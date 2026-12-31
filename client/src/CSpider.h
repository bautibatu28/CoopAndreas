#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// A huge spider which chases one of the players, and goes for another one when he isn't there anymore. Nobody can hurt it, they
// have to run away from it. How it walks is in CSpiderWalk, what it wants in CSpiderMind and what it looks like in CSpiderSkin,
// this puts it into the game.
//
// The computer of whoever is chased moves it. Everybody moves its legs by himself
class CSpider
{
public:
    static constexpr int EFFECT = 176;

    static const SChaosEffect* GetAll(int& count);
    static void HandlePacket(const Packets::Chaos::ChaosSpider& packet);
    static void DrawInWorld();
    static void DrawScreen();
};
