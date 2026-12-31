#pragma once

#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// The physics of Half-Life for a while: he runs, jumps and falls like there, he sees it from his eyes, and he has got a rocket
// launcher whose rockets throw him up. How he moves is in CHalfMove, this puts it into the game.
//
// It happens to everybody when the chaos mode chooses it, and whoever wants it can have it for a minute with J. Only he moves
// himself, the others see him as usual. The rockets are seen by everybody
class CHalfLife
{
public:
    static constexpr int EFFECT = 177;

    static void Init();
    static const SChaosEffect* GetAll(int& count);
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);
    static void ReadControls(CPad* pPad);
    static void HandlePacket(const Packets::Chaos::HalfRocket& packet);
    static void ProcessRockets();  // also the ones of the others, so always
    static bool IsHidden(const CPed* pPed);
    static void DrawInWorld();
    static void DrawScreen();

private:
    static constexpr int KEY = 'J';
    static constexpr uint32_t OWN_MS = 60000;
};
