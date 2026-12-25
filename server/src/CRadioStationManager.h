#pragma once

#include "network/packets/radio.h"

class CNetworkPlayer;

// chooses who leads every radio station and remembers what is on the air
class CRadioStationManager
{
public:
    static void HandleState(Packets::Radio::RadioStationState& packet, CNetworkPlayer* pNetworkPlayer);
    static void HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer);
    static void SendAllTo(CNetworkPlayer* pNetworkPlayer);

private:
    struct SStation
    {
        playerid_t leader{};
        server_time_t lastHeardAt = 0;
        Packets::Radio::RadioStationState state{};
    };

    static bool HasActiveLeader(const SStation& station);

    static SStation ms_aStations[RadioShared::LAST_STATION + 1];
};
