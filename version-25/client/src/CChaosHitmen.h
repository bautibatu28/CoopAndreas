#pragma once

// Nobody else is playing, so somebody is paid to look for the player. They come in cars, two in each one: the car goes after him,
// and when it is close enough or it is stuck, they get out and shoot
class CChaosHitmen
{
public:
    static void Begin();
    static void Process();
    static void End();
};
