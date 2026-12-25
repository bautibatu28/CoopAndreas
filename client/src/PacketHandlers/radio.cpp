#include "stdafx.h"
#include "CRadioSync.h"
#include "network/packets/radio.h"

PACKET_HANDLER(ePacketType::RADIO_STATION_STATE, Packets::Radio::RadioStationState* pRadioStationState)
{
    CRadioSync::HandlePacket(*pRadioStationState);
}

PACKET_HANDLER(ePacketType::RADIO_VEHICLE_STATION, Packets::Radio::RadioVehicleStation* pRadioVehicleStation)
{
    CRadioVehicleSync::HandlePacket(*pRadioVehicleStation);
}
