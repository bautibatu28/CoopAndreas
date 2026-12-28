#pragma once

#include <string>
#include <vector>

// From one place to another one, with the chat (/tp, /traer) or with the menu of the B
class CTeleport
{
public:
    // everybody but this player
    static std::vector<playerid_t> GetOthers();

    // they say in the chat what has gone wrong
    static void GoTo(const playerid_t& playerid);
    static void GoToMark();  // the one that he has put on the map
    static void GoHome();
    // only the host
    static void Bring(const playerid_t& playerid);
    static void BringEverybody();

    static bool HandleChatMessage(const std::wstring& text);

private:
    static bool IsPossible();
    static void Move(const CVector& position, bool hasGround);
    static bool SendForHim(const playerid_t& playerid, int index);
};
