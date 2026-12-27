#pragma once

// The game keeps pointers to the particle effects after they are deleted, and later it kills with them somebody else's effect
// which has got the same place in the memory. It may be one of the effects which always have to be there, like the blood or the
// sparks, and then the next shot crashes the game
class CFxGuard
{
public:
    static void Init();
    static void Process();
};
