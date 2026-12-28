#pragma once

#include "CChaosEffects.h"

// The phone rings. Each player answers it, or doesn't, and what comes afterwards depends on who was calling. All of them have
// the same name, so nobody knows it before
class CChaosCall
{
public:
    static const SChaosEffect* GetAll(int& count);

    // true - it was for the phone
    static bool HandleKey(char key);
    static void Draw();
    static void DrawInWorld();
    static void DrawOnMap();
    static void RememberVehicle();  // for the garage, in each frame

    // the one which isn't an effect by itself: it answers alone, and nobody understands it
    static void RingFromSpace();
    static void ProcessFromSpace();
    static void HangUpFromSpace();
};
