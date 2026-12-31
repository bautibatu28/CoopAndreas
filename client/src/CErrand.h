#pragma once

#include "network/packets/errand.h"

// A tramp next to a cemetery pays for burying food in all the others. Nothing in the game tells where he is, the radio does. The
// server remembers how far it has got, so it can be finished another day; whoever plays can share the places out
class CErrand
{
public:
    static void Process();
    static void Reset();
    static void HandleRestart();  // of the game, not of the server
    static void HandlePacket(const Packets::Errand::ErrandState& packet);

    static void DrawInWorld();
    static void Draw();
    static void DrawOnMap();
    static bool IsBusy();  // nothing else has to happen now
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);
    static bool HandleChatMessage(const std::wstring& text);
};
