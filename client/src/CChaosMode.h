#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include "CChaosEffects.h"
#include "network/packets/chaos.h"

// From time to time something happens to everybody at once. It is chosen at random, or, if the host wants, there are three
// options and everybody votes.
//
// The host decides everything and sends the whole state. All of them, the host too, only follow it: they begin what is in the
// state and finish what isn't there anymore. There is nothing during the missions, one death would be enough to fail them
class CChaosMode
{
public:
    static void Reset();
    static void Process();
    static void Draw();

    // disconnected
    static void Stop();

    // true - the message was for us, it isn't sent to the others
    static bool HandleChatMessage(const std::wstring& text);
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);

    // it doesn't last until its end. Only the host can do it, the others get it from him
    static void FinishEarly(int effect, uint32_t startedAt);

    // only for this player, also when the mode is off. It waits until it is possible
    static void StartPrivate(int effect, uint32_t durationMs);
    static bool StopPrivate(int effect);  // false - it isn't happening

    static void HandlePacket(const Packets::Chaos::ChaosModeState& packet);
    static void HandlePacket(const Packets::Chaos::ChaosVote& packet);

private:
    using State = Packets::Chaos::ChaosModeState;

    static bool IsPaused();
    static bool IsSpiderHere();
    static void RemoveSpider();
    static void ProcessHost();
    static void ProcessEffects();
    static void FinishAll();
    static void ProcessPrivate();
    static void FinishPrivate(int group);  // CHAOS_GROUP_NONE - all of them
    static void Run(SChaosRun& run, SChaosEffect::Function function, const char* what);

    static void HandleCommand(const std::wstring& arguments);
    static void Enable(bool isEnabled);
    static void Send();

    static bool IsAvailable(int effect, bool ignoreHistory);
    static std::vector<int> GetAvailable(bool ignoreHistory);
    static bool StartRandom();
    static bool StartVote();
    static void FinishVote();
    static uint32_t GetPause();  // from one to the next one, or to the next vote
    static void Start(int effect);
    static void StartExtra(int effect);
    static void StartExplosion();
    static void ProcessExplosion();
    static int GetExplosionSize();
    static bool AddCompanion();  // one more which doesn't disturb the ones which there are already
    static void AddActive(int effect);

    static void Vote(int option);
    static void CountVotes();

    struct SPrivate
    {
        SChaosRun run;
        uint32_t durationMs = 0;
        uint32_t askedAt = 0;  // GetTickCount
        bool isRunning = false;
    };
    static std::vector<SPrivate> ms_aPrivate;

    static State ms_state;
    static std::vector<SChaosRun> ms_aRuns;

    // the host
    static std::map<uint32_t, int> ms_votes;  // player -> option
    static std::vector<int> ms_aHistory;
    static inline uint32_t ms_nLastSentAt = 0;  // GetTickCount
    static inline bool ms_bChanged = false;
    static inline bool ms_bWasPaused = false;
    static inline bool ms_bVoteMode = false;
    static inline int ms_nUntilExplosion = 0;  // how many effects before it
    static inline int ms_nExplosionLeft = 0;   // how many are still to be added
    static inline uint32_t ms_nExplosionAt = 0;  // when the next of them is added
    static inline int ms_nExtraLeft = 0;       // the ones which come together with the last one
    static inline uint32_t ms_nExtraAt = 0;

    static inline bool ms_bWasEnabled = false;
    static inline int ms_nMyOption = -1;
    static inline uint32_t ms_nMyVote = 0;  // when that vote ends
};
