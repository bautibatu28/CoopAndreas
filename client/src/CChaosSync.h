#pragma once

#include <cstdint>
#include "network/packets/chaos.h"

// Makes SA Rainbomizer (https://github.com/Parik27/SA.Rainbomizer) work together with the other players. It doesn't do
// anything if nobody has it.
//
// - the colours of the vehicles, the sky, the lights and the texts, and the riots are the same as the host has
// - a pedestrian is randomized only by the player who creates it, the others get the result
// - the pickups are chosen here instead of the Rainbomizer, by the place where they are, so they are the same too
class CChaosSync
{
public:
    static void Init();
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Chaos::WorldLook& packet);
    static void HandlePacket(const Packets::Chaos::ChaosState& packet);

    // a new player doesn't know anything yet
    static void OnPlayerConnected();

    static bool IsRainbomizerLoaded();

    // the same number for everybody, chosen by the host
    static uint32_t GetWorldSeed();
    static uint32_t Mix(uint32_t hash, uint32_t value);

    // set while a pedestrian of another player is being created
    static inline bool ms_bCreatingNetworkPed = false;

private:
    static void ProcessHost(uint32_t now);
    static void ProcessClient();

    struct SChunk
    {
        bool known = false;
        uint8_t data[ChaosShared::CHUNK_SIZE]{};
    };

    static SChunk ms_aChunks[ChaosShared::MAX_CHUNKS];

    static inline bool ms_bStateKnown = false;
    static inline uint32_t ms_nColourSeed = 0;
    static inline bool ms_bRiot = false;

    static inline int ms_nNextChunk = 0;
    static inline uint32_t ms_nLastChunkAt = 0;
    static inline uint32_t ms_nLastStateAt = 0;
};
