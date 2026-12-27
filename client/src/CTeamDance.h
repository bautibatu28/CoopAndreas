#pragma once

#include <map>
#include "network/packets/team.h"

// The minigame with the arrows. Each player runs the script of the game on his own computer, with his own music, arrows and
// points, so it feels as in the original game. Here only the beginning, the end, the steps and the points are shared
class CTeamDance
{
public:
    static void Reset();
    static void Process();
    static void Draw();

    static void HandlePacket(const Packets::Team::Dance& packet);
    static void HandlePacket(const Packets::Team::DanceScore& packet);
    static void HandlePacket(const Packets::Team::DanceMove& packet);

    static void AfterCommand(CRunningScript* pScript, int opcode);

    // the script of the dance is running here because of the mission of another player. The camera, the fades, etc. of the
    // mission would disturb it
    static bool IsPlaying() { return ms_eStep == STEP_LOADING || ms_eStep == STEP_RUNNING || ms_eStep == STEP_STOPPING; }

private:
    enum eStep
    {
        STEP_NONE,
        STEP_LOADING,
        STEP_RUNNING,
        STEP_STOPPING,
        STEP_DONE  // until the host finishes too
    };

    struct SScore
    {
        int id = 0;
        int score = 0;
        int counted = 0;  // how much of it is already in the score of the lowrider
    };

    static void Begin(int kind, int track, const CVector& position, float heading, float side);
    static void Finish();
    static void Send();
    static void ProcessHost();
    static void ProcessLocal();
    static void ProcessMoves();
    static void AddLowriderPoints();
    static void CountParty();
    static bool StartScript();
    static void KillScript();
    static void PlayMove(CPlayerPed* pPed, int style, int move);
    static void ClearMoves();
    static int GetOwnScore();
    static int GetBeatStatus();
    static const Packets::Team::Dance::SDancer* FindMe();

    static inline Packets::Team::Dance ms_state{};
    static inline uint32_t ms_nHeardAt = 0;
    static inline int ms_nLastId = 0;
    static inline uint32_t ms_nSentAt = 0;

    static inline eStep ms_eStep = STEP_NONE;
    static inline int ms_nStepId = 0;  // the dance which `ms_eStep` is about
    static inline uint32_t ms_nStepAt = 0;
    static inline int ms_nSentScore = 0;
    static inline uint32_t ms_nScoreSentAt = 0;
    static inline int ms_nLastMove = -1;

    static std::map<uint32_t, SScore> ms_scores;  // of the other players
};
