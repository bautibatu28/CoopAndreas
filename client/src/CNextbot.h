#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// A flat picture which chases the players with its own sound, and whoever is touched by it blows up.
//
// The host moves them, the others are only told where they are. Everybody decides by himself if he has been touched
class CNextbot
{
public:
    static void Init();
    static const SChaosEffect* GetAll(int& count);
    static void HandlePacket(const Packets::Chaos::ChaosNextbot& packet);
};
