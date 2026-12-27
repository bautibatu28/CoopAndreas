#include "stdafx.h"
#include <cmath>
#include <network/packets/vehicles.h>

CNetworkVehicle::CNetworkVehicle(vehicleid_t vehicleid, unsigned short model, CVector pos, float rot)
{
    m_vehicleId = vehicleid;
    m_nModelId = model;
    m_vecPosition = pos;
    m_vecRotation = CVector(-std::sin(rot), std::cos(rot), 0.0f);
}

float CNetworkVehicle::GetHeading() const
{ return std::atan2(-m_vecRotation.x, m_vecRotation.y); }

CNetworkPlayer* CNetworkVehicle::GetAnyOccupant() const
{
    for (CNetworkPlayer* player : m_pPlayers)
    {
        if (player)
            return player;
    }
    return nullptr;
}

void CNetworkVehicle::ReassignSyncer(CNetworkPlayer* newSyncer)
{
    if (m_pSyncer != newSyncer)
    {
        Packets::Vehicles::AssignVehicleSyncer packet{};
        packet.vehicleid = m_vehicleId;

        // send to the old vehicle syncer
        if (m_pSyncer)
        {
            GetPacketFactory().Send(packet, m_pSyncer);
        }

        // send to the new
        GetPacketFactory().Send(packet, newSyncer);

        m_pSyncer = newSyncer;
    }
}

void CNetworkVehicle::SetOccupant(int8_t seatid, CNetworkPlayer* player)
{
    if (seatid < 0 || seatid > 7)
        return;

    if (this->m_pPlayers[seatid] == player && player && player->m_vehicleId == this->m_vehicleId &&
        player->m_nSeatId == seatid)
    {
        return;
    }

    if (this->m_pPlayers[seatid])
    {
        this->m_pPlayers[seatid]->m_vehicleId = vehicleid_t();
        this->m_pPlayers[seatid]->m_nSeatId = -1;
    }

    if (player)
    {
        // one person can't be in two seats
        player->RemoveFromVehicle();
    }

    this->m_pPlayers[seatid] = player;

    if (player)
    {
        player->m_vehicleId = this->m_vehicleId;
        player->m_nSeatId = seatid;
    }
}
