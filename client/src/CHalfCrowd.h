#pragma once

#include "CHalfBody.h"
#include "network/packets/chaos.h"

// Everybody who has got the physics of Half-Life also moves his body like there: the others see him like that, and he sees himself
// when he looks from behind. The movements are in CHalfBody, here they are put into the bones of the pedestrians, after the game has
// put its own ones
class CHalfCrowd
{
public:
    static void Init();
    // in each frame while he is moved by these physics. Nobody is told anything about his body when it isn't called
    static void SetMine(const CHalfBody::SState& state);
    static void Shoot();
    static void Process();
    static void HandlePacket(const Packets::Chaos::HalfBody& packet);
};
