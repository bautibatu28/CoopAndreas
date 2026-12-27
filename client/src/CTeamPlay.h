#pragma once

#include "network/packets/team.h"

// The special moments of the missions, which were only for one player, are for everybody. See TeamShared for what there is, and
// CTeamRide, CTeamDance, CTeamRace and CTeamBoxes for each of them
class CTeamPlay
{
public:
    static void Reset();
    static void Stop();  // not connected
    static void OnHostChanged();
    static void Process();
    static void Draw();

    static void HandlePacket(const Packets::Team::Scene& packet);
    static void HandlePacket(const Packets::Team::Action& packet);

    // each command of each script of this game
    static void BeforeCommand(CRunningScript* pScript);
    static void AfterCommand(CRunningScript* pScript, int opcode);

    // `condition` and `logicalOp` - the ones from before the command
    static void ChangeAnswer(CRunningScript* pScript, bool isTrue, bool condition, uint16_t logicalOp);

    // the mission of the host wants something from this player, but he is busy with his own minigame
    static bool ShouldIgnore(int opcode);

    // brings the ones who are farther than `minDistance` to the host, wherever he is
    static void BringEverybody(float minDistance);

private:
    static bool IsFallingWithParachute(CPlayerPed* pPed);
    static void ProcessHost();
    static void ProcessScreen();
    static void ProcessParachute();
    static void Jump(const CVector& position);
    static void TakeJetpack();

    static inline bool ms_bOnline = false;
    static inline bool ms_bCondition = false;
    static inline uint16_t ms_nLogicalOp = 0;

    static inline uint32_t ms_nSceneSentAt = 0;
    static inline bool ms_bSentBlack = false;
    static inline uint32_t ms_nFallingSince = 0;
    static inline bool ms_bDropped = false;

    static inline bool ms_bHostIsBlack = false;
    static inline uint32_t ms_nSceneHeardAt = 0;
    static inline uint32_t ms_nBlackSince = 0;

    static inline bool ms_bJumping = false;  // this player was given a parachute here
    static inline uint32_t ms_nJumpAt = 0;
    static inline uint32_t ms_nLandedAt = 0;
    static inline bool ms_bWantsJetpack = false;
};
