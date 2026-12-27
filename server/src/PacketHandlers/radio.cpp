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

    if (auto pNetworkVehicle = CNetworkVehicleManager::GetVehicle(pRadioVehicleStation->vehicleid))
    {
        pNetworkVehicle->m_nRadioStation = static_cast<uint8_t>(pRadioVehicleStation->station);
        pRadioVehicleStation->senderPlayerid = pNetworkPlayer->m_playerId;
        GetPacketFactory().SendToAll(*pRadioVehicleStation);
    }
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
