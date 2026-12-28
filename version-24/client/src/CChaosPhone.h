#pragma once

#include "network/packets/chaos.h"

// The player takes his phone out of the pocket, looks at it while it rings and talks, and everybody sees it. It is the task that
// the game uses in its own calls: the player can walk meanwhile
class CChaosPhone
{
public:
    // of this player, for this frame only: when nobody asks for it anymore, he puts it away
    static void Use(int phone);  // ChaosShared::ePhone

    static void HandlePacket(const Packets::Chaos::ChaosAction& packet);
    static void Process();
    static void Reset();
};
