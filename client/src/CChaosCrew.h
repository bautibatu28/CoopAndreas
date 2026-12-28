#pragma once

// The people who come for this player: the fan, who follows him everywhere or wants to hit him, and the girls who haven't been
// paid. They are pedestrians of this computer, the others see them like any other one
class CChaosCrew
{
public:
    static bool SendFan(bool isFriend);  // false - there is no place for him here
    static void SendGirls();

    static void Process();
    static void Reset();  // everybody goes away
};
