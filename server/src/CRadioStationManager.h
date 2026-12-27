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

    static void HandleOwnRadioClock(Packets::Radio::OwnRadioClock& packet, CNetworkPlayer* pNetworkPlayer);

private:
    struct SStation
    {
        playerid_t leader{};
        server_time_t lastHeardAt = 0;
        Packets::Radio::RadioStationState state{};
    };

    static bool HasActiveLeader(const SStation& station);

    static uint32_t GetOwnRadioBase();

    static SStation ms_aStations[RadioShared::LAST_STATION + 1];
    static inline uint32_t ms_nOwnRadioBase = 0;  // 0 - it hasn't been chosen yet
};
