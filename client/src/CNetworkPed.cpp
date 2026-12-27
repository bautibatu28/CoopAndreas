#include "stdafx.h"
#include "CNetworkPed.h"
#include "CChaosSync.h"
#include "CModLog.h"
#include <CTaskSimpleCarSetPedInAsPassenger.h>
#include <CCarEnterExit.h>
#include <CTaskSimpleCarSetPedOut.h>
#include <Hooks/PedHooks.h>

static constexpr int MODEL_DEFAULT_PED = 7;  // MALE01, it is always in the memory

static bool IsPedModelLoaded(int modelId)
{
    CBaseModelInfo* pModelInfo = CModelInfo::GetModelInfo(modelId);
    return pModelInfo && pModelInfo->GetModelType() == MODEL_INFO_PED && pModelInfo->m_pRwObject &&
           CStreaming::ms_aInfoForModel[modelId].m_nLoadState == LOADSTATE_LOADED;
}

// The game crashes in the constructor of the pedestrian if its model isn't in the memory
static bool LoadPedModel(int modelId, const char* specialModelName)
{
    if (modelId < 0 || modelId >= 20000 || !CModelInfo::GetModelInfo(modelId))
    {
        return false;
    }

    if (modelId >= MODEL_SPECIAL01 && modelId <= MODEL_SPECIAL10)
    {
        // without the name it would load a random piece of the archive
        if (specialModelName[0] == '\0')
        {
            return IsPedModelLoaded(modelId);
        }
        CStreaming::RequestSpecialModel(modelId, specialModelName, 0);
    }
    else
    {
        CStreaming::RequestModel(modelId, 0);
    }
    CStreaming::LoadAllRequestedModels(false);
    if (IsPedModelLoaded(modelId))
    {
        return true;
    }

    // there were too many things to load, or it was unloaded at once because nobody needed it
    unsigned char oldFlags = CStreaming::ms_aInfoForModel[modelId].m_nFlags;
    CStreaming::RequestModel(modelId, GAME_REQUIRED | PRIORITY_REQUEST);
    CStreaming::LoadAllRequestedModels(true);
    if (!(oldFlags & GAME_REQUIRED))
    {
        CStreaming::SetModelIsDeletable(modelId);
        CStreaming::SetModelTxdIsDeletable(modelId);
    }
    return IsPedModelLoaded(modelId);
}

CNetworkPed::CNetworkPed(pedid_t pedid, int modelId, ePedType pedType, CVector pos, unsigned char createdBy, char specialModelName[])
{
    ePedType networkPedType = pedType;
    m_pedId = pedid;
    m_nPedType = networkPedType;
    m_bSyncing = false;
    m_nCreatedBy = createdBy;

    // There is no room for more. The game crashed here, now this one just isn't seen. The rest is for the players
    static constexpr int PLACES_FOR_PLAYERS = Config::MAX_SERVER_PLAYERS;
    if (static_cast<int>(CPools::ms_pPedPool->GetNoOfFreeSpaces()) <= PLACES_FOR_PLAYERS)
    {
        CModLog::Note("no entran mas peatones, no se muestra el %d de otro jugador", modelId);
        return;
    }

    if (!LoadPedModel(modelId, specialModelName))
    {
        CModLog::Write("No se pudo cargar el personaje %d (%.7s) que mando otro jugador, pongo uno comun", modelId, specialModelName);
        modelId = MODEL_DEFAULT_PED;
        pedType = PED_TYPE_CIVMALE;
    }

    if (pedType == PED_TYPE_COP)
    {
        switch (modelId) 
        {
        case MODEL_LAPDM1:
            modelId = COP_TYPE_LAPDM1;
            break;
        case MODEL_CSHER:
            modelId = COP_TYPE_CSHER;
            break;
        case MODEL_SWAT:
            modelId = COP_TYPE_SWAT1;
            break;
        case MODEL_FBI:
            modelId = COP_TYPE_FBI;
            break;
        case MODEL_ARMY:
            modelId = COP_TYPE_ARMY;
            break;
        }
    }

    CChaosSync::ms_bCreatingNetworkPed = true;

    if (pedType == PED_TYPE_COP)
    {
        m_pPed = new CCopPed((eCopType)modelId);
    }
    else if (pedType == PED_TYPE_MEDIC || pedType == PED_TYPE_FIREMAN)
    {
        m_pPed = new CEmergencyPed(pedType, modelId);
    }
    else
    {
        m_pPed = new CCivilianPed(pedType, modelId);
    }

    CChaosSync::ms_bCreatingNetworkPed = false;

    if (!m_pPed)
    {
        return;
    }

    m_pPed->RegisterReference((CEntity**)&m_pPed);

    m_pPed->m_nCreatedBy = 2;
    m_pPed->m_pIntelligence->SetPedDecisionMakerType(-1);
    m_pPed->m_pIntelligence->SetSeeingRange(30.0);
    m_pPed->m_pIntelligence->SetHearingRange(30.0);
    m_pPed->m_pIntelligence->m_fDmRadius = 0.0f;
    m_pPed->m_pIntelligence->m_nDmNumPedsToScan = 0;
    
    m_pPed->SetPosn(pos);
    m_pPed->SetOrientation(0.f, 0.f, 0.f);
    CWorld::Add(m_pPed);

    // THIS IS AN EXPERIMENTAL SOLUTION FOR THE 0x4D68BA CRASH
    m_pPed->m_bStreamingDontDelete = true;
}

CNetworkPed::~CNetworkPed()
{
    if (m_pPed)
    {
        m_pPed->CleanUpOldReference((CEntity**)&m_pPed);
    }

    if (m_bSyncing)
    {
        Packets::Peds::PedRemove packet{};
        packet.pedid = m_pedId;
        GetPacketFactory().Send(packet);
    }
    else
    {

        if (m_pPed && m_pPed->m_matrix->m_pOwner)
        {
            if (m_pPed->m_nPedFlags.bInVehicle)
            {
                plugin::Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(m_pPed), 0.f, 0.f, 0.f);
            }

            CWorld::Remove(m_pPed);
            //CWorld::RemoveReferencesToDeletedObject(m_pPed);
            m_pPed->Remove();
            delete m_pPed;
        }
    }
    m_pPed = nullptr;
}

CNetworkPed* CNetworkPed::CreateHosted(CPed* ped)
{
    ped->field_54C += 5000; // m_nTimeTillWeNeedThisPed

    CNetworkPed* networkPed = new CNetworkPed();

    networkPed->m_pPed = ped;
    ped->RegisterReference((CEntity**)&networkPed->m_pPed);

    networkPed->m_pedId = CNetworkPedManager::AllocatePedId();
    networkPed->m_nCreatedBy = ped->m_nCreatedBy;
    networkPed->m_bSyncing = true;

    CNetworkPedManager::Add(networkPed);

    Packets::Peds::PedSpawn packet{};
    packet.pedid = networkPed->m_pedId;
    packet.modelId = static_cast<eModelID>(ped->m_nModelIndex);
    packet.pos = ped->m_matrix->pos;
    packet.pedType = static_cast<ePedType>(ped->m_nPedType);
    packet.createdBy = static_cast<eCharCreatedBy>(ped->m_nCreatedBy);

    if (packet.modelId >= MODEL_SPECIAL01 && packet.modelId <= MODEL_SPECIAL10)
    {
        strcpy_s(packet.specialModelName, PedHooks::ms_aszLoadedSpecialModels[packet.modelId - MODEL_SPECIAL01]);
        packet.specialModelName[7] = '\0';
    }
    GetPacketFactory().Send(packet);

    return networkPed;
}

void CNetworkPed::WarpIntoVehicleDriver(CVehicle* vehicle)
{
    assert(m_pPed != nullptr);

    if (!vehicle->IsVTableValid() || !m_pPed->IsVTableValid())
    {
        return;
    }

    if (m_pPed->m_nPedFlags.bInVehicle && m_pPed->m_pVehicle)
    {
        RemoveFromVehicle(m_pPed->m_pVehicle);
    }

    m_pPed->m_pIntelligence->FlushImmediately(false);

    if (!m_bSyncing)
    {
        m_pPed->m_nPedFlags.CantBeKnockedOffBike = 1; // 1 - never
    }

    auto task = CTaskSimpleCarSetPedInAsDriver(vehicle, nullptr);
    task.m_bWarpingInToCar = true;
    CUtil::ProcessVehicleTaskAtOnce(task, m_pPed);
}

void CNetworkPed::WarpIntoVehiclePassenger(CVehicle* vehicle, int seatid)
{
    assert(m_pPed != nullptr);

    if (!vehicle->IsVTableValid() || !m_pPed->IsVTableValid())
    {
        return;
    }

    if (m_pPed->m_nPedFlags.bInVehicle && m_pPed->m_pVehicle)
    {
        RemoveFromVehicle(m_pPed->m_pVehicle);
    }

    m_pPed->m_pIntelligence->FlushImmediately(false);

    if (!m_bSyncing)
    {
        m_pPed->m_nPedFlags.CantBeKnockedOffBike = 1; // 1 - never
    }

    int doorId = CCarEnterExit::ComputeTargetDoorToEnterAsPassenger(vehicle, seatid);
    auto task = CTaskSimpleCarSetPedInAsPassenger(vehicle, doorId, nullptr);
    task.m_bWarpingInToCar = true;
    CUtil::ProcessVehicleTaskAtOnce(task, m_pPed);
}

void CNetworkPed::RemoveFromVehicle(CVehicle* vehicle)
{
    assert(m_pPed != nullptr);

    if (!vehicle->IsVTableValid() || !m_pPed->IsVTableValid())
    {
        return;
    }

    m_pPed->m_pIntelligence->m_TaskMgr.SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);

    if (!m_bSyncing)
    {
        m_pPed->m_nPedFlags.CantBeKnockedOffBike = 2; // 2 - normal
    }

    auto task = CTaskSimpleCarSetPedOut(vehicle, 1, false);
    task.m_bWarpingOutOfCar = true;
    CUtil::ProcessVehicleTaskAtOnce(task, m_pPed);

    m_pPed->m_pIntelligence->FlushImmediately(true); // create a default primary task (fix bug)
}

void CNetworkPed::ClaimOnRelease()
{
    if (m_bClaimOnRelease || m_bSyncing)
        return;

    Packets::Peds::PedClaimOnRelease packet{};
    packet.pedid = m_pedId;
    GetPacketFactory().Send(packet);

    m_bClaimOnRelease = true;
}

void CNetworkPed::CancelClaim()
{
    if (!m_bClaimOnRelease || m_bSyncing)
        return;

    Packets::Peds::PedCancelClaim packet{};
    packet.pedid = m_pedId;
    GetPacketFactory().Send(packet);

    m_bClaimOnRelease = false;
}

void CNetworkPed::ApplyWeaponSnapshot(Packets::Players::SWeaponSnapshot& weaponSnapshot)
{
    if (m_pPed == nullptr)
    {
        return;
    }

    // TODO refactor CUtil
    CUtil::GiveWeaponByPacket(this, weaponSnapshot.iWeaponType, weaponSnapshot.nAmmo);
    m_pPed->m_aWeapons[m_pPed->m_nActiveWeaponSlot].m_nState = static_cast<eWeaponState>(weaponSnapshot.iWeaponState);
}
