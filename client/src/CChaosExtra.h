#pragma once

#include "CChaosEffects.h"

// The second part of the effects: the shape and the physics of the vehicles, the things that happen around the players and
// the little games. The rules are the same as in the first part: everybody does it in his own game
class CChaosExtra
{
public:
    static void Init();
    static const SChaosEffect* GetAll(int& count);

    static void ReadControls(CPad* pPad);  // as the player has pressed them, before the other effects change them
    static void MoveCamera(CCamera* pCamera);
    static void Draw();

    // only what is drawn is changed, it has to be put back in each frame
    static void DeformVehicle(CVehicle* pVehicle);
    static void RestoreVehicles();
};
