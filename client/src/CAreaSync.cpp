#include "stdafx.h"
#include "CAreaSync.h"
#include "CEntryExitManager.h"
#include "CModLog.h"

static constexpr uint32_t RESEND_MS = 4000;  // for the ones who come later, or whose copy of the player was created again
static constexpr float DOOR_RADIUS = 1.0f;   // the same as the missions use
static constexpr int DOOR_BLOCKED = 2;       // until he steps out of the marker, otherwise it would take him out again

void CAreaSync::Process()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    // on the way through a door it changes in the middle, CEntryExitTransitionSync sends it in the end
    if (!pPed || CEntryExitManager::mp_Active)
    {
        return;
    }

    int area = pPed->m_nAreaCode;
    uint32_t now = GetTickCount();
    if (area == ms_nSentArea && now - ms_nSentAt < RESEND_MS)
    {
        return;
    }
    ms_nSentArea = area;
    ms_nSentAt = now;
    Packets::Team::Area packet{};
    packet.area = static_cast<uint8_t>(area);
    GetPacketFactory().Send(packet);
}

void CAreaSync::HandlePacket(const Packets::Team::Area& packet)
{
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(packet.senderPlayerid);
    if (!pNetworkPlayer || !pNetworkPlayer->m_pPed)
    {
        return;
    }
    CPlayerPed* pPed = pNetworkPlayer->m_pPed;
    pPed->m_nAreaCode = packet.area;
    if (pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle && pPed->m_pVehicle->m_pDriver == pPed)
    {
        pPed->m_pVehicle->m_nAreaCode = packet.area;
    }
}

static CEntryExit* FindDoor(void* pDoor)
{
    // the pointer may be an old one
    for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
    {
        if (pEntryExit == pDoor)
        {
            return pEntryExit;
        }
    }
    return nullptr;
}

void CAreaSync::WriteDoor(Packets::Scripts::TeleportPlayerScripted& packet)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    CEntryExit* pDoor = pPed && packet.areaId != 0 && pPed->m_pEnex ? FindDoor(pPed->m_pEnex) : nullptr;
    packet.bHasDoor = pDoor != nullptr;
    if (pDoor)
    {
        packet.doorX = (pDoor->m_recEntrance.left + pDoor->m_recEntrance.right) * 0.5f;
        packet.doorY = (pDoor->m_recEntrance.bottom + pDoor->m_recEntrance.top) * 0.5f;
    }
}

void CAreaSync::Enter(CPlayerPed* pPed, const Packets::Scripts::TeleportPlayerScripted& packet)
{
    bool wasInside = pPed->m_nAreaCode != 0 || CGame::currArea != 0;
    pPed->m_pEnex = nullptr;

    if (packet.areaId != 0 && packet.bHasDoor && std::isfinite(packet.doorX) && std::isfinite(packet.doorY))
    {
        // the same as the mission does with the host: the light of the interior and the way back
        int index = CEntryExitManager::FindNearestEntryExit(CVector2D(packet.doorX, packet.doorY), DOOR_RADIUS, -1);
        if (index >= 0)
        {
            Command<Commands::SET_CHAR_HAS_USED_ENTRY_EXIT>(CPools::GetPedRef(pPed), packet.doorX, packet.doorY, DOOR_RADIUS);
        }
    }
    else if (packet.areaId == 0 && wasInside)
    {
        CEntryExitManager::ms_entryExitStackPosn = 0;
        plugin::Call<0x55FF20, bool>(false);  // CTimeCycle::StopExtraColour, the light of the interior
    }

    if (!CEntryExitManager::mp_Active)
    {
        CEntryExitManager::ms_exitEnterState = DOOR_BLOCKED;
    }
    pPed->m_nAreaCode = packet.areaId;
    Command<Commands::SET_AREA_VISIBLE>(static_cast<int>(packet.areaId));
    if (wasInside || packet.areaId != 0)
    {
        CModLog::Write("La mision me lleva %s", packet.areaId != 0 ? "a un interior con el anfitrion" : "afuera con el anfitrion");
    }
}
