#include "stdafx.h"
#include "CRadioStationManager.h"

CRadioStationManager::SStation CRadioStationManager::ms_aStations[RadioShared::LAST_STATION + 1];

bool CRadioStationManager::HasActiveLeader(const SStation& station)
{
    return station.leader.valid() && g_serverTime - station.lastHeardAt < RadioShared::LEADER_TIMEOUT_MS &&
           CNetworkPlayerManager::GetPlayer(station.leader) != nullptr;
}

void CRadioStationManager::HandleState(Packets::Radio::RadioStationState& packet, CNetworkPlayer* pNetworkPlayer)
{
    if (!RadioShared::IsSyncedStation(packet.station))
    {
        return;
    }

    const playerid_t sender = pNetworkPlayer->m_playerId;

    // a player listens to one station at a time
    for (int i = RadioShared::FIRST_STATION; i <= RadioShared::LAST_STATION; i++)
    {
        if (ms_aStations[i].leader == sender && (i != packet.station || !packet.listening))
        {
            ms_aStations[i].leader = playerid_t();
        }
    }

    if (!packet.listening)
    {
        return;
    }

    SStation& station = ms_aStations[packet.station];

    if (!HasActiveLeader(station))
    {
        station.leader = sender;
    }

    if (station.leader != sender)
    {
        return;
    }

    packet.leaderPlayerid = sender;
    station.lastHeardAt = g_serverTime;
    station.state = packet;

    // the sender gets it too, that's how it knows that it is the leader
    GetPacketFactory().SendToAll(packet);
}

void CRadioStationManager::HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer)
{
    for (SStation& station : ms_aStations)
    {
        if (station.leader == pNetworkPlayer->m_playerId)
        {
            station.leader = playerid_t();
        }
    }
}

void CRadioStationManager::SendAllTo(CNetworkPlayer* pNetworkPlayer)
{
    for (int i = RadioShared::FIRST_STATION; i <= RadioShared::LAST_STATION; i++)
    {
        if (HasActiveLeader(ms_aStations[i]))
        {
            GetPacketFactory().Send(ms_aStations[i].state, pNetworkPlayer);
        }
    }

    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        if (pNetworkVehicle->m_nRadioStation == 0)
        {
            continue;
        }

        Packets::Radio::RadioVehicleStation packet{};
        packet.vehicleid = pNetworkVehicle->m_vehicleId;
        packet.station = pNetworkVehicle->m_nRadioStation;
        GetPacketFactory().Send(packet, pNetworkPlayer);
    }
}
