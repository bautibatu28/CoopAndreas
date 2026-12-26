#include "stdafx.h"
#include "CEmoteSync.h"
#include "CServerTime.h"
#include <CTaskSimpleRunNamedAnim.h>

using namespace EmoteShared;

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
};

static constexpr int FIRST_ANIM_BLOCK_MODEL = 25575;
static constexpr int KEY_THRESHOLD = 30;

// the same flags as TASK_PLAY_ANIM uses for a looped animation: partial, looped, removed when finished
static constexpr int EMOTE_ANIM_FLAGS = 0x10 | 0x2 | 0x8;
static constexpr float BLEND_DELTA = 4.0f;

static constexpr uint32_t START_TIMEOUT_MS = 2000;
static constexpr uint32_t REMOTE_STANDSTILL_TIMEOUT_MS = 1000;
static constexpr uint32_t REMOTE_RESTART_COOLDOWN_MS = 1000;
static constexpr uint32_t MAX_TIME_IN_AIR_MS = 500;
static constexpr float MAX_ANIM_DRIFT = 0.25f;

std::vector<CEmoteSync::SRemote> CEmoteSync::ms_aRemotes;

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
        if (_stricmp(pAnimTask->m_animName, emote.animName) == 0 &&
            _stricmp(pAnimTask->m_animGroupName, emote.animBlock) == 0)
        {
            return pAnimTask;
        }
    }
    return nullptr;
}

static bool IsPlaying(CPlayerPed* pPed, const SEmote& emote)
{
    CTaskSimpleRunNamedAnim* pTask = GetEmoteTask(pPed);
    return pTask && _stricmp(pTask->m_animName, emote.animName) == 0;
}

static void ClearEmoteTask(CPlayerPed* pPed)
{
    if (GetEmoteTask(pPed))
    {
        pPed->m_pIntelligence->m_TaskMgr.SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);
    }
}

static bool Play(CPlayerPed* pPed, const SEmote& emote)
{
    if (!LoadAnimBlock(emote.animBlock))
    {
        return false;
    }

    // the on foot task is suspended by the emote, so it won't stop the ped by itself
    pPed->m_pPlayerData->m_fMoveBlendRatio = 0.0f;
    pPed->SetMoveState(PEDMOVE_STILL);

    auto pTask = new CTaskSimpleRunNamedAnim(
        emote.animName, emote.animBlock, EMOTE_ANIM_FLAGS, BLEND_DELTA, -1, false, false, false, false);
    pPed->m_pIntelligence->m_TaskMgr.SetTask(pTask, TASK_PRIMARY_PRIMARY, false);
    return true;
}

// The position in the animation depends only on the server time, so everyone who dances the same is in step
static void AlignAnimation(CPlayerPed* pPed)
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
    drift = std::min(drift, total - drift);
    if (drift > MAX_ANIM_DRIFT)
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

bool CEmoteSync::IsAllowed()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!IsOnFootAndAlive(pPed) || CPad::GetPad(0)->DisablePlayerControls != 0 || CCutsceneMgr::ms_running ||
        CUtil::IsDucked(pPed))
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

void CEmoteSync::Stop()
{
    ms_nRequested = EMOTE_NONE;
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        Finish(pPed);
    }
}

void CEmoteSync::Finish(CPlayerPed* pPed)
{
    if (!IsActive())
    {
        return;
    }

    ms_nEmote = EMOTE_NONE;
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
        else if (!wantsToMove && IsStandingStill(pPed) && Play(pPed, *FindEmote(ms_nRequested)))
        {
            if (!IsActive())
            {
                ms_nSavedWeaponSlot = pPed->m_pPlayerData->m_nChosenWeapon;
            }
            ms_nEmote = ms_nRequested;
            ms_nRequested = EMOTE_NONE;
            Send(ms_nEmote);
        }
    }

    if (!IsActive())
    {
        return;
    }

    if (!allowed || inAir || wantsToMove || !IsPlaying(pPed, *FindEmote(ms_nEmote)))
    {
        Finish(pPed);
        return;
    }

    // nothing in the hands, the game takes the weapon back when it is over
    pPed->m_pPlayerData->m_nChosenWeapon = 0;

    AlignAnimation(pPed);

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

    if (it->emote != packet.emote)
    {
        it->emote = packet.emote;
        it->waitingSince = GetTickCount();
        it->startedAt = 0;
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
            AlignAnimation(pPed);
            continue;
        }

        if (GetPrimaryTask(pPed) && !GetEmoteTask(pPed))
        {
            continue;  // busy
        }

        if (remote.startedAt != 0 && now - remote.startedAt < REMOTE_RESTART_COOLDOWN_MS)
        {
            continue;
        }

        // it takes a moment until the ped arrives where the player has stopped
        bool isStill = IsStandingStill(pPed) && !IsWantingToMove(pNetworkPlayer->m_newControllerState);
        if (!isStill && now - remote.waitingSince < REMOTE_STANDSTILL_TIMEOUT_MS)
        {
            continue;
        }

        if (Play(pPed, *pEmote))
        {
            remote.startedAt = now;
            remote.waitingSince = now;
        }
    }
}

void CEmoteSync::Process()
{
    ProcessLocal();
    ProcessRemote();
}
