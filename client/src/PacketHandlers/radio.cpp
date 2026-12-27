#include "stdafx.h"
#include "COwnRadio.h"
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

PACKET_HANDLER(ePacketType::OWN_RADIO_CLOCK, Packets::Radio::OwnRadioClock* pOwnRadioClock)
{
    COwnRadio::HandlePacket(*pOwnRadioClock);
}

PACKET_HANDLER(ePacketType::OWN_RADIO_FILE, Packets::Radio::OwnRadioFile* pOwnRadioFile)
{
    COwnRadio::HandlePacket(*pOwnRadioFile);
}
