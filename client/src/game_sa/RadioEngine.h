#pragma once

#include <cstddef>
#include <cstdint>

// The radio internals of gta_sa.exe 1.0 US. The layouts come from gta-reversed (CAERadioTrackManager), the ones of
// plugin-sdk are incomplete.
namespace RadioEngine
{
enum eMode : int32_t
{
    MODE_STARTING,
    MODE_WAITING_TO_PLAY,
    MODE_PLAYING,
    MODE_STOPPING,
    MODE_STOPPING_SILENCED,
    MODE_STOPPING_CHANNELS_STOPPED,
    MODE_WAITING_TO_STOP,
    MODE_STOPPED
};

enum eTrackType : int8_t
{
    TRACK_INDENT,
    TRACK_ADVERT,
    TRACK_DJ_BANTER,
    TRACK_INTRO,
    TRACK_MUSIC,
    TRACK_OUTRO,
    TRACK_NONE,
    TRACK_USER
};

static constexpr int QUEUE_SIZE = 5;
static constexpr int STATION_COUNT = 14;

struct SSettings
{
    int32_t trackQueue[QUEUE_SIZE];
    int32_t currTrackId;
    int32_t prevTrackId;
    int32_t playTime;
    int32_t trackLength;
    int8_t trackFlags;
    int8_t station;
    int8_t bassSetting;
    float bassGain;
    int8_t trackTypes[QUEUE_SIZE];
    int8_t currTrackType;
    int8_t prevTrackType;
    int8_t trackIndices[QUEUE_SIZE];
    int8_t currTrackIndex;
    int8_t prevTrackIndex;
};
static_assert(sizeof(SSettings) == 0x3C, "wrong SSettings size");
static_assert(offsetof(SSettings, station) == 0x25, "wrong SSettings layout");
static_assert(offsetof(SSettings, trackIndices) == 0x33, "wrong SSettings layout");

struct SStationState
{
    int32_t elapsed[3];
    int32_t timeInPauseMode;
    int32_t timeInMs;
    int32_t trackPlayTime;
    int32_t trackQueue[3];
    int8_t trackTypes[3];
    int8_t gameClockDays;
    int8_t gameClockHours;
};
static_assert(sizeof(SStationState) == 0x2C, "wrong SStationState size");

struct SManager
{
    bool startRequested;
    bool displayStationName;
    char field_2;
    bool enabledInPauseMode;
    bool bassEnhance;
    bool pauseMode;
    bool retuneJustStarted;
    bool radioAutoSelect;
    uint8_t tracksInARow[STATION_COUNT];
    uint8_t savedClockDays;
    uint8_t savedClockHours;
    int32_t listenTimes[STATION_COUNT];
    uint32_t timeRetuned;
    uint32_t timeToDisplayName;
    uint32_t savedTime;
    uint32_t retuneStartedTime;
    uint32_t playBeginTime;
    int32_t hwClientHandle;
    int32_t mode;
    int32_t stationsListed;
    int32_t stationsListDown;
    int32_t savedStation;
    int32_t menuRequest;
    int32_t scriptRequest;
    float duckedVolume;
    float duckFadeRate;
    SSettings requested;
    SSettings active;
    SStationState states[STATION_COUNT];
    uint32_t field_368;
    int32_t userTrackMode;
};
static_assert(sizeof(SManager) == 0x370, "wrong SManager size");
static_assert(offsetof(SManager, mode) == 0x68, "wrong SManager layout");
static_assert(offsetof(SManager, requested) == 0x88, "wrong SManager layout");
static_assert(offsetof(SManager, states) == 0x100, "wrong SManager layout");

struct SPlayback
{
    int32_t state;        // < -1 and not -3 - not playing
    int32_t positionMs;   // the audible position when the engine has read it from the sound card
    uint32_t ageMs;       // how long ago it was read
    uint32_t stamp;       // changes when the position is read again, about once a second
    int32_t decodedMs;    // how much of the current track is already decoded
    int32_t bufferMs;     // the length of a half of the sound buffer
};

SManager& GetManager();
int GetPlayingTrackId();
int GetTrackCount();
bool GetPlayback(SPlayback& playback);

// Where the current track is heard right now, calculated from the sound card itself. It is known from the moment when the track
// begins to be decoded, some seconds before it is heard: then it is < 0
bool GetAudiblePosition(int32_t& positionMs);

// For the audio thread, when it is asked for the next half of the sound buffer: how soon that half will be heard, ms
int GetTimeUntilNextBuffer();
bool IsPaused();

// makes the audio thread play `nextTrackId` after `trackId`. Doesn't interrupt `trackId` if it is already playing
void SetTracks(int trackId, int nextTrackId, int8_t flags);

// adds random tracks to the queue, the same way as the game does. An intro also adds its song and outro
bool QueueUp(int station, int8_t* count, eTrackType type, SSettings& settings);
void ChooseTracks(int station);
bool ContinueStation(int station, bool skipTrack);

bool IsRadioOn();
bool IsAmbienceTrackActive();
bool DoesAmbienceTrackOverrideRadio();
void StopAmbienceTrack();
void ReportRetuneStop();
uint32_t GetPauseModeTime();
void Retune(int station);
}  // namespace RadioEngine
