#pragma once

// What falls from the sky and what blows up because of the chaos hurts, but it never kills somebody who was well: all the
// explosions of about one second together take a quarter of the health at most. The ones which another player causes with his
// weapons are as always
class CChaosShield
{
public:
    static void Init();
    static void SetActive(bool isActive);
    static void Process();

    // an explosion of the chaos mode. The vehicle of the player isn't destroyed at once either
    static void Explode(int type, const CVector& position, float shake);
};
