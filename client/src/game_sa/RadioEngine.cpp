#include "stdafx.h"
#include "RadioEngine.h"
#include <CAEAudioHardware.h>

namespace RadioEngine
{
SManager& GetManager()
{ return *reinterpret_cast<SManager*>(0x8CB6F8); }

int GetPlayingTrackId()
{ return AEAudioHardware.m_streamThread.m_nPlayingTrackID; }

int GetTrackCount()
{
    // CAETrackLoader::m_nTrackCount
    const uintptr_t loader = static_cast<uintptr_t>(AEAudioHardware.m_streamThread.m_pMp3TrackLoader);
    return loader ? *reinterpret_cast<int*>(loader + 0x4) : 0;
}

bool GetPlayback(SPlayback& playback)
{
    // GetTrackPlayTime and GetTrackLengthMs may be cut to 16 bits, that's only 32 seconds. The fields are not
    const uintptr_t channel = reinterpret_cast<uintptr_t>(AEAudioHardware.m_streamThread.m_pStreamingChannel);
    if (!channel)
    {
        return false;
    }

    static constexpr uint32_t HALF_BUFFER_SIZE = 0x60000;
    static constexpr uint32_t BYTES_PER_SAMPLE = 4;

    const uint32_t frequency = *reinterpret_cast<volatile uint32_t*>(channel + 0x3C);
    if (frequency < 8000 || frequency > 96000)
    {
        return false;
    }

    // the audio thread writes them, so make sure that they belong together
    const uint32_t stamp = *reinterpret_cast<volatile uint32_t*>(channel + 0x60088);
    playback.state = *reinterpret_cast<volatile int32_t*>(channel + 0x60074);
    playback.decodedMs = *reinterpret_cast<volatile int32_t*>(channel + 0x60078);
    playback.positionMs = *reinterpret_cast<volatile int32_t*>(channel + 0x6007C);
    if (stamp != *reinterpret_cast<volatile uint32_t*>(channel + 0x60088))
    {
        return false;
    }

    // CAEAudioUtility::GetCurrentTimeInMS
    const uint32_t now = static_cast<uint32_t>(plugin::CallAndReturn<uint64_t, 0x4D9E80>());
    playback.stamp = stamp;
    playback.ageMs = now - stamp;
    playback.bufferMs = static_cast<int32_t>(HALF_BUFFER_SIZE / BYTES_PER_SAMPLE * 1000ull / frequency);
    return true;
}

bool GetAudiblePosition(int32_t& positionMs)
{
    static constexpr uint32_t HALF_BUFFER_SIZE = 0x60000;
    static constexpr uint32_t BYTES_PER_SAMPLE = 4;
    static constexpr int GET_CURRENT_POSITION = 4;  // IDirectSoundBuffer::GetCurrentPosition
    static constexpr int32_t STATE_STARTED = -1;
    static constexpr int32_t STATE_PLAYING = -3;

    const uintptr_t channel = reinterpret_cast<uintptr_t>(AEAudioHardware.m_streamThread.m_pStreamingChannel);
    void** pBuffer = channel ? *reinterpret_cast<void***>(channel + 0x8) : nullptr;
    const uint32_t frequency = channel ? *reinterpret_cast<volatile uint32_t*>(channel + 0x3C) : 0;
    if (!pBuffer || frequency < 8000 || frequency > 96000)
    {
        return false;
    }
    const int32_t state = *reinterpret_cast<volatile int32_t*>(channel + 0x60074);
    if (state != STATE_STARTED && state != STATE_PLAYING)
    {
        return false;
    }

    using GetCurrentPosition = HRESULT(__stdcall*)(void* This, DWORD* pPlayCursor, DWORD* pWriteCursor);
    DWORD cursor = 0;
    void** pMethods = static_cast<void**>(*pBuffer);
    if (reinterpret_cast<GetCurrentPosition>(pMethods[GET_CURRENT_POSITION])(pBuffer, &cursor, nullptr) < 0)
    {
        return false;
    }

    // The buffer has two halves. When the first one has been heard the engine fills it again while the second one is heard, and
    // so on. What is decoded ends in the half which isn't being heard now, or in this one if the engine hasn't filled it yet
    const uint8_t lastFilledFor = *reinterpret_cast<volatile uint8_t*>(channel + 0x66);
    const int32_t decoded = *reinterpret_cast<volatile int32_t*>(channel + 0x60078);
    const uint8_t half = static_cast<uint8_t>(cursor / HALF_BUFFER_SIZE);
    const int32_t bufferMs = static_cast<int32_t>(HALF_BUFFER_SIZE / BYTES_PER_SAMPLE * 1000ull / frequency);
    const int32_t offsetMs = static_cast<int32_t>(cursor % HALF_BUFFER_SIZE / BYTES_PER_SAMPLE * 1000ull / frequency);
    if (half != lastFilledFor)
    {
        return false;  // it is doing it right now, it can't be said if it is already counted
    }
    positionMs = decoded - 2 * bufferMs + offsetMs;
    return true;
}

int GetTimeUntilNextBuffer()
{
    static constexpr uint32_t HALF_BUFFER_SIZE = 0x60000;
    static constexpr uint32_t BYTES_PER_SAMPLE = 4;
    static constexpr int GET_CURRENT_POSITION = 4;  // IDirectSoundBuffer::GetCurrentPosition

    const uintptr_t channel = reinterpret_cast<uintptr_t>(AEAudioHardware.m_streamThread.m_pStreamingChannel);
    void** pBuffer = channel ? *reinterpret_cast<void***>(channel + 0x8) : nullptr;
    const uint32_t frequency = channel ? *reinterpret_cast<uint32_t*>(channel + 0x3C) : 0;
    if (!pBuffer || frequency < 8000 || frequency > 96000)
    {
        return 0;
    }

    using GetCurrentPosition = HRESULT(__stdcall*)(void* This, DWORD* pPlayCursor, DWORD* pWriteCursor);
    DWORD playCursor = 0;
    void** pMethods = static_cast<void**>(*pBuffer);
    reinterpret_cast<GetCurrentPosition>(pMethods[GET_CURRENT_POSITION])(pBuffer, &playCursor, nullptr);

    // the other half is being heard now
    const uint32_t left = HALF_BUFFER_SIZE - playCursor % HALF_BUFFER_SIZE;
    return static_cast<int>(left / BYTES_PER_SAMPLE * 1000ull / frequency);
}

bool IsPaused()
{ return CTimer::m_UserPause || CTimer::m_CodePause; }

void SetTracks(int trackId, int nextTrackId, int8_t flags)
{
    // CAEAudioHardware::PlayTrack
    plugin::CallMethod<0x4D8F10, CAEAudioHardware*, int, int, int, int, int, int>(
        &AEAudioHardware, trackId, nextTrackId, 0, flags, false, false);
}

bool QueueUp(int station, int8_t* count, eTrackType type, SSettings& settings)
{
    return plugin::CallMethodAndReturn<bool, 0x4EA670, SManager*, int, int8_t*, int, SSettings*>(
        &GetManager(), station, count, type, &settings);
}

void ChooseTracks(int station)
{ plugin::CallMethod<0x4EB180, SManager*, int>(&GetManager(), station); }

bool ContinueStation(int station, bool skipTrack)
{ return plugin::CallMethodAndReturn<bool, 0x4EAC30, SManager*, int, int>(&GetManager(), station, skipTrack); }

bool IsRadioOn()
{ return plugin::CallMethodAndReturn<bool, 0x4E8350, SManager*>(&GetManager()); }

bool IsAmbienceTrackActive()
{ return plugin::CallMethodAndReturn<bool, 0x507210, CAudioEngine*>(&AudioEngine); }

bool DoesAmbienceTrackOverrideRadio()
{ return plugin::CallMethodAndReturn<bool, 0x507270, CAudioEngine*>(&AudioEngine); }

void StopAmbienceTrack()
{ plugin::CallMethod<0x507220, CAudioEngine*, int>(&AudioEngine, false); }

void ReportRetuneStop()
{ AudioEngine.ReportFrontendAudioEvent(AE_FRONTEND_RADIO_RETUNE_STOP, 0.0f, 1.0f); }

uint32_t GetPauseModeTime()
{ return CTimer::m_snTimeInMillisecondsPauseMode; }

void Retune(int station)
{ GetManager().scriptRequest = station; }
}  // namespace RadioEngine
