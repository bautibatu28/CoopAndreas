#pragma once

#include <string>
#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// Somebody calls one of the players and tells him to do something quickly, and all the others see how he is doing. If he doesn't
// do it, it rains rockets and car bombs on him.
//
// Only the one who has been chosen knows what he has done, so he tells it to the others
class CChaosChallenge
{
public:
    static const SChaosEffect* GetAll(int& count);

    static void ReadControls(CPad* pPad);
    static void OnChatMessage(const std::wstring& text);  // what this player has written
    static void HandlePacket(const Packets::Chaos::ChaosChallenge& packet);
    static void Draw();
};
