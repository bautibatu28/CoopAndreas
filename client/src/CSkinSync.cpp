#include "stdafx.h"
#include "CSkinSync.h"
#include "SkinList.h"

using namespace EmoteShared;

static constexpr int MODEL_CJ = 0;
static constexpr uint32_t SEND_DELAY_MS = 600;  // the player is still looking for the skin
static const char* SAVE_FILE_NAME = "CoopAndreas_skin.txt";

std::vector<CSkinSync::SRemote> CSkinSync::ms_aRemotes;

static bool bClothesSkipped = false;

// requested by us and not released yet
static std::vector<int> aRequestedModels;

// The clothes can be put only on CJ, for any other model it would spoil the pedestrian
static void __cdecl CClothes__ConstructPedModel_Hook(
    unsigned int model, CPedClothesDesc& newClothes, const CPedClothesDesc* pOldClothes, bool isCutscene)
{
    if (model != MODEL_CJ)
    {
        bClothesSkipped = true;
        return;
    }

    // the old clothes haven't really been put on, so don't rely on them
    if (bClothesSkipped)
    {
        bClothesSkipped = false;
        pOldClothes = nullptr;
    }
    CClothes::ConstructPedModel(model, newClothes, pOldClothes, isCutscene);
}

static bool IsValidSkin(int model)
{
    return std::any_of(std::begin(aSkins), std::end(aSkins), [&](const SSkin& skin) { return skin.model == model; });
}

// Only while the ped doesn't do anything special, because its animations are started over
static bool CanChangeModel(CPlayerPed* pPed)
{
    if (!pPed || !pPed->m_pRwObject || !pPed->m_pIntelligence || !pPed->IsAlive() || pPed->m_nPedFlags.bInVehicle ||
        !pPed->m_nPedFlags.bIsStanding || CCutsceneMgr::ms_running || CUtil::IsPedHasJetpack(pPed))
    {
        return false;
    }

    CTaskManager& tasks = pPed->m_pIntelligence->m_TaskMgr;
    for (int i = TASK_PRIMARY_PHYSICAL_RESPONSE; i <= TASK_PRIMARY_PRIMARY; i++)
    {
        if (tasks.m_aPrimaryTasks[i])
        {
            return false;
        }
    }
    return !tasks.m_aSecondaryTasks[TASK_SECONDARY_ATTACK] && !tasks.m_aSecondaryTasks[TASK_SECONDARY_DUCK] &&
           !tasks.m_aSecondaryTasks[TASK_SECONDARY_PARTIAL_ANIM];
}

static void ApplyModel(CPlayerPed* pPed, int model)
{
    if (CTask* pTask = pPed->m_pIntelligence->m_TaskMgr.m_aSecondaryTasks[TASK_SECONDARY_IK])
    {
        pTask->MakeAbortable(pPed, ABORT_PRIORITY_IMMEDIATE, nullptr);
    }

    unsigned int animGroup = pPed->m_nAnimGroup;
    pPed->DeleteRwObject();
    pPed->m_nModelIndex = static_cast<unsigned short>(-1);
    pPed->SetModelIndex(model);
    pPed->m_nAnimGroup = animGroup;

    if (model == MODEL_CJ)
    {
        CClothes::RebuildPlayer(pPed, false);
    }
}

static void RequestSkinModel(int model)
{
    if (std::find(aRequestedModels.begin(), aRequestedModels.end(), model) == aRequestedModels.end())
    {
        aRequestedModels.push_back(model);
    }
    CStreaming::RequestModel(model, eStreamingFlags::GAME_REQUIRED);
}

// it stays in the memory while somebody uses it
static void ReleaseSkinModel(int model)
{
    aRequestedModels.erase(std::remove(aRequestedModels.begin(), aRequestedModels.end(), model), aRequestedModels.end());
    CStreaming::SetModelIsDeletable(model);
    CStreaming::SetModelTxdIsDeletable(model);
}

static void UpdateModel(CPlayerPed* pPed, int model)
{
    if (!pPed || pPed->m_nModelIndex == model || !CanChangeModel(pPed))
    {
        return;
    }

    if (model != MODEL_CJ && CStreaming::ms_aInfoForModel[model].m_nLoadState != LOADSTATE_LOADED)
    {
        RequestSkinModel(model);
        return;
    }

    ApplyModel(pPed, model);

    if (model != MODEL_CJ)
    {
        ReleaseSkinModel(model);
    }
}

void CSkinSync::Init()
{
    patch::RedirectCall(0x5A834D, CClothes__ConstructPedModel_Hook);  // CClothes::RebuildPlayer
}

void CSkinSync::Load()
{
    ms_bLoaded = true;
    if (FILE* file = fopen(SAVE_FILE_NAME, "r"))
    {
        int skin = 0;
        if (fscanf(file, "%d", &skin) == 1 && IsValidSkin(skin))
        {
            ms_nSkin = skin;
        }
        fclose(file);
    }
}

void CSkinSync::Save()
{
    if (FILE* file = fopen(SAVE_FILE_NAME, "w"))
    {
        fprintf(file, "%d\n", ms_nSkin);
        fclose(file);
    }
}

void CSkinSync::Reset()
{
    if (!ms_bLoaded)
    {
        Load();
    }
    ms_aRemotes.clear();
    ms_nSentSkin = MODEL_CJ;  // everyone is CJ by default
    ms_nLastSentAt = 0;
}

void CSkinSync::Select(int skin)
{
    if (IsValidSkin(skin) && skin != ms_nSkin)
    {
        ms_nSkin = skin;
        ms_nSelectedAt = GetTickCount();
    }
}

void CSkinSync::Send()
{
    Packets::Emotes::PlayerSkin packet{};
    packet.skin = ms_nSkin;
    GetPacketFactory().Send(packet);
    ms_nLastSentAt = GetTickCount();
}

void CSkinSync::HandlePacket(const Packets::Emotes::PlayerSkin& packet)
{
    if (!IsValidSkin(packet.skin))
    {
        return;
    }

    for (SRemote& remote : ms_aRemotes)
    {
        if (remote.playerid == packet.senderPlayerid.value)
        {
            remote.skin = packet.skin;
            return;
        }
    }

    SRemote remote{};
    remote.playerid = packet.senderPlayerid.value;
    remote.skin = packet.skin;
    ms_aRemotes.push_back(remote);
}

void CSkinSync::Process()
{
    uint32_t now = GetTickCount();

    UpdateModel(FindPlayerPed(0), ms_nSkin);

    if (ms_nSkin != ms_nSentSkin)
    {
        if (now - ms_nSelectedAt >= SEND_DELAY_MS)
        {
            ms_nSentSkin = ms_nSkin;
            Send();
            Save();
        }
    }
    else if (ms_nSkin != MODEL_CJ && now - ms_nLastSentAt >= SKIN_HEARTBEAT_MS)
    {
        Send();  // for the players who have joined later
    }

    for (size_t i = 0; i < ms_aRemotes.size();)
    {
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(ms_aRemotes[i].playerid);
        if (!pNetworkPlayer)
        {
            ms_aRemotes.erase(ms_aRemotes.begin() + i);
            continue;
        }
        UpdateModel(pNetworkPlayer->m_pPed, ms_aRemotes[i].skin);
        i++;
    }

    // the skins which have been skipped before they were loaded
    for (int model : std::vector<int>(aRequestedModels))
    {
        bool isWanted = ms_nSkin == model || std::any_of(ms_aRemotes.begin(), ms_aRemotes.end(),
                                                 [&](const SRemote& remote) { return remote.skin == model; });
        if (!isWanted)
        {
            ReleaseSkinModel(model);
        }
    }
}
