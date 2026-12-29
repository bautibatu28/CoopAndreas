#include "stdafx.h"
#include "CEmoteSync.h"
#include "CServerTime.h"
#include "CIntoxication.h"
#include "CModLog.h"
#include <CTaskSimpleRunNamedAnim.h>
#include <CObject.h>
#include <FxManager_c.h>
#include <FxSystem_c.h>

using namespace EmoteShared;

static constexpr int MODEL_BEER_BOTTLE = 1484;
static constexpr int MODEL_CIGARETTE = 1485;
static constexpr int ANIM_DRINK_BEER = 299;  // drnkbr_prtl
static constexpr int ANIM_SMOKE = 300;       // smkcig_prtl

static constexpr int EMOTE_CIGARETTE = 40;
static constexpr int EMOTE_JOINT = 41;
static constexpr int EMOTE_BEER = 42;

static const SEmote aEmotes[] = {
    {1, "dnce_M_a", "DANCING"},
    {2, "dnce_M_b", "DANCING"},
    {3, "dnce_M_c", "DANCING"},
    {4, "dnce_M_d", "DANCING"},
    {5, "dnce_M_e", "DANCING"},
    {6, "dance_loop", "DANCING"},
    {7, "DAN_Loop_A", "DANCING"},
    {8, "STR_Loop_A", "STRIP"},
    {20, "RAP_A_Loop", "RAPPING"},
    {21, "RAP_B_Loop", "RAPPING"},
    {22, "RAP_C_Loop", "RAPPING"},
    {23, "bd_clap", "DANCING"},
    {24, "wave_loop", "ON_LOOKERS"},
    {25, "Laugh_01", "RAPPING"},
    {EMOTE_CIGARETTE, "smkcig_prtl", "GANGS", MODEL_CIGARETTE, ANIM_SMOKE, 8, 10000, 2700},
    {EMOTE_JOINT, "smkcig_prtl", "GANGS", MODEL_CIGARETTE, ANIM_SMOKE, 6, 9500, 2700},
    {EMOTE_BEER, "drnkbr_prtl", "GANGS", MODEL_BEER_BOTTLE, ANIM_DRINK_BEER, 10, 5500, 0},

    // for two players, see CInteractionSync
    {60, "Playa_Kiss_01", "KISSING", 0, 0, 0, 0, 0, 5000},
    {61, "Grlfrd_Kiss_01", "KISSING", 0, 0, 0, 0, 0, 4170},
    {62, "Playa_Kiss_02", "KISSING", 0, 0, 0, 0, 0, 5770},
    {63, "Grlfrd_Kiss_02", "KISSING", 0, 0, 0, 0, 0, 5770},
    {64, "Playa_Kiss_03", "KISSING", 0, 0, 0, 0, 0, 7000},
    {65, "Grlfrd_Kiss_03", "KISSING", 0, 0, 0, 0, 0, 7000},
    {70, "hndshkaa", "GANGS", 0, 0, 0, 0, 0, 4000},
    {72, "hndshkba", "GANGS", 0, 0, 0, 0, 0, 2330},
    {74, "hndshkca", "GANGS", 0, 0, 0, 0, 0, 3330},
    {75, "hndshkcb", "GANGS", 0, 0, 0, 0, 0, 3330},
    {76, "hndshkfa", "GANGS", 0, 0, 0, 0, 0, 4170},
    {77, "hndshkfa_swt", "GANGS", 0, 0, 0, 0, 0, 4170},

    // to bury something, see CErrand
    {90, "BOM_Plant_Loop", "BOMBER"},
};

static constexpr int FIRST_ANIM_BLOCK_MODEL = 25575;
static constexpr int KEY_THRESHOLD = 30;
static constexpr int ANIM_GROUP_GANGS_ID = 52;
static constexpr uint32_t FIRST_ITEM_USE_DELAY_MS = 700;

// the same flags as TASK_PLAY_ANIM uses for a looped animation: partial, looped, removed when finished
static constexpr int EMOTE_ANIM_FLAGS = 0x10 | 0x2 | 0x8;
static constexpr int EMOTE_ONCE_ANIM_FLAGS = 0x10 | 0x8;
static constexpr float BLEND_DELTA = 4.0f;
static constexpr uint32_t PARTNER_TIMEOUT_MS = 1500;

static constexpr uint32_t START_TIMEOUT_MS = 2000;
static constexpr uint32_t REMOTE_STANDSTILL_TIMEOUT_MS = 1000;
static constexpr uint32_t REMOTE_RESTART_COOLDOWN_MS = 1000;
static constexpr uint32_t MAX_TIME_IN_AIR_MS = 500;
static constexpr float MAX_ANIM_DRIFT = 0.25f;
static constexpr float MAX_PAIRED_ANIM_DRIFT = 0.05f;  // the hands have to meet

std::vector<CEmoteSync::SRemote> CEmoteSync::ms_aRemotes;

// how much of an emote that is played once has passed
static uint32_t GetElapsed(uint32_t startedAt)
{
    int32_t elapsed = static_cast<int32_t>(g_serverTime - startedAt);
    return static_cast<uint32_t>(std::max(elapsed, 0));
}

static const SEmote* FindEmote(int id)
{
    for (const SEmote& emote : aEmotes)
    {
        if (emote.id == id)
        {
            return &emote;
        }
    }
    return nullptr;
}

// false - it isn't loaded yet, try again in the next frame
static bool LoadAnimBlock(const char* name)
{
    int index = CAnimManager::GetAnimationBlockIndex(name);
    if (index < 0)
    {
        return false;
    }
    if (CAnimManager::ms_aAnimBlocks[index].bLoaded)
    {
        return true;
    }
    CStreaming::RequestModel(FIRST_ANIM_BLOCK_MODEL + index, eStreamingFlags::GAME_REQUIRED);
    return false;
}

static bool LoadItemModel(int model)
{
    if (CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED)
    {
        return true;
    }
    CStreaming::RequestModel(model, eStreamingFlags::GAME_REQUIRED);
    return false;
}

static CTask* GetPrimaryTask(CPlayerPed* pPed)
{ return pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks[TASK_PRIMARY_PRIMARY]; }

// Missions use the same slot and the same task for their own animations, so check that it is really ours
static CTaskSimpleRunNamedAnim* GetEmoteTask(CPlayerPed* pPed)
{
    CTask* pTask = GetPrimaryTask(pPed);
    if (!pTask || pTask->GetTaskType() != TASK_SIMPLE_NAMED_ANIM)
    {
        return nullptr;
    }

    auto pAnimTask = static_cast<CTaskSimpleRunNamedAnim*>(pTask);
    for (const SEmote& emote : aEmotes)
    {
        if (emote.itemModel == 0 && _stricmp(pAnimTask->m_animName, emote.animName) == 0 &&
            _stricmp(pAnimTask->m_animGroupName, emote.animBlock) == 0)
        {
            return pAnimTask;
        }
    }
    return nullptr;
}

static CTask* GetHoldTask(CPlayerPed* pPed)
{
    CTask* pTask = pPed->m_pIntelligence->m_TaskMgr.m_aSecondaryTasks[TASK_SECONDARY_PARTIAL_ANIM];
    return pTask && pTask->GetTaskType() == TASK_SIMPLE_HOLD_ENTITY ? pTask : nullptr;
}

// 0 - nothing, or it isn't one of ours
static int GetHeldItem(CPlayerPed* pPed)
{
    CEntity* pEntity = GetHoldTask(pPed) ? pPed->GetEntityThatThisPedIsHolding() : nullptr;
    int model = pEntity ? pEntity->m_nModelIndex : 0;
    return model == MODEL_BEER_BOTTLE || model == MODEL_CIGARETTE ? model : 0;
}

static bool IsPlaying(CPlayerPed* pPed, const SEmote& emote)
{
    if (emote.itemModel != 0)
    {
        return GetHeldItem(pPed) == emote.itemModel;
    }
    CTaskSimpleRunNamedAnim* pTask = GetEmoteTask(pPed);
    return pTask && _stricmp(pTask->m_animName, emote.animName) == 0;
}

// The task of the game stays forever with nothing in the hand after the thing is dropped. While it is there the weapon isn't
// drawn, nothing else can be held and the skin can't be changed
static void RemoveEmptyHoldTask(CPlayerPed* pPed)
{
    CTask* pTask = GetHoldTask(pPed);
    if (!pTask || pPed->GetEntityThatThisPedIsHolding())
    {
        return;
    }
    pTask->MakeAbortable(pPed, ABORT_PRIORITY_URGENT, nullptr);  // stop the animation too
    pPed->m_pIntelligence->m_TaskMgr.SetTaskSecondary(nullptr, TASK_SECONDARY_PARTIAL_ANIM);
}

static void ClearEmoteTask(CPlayerPed* pPed)
{
    if (GetEmoteTask(pPed))
    {
        pPed->m_pIntelligence->m_TaskMgr.SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);
    }
    if (GetHeldItem(pPed) != 0)
    {
        pPed->DropEntityThatThisPedIsHolding(true);  // and delete it
    }
    RemoveEmptyHoldTask(pPed);
}

// The game attaches the smoke to the head by a pointer into the model of the ped, and it is left dangling when the model is
// changed while the smoke is still there. So the smoke only starts at the head and it is free afterwards
static void ExhaleSmoke(CPlayerPed* pPed)
{
    static constexpr int BONE_ID_HEAD = 5;
    static constexpr float MAX_HEAD_DISTANCE = 3.0f;

    RpHAnimHierarchy* pHierarchy = pPed->m_pRwClump ? GetAnimHierarchyFromSkinClump(pPed->m_pRwClump) : nullptr;
    int index = pHierarchy ? RpHAnimIDGetIndex(pHierarchy, BONE_ID_HEAD) : -1;
    if (index < 0)
    {
        return;
    }

    RwV3d head{};
    pPed->GetBonePosition(head, BONE_ID_HEAD, true);  // it updates the bones if they are old

    RwMatrix matrix = RpHAnimHierarchyGetMatrixArray(pHierarchy)[index];
    matrix.flags = 0;
    matrix.pos.x += matrix.up.x * 0.1f;
    matrix.pos.y += matrix.up.y * 0.1f;
    matrix.pos.z += matrix.up.z * 0.1f;

    // the bones aren't ready if the ped has never been drawn, it is false for NaN too
    CVector distance = CVector(matrix.pos.x, matrix.pos.y, matrix.pos.z) - pPed->GetPosition();
    if (!(distance.Magnitude() < MAX_HEAD_DISTANCE))
    {
        return;
    }

    static char fxName[] = "exhale";
    RwMatrix* pNoParent = nullptr;
    if (FxSystem_c* pFx = g_fxMan.CreateFxSystem(fxName, &matrix, pNoParent, false))
    {
        pFx->PlayAndKill();
    }
}

static bool Play(CPlayerPed* pPed, const SEmote& emote)
{
    if (!LoadAnimBlock(emote.animBlock))
    {
        return false;
    }

    if (emote.itemModel != 0)
    {
        if (!LoadItemModel(emote.itemModel))
        {
            return false;
        }
        ClearEmoteTask(pPed);
        if (pPed->m_pIntelligence->m_TaskMgr.m_aSecondaryTasks[TASK_SECONDARY_PARTIAL_ANIM])
        {
            return false;  // the hands are busy with something of the game
        }
        pPed->GiveObjectToPedToHold(emote.itemModel, true);
        return GetHeldItem(pPed) == emote.itemModel;
    }
    ClearEmoteTask(pPed);

    // the on foot task is suspended by the emote, so it won't stop the ped by itself
    pPed->m_pPlayerData->m_fMoveBlendRatio = 0.0f;
    pPed->SetMoveState(PEDMOVE_STILL);

    auto pTask = new CTaskSimpleRunNamedAnim(emote.animName, emote.animBlock,
        emote.durationMs != 0 ? EMOTE_ONCE_ANIM_FLAGS : EMOTE_ANIM_FLAGS, BLEND_DELTA, -1, false, false, false, false);
    pPed->m_pIntelligence->m_TaskMgr.SetTask(pTask, TASK_PRIMARY_PRIMARY, false);
    return true;
}

// The position in the animation depends only on the server time, so everyone who dances the same is in step
static void AlignAnimation(CPlayerPed* pPed, const SEmote& emote, uint32_t startedAt)
{
    CTaskSimpleRunNamedAnim* pTask = GetEmoteTask(pPed);
    if (!pTask || !pTask->m_pAnim || !pTask->m_pAnim->m_pHierarchy)
    {
        return;
    }

    float total = pTask->m_pAnim->m_pHierarchy->m_fTotalTime;
    uint32_t totalMs = static_cast<uint32_t>(total * 1000.0f);
    if (totalMs < 100)
    {
        return;
    }

    float target = (g_serverTime % totalMs) / 1000.0f;
    float drift = fabsf(pTask->m_pAnim->m_fCurrentTime - target);
    float maxDrift = MAX_ANIM_DRIFT;
    if (emote.durationMs != 0)
    {
        target = GetElapsed(startedAt) / 1000.0f;
        if (target > total - MAX_ANIM_DRIFT)
        {
            return;  // it is about to finish by itself
        }
        drift = fabsf(pTask->m_pAnim->m_fCurrentTime - target);
        maxDrift = MAX_PAIRED_ANIM_DRIFT;
    }
    else
    {
        drift = std::min(drift, total - drift);
    }
    if (drift > maxDrift)
    {
        pTask->m_pAnim->SetCurrentTime(target);
    }
}

static bool IsOnFootAndAlive(CPlayerPed* pPed)
{
    return pPed && pPed->m_pIntelligence && pPed->m_pPlayerData && pPed->m_pRwObject && pPed->IsAlive() &&
           !pPed->m_nPedFlags.bInVehicle && !CUtil::IsPedHasJetpack(pPed) && !pPed->m_pIntelligence->GetTaskSwim();
}

static bool IsWantingToMove(const CControllerState& state)
{
    return abs(state.LeftStickX) > KEY_THRESHOLD || abs(state.LeftStickY) > KEY_THRESHOLD || state.ButtonSquare ||
           state.ButtonTriangle || state.ButtonCross || state.ButtonCircle || state.RightShoulder1 ||
           state.ShockButtonL;
}

static bool IsUsingHands(const CControllerState& state)
{ return state.ButtonCircle || state.RightShoulder1; }

static bool IsStandingStill(CPlayerPed* pPed)
{ return pPed->m_nMoveState <= PEDMOVE_TURN_R; }

void CEmoteSync::Reset()
{
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        Finish(pPed);
    }
    ms_nEmote = EMOTE_NONE;
    ms_nRequested = EMOTE_NONE;
    ms_aRemotes.clear();
}

bool CEmoteSync::IsDancing()
{
    const SEmote* pEmote = FindEmote(ms_nEmote);
    return pEmote && pEmote->itemModel == 0;
}

// true - it has just been used
bool CEmoteSync::ProcessItem(CPlayerPed* pPed, const SEmote& emote, SItemUse& use)
{
    uint32_t now = GetTickCount();

    if (use.exhaleAt != 0 && now >= use.exhaleAt)
    {
        use.exhaleAt = 0;
        ExhaleSmoke(pPed);
    }

    if (now < use.nextAt || use.uses >= emote.itemUses)
    {
        return false;
    }

    // CTaskSimpleHoldEntity::PlayAnim
    plugin::CallMethod<0x691720, CTask*, int, int>(GetHoldTask(pPed), emote.itemAnimId, ANIM_GROUP_GANGS_ID);
    use.uses++;
    use.nextAt = now + emote.itemUseMs;
    use.exhaleAt = emote.itemExhaleMs != 0 ? now + emote.itemExhaleMs : 0;
    return true;
}

bool CEmoteSync::IsAllowed()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!IsOnFootAndAlive(pPed) || CPad::GetPad(0)->DisablePlayerControls != 0 || CCutsceneMgr::ms_running ||
        CUtil::IsDucked(pPed) || pPed->m_pAttachedTo)
    {
        return false;
    }

    // jumping, climbing, getting in a car, or the mission has something for the player to do
    return !GetPrimaryTask(pPed) || GetEmoteTask(pPed);
}

void CEmoteSync::Send(int emote)
{
    if (!CNetwork::m_bAuthenticated)
    {
        return;
    }
    Packets::Emotes::PlayerEmote packet{};
    packet.emote = emote;
    packet.startedAt = ms_nStartedAt;
    GetPacketFactory().Send(packet);
    ms_nLastSentAt = GetTickCount();
}

void CEmoteSync::Start(int emote)
{
    if (!FindEmote(emote) || !IsAllowed())
    {
        return;
    }
    ms_nRequested = emote;
    ms_nRequestedAt = GetTickCount();
}

void CEmoteSync::StartPaired(int emote, uint32_t startedAt)
{
    const SEmote* pEmote = FindEmote(emote);
    if (!pEmote || !IsAllowed())
    {
        return;
    }
    ms_nRequested = emote;
    ms_nRequestedAt = GetTickCount();
    ms_nStartedAt = startedAt;
}

void CEmoteSync::Preload(int emote)
{
    if (const SEmote* pEmote = FindEmote(emote))
    {
        LoadAnimBlock(pEmote->animBlock);
    }
}

// The other player has walked away
bool CEmoteSync::IsPartnerGone()
{
    if (GetElapsed(ms_nStartedAt) < PARTNER_TIMEOUT_MS)
    {
        return false;
    }
    return std::none_of(ms_aRemotes.begin(), ms_aRemotes.end(), [](const SRemote& remote)
        { return remote.emote != EMOTE_NONE && remote.emoteStartedAt == ms_nStartedAt; });
}

void CEmoteSync::Stop()
{
    ms_nRequested = EMOTE_NONE;
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        Finish(pPed);
    }
}

void CEmoteSync::PutAwayItem()
{
    const SEmote* pEmote = FindEmote(ms_nEmote);
    if (pEmote && pEmote->itemModel != 0)
    {
        Stop();
    }
}

void CEmoteSync::Finish(CPlayerPed* pPed)
{
    if (!IsActive())
    {
        return;
    }

    CModLog::Note("este jugador termino la accion %d", ms_nEmote);
    ms_nEmote = EMOTE_NONE;
    ms_bWeaponPutAway = false;
    if (pPed->m_pIntelligence)
    {
        ClearEmoteTask(pPed);
    }
    if (pPed->m_pPlayerData && pPed->m_pPlayerData->m_nChosenWeapon == 0)
    {
        pPed->m_pPlayerData->m_nChosenWeapon = static_cast<uint8_t>(ms_nSavedWeaponSlot);
    }
    Send(EMOTE_NONE);
}

void CEmoteSync::ProcessLocal()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed)
    {
        return;
    }

    uint32_t now = GetTickCount();
    bool allowed = IsAllowed();
    bool wantsToMove = IsWantingToMove(CPad::GetPad(0)->NewState);

    if (pPed->m_nPedFlags.bIsStanding)
    {
        ms_nLastStandingAt = now;
    }
    bool inAir = now - ms_nLastStandingAt > MAX_TIME_IN_AIR_MS;

    if (ms_nRequested != EMOTE_NONE)
    {
        if (!allowed || inAir || now - ms_nRequestedAt > START_TIMEOUT_MS)
        {
            ms_nRequested = EMOTE_NONE;
        }
        else if ((FindEmote(ms_nRequested)->itemModel != 0 || (!wantsToMove && IsStandingStill(pPed))) &&
                 Play(pPed, *FindEmote(ms_nRequested)))
        {
            if (!IsActive())
            {
                ms_nSavedWeaponSlot = pPed->m_pPlayerData->m_nChosenWeapon;
            }
            ms_nEmote = ms_nRequested;
            if (FindEmote(ms_nEmote)->durationMs == 0)
            {
                ms_nStartedAt = g_serverTime;
            }
            ms_nRequested = EMOTE_NONE;
            ms_item = SItemUse();
            ms_item.nextAt = now + FIRST_ITEM_USE_DELAY_MS;
            Send(ms_nEmote);
            CModLog::Note("este jugador empezo la accion %d (skin %d)", ms_nEmote, pPed->m_nModelIndex);
        }
    }

    if (!IsActive())
    {
        return;
    }

    const SEmote& emote = *FindEmote(ms_nEmote);
    if (emote.itemModel != 0)
    {
        // the player can walk, run and jump with it
        bool isOver = ms_item.uses >= emote.itemUses && now >= ms_item.nextAt;
        if (!IsOnFootAndAlive(pPed) || CCutsceneMgr::ms_running || isOver || !IsPlaying(pPed, emote) ||
            IsUsingHands(CPad::GetPad(0)->NewState))
        {
            Finish(pPed);
            return;
        }

        if (ProcessItem(pPed, emote, ms_item))
        {
            if (ms_nEmote == EMOTE_BEER)
            {
                CIntoxication::AddAlcohol(0.045f);
            }
            else if (ms_nEmote == EMOTE_JOINT)
            {
                CIntoxication::AddWeed(0.12f);
            }
        }
    }
    else if (!allowed || inAir || wantsToMove || !IsPlaying(pPed, emote))
    {
        Finish(pPed);
        return;
    }

    // nothing in the hands, the game takes the weapon back when it is over
    if (ms_bWeaponPutAway && pPed->m_pPlayerData->m_nChosenWeapon != 0)
    {
        // the player has just taken a weapon, don't fight with him over it
        Finish(pPed);
        return;
    }
    pPed->m_pPlayerData->m_nChosenWeapon = 0;
    ms_bWeaponPutAway = true;

    if (emote.durationMs != 0 && IsPartnerGone())
    {
        Finish(pPed);
        return;
    }
    AlignAnimation(pPed, emote, ms_nStartedAt);

    if (now - ms_nLastSentAt >= HEARTBEAT_MS)
    {
        Send(ms_nEmote);
    }
}

void CEmoteSync::HandlePacket(const Packets::Emotes::PlayerEmote& packet)
{
    playerid_t playerid = packet.senderPlayerid.value;

    auto it = std::find_if(ms_aRemotes.begin(), ms_aRemotes.end(),
        [&](const SRemote& remote) { return remote.playerid == playerid; });

    if (it == ms_aRemotes.end())
    {
        if (packet.emote == EMOTE_NONE)
        {
            return;
        }
        SRemote remote{};
        remote.playerid = playerid;
        ms_aRemotes.push_back(remote);
        it = ms_aRemotes.end() - 1;
    }

    if (it->emote != packet.emote || it->emoteStartedAt != packet.startedAt)
    {
        it->emote = packet.emote;
        it->emoteStartedAt = packet.startedAt;
        it->waitingSince = GetTickCount();
        it->startedAt = 0;
        it->item = SItemUse();
        it->item.nextAt = GetTickCount() + FIRST_ITEM_USE_DELAY_MS;
    }
    it->heardAt = GetTickCount();
}

void CEmoteSync::ProcessRemote()
{
    uint32_t now = GetTickCount();

    for (size_t i = 0; i < ms_aRemotes.size();)
    {
        SRemote& remote = ms_aRemotes[i];
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(remote.playerid);
        CPlayerPed* pPed = pNetworkPlayer ? pNetworkPlayer->m_pPed : nullptr;
        bool isUsable = IsOnFootAndAlive(pPed);

        if (!pNetworkPlayer || remote.emote == EMOTE_NONE || now - remote.heardAt > TIMEOUT_MS)
        {
            CModLog::Note("el jugador %d termino la accion", static_cast<int>(remote.playerid.value()));
            if (pPed && pPed->m_pIntelligence)
            {
                ClearEmoteTask(pPed);
            }
            ms_aRemotes.erase(ms_aRemotes.begin() + i);
            continue;
        }
        i++;

        // the emote may be unknown if the other player has a newer version
        const SEmote* pEmote = FindEmote(remote.emote);
        if (!isUsable || !pEmote)
        {
            continue;
        }

        if (IsPlaying(pPed, *pEmote))
        {
            if (pEmote->itemModel != 0)
            {
                ProcessItem(pPed, *pEmote, remote.item);
            }
            else
            {
                AlignAnimation(pPed, *pEmote, remote.emoteStartedAt);
            }
            continue;
        }

        if (pEmote->durationMs != 0 && GetElapsed(remote.emoteStartedAt) + 300 >= pEmote->durationMs)
        {
            continue;  // it is over, don't start it again
        }

        if (pEmote->itemModel == 0 && GetPrimaryTask(pPed) && !GetEmoteTask(pPed))
        {
            continue;  // busy
        }

        if (remote.startedAt != 0 && now - remote.startedAt < REMOTE_RESTART_COOLDOWN_MS)
        {
            continue;
        }

        // it takes a moment until the ped arrives where the player has stopped
        bool isStill = pEmote->itemModel != 0 ||
                       (IsStandingStill(pPed) && !IsWantingToMove(pNetworkPlayer->m_newControllerState));
        if (!isStill && now - remote.waitingSince < REMOTE_STANDSTILL_TIMEOUT_MS)
        {
            continue;
        }

        if (Play(pPed, *pEmote))
        {
            remote.startedAt = now;
            remote.waitingSince = now;
            CModLog::Note("el jugador %d empezo la accion %d (skin %d)", static_cast<int>(remote.playerid.value()), remote.emote,
                pPed->m_nModelIndex);
        }
    }
}

void CEmoteSync::Process()
{
    ProcessLocal();
    ProcessRemote();
}
