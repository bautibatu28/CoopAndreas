#pragma once

#include "network/packets/emotes.h"

// The weapons which aren't in the hands are seen on the body: the long ones on the back, the small ones at the waist. Everybody says
// what he carries, so the others see it too. The places are the ones of "The weapon is on the player", by ArtemQa146
class CBodyGuns
{
public:
    static void Init();
    static void Process();
    static void HandlePacket(const Packets::Emotes::PlayerWeapons& packet);
    static bool HandleChatMessage(const std::wstring& text);  // /armas, /armas espalda
};
