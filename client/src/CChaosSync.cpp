#include "stdafx.h"
#include "CChaosSync.h"
#include "CServerTime.h"
#include "SkinList.h"
#include "CRainbomizerFix.h"
#include <CPickups.h>

using namespace ChaosShared;

// what is shared as it is in the memory of the game
struct SRegion
{
    uintptr_t address;
    int size;
};

static const SRegion aRegions[] = {
    {0xB4E480, 512},   // CVehicleModelInfo::ms_vehicleColourTable
    {0xB79FD8, 9384},  // CTimeCycle, from m_nDirectionalMult to m_nAmbientRed, [8 hours][23 weathers]
};
static constexpr int TOTAL_SIZE = 512 + 9384;
static constexpr int CHUNK_COUNT = (TOTAL_SIZE + CHUNK_SIZE - 1) / CHUNK_SIZE;
static_assert(CHUNK_COUNT <= MAX_CHUNKS, "increase MAX_CHUNKS");

static constexpr uintptr_t FAR_CLIP_ADDRESS = 0xB7B1D0;  // CTimeCycle::m_fFarClip, int16
static constexpr int FAR_CLIP_COUNT = 8 * 23;
static constexpr int16_t MIN_FAR_CLIP = 450;  // Rainbomizer goes down to 100, it is impossible to drive like that

static constexpr uintptr_t RIOT_CHEAT_ADDRESS = 0x969130 + 69;

// the only version whose internals are known: v3.2, the seed of all its colours
static constexpr char RAINBOMIZER_NAME[] = "SA.Rainbomizer.asi";
static constexpr uint32_t RAINBOMIZER_TIMESTAMP = 0x61219B63;
static constexpr uint32_t RAINBOMIZER_SEED_OFFSET = 0xB6AB4;
// it also moves all the colours by numbers which are random in every computer
static constexpr uint32_t RAINBOMIZER_RAINBOW_OFFSET = 0xB6AC0;
static constexpr uint32_t RAINBOMIZER_TEXT_OFFSET = 0xB6AD8;
static constexpr uint32_t RAINBOMIZER_WEAPON_ICON_OFFSET = 0xB6A98;  // int[3]

static constexpr uint32_t CHUNK_INTERVAL_MS = 40;
static constexpr uint32_t STATE_INTERVAL_MS = 1000;

CChaosSync::SChunk CChaosSync::ms_aChunks[MAX_CHUNKS];

bool CChaosSync::IsRainbomizerLoaded()
{
    static bool isLoaded = GetModuleHandleA(RAINBOMIZER_NAME) != nullptr;
    return isLoaded;
}

static uint32_t* GetColourSeed()
{
    static uint32_t* pSeed = []() -> uint32_t*
    {
        auto base = reinterpret_cast<uintptr_t>(GetModuleHandleA(RAINBOMIZER_NAME));
        if (base == 0)
        {
            return nullptr;
        }
        auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
        auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dos->e_lfanew);
        return nt->FileHeader.TimeDateStamp == RAINBOMIZER_TIMESTAMP
                   ? reinterpret_cast<uint32_t*>(base + RAINBOMIZER_SEED_OFFSET)
                   : nullptr;
    }();
    return pSeed;
}

uint32_t CChaosSync::GetWorldSeed()
{
    uint32_t* pSeed = GetColourSeed();
    return pSeed ? *pSeed : 0;
}

static void MakeColoursEqual()
{
    if (uint32_t* pSeed = GetColourSeed())
    {
        uint8_t* base = reinterpret_cast<uint8_t*>(pSeed) - RAINBOMIZER_SEED_OFFSET;
        *reinterpret_cast<int*>(base + RAINBOMIZER_RAINBOW_OFFSET) = 0;
        *reinterpret_cast<int*>(base + RAINBOMIZER_TEXT_OFFSET) = 0;
        int* pWeaponIcon = reinterpret_cast<int*>(base + RAINBOMIZER_WEAPON_ICON_OFFSET);
        pWeaponIcon[0] = 200;
        pWeaponIcon[1] = 120;
        pWeaponIcon[2] = 40;
    }
}

template <typename Function>
static void ForEachPart(int chunk, Function function)
{
    int begin = chunk * CHUNK_SIZE;
    int end = std::min(begin + CHUNK_SIZE, TOTAL_SIZE);
    int regionBegin = 0;
    for (const SRegion& region : aRegions)
    {
        int regionEnd = regionBegin + region.size;
        int from = std::max(begin, regionBegin);
        int to = std::min(end, regionEnd);
        if (from < to)
        {
            function(reinterpret_cast<uint8_t*>(region.address + from - regionBegin), from - begin, to - from);
        }
        regionBegin = regionEnd;
    }
}

// Pedestrians

static uintptr_t SetModelIndex_ptr = 0;

static void __fastcall CEntity__SetModelIndex_Hook(CEntity* This, SKIP_EDX, unsigned int model)
{
    bool isPlayer = static_cast<CPed*>(This)->m_nPedType <= PED_TYPE_PLAYER2;
    if (isPlayer || CChaosSync::ms_bCreatingNetworkPed)
    {
        plugin::CallMethod<0x532AE0, CEntity*, unsigned int>(This, model);
        return;
    }
    if (SetModelIndex_ptr != 0x532AE0 && CChaosSync::IsRainbomizerLoaded())
    {
        model = CRainbomizerFix::PickPedModel(static_cast<CPed*>(This), static_cast<int>(model));
        plugin::CallMethod<0x532AE0, CEntity*, unsigned int>(This, model);
        return;
    }
    reinterpret_cast<void(__thiscall*)(CEntity*, unsigned int)>(SetModelIndex_ptr)(This, model);
}

// CPopCycle::PickPedMIToStreamInForCurrentZone. The one of the Rainbomizer looks for a model which isn't in the memory yet,
// and never returns when all of them are: the game freezes
static int __cdecl CPopCycle__PickPedMIToStreamIn_Hook()
{
    static const int* pPedsLoaded = reinterpret_cast<const int*>(0x8E4C00);  // CStreaming::ms_pedsLoaded
    static constexpr int PEDS_LOADED_COUNT = 8;

    int candidates[std::size(aSkins)];
    int count = 0;
    for (const SSkin& skin : aSkins)
    {
        if (skin.model != 0 &&
            std::find(pPedsLoaded, pPedsLoaded + PEDS_LOADED_COUNT, skin.model) == pPedsLoaded + PEDS_LOADED_COUNT)
        {
            candidates[count++] = skin.model;
        }
    }
    return candidates[rand() % count];  // at most 8 of them are excluded
}

// Pickups

static constexpr int PICKUP_TYPE_ON_STREET = 2;
static constexpr int PICKUP_TYPE_ONCE = 3;
static constexpr int PICKUP_TYPE_ON_STREET_SLOW = 15;

// weapons, health, armour, bribe, adrenaline, jetpack, parachute
static const int aPickupModels[] = {331, 333, 334, 335, 336, 337, 338, 339, 341, 325, 326, 342, 343, 344, 346, 347, 348,
    349, 350, 351, 352, 353, 355, 356, 372, 357, 358, 359, 360, 361, 362, 363, 365, 366, 367, 371, 370, 1240, 1240,
    1242, 1242, 1247, 1241};
static constexpr int WEAPON_MODEL_COUNT = 33;  // the first ones, a dead ped can drop only a weapon

static bool IsReplaceable(int model)
{
    return model != 367 && model != 371 && model != 370 &&
           std::find(std::begin(aPickupModels), std::end(aPickupModels), model) != std::end(aPickupModels);
}

uint32_t CChaosSync::Mix(uint32_t hash, uint32_t value)
{
    hash ^= value + 0x9E3779B9u + (hash << 6) + (hash >> 2);
    hash *= 0x85EBCA6Bu;
    return hash ^ (hash >> 13);
}

static int __cdecl CPickups__GenerateNewOne_Hook(float x, float y, float z, unsigned int model, unsigned char type,
    unsigned int ammo, unsigned int moneyPerDay, bool isEmpty, char* message)
{
    bool isRandom = type == PICKUP_TYPE_ON_STREET || type == PICKUP_TYPE_ON_STREET_SLOW ||
                    (type == PICKUP_TYPE_ONCE && !CTheScripts::IsPlayerOnAMission());
    if (CChaosSync::IsRainbomizerLoaded() && isRandom && IsReplaceable(model))
    {
        uint32_t hash = CChaosSync::Mix(model, static_cast<uint32_t>(lroundf(x)));
        hash = CChaosSync::Mix(hash, static_cast<uint32_t>(lroundf(y)));
        hash = CChaosSync::Mix(hash, static_cast<uint32_t>(lroundf(z)));
        model = aPickupModels[hash % std::size(aPickupModels)];
        ammo = 0;  // the usual amount for the weapon
    }
    return plugin::CallAndReturn<int, 0x456F20, float, float, float, unsigned int, unsigned char, unsigned int,
        unsigned int, bool, char*>(x, y, z, model, type, ammo, moneyPerDay, isEmpty, message);
}

static int __cdecl CPickups__GenerateNewOne_WeaponType_Hook(float x, float y, float z, unsigned int weaponType,
    unsigned char type, unsigned int ammo, bool isEmpty, char* message)
{
    if (CChaosSync::IsRainbomizerLoaded() && weaponType != 0 && !CTheScripts::IsPlayerOnAMission())
    {
        // the ped falls in slightly different places, so don't rely on the position. It changes every 20 seconds
        uint32_t hash = CChaosSync::Mix(CChaosSync::Mix(0x5A17, weaponType), g_serverTime / 20000);
        unsigned int model = aPickupModels[hash % WEAPON_MODEL_COUNT];
        return plugin::CallAndReturn<int, 0x456F20, float, float, float, unsigned int, unsigned char, unsigned int,
            unsigned int, bool, char*>(x, y, z, model, type, 0, 0, isEmpty, message);
    }
    return plugin::CallAndReturn<int, 0x457380, float, float, float, unsigned int, unsigned char, unsigned int, bool,
        char*>(x, y, z, weaponType, type, ammo, isEmpty, message);
}

void CChaosSync::Init()
{
    // the asi plugins have already put their hooks
    SetModelIndex_ptr = injector::GetBranchDestination(0x5E4890).as_int();
    patch::RedirectCall(0x5E4890, CEntity__SetModelIndex_Hook);  // CPed::SetModelIndex

    if (IsRainbomizerLoaded())
    {
        patch::RedirectJump(0x60FFD0, CPopCycle__PickPedMIToStreamIn_Hook);

        for (uintptr_t address : {0x445098, 0x445AFD, 0x458A58, 0x47E636, 0x480658, 0x481744, 0x48B243, 0x48CEB9,
                 0x592103, 0x5B49C6, 0x67B6DE})
        {
            patch::RedirectCall(address, CPickups__GenerateNewOne_Hook);
        }
        for (uintptr_t address : {0x4592F7, 0x5921B5})
        {
            patch::RedirectCall(address, CPickups__GenerateNewOne_WeaponType_Hook);
        }
    }
}

void CChaosSync::Reset()
{
    for (SChunk& chunk : ms_aChunks)
    {
        chunk.known = false;
    }
    ms_bStateKnown = false;
    ms_nNextChunk = 0;
}

void CChaosSync::OnPlayerConnected()
{
    if (CLocalPlayer::m_bIsHost)
    {
        Reset();  // send everything again
    }
}

// CTimeCycle::Initialise reads the sky with sscanf, Rainbomizer takes this call if it has to be random
static bool IsSkyRandom()
{
    static const bool isRandom = injector::GetBranchDestination(0x5BBCE2).as_int() != 0x8220AD;
    return isRandom;
}

// The weather which Rainbomizer has chosen before is kept in the save, and it would never change again. Without it, only the
// missions force the weather
static void ReleaseWeather()
{
    if (!IsSkyRandom() && !CTheScripts::IsPlayerOnAMission() && !CCutsceneMgr::ms_running &&
        CWeather::ForcedWeatherType >= 0)
    {
        CWeather::ForcedWeatherType = -1;
    }
}

void CChaosSync::ProcessHost(uint32_t now)
{
    if (IsSkyRandom())
    {
        auto pFarClip = reinterpret_cast<int16_t*>(FAR_CLIP_ADDRESS);
        for (int i = 0; i < FAR_CLIP_COUNT; i++)
        {
            pFarClip[i] = std::max(pFarClip[i], MIN_FAR_CLIP);
        }
    }

    // look at one chunk at a time, it takes less than a second to go through all of them
    if (now - ms_nLastChunkAt >= CHUNK_INTERVAL_MS)
    {
        ms_nLastChunkAt = now;
        SChunk& chunk = ms_aChunks[ms_nNextChunk];

        Packets::Chaos::WorldLook packet{};
        packet.chunk = ms_nNextChunk;
        ForEachPart(ms_nNextChunk,
            [&](uint8_t* memory, int offset, int size) { memcpy(packet.data + offset, memory, size); });

        if (!chunk.known || memcmp(chunk.data, packet.data, CHUNK_SIZE) != 0)
        {
            memcpy(chunk.data, packet.data, CHUNK_SIZE);
            chunk.known = true;
            GetPacketFactory().Send(packet);
        }
        ms_nNextChunk = (ms_nNextChunk + 1) % CHUNK_COUNT;
    }

    // nobody could finish a mission in the middle of a riot, the people which are needed for it would be killed
    if (CTheScripts::IsPlayerOnAMission())
    {
        *reinterpret_cast<uint8_t*>(RIOT_CHEAT_ADDRESS) = 0;
    }

    uint32_t seed = GetWorldSeed();
    bool riot = *reinterpret_cast<uint8_t*>(RIOT_CHEAT_ADDRESS) != 0;
    if (!ms_bStateKnown || seed != ms_nColourSeed || riot != ms_bRiot || now - ms_nLastStateAt >= STATE_INTERVAL_MS * 5)
    {
        ms_bStateKnown = true;
        ms_nColourSeed = seed;
        ms_bRiot = riot;
        ms_nLastStateAt = now;

        Packets::Chaos::ChaosState packet{};
        packet.colourSeed = seed;
        packet.riot = riot;
        GetPacketFactory().Send(packet);
    }
}

// The own Rainbomizer rolls the dice again on every fade, so keep putting the values of the host back
void CChaosSync::ProcessClient()
{
    for (int i = 0; i < CHUNK_COUNT; i++)
    {
        const SChunk& chunk = ms_aChunks[i];
        if (!chunk.known)
        {
            continue;
        }
        ForEachPart(i,
            [&](uint8_t* memory, int offset, int size)
            {
                if (memcmp(memory, chunk.data + offset, size) != 0)
                {
                    memcpy(memory, chunk.data + offset, size);
                }
            });
    }

    if (ms_bStateKnown)
    {
        uint32_t* pSeed = GetColourSeed();
        if (pSeed && ms_nColourSeed != 0)
        {
            *pSeed = ms_nColourSeed;
        }
        *reinterpret_cast<uint8_t*>(RIOT_CHEAT_ADDRESS) = ms_bRiot ? 1 : 0;
    }

    // the weather comes from the host, see CWeatherSync
    if (IsRainbomizerLoaded())
    {
        CWeather::ForcedWeatherType = -1;
    }
}

void CChaosSync::Process()
{
    MakeColoursEqual();
    if (!CLocalPlayer::m_bIsHost)
    {
        ProcessClient();
    }
    else
    {
        ReleaseWeather();
        if (IsRainbomizerLoaded())
        {
            ProcessHost(GetTickCount());
        }
    }
}

void CChaosSync::HandlePacket(const Packets::Chaos::WorldLook& packet)
{
    if (CLocalPlayer::m_bIsHost || packet.chunk >= CHUNK_COUNT)
    {
        return;
    }
    memcpy(ms_aChunks[packet.chunk].data, packet.data, CHUNK_SIZE);
    ms_aChunks[packet.chunk].known = true;
}

void CChaosSync::HandlePacket(const Packets::Chaos::ChaosState& packet)
{
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    ms_nColourSeed = packet.colourSeed;
    ms_bRiot = packet.riot;
    ms_bStateKnown = true;
}
