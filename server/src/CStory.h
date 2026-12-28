#pragma once

#include "network/packets/story.h"

class CNetworkPlayer;

// Whoever lives on the mountain is met once. How far it has got is in historia.txt next to the server: without that file it
// begins again
class CStory
{
public:
    static void SendTo(CNetworkPlayer* pNetworkPlayer);
    static void Handle(const Packets::Story::StoryEvent& packet, CNetworkPlayer* pNetworkPlayer);
    static void HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer);
};
