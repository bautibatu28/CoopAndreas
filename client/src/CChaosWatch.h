#pragma once

#include "CChaosEffects.h"

// One of the players is on the air, and all the others have to watch him: they see his game instead of their own one. Meanwhile
// they stand still and nothing can happen to them
class CChaosWatch
{
public:
    static const SChaosEffect* GetAll(int& count);

    // true - the player is watching, he can't move
    static bool HoldControls(CPad* pPad);
    static void MoveCamera(CCamera* pCamera);
    static void Draw();
};
