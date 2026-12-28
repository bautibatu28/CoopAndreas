#pragma once

#include "CChaosEffects.h"

// What falls from the sky on the players: rockets, which everybody sees at the same time, and vehicles, which are like any other
class CChaosStrike
{
public:
    static constexpr uint32_t ROCKET_FALL_MS = 1250;

    static const SChaosEffect* GetAll(int& count);

    // the others see it too
    static void DropRocket(const CVector& target);
    static void AddRocket(const CVector& target);  // only here
    // `isBomb` - it explodes when it touches something
    static bool DropVehicle(int model, const CVector& target, bool isBomb);
    // A place around the player. If he moves, it is where he is going to be
    static CVector Aim(CPlayerPed* pPed, float minDistance, float maxDistance);
    static bool CanHit(CPlayerPed* pPed);  // not inside a building

    static void Reset();
    static void Process();
    static void DrawInWorld();
};
