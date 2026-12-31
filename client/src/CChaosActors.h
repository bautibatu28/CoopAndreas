#pragma once

#include <vector>
#include "network/packets/chaos.h"

// The pedestrians who have a role in an event: the fan, who doesn't stop talking while he is alive, and the aliens, who only look
// like that. Whoever moves one of them tells it to the others from time to time, so everybody sees and hears the same
class CChaosActors
{
public:
    // of this player
    static void Cast(CPed* pPed, int actor, int variant = 0);  // ChaosShared::eActor
    static void Dress(CPed* pPed, int skin);  // CCustomSkins, only here

    static void HandlePacket(const Packets::Chaos::ChaosActor& packet);
    static void Process();
    static CPed* Find(int actor);  // null - there isn't any here
    static std::vector<CPed*> FindAll(int actor);  // the ones who are alive
    static void Reset();
    static void Draw();  // what the closest one is saying

    // how loud something is from there
    static void PlaceSound(int clip, const CVector& position, float maxDistance, float volume);
};
