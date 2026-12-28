#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// Somebody whom nobody understands calls everybody at once, a flying saucer comes for each one, and all of them wake up in the
// laboratory under the desert, which is full of aliens. There is something at the other end of the corridor that takes them back
class CChaosAbduction
{
public:
    static constexpr int EFFECT = 170;

    static const SChaosEffect* GetAll(int& count);
    static bool IsHappening();

    static bool HoldControls(CPad* pPad);
    static void HandlePacket(const Packets::Chaos::ChaosGame& packet);  // the ones who have got out
    static void DrawInWorld();
    static void Draw();
};
