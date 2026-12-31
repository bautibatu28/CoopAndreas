#pragma once

#include <atomic>
#include <cstdint>
#include <string>
#include "CRadioProgram.h"
#include "network/packets/radio.h"

// One more radio station, with the files from CoopAndreas\radio. It takes the place of the user track player, which is after
// WCTR and before the radio is off.
//
// It is always on the air, like a real one: where it is now depends only on the clock of the server and on the length of the
// files, so everybody who has the same files hears the same thing, and nobody has to send anything about it
class COwnRadio
{
public:
    // instead of the number of a track, the game doesn't have so many of them
    static constexpr int TRACK_ID = 100000;

    static void Init();
    static void Process();
    static bool IsAvailable() { return ms_eState == STATE_READY; }

    static void HandlePacket(const Packets::Radio::OwnRadioClock& packet);
    static void HandlePacket(const Packets::Radio::OwnRadioFile& packet);
    static void OnPlayerConnected() { ms_bAnnounce = true; }

    // the others in the vehicle are listening to it, but there is nothing to play here
    static void TellThatFileIsMissing();

    // true - the message was for us
    static bool HandleChatMessage(const std::wstring& text);

    // for the audio thread, only when it is available
    static const SRadioProgram& GetProgram() { return ms_program; }
    static double GetPositionMs(uint32_t tick);
    static uint64_t GetClockMs(uint32_t tick);  // the same for everybody, also without any radio
    static int GetStartLatency() { return ms_nStartLatency; }
    static void CorrectStartLatency(double errorMs);

    static char* GetStationName() { return ms_szName; }

private:
    enum eState
    {
        STATE_EMPTY,
        STATE_LOADING,
        STATE_LOADED,  // the game hasn't been told yet
        STATE_READY,
    };

    static void StartLoading(bool isAsked);
    static unsigned long __stdcall LoadThread(void*);
    static void Load();
    static void JumpTo(uint32_t positionMs);
    static void RestartIfPlaying();

    static inline std::atomic<int> ms_eState = STATE_EMPTY;
    static inline bool ms_bAsked = false;  // the player waits for the answer
    static inline bool ms_bAnnounce = true;
    static inline bool ms_bWasConnected = false;

    static SRadioProgram ms_program;
    static std::vector<std::wstring> ms_aFailed;
    static std::wstring ms_nameFromFile;  // nombre.txt
    static std::string ms_chatName;
    static inline char ms_szName[48] = "";  // in the letters of the game

    static inline std::atomic<uint32_t> ms_nBase = 0;
    static inline std::atomic<int32_t> ms_nServerTimeOffset = 0;
    static inline double ms_fServerTimeOffset = 0.0;
    static inline std::atomic<int> ms_nStartLatency = 250;
};
