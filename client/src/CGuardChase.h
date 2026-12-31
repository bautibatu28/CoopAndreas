#pragma once

// The ones who want the president: they think that he has to stay. On foot at the observatory, behind the car in theirs, and across
// the road. Each player moves his part of them
class CGuardChase
{
public:
    static void Begin();  // at the observatory
    // `pCar`: the one of the president, null - it isn't here. `hasLeft`: they are already on the way
    static void Process(CPlayerPed* pPlayer, CVehicle* pCar, bool hasLeft);
    static void End();  // they give up
    static void Forget();
    static void DrawMarks();
    static int CountCars(const CVector& around, float distance);  // of all the players
    static bool HasNewBlock();  // true - the road has just been closed, once
};
