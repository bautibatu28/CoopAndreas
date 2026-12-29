#pragma once

// What happens to the world when all the dead have eaten: it is always midnight, the sky and the water are red, whoever walks in
// the street stands still and looks at the player, and the moon isn't the moon. It hangs over the place where they have to go
class CCurse
{
public:
    // `wanted`: 0 - everything is all right, 1 - the worst. It comes and goes slowly
    static void Process(float wanted, bool canDisturb);
    static float GetPower();
    static void ChangeColours();  // after the game has calculated them
    static void DrawInWorld();
    static void Reset();
    static void Forget();  // the game begins again

    static int GetFood();  // the model of the milanesa, < 0 - there isn't any
};
