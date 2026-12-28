#pragma once

#include <string>
#include "network/packets/chaos.h"

// What a player can pay for, so that it happens only to another one
class CChaosPranks
{
public:
    struct SPrank
    {
        const wchar_t* name;
        int price;
        int icon;
        float hue;
    };
    static const SPrank& Get(int prank);  // ChaosShared::ePrank

    // false - he can't pay it or it isn't possible now, he has been told
    static bool Buy(int prank, const playerid_t& target);
    static void HandlePacket(const Packets::Chaos::ChaosPrank& packet);
    static std::wstring GetDedication();  // of the last one that this player has got
};
