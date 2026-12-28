#pragma once

#include "CChaosEffects.h"

// Pictures from CoopAndreas\caos\lobotomia over the whole screen, some seconds each, with the sounds of the same folder
class CChaosLobotomy
{
public:
    static const SChaosEffect* GetAll(int& count);

    static void Draw();
    static void MoveCamera(CCamera* pCamera);

    // Of this player only, it is remembered. Without them the pictures appear slowly
    static bool HasFlashes();
    static void SetFlashes(bool isEnabled);
};
