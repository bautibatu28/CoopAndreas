#pragma once

#include "CChaosEffects.h"

// The effects with the colours of the sky, of the water, of the fog and of the light. The game calculates them in each frame, so
// they are only changed afterwards and there is nothing to put back
class CChaosSky
{
public:
    static void Init();
    static const SChaosEffect* GetAll(int& count);
    static void Draw();
};
