#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// The small games for money: a duel, penalties, a tug of war and the bikes of light, one player against another one while the
// rest watches, or against the computer. And the horses, where everybody bets.
//
// Nothing is sent as a video: what is random comes from the seed of the effect, and each player only tells what he has pressed
class CChaosGames
{
public:
    static const SChaosEffect* GetAll(int& count);

    static bool IsPlaying();  // this player has his hands busy
    // true - the player is playing, he can't do anything else
    static bool HoldControls(CPad* pPad);
    static bool HandleKey(int key);
    static void HandlePacket(const Packets::Chaos::ChaosGame& packet);
    static void Draw();

    // somebody laughs at the one who has lost
    static void LaughAtLoser();
};
