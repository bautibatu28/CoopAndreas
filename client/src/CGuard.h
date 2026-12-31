#pragma once

#include "network/packets/guard.h"

// The mission of the president. He speaks every day in front of the observatory, and nothing in the game tells it
class CGuard
{
public:
    static void HandlePacket(const Packets::Guard::GuardState& packet);
    static void Process();
    static void DrawInWorld();
    static void Draw();
    static void DrawOnMap();
    static bool WndProc(UINT message, WPARAM wParam);
    static void Reset();
    static void HandleRestart();  // of the game, not of the server
    static bool IsBusy();  // nothing else should happen now
};
