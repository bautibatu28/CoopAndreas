#pragma once

#include "network/packets/errand.h"

// Whoever comes out during the errand: the priest and his helpers, the ones who steal the bag, the guards, the competition and the
// dead ones. The server says how many there are, and each of them is made and moved by one of the players who are there. If that
// player can't go on, the others get them
class CErrandCrew
{
public:
    static void HandlePacket(const Packets::Errand::ErrandGrant& packet);
    static void Process(const Packets::Errand::ErrandState& state, bool mayCome);
    static void Reset(bool isTold);
    static void Forget();  // the game has thrown them away by itself

    static int GetOwnCount(int place);
    static void Haunt(CPlayerPed* pPlayer);  // one of the dead comes to him, wherever he is
    static bool IsWatched(const CVector& place, float maxDistance);  // by one of the guards
    static void CallGuards(CPlayerPed* pPlayer);

    // the dead ones are breaded: only the fire is good against them
    static void DrawMarks();  // the arrows over the ones who are fighting
    static float ChangeDamage(const CPed* pPed, float amount, int weapon);
};
