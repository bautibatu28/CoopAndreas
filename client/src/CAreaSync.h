#pragma once

#include "network/packets/scripts.h"
#include "network/packets/team.h"

// The interiors: in which one each player is, and how to get somebody into the one of the host. The game knows it only for the
// player of this computer, and the missions take only the host through the door
class CAreaSync
{
public:
    static void Process();
    static void HandlePacket(const Packets::Team::Area& packet);

    // the door which the player of this computer has used
    static void WriteDoor(Packets::Scripts::TeleportPlayerScripted& packet);

    // this player is about to be moved to that interior, or outside
    static void Enter(CPlayerPed* pPed, const Packets::Scripts::TeleportPlayerScripted& packet);

private:
    static inline int ms_nSentArea = -1;
    static inline uint32_t ms_nSentAt = 0;
};
