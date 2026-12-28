#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// There is a price on the head of one of the players. He gets some seconds to run away, and then all the others see him on the
// map. Whoever kills him gets the money, which grows with the time. If he survives, it is for him.
//
// Only the one who is wanted knows who has hurt him, so he decides how it goes and tells it to the others. When there is nobody
// else, hitmen are sent
class CChaosHunt
{
public:
    static constexpr int EFFECT = 162;

    static const SChaosEffect* GetAll(int& count);
    // one of them would spoil the other one
    static bool AreEnemies(int effect, int other);

    static bool IsHappening();
    static bool IsHiddenOnMap(const playerid_t& playerid);
    static bool IsWantedOnMap(const playerid_t& playerid);

    static void HandlePacket(const Packets::Chaos::ChaosHunt& packet);
    static void Draw();
};
