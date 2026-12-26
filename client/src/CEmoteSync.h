#pragma once

#include <cstdint>
#include <vector>
#include "network/packets/emotes.h"

struct SEmote
{
    int id;  // it is sent over the network, never reuse it
    const char* animName;
    const char* animBlock;
};

// Dances and gestures. The animation is played by the game's own scripted animation task, the same one that the
// missions use, and it lasts until the player moves
class CEmoteSync
{
public:
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Emotes::PlayerEmote& packet);

    static void Start(int emote);
    static void Stop();

    static bool IsAllowed();
    static bool IsActive() { return ms_nEmote != EmoteShared::EMOTE_NONE; }

private:
    struct SRemote
    {
        playerid_t playerid{};
        int emote = EmoteShared::EMOTE_NONE;
        uint32_t heardAt = 0;
        uint32_t waitingSince = 0;  // waiting for the ped to stand still
        uint32_t startedAt = 0;
    };

    static void ProcessLocal();
    static void ProcessRemote();
    static void Finish(CPlayerPed* pPed);
    static void Send(int emote);

    static inline int ms_nEmote = EmoteShared::EMOTE_NONE;
    static inline int ms_nRequested = EmoteShared::EMOTE_NONE;
    static inline uint32_t ms_nRequestedAt = 0;
    static inline uint32_t ms_nLastSentAt = 0;
    static inline uint32_t ms_nLastStandingAt = 0;
    static inline int ms_nSavedWeaponSlot = 0;

    static std::vector<SRemote> ms_aRemotes;
};
