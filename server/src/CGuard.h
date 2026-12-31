#pragma once

#include "network/packets/guard.h"

class CNetworkPlayer;

// How far the mission of the president has got. It is only remembered that it has ended, in presidente.txt next to the server
class CGuard
{
public:
    static void SendTo(CNetworkPlayer* pNetworkPlayer);
    static void Handle(const Packets::Guard::GuardEvent& packet, CNetworkPlayer* pNetworkPlayer);
    static void HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer);
};
