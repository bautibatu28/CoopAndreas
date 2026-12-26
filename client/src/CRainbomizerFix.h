#pragma once

// SA Rainbomizer was made for one player and for the limits of the original game. This replaces the parts of it which
// would freeze or crash the game in a long session, or which every player would see in a different way. Everything that is
// replaced stays random, and nothing is touched if the Rainbomizer isn't loaded
class CRainbomizerFix
{
public:
    // after all the other hooks
    static void Init();

    // which model a new pedestrian of this player gets
    static int PickPedModel(CPed* pPed, int model);
};
