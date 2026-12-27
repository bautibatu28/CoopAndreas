#include "stdafx.h"
#include "CSkinSync.h"
#include "CCustomSkins.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "SkinList.h"

using namespace EmoteShared;

static constexpr int MODEL_CJ = 0;
static constexpr int MODEL_DEFAULT_PED = 7;  // MALE01, the game breaks if it isn't in the memory
static constexpr uint32_t SEND_DELAY_MS = 600;  // the player is still looking for the skin
static const char* SAVE_FILE_NAME = "CoopAndreas_skin.txt";

std::vector<CSkinSync::SRemote> CSkinSync::ms_aRemotes;

static bool bClothesSkipped = false;

// Kept in the memory by us and not released yet. The game keeps some of the pedestrians by itself (the default one, the police,
// the gangs), they must not be here, or it would look for them after they are gone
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

// CClothes::PlayerClothes, what the last player who was dressed has on
static CPedClothesDesc& lastClothes = *reinterpret_cast<CPedClothesDesc*>(0xBC1C78);

// CJ of the cutscenes has only a model of his own, the textures are the ones of the last player who was dressed. There is only
// one player in the original game, but here it may be somebody else with other clothes. CJ came out with them, and the game
// crashed if he had glasses, a hat, a chain or a watch and the other one hadn't
static void __cdecl CClothes__ConstructPedModel_Cutscene_Hook(
    unsigned int model, CPedClothesDesc& newClothes, const CPedClothesDesc* pOldClothes, bool isCutscene)
{
    if (CStreaming::ms_aInfoForModel[MODEL_CJ].m_nLoadState == LOADSTATE_LOADED)
    {
        CClothes::ConstructPedModel(MODEL_CJ, newClothes, nullptr, false);
        lastClothes = newClothes;
        bClothesSkipped = false;
    }
    CClothes::ConstructPedModel(model, newClothes, pOldClothes, isCutscene);
}

// CClothesBuilder::ConstructGeometryAndSkinArrays. It can't put a part of the clothes without its texture
static void __cdecl ConstructGeometryAndSkinArrays_Hook(RpHAnimHierarchy* pBones, RpGeometry** ppGeometry,
    RwMatrixWeights** ppWeights, RwUInt32** ppIndices, unsigned int count, RpGeometry** ppParts, RpMaterial** ppMaterials)
{
    for (unsigned int i = 0; i < count; i++)
    {
        if (ppParts[i] && !ppMaterials[i])
        {
            CModLog::Note("falta la textura de la parte %u de la ropa, no se muestra", i);
            RpGeometryDestroy(ppParts[i]);
            ppParts[i] = nullptr;
        }
    }
    plugin::Call<0x5A6530, RpHAnimHierarchy*, RpGeometry**, RwMatrixWeights**, RwUInt32**, unsigned int, RpGeometry**,
        RpMaterial**>(pBones, ppGeometry, ppWeights, ppIndices, count, ppParts, ppMaterials);
}

static bool IsValidSkin(int model)
{
    const int custom = CCustomSkins::FindByModel(model);
    if (custom >= 0)
    {
        return !CCustomSkins::HasFailed(custom);
    }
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

static bool IsKeptByUs(int model)
{ return std::find(aRequestedModels.begin(), aRequestedModels.end(), model) != aRequestedModels.end(); }

static void RequestSkinModel(int model)
{
    bool isKeptByGame = !IsKeptByUs(model) &&
                        (CStreaming::ms_aInfoForModel[model].m_nFlags & eStreamingFlags::GAME_REQUIRED) != 0;
    if (!isKeptByGame && !IsKeptByUs(model) && model != MODEL_DEFAULT_PED)
    {
        aRequestedModels.push_back(model);
    }
    CStreaming::RequestModel(model, eStreamingFlags::GAME_REQUIRED);
}

// it stays in the memory while somebody uses it
static void ReleaseSkinModel(int model)
{
    if (!IsKeptByUs(model))
    {
        return;
    }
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

    const int custom = CCustomSkins::FindByModel(model);
    if (custom >= 0)
    {
        if (!CCustomSkins::Load(custom))
        {
            return;
        }
    }
    else if (model != MODEL_CJ && CStreaming::ms_aInfoForModel[model].m_nLoadState != LOADSTATE_LOADED)
    {
        RequestSkinModel(model);
        return;
    }

    CModLog::Note("skin de %s: %d -> %d", pPed == FindPlayerPed(0) ? "este jugador" : "otro jugador", pPed->m_nModelIndex, model);
    ApplyModel(pPed, model);
    ReleaseSkinModel(model);
}

void CSkinSync::Init()
{
    patch::RedirectCall(0x5A834D, CClothes__ConstructPedModel_Hook);           // CClothes::RebuildPlayer
    patch::RedirectCall(0x5A82AF, CClothes__ConstructPedModel_Cutscene_Hook);  // CClothes::RebuildCutscenePlayer
    patch::RedirectCall(0x5A6CA0, ConstructGeometryAndSkinArrays_Hook);        // CClothesBuilder::CreateSkinnedClump
}

void CSkinSync::Load()
{
    ms_bLoaded = true;
    if (FILE* file = fopen(SAVE_FILE_NAME, "r"))
    {
        // the number of the pedestrian, or -1 and the hash of the name
        int skin = 0;
        unsigned int hash = 0;
        const int count = fscanf(file, "%d %u", &skin, &hash);
        if (count == 2 && skin == -1)
        {
            const int custom = CCustomSkins::FindByHash(hash);
            skin = custom >= 0 ? CCustomSkins::GetModel(custom) : MODEL_CJ;
        }
        if (count >= 1 && IsValidSkin(skin))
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
        const int custom = CCustomSkins::FindByModel(ms_nSkin);
        if (custom >= 0)
        {
            fprintf(file, "-1 %u\n", CCustomSkins::GetHash(custom));
        }
        else
        {
            fprintf(file, "%d\n", ms_nSkin);
        }
        fclose(file);
    }
}

void CSkinSync::Reset()
{
    if (!ms_bLoaded)
    {
        CCustomSkins::Find();
        Load();
    }
    ms_aRemotes.clear();
    ms_nTemporarySkin = NO_TEMPORARY_SKIN;
    ms_nSentSkin = MODEL_CJ;  // everyone is CJ by default
    CStreaming::RequestModel(MODEL_DEFAULT_PED, eStreamingFlags::GAME_REQUIRED);  // nobody may have released it
    ms_nLastSentAt = 0;
}

void CSkinSync::Select(int skin)
{
    if (IsValidSkin(skin) && skin != ms_nSkin)
    {
        ms_nSkin = skin;
        ms_nSelectedAt = GetTickCount();
        CEmoteSync::PutAwayItem();  // the skin can't be changed with something in the hand
    }
}

void CSkinSync::SetTemporary(int skin)
{
    ms_nTemporarySkin = IsValidSkin(skin) ? skin : NO_TEMPORARY_SKIN;
    ms_nSelectedAt = GetTickCount() - SEND_DELAY_MS;
}

void CSkinSync::Send()
{
    Packets::Emotes::PlayerSkin packet{};
    const int custom = CCustomSkins::FindByModel(GetCurrent());
    packet.skin = custom >= 0 ? MODEL_CJ : GetCurrent();
    packet.customSkin = custom >= 0 ? CCustomSkins::GetHash(custom) : 0;
    GetPacketFactory().Send(packet);
    ms_nLastSentAt = GetTickCount();
}

// he will be seen as CJ
static void TellAboutMissingSkin(const Packets::Emotes::PlayerSkin& packet)
{
    static std::vector<std::pair<int, uint32_t>> aTold;
    const std::pair<int, uint32_t> missing(static_cast<int>(packet.senderPlayerid.value.value()), packet.customSkin);
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(packet.senderPlayerid.value);
    if (!pNetworkPlayer || std::find(aTold.begin(), aTold.end(), missing) != aTold.end())
    {
        return;
    }
    aTold.push_back(missing);
    CChat::AddMessage("{ffc850}" + pNetworkPlayer->GetName() +
                      "{ffffff} tiene una skin que no ten\xC3\xA9" "s. Pedile los archivos de la carpeta CoopAndreas\\skins");
}

void CSkinSync::HandlePacket(const Packets::Emotes::PlayerSkin& packet)
{
    int skin = packet.skin;
    if (packet.customSkin != 0)
    {
        const int custom = CCustomSkins::FindByHash(packet.customSkin);
        if (custom < 0)
        {
            TellAboutMissingSkin(packet);
        }
        skin = custom >= 0 && !CCustomSkins::HasFailed(custom) ? CCustomSkins::GetModel(custom) : MODEL_CJ;
    }
    if (!IsValidSkin(skin))
    {
        return;
    }

    for (SRemote& remote : ms_aRemotes)
    {
        if (remote.playerid == packet.senderPlayerid.value)
        {
            remote.skin = skin;
            return;
        }
    }

    SRemote remote{};
    remote.playerid = packet.senderPlayerid.value;
    remote.skin = skin;
    ms_aRemotes.push_back(remote);
}

void CSkinSync::Process()
{
    uint32_t now = GetTickCount();

    if (!IsValidSkin(ms_nSkin))
    {
        Select(MODEL_CJ);  // its file is wrong
    }
    int skin = GetCurrent();
    UpdateModel(FindPlayerPed(0), skin);

    if (skin != ms_nSentSkin)
    {
        if (now - ms_nSelectedAt >= SEND_DELAY_MS)
        {
            ms_nSentSkin = skin;
            Send();
            if (ms_nTemporarySkin == NO_TEMPORARY_SKIN)
            {
                Save();
            }
        }
    }
    else if (skin != MODEL_CJ && now - ms_nLastSentAt >= SKIN_HEARTBEAT_MS)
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
        bool isWanted = skin == model || std::any_of(ms_aRemotes.begin(), ms_aRemotes.end(),
                                                 [&](const SRemote& remote) { return remote.skin == model; });
        if (!isWanted)
        {
            ReleaseSkinModel(model);
        }
    }
}
