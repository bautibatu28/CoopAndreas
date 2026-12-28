#include "stdafx.h"
#include "CRadioStationManager.h"
#include "network/packet_handler.h"
#include "network/packets/radio.h"

PACKET_HANDLER(ePacketType::RADIO_STATION_STATE, Packets::Radio::RadioStationState* pRadioStationState,
    CNetworkPlayer* pNetworkPlayer)
{
    CRadioStationManager::HandleState(*pRadioStationState, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::RADIO_VEHICLE_STATION, Packets::Radio::RadioVehicleStation* pRadioVehicleStation,
    CNetworkPlayer* pNetworkPlayer)
{
    if (!RadioShared::IsSharedVehicleStation(pRadioVehicleStation->station))
    {
        return;
    }

    static uint32_t nRevision = 0;
    CNetworkVehicle* pNetworkVehicle = CNetworkVehicleManager::GetVehicle(pRadioVehicleStation->vehicleid);
    if (!pNetworkVehicle)
    {
        return;
    }
    if (pRadioVehicleStation->isFirst && pNetworkVehicle->m_nRadioStation != 0)
    {
        // somebody was faster, tell him what it is
        pRadioVehicleStation->station = pNetworkVehicle->m_nRadioStation;
        pRadioVehicleStation->revision = pNetworkVehicle->m_nRadioRevision;
        pRadioVehicleStation->senderPlayerid = playerid_t();
        GetPacketFactory().Send(*pRadioVehicleStation, pNetworkPlayer);
        return;
    }
    pNetworkVehicle->m_nRadioStation = static_cast<uint8_t>(pRadioVehicleStation->station);
    pNetworkVehicle->m_nRadioRevision = ++nRevision;
    pRadioVehicleStation->revision = nRevision;
    pRadioVehicleStation->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pRadioVehicleStation);
}

PACKET_HANDLER(ePacketType::OWN_RADIO_CLOCK, Packets::Radio::OwnRadioClock* pOwnRadioClock, CNetworkPlayer* pNetworkPlayer)
{
    CRadioStationManager::HandleOwnRadioClock(*pOwnRadioClock, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::OWN_RADIO_FILE, Packets::Radio::OwnRadioFile* pOwnRadioFile, CNetworkPlayer* pNetworkPlayer)
{
    pOwnRadioFile->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pOwnRadioFile, pNetworkPlayer);
}
