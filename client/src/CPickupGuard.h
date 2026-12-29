#pragma once

// The game crashed because one of the things on the ground had a broken pointer to its object. All of them are looked at just
// before the game uses them, and whatever is broken is made again by the game itself
class CPickupGuard
{
public:
    static void Init();
};
