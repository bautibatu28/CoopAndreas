#pragma once

#include <cstdint>

// The HUD of the game in many colours, only for a while: the health, the armour and the breath are a rainbow, there is a ring
// around the radar, and the money, the clock, the ammo, the stars and the picture of the weapon change their colour
class CRainbowHud
{
public:
    static void Init();
    static void Show(uint32_t durationMs);
    static void SetAlways(bool isAlways);  // while the chaos mode is on
    static void Hide();   // slowly
    static void Reset();  // at once
    static void Process();
};
