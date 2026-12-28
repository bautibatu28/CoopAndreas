#pragma once

// People who are only here for the scenery: whoever serves in a shop, somebody who stands in the street. Each player has got his
// own ones, the others aren't told about them. Nothing can hurt or move them
class CLocalPeds
{
public:
    // null - there is no room or no model. `skin` is one of CCustomSkins, -1 to use a model of the game
    static CPed* Create(int model, int skin, const CVector& position, float heading, int area);
    static void Destroy(CPed*& pPed);
    static bool IsOurs(const CPed* pPed);
    static void Reset();  // the game has thrown them away by itself

    // one animation, nothing else moves him. False - the animations aren't loaded yet
    static bool PlayAnim(CPed* pPed, const char* name, const char* file, float blend, bool isLooped, bool isKept);
    // 0..1, 1 also if he isn't doing it
    static float GetAnimPart(CPed* pPed, const char* name);
};
