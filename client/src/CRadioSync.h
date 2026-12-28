#pragma once

#include <cstdint>
#include <unordered_map>
#include "network/packets/radio.h"
#include "game_sa/RadioEngine.h"

// Makes everyone hear the same thing on the same radio station, see network/packets/radio.h
class CRadioSync
{
public:
    static void Reset();
    static void Process();

    static void HandlePacket(const Packets::Radio::RadioStationState& packet);

    // replaces CAERadioTrackManager::StartRadio
    static void StartRadio(
        RadioEngine::SManager& manager, int station, int8_t bassSetting, float bassGain, bool skipTrack);

private:
    struct SStation
    {
        bool valid = false;
        playerid_t leader{};
        uint32_t receivedAt = 0;
        RadioShared::Timeline timeline{};
        RadioShared::Timeline previous{};  // the leader goes on to the next track some seconds before it is heard
    };

    // the track that is playing right now
    struct SSegment
    {
        int trackId = -1;
        uint32_t startedAt = 0;
        bool exact = false;
        int resyncs = 0;

        int32_t samples[3]{};  // measured `startedAt`, relative to `sampleBase`
        uint32_t sampleBase = 0;
        uint32_t sampledAt = 0;
        int sampleCount = 0;
    };

    static bool IsFollowing(const SStation& station);
    static bool IsPlayable(const RadioShared::Timeline& timeline);
    static bool IsCalibrating();

    static void BeginSegment(const RadioEngine::SSettings& active, bool justStarted);
    static void Measure();
    static void Calibrate();
    static void AddSample(uint32_t startedAt);
    static bool GetMeasuredStart(uint32_t& startedAt);

    static void Lead(RadioEngine::SManager& manager, SStation& station);
    static void Follow(RadioEngine::SManager& manager, SStation& station);
    static void ExtendQueue(RadioEngine::SManager& manager);
    static void ApplyQueue(RadioEngine::SSettings& active, const RadioShared::Timeline& timeline, int from, int to);
    static RadioShared::Timeline GetAudibleTimeline(const SStation& station);
    static void FillFromTimeline(RadioEngine::SSettings& settings, const SStation& station);
    static uint32_t GetResyncCooldown();
    static void Resync(RadioEngine::SManager& manager);

    static void Publish(const RadioEngine::SSettings& active, SStation* pStation);
    static void StopListening();

    static SStation ms_aStations[RadioShared::LAST_STATION + 1];
    static SSegment ms_segment;

    static inline int ms_nListeningTo = 0;     // 0 - nothing
    static inline int ms_nPendingStation = 0;  // starting with the shared timeline, 0 - no
    static inline uint32_t ms_nPlayingSince = 0;
    static inline uint32_t ms_nLastSentAt = 0;
    static inline uint32_t ms_nLastResyncAt = 0;
    static inline uint32_t ms_nMismatchSince = 0;
    static inline bool ms_bMismatch = false;
    static inline bool ms_bSendNow = false;

    // whether the position which is read from the sound card agrees with the one of the game, when that one is reliable
    static inline int ms_nPreciseTrust = 3;

    static inline uint32_t ms_nLastStamp = 0;
    static inline uint32_t ms_nLastProgressAt = 0;

    // How long it takes to start a track. It is measured each time when the radio starts, also when nobody else is listening, so
    // it is already known when it is needed
    static inline int ms_nStartLatency = 150;
    static inline bool ms_bCalibrate = false;
    static inline bool ms_bLatencyKnown = false;
    static inline uint32_t ms_nExpectedStart = 0;  // of the track, if the latency is right
};

// Everyone in the same vehicle listens to the same station. The server knows which one, and the game of each player is put back to
// it whenever it plays something else, as many times as it is needed. Only a press of the button changes it
class CRadioVehicleSync
{
public:
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Radio::RadioVehicleStation& packet);
    // this player has pressed "the next station" or "the previous station"
    static void OnButton();

private:
    struct SKnown
    {
        int station = 0;
        uint32_t revision = 0;
    };

    static int GetSettledStation();
    static void Ask(int station, bool isFirst);
    static int GetPlayable(int station);  // without the files there is only silence instead of the own station

    static inline std::unordered_map<vehicleid_t, SKnown> ms_mapStations;
    static inline vehicleid_t ms_vehicleId{};
    static inline uint32_t ms_nEnteredAt = 0;
    static inline bool ms_bButton = false;   // pressed, and the game is still tuning
    static inline int ms_nPending = 0;       // what this player has asked for, until the server answers
    static inline uint32_t ms_nPendingAt = 0;
    static inline uint32_t ms_nWrongSince = 0;  // the game plays something else, 0 - it doesn't
    static inline uint32_t ms_nLastRetuneAt = 0;
    static inline int ms_nRetunes = 0;
};
