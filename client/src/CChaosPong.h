#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// Two of the players play ping pong for the half of the money of the one who loses, and the others watch. Whoever is alone plays
// against the computer
class CChaosPong
{
public:
    static const SChaosEffect* GetAll(int& count);

    // true - the player is playing, he can't do anything else
    static bool HoldControls(CPad* pPad);
    static void HandlePacket(const Packets::Chaos::ChaosPong& packet);
    static void Draw();
    static bool IsPlaying();  // this player
};
