#pragma once

#include <deque>
#include <map>
#include <vector>
#include "network/packets/team.h"

// The boxes of the two missions with Ryder: the others steal them from the house too, and throw them from the train
class CTeamBoxes
{
public:
    static void Reset();
    static void Process();
    static void Draw();
    static void HandlePacket(const Packets::Team::Action& packet);

    // a mission of the host, in each frame
    static void ProcessMission(CRunningScript* pScript);

private:
    enum eCarry
    {
        CARRY_NOTHING,
        CARRY_BOX,
        CARRY_CAN_TAKE,  // only a hint for him
        CARRY_CAN_LEAVE
    };

    struct SCarrier  // the host
    {
        int box = -1;
        bool wasPressed = false;
        uint32_t changedAt = 0;
        int sent = CARRY_NOTHING;
    };

    struct SThrow
    {
        int power = 0;
        CVector position{};
        CVector direction{};
    };

    static void ProcessHouse();
    static void ProcessTrain();
    static void Tell(CNetworkPlayer* pNetworkPlayer, SCarrier& carrier, int value);
    static void Drop(CNetworkPlayer* pNetworkPlayer, SCarrier& carrier);
    static void ProcessArms(playerid_t playerid, CPlayerPed* pPed, bool isCarrying);

    static std::map<uint32_t, SCarrier> ms_carriers;
    static std::deque<SThrow> ms_aThrows;

    static std::map<uint32_t, int> ms_told;          // what the host has said about each player
    static std::vector<objectid_t> ms_aCarried;      // they don't collide now
    static inline uint32_t ms_nToldAt = 0;
    static inline bool ms_bNoCars = false;
};
