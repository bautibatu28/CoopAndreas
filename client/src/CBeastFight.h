#pragma once

#include "network/packets/story.h"

// The fight with whoever lives on the mountain, besides that he runs after them. He throws stones at the ones whom he can't reach,
// jumps on the ones who are around him and runs against the rest. Whoever moves him decides what he does, and everybody works out
// by himself where each stone goes and whether it has hit him
class CBeastFight
{
public:
    // Only who moves him. True - he is busy with something of this, nobody else can tell him what to do
    static bool Order(CPed* pBeast, int handle);
    // before it is taken away from his health
    static float ChangeDamage(const CPed* pBeast, float amount, const CEntity* pDamager);

    // Everybody
    static void HandlePacket(const Packets::Story::StoryAct& packet);
    static void Process(CPlayerPed* pPlayer, CPed* pBeast);  // null - there isn't any
    static bool HasBegun();
    static float GetFury();
    static float GetStrength();             // of his blows
    static bool IsSafe();                   // this player is on the ground, or he has just got up
    static void KnockDown(CPlayerPed* pPlayer, float part, const CVector& push);  // `part` - of all his health     // 1 - like at the beginning
    static bool IsCharging();
    static void Reset();
    static void Forget();  // the game has thrown everything away by itself

    static void Draw();       // under the money, and the arrow over him
    static void DrawOnMap();
};
