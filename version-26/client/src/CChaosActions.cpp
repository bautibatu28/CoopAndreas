#include "stdafx.h"
#include "CChaosActions.h"
#include "CChaosGames.h"
#include "CChaosPhone.h"
#include "CChaosStrike.h"
#include "CChaosTools.h"

using Packets::Chaos::ChaosAction;

static bool bWantedChanged = false;
static uint32_t nWantedAt = 0;
static unsigned int nOldMaximum = 0;

static bool IsUsable(CVehicle* pVehicle)
{ return pVehicle && pVehicle->m_matrix && !ChaosTools::IsTrain(pVehicle); }

static bool IsOwn(CNetworkVehicle* pNetworkVehicle)
{
    CPed* pDriver = pNetworkVehicle->m_pVehicle->m_pDriver;
    if (pDriver && pDriver->IsPlayer())
    {
        return pDriver == FindPlayerPed(0);
    }
    return pNetworkVehicle->m_bSyncing;
}

static void Push(CVehicle* pVehicle, const CVector& speed, const CVector& turn)
{
    ChaosTools::WakeUp(pVehicle);
    pVehicle->m_vecMoveSpeed = speed;
    pVehicle->m_vecTurnSpeed = turn;
}

static void BlowUp(CVehicle* pVehicle)
{
    const CVector center = pVehicle->GetPosition();
    if (pVehicle->m_nStatus != STATUS_WRECKED)
    {
        // each kind of vehicle does it in its own way, the script command knows it
        Command<Commands::EXPLODE_CAR>(CPools::GetVehicleRef(pVehicle));
    }
    ChaosTools::Explode(center);
    ChaosTools::Explode(CVector(center.x + 4.0f, center.y - 3.0f, center.z));
}

void CChaosActions::PushVehicle(CVehicle* pVehicle, const CVector& speed, const CVector& turn)
{
    if (!IsUsable(pVehicle))
    {
        return;
    }
    Push(pVehicle, speed, turn);  // here at once, it will come back corrected if it isn't ours
    CNetworkVehicle* pNetworkVehicle = CNetworkVehicleManager::GetVehicle(pVehicle);
    if (pNetworkVehicle && !IsOwn(pNetworkVehicle))
    {
        ChaosAction packet{};
        packet.action = ChaosShared::ACTION_PUSH_VEHICLE;
        packet.vehicleid = pNetworkVehicle->m_vehicleId;
        packet.speed = speed;
        packet.turn = turn;
        GetPacketFactory().Send(packet);
    }
}

void CChaosActions::Explode(const CVector& position)
{
    ChaosTools::Explode(position);
    ChaosAction packet{};
    packet.action = ChaosShared::ACTION_EXPLODE;
    packet.position = position;
    GetPacketFactory().Send(packet);
}

void CChaosActions::ExplodeVehicle(CVehicle* pVehicle)
{
    CNetworkVehicle* pNetworkVehicle = CNetworkVehicleManager::GetVehicle(pVehicle);
    if (!IsUsable(pVehicle) || !pNetworkVehicle)
    {
        return;
    }
    ChaosAction packet{};
    packet.action = ChaosShared::ACTION_EXPLODE_VEHICLE;
    packet.vehicleid = pNetworkVehicle->m_vehicleId;
    packet.position = pVehicle->GetPosition();
    BlowUp(pVehicle);
    GetPacketFactory().Send(packet);
}

void CChaosActions::HandlePacket(const ChaosAction& packet)
{
    if (packet.action == ChaosShared::ACTION_PHONE)
    {
        CChaosPhone::HandlePacket(packet);
        return;
    }
    if (packet.action == ChaosShared::ACTION_MISSION_FAILED)
    {
        CChaosGames::LaughAtLoser();
        return;
    }
    if (!FindPlayerPed(0) || CCutsceneMgr::ms_running)
    {
        return;
    }
    if (packet.action == ChaosShared::ACTION_EXPLODE)
    {
        ChaosTools::Explode(packet.position);
        return;
    }
    if (packet.action == ChaosShared::ACTION_ROCKET)
    {
        CChaosStrike::AddRocket(packet.position);
        return;
    }
    CNetworkVehicle* pNetworkVehicle = CNetworkVehicleManager::GetVehicle(packet.vehicleid);
    if (!pNetworkVehicle || !IsUsable(pNetworkVehicle->m_pVehicle))
    {
        if (packet.action == ChaosShared::ACTION_EXPLODE_VEHICLE)
        {
            ChaosTools::Explode(packet.position);
        }
        return;
    }
    if (packet.action == ChaosShared::ACTION_EXPLODE_VEHICLE)
    {
        BlowUp(pNetworkVehicle->m_pVehicle);
    }
    else if (IsOwn(pNetworkVehicle))
    {
        Push(pNetworkVehicle->m_pVehicle, packet.speed, packet.turn);
    }
}

void CChaosActions::OnMissionFailed()
{
    CChaosGames::LaughAtLoser();
    ChaosAction packet{};
    packet.action = ChaosShared::ACTION_MISSION_FAILED;
    GetPacketFactory().Send(packet);
}

void CChaosActions::SetWanted(int level)
{
    CPlayerPed* pPed = ChaosTools::GetPlayer();
    if (!pPed)
    {
        return;
    }
    if (!bWantedChanged)
    {
        nOldMaximum = CWanted::MaximumWantedLevel;
    }
    pPed->CheatWantedLevel(level);
    bWantedChanged = level > 0;
    nWantedAt = GetTickCount();
}

void CChaosActions::Process()
{
    if (!bWantedChanged || GetTickCount() - nWantedAt < 3000)
    {
        return;
    }
    const CWanted* pWanted = FindPlayerWanted(0);
    if (pWanted && pWanted->m_nWantedLevel == 0)
    {
        bWantedChanged = false;
        if (nOldMaximum < CWanted::MaximumWantedLevel)
        {
            CWanted::SetMaximumWantedLevel(static_cast<int>(nOldMaximum));
        }
    }
}
