#pragma once

#include <vector>
#include "network/packets/team.h"

// There are missions in which the player only shoots: somebody else drives, or he is in a turret. The others were left behind.
// Here they are attached to the same thing, next to the host, with the same weapon
class CTeamRide
{
public:
    static void Reset();
    static void Process();
    static void Draw();
    static void HandlePacket(const Packets::Team::Ride& packet);

    // a mission of the host
    static void AfterCommand(CRunningScript* pScript, int opcode);

    // this player is attached to something by the ride
    static bool IsRiding() { return ms_bRiding; }
    static bool HasSeat(playerid_t playerid);
    static CEntity* GetEntity() { return ms_state.id != 0 ? ms_state.entity.GetEntity() : nullptr; }

private:
    static void Start(CRunningScript* pScript, CEntity* pEntity, bool isHostAttached);
    static void Finish();
    static void Send();
    static void ProcessHost();
    static void ProcessLocal();
    static void ProcessOthers();
    static void ProcessThrow();
    static void Attach(CPlayerPed* pPed, CEntity* pEntity, const Packets::Team::Ride::SSeat& seat);
    static void Detach(CPlayerPed* pPed);
    static const Packets::Team::Ride::SSeat* FindSeat(playerid_t playerid);

    static inline Packets::Team::Ride ms_state{};
    static inline uint32_t ms_nHeardAt = 0;

    // the host
    static inline int ms_nLastId = 0;
    static inline bool ms_bHostAttached = false;
    static inline uint32_t ms_nSentAt = 0;
    static inline uint32_t ms_nGatherAt = 0;  // when to bring the others to the host after the ride, 0 - nothing to do

    // this player
    static inline bool ms_bRiding = false;
    static inline uint32_t ms_nAttachedAt = 0;
    static inline uint32_t ms_nProtectedUntil = 0;
    static inline uint32_t ms_nPowerSince = 0;
    static inline uint32_t ms_nThrownAt = 0;

    static std::vector<playerid_t> ms_aAttached;  // the other ones
};
