#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// A huge spider which chases one of the players, and goes for another one when he isn't there anymore. Nobody can hurt it, and it
// goes away by itself after a while. How it walks is in CSpiderWalk, what it wants in CSpiderMind and what it looks like in CSpiderSkin,
// this puts it into the game.
//
// The computer of whoever is chased moves it. Everybody moves its legs by himself
class CSpider
{
public:
    static constexpr int EFFECT = 176;
    static constexpr uint32_t SHOWN_MS = 5000;  // its name, and never again

    static const SChaosEffect* GetAll(int& count);
    static bool CanStart();  // everything is loaded, and there is somebody outside
    static bool IsAllowed();  // the host can get rid of it for good, and it stays that way the next time he plays
    static void SetAllowed(bool isAllowed);
    static void HandlePacket(const Packets::Chaos::ChaosSpider& packet);
    static void DrawInWorld();
    static void DrawScreen();
};
