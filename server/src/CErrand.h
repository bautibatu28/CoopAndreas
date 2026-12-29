#pragma once

#include "network/packets/errand.h"

class CNetworkPlayer;

// How far the deliveries have got. It is in milanesas.txt next to the server, so it can be finished another day: without that file
// it begins again
class CErrand
{
public:
    static void SendTo(CNetworkPlayer* pNetworkPlayer);
    static void Handle(const Packets::Errand::ErrandEvent& packet, CNetworkPlayer* pNetworkPlayer);
    static void HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer);
};
