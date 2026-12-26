#pragma once

#include <cstdint>
#include <vector>
#include "network/packets/emotes.h"

struct SEmote
{
    int id;  // it is sent over the network, never reuse it
    const char* animName;
    const char* animBlock;

    // for the things that are held in the hand
    int itemModel = 0;
    int itemAnimId = 0;
    int itemUses = 0;           // how many times it can be used before it is over
    uint32_t itemUseMs = 0;     // from one use to the next one
    uint32_t itemExhaleMs = 0;  // when to blow the smoke out after the beginning of a use, 0 - no smoke

    uint32_t durationMs = 0;  // it is played only once, 0 - until the player moves
};

struct SItemUse
{
    uint32_t nextAt = 0;
    uint32_t exhaleAt = 0;
    int uses = 0;
};

// Dances, gestures and things to smoke and drink.
//
// The dances are played by the game's own scripted animation task, the same one that the missions use, and they last
// until the player moves. The things are held by the task that the gang members use for their beers and joints, so the
// player can walk around with them. Every player creates the thing locally, only the id of the emote is synced
class CEmoteSync
{
public:
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Emotes::PlayerEmote& packet);

    static void Start(int emote);
    static void Stop();
    static void PutAwayItem();

    // a part of something that two players do together, it is started immediately
    static void StartPaired(int emote, uint32_t startedAt);
    static void Preload(int emote);

    static bool IsAllowed();
    static bool IsActive() { return ms_nEmote != EmoteShared::EMOTE_NONE; }
    static bool IsDancing();

private:
    struct SRemote
    {
        playerid_t playerid{};
        int emote = EmoteShared::EMOTE_NONE;
        uint32_t emoteStartedAt = 0;  // server time
        uint32_t heardAt = 0;
        uint32_t waitingSince = 0;  // waiting for the ped to stand still
        uint32_t startedAt = 0;
        SItemUse item{};
    };

    static bool ProcessItem(CPlayerPed* pPed, const SEmote& emote, SItemUse& use);

    static void ProcessLocal();
    static void ProcessRemote();
    static void Finish(CPlayerPed* pPed);
    static void Send(int emote);
    static bool IsPartnerGone();

    static inline int ms_nEmote = EmoteShared::EMOTE_NONE;
    static inline int ms_nRequested = EmoteShared::EMOTE_NONE;
    static inline uint32_t ms_nRequestedAt = 0;
    static inline uint32_t ms_nStartedAt = 0;  // server time
    static inline uint32_t ms_nLastSentAt = 0;
    static inline uint32_t ms_nLastStandingAt = 0;
    static inline int ms_nSavedWeaponSlot = 0;
    static inline bool ms_bWeaponPutAway = false;
    static inline SItemUse ms_item{};

    static std::vector<SRemote> ms_aRemotes;
};
