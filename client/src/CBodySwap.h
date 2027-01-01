#pragma once

// Changes the whole body of a pedestrian. The tasks of the game keep the address of the movements which they have started, and write
// there when they finish. So the movements go on in the new body, like when the game changes the clothes of CJ
class CBodySwap
{
public:
    static void SetModel(CPed* pPed, int model);
};
