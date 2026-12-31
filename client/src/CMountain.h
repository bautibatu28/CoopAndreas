#pragma once

#include "network/packets/story.h"

// Somebody walks on the mountain at night, and it isn't his house. Nothing in the game tells where he is: he has to be found.
// Each of the two meetings happens once, the server remembers it
class CMountain
{
public:
    static void Process();
    static void Reset();
    static void HandleRestart();  // of the game, not of the server
    static void HandlePacket(const Packets::Story::StoryState& packet);
    static void DrawInWorld();  // the light of the ship
    static bool IsInScene();
    // how much of this damage he takes, the best weapons aren't enough to finish it in a moment
    static float LimitDamage(const CPed* pPed, float amount, const CEntity* pDamager);
};
