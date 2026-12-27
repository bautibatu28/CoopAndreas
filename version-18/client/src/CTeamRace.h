#pragma once

#include "network/packets/team.h"

// The races of the host: the others get a vehicle too, and they see the checkpoints. It is a race of the team, the next
// checkpoint comes when anybody of the team has taken the current one
class CTeamRace
{
public:
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Team::Race& packet);

    // `isTrue` - the answer of the game
    static bool IsCheckpointTaken(CRunningScript* pScript, int opcode, bool isTrue);

private:
    static void Begin(CRunningScript* pScript, int stage);
    static void Finish();
    static void Send();
    static void ProcessHost();
    static void KeepOnGrid();
    static void KeepVehicle();
    static bool IsAtStart();
    static void ProcessLocal();
    static bool TakePlace(const CVector& position);
    static void ShowPhase(int phase);
    static bool IsRacing(playerid_t playerid);

    static inline Packets::Team::Race ms_state{};
    static inline int ms_nLastId = 0;
    static inline uint32_t ms_nSentAt = 0;
    static inline uint32_t ms_nHeardAt = 0;
    static inline CVector ms_checkpoint{};
    static inline uint32_t ms_nCheckpointAt = 0;
    static inline int ms_nPoint = 0;  // of the host, for the log
    static inline uint32_t ms_nPlacedAt = 0;

    static inline int ms_nPlacedId = 0;  // the race in which this player already has his place
    static inline int ms_nShownPhase = 0;
    static inline bool ms_bFrozen = false;
    static inline uint32_t ms_nFrozenAt = 0;
};
