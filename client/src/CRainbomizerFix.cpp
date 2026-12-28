#include "stdafx.h"
#include "CRainbomizerFix.h"
#include "CChaosSync.h"
#include "CServerTime.h"
#include "SkinList.h"
#include <CCarGenerator.h>
#include <numeric>
#include <random>

static constexpr int FIRST_VEHICLE = 400;
static constexpr int LAST_VEHICLE = 611;

// they stay in the memory once they are loaded
static constexpr int MAX_VEHICLES_TO_STREAM = 110;

static constexpr uint32_t PARKED_CARS_CHANGE_MS = 10 * 60 * 1000;

static std::mt19937 rng;

static int Random(int count)
{
    return static_cast<int>(rng() % static_cast<uint32_t>(count));
}

static bool IsModelLoaded(int model)
{
    return CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED;
}

// Vehicles

static int GetVehicleType(int model)
{
    auto pInfo = reinterpret_cast<CVehicleModelInfo*>(CModelInfo::ms_modelInfoPtrs[model]);
    return pInfo ? static_cast<int>(pInfo->m_nVehicleType) : -1;
}

// Never appears on its own: the trains need rails, the trailers can't move, nobody fits in the RC toys, the biggest planes
// block the whole street, and the hotdog van comes with its own script
static bool IsStreetVehicle(int model)
{
    static constexpr int EXCLUDED[] = {441, 464, 465, 501, 564, 594, 553, 577, 592, 588};
    int type = GetVehicleType(model);
    return type >= 0 && type != VEHICLE_TRAIN && type != VEHICLE_TRAILER &&
           std::find(std::begin(EXCLUDED), std::end(EXCLUDED), model) == std::end(EXCLUDED);
}

static bool IsAllowedByScripts(int model)
{
    // CTheScripts::HasCarModelBeenSuppressed, HasVehicleModelBeenBlockedByScript
    return !plugin::CallAndReturn<bool, 0x46A810, int>(model) && !plugin::CallAndReturn<bool, 0x46A890, int>(model);
}

template <typename Predicate>
static int PickVehicle(Predicate predicate)
{
    int models[LAST_VEHICLE - FIRST_VEHICLE + 1];
    int count = 0;
    for (int model = FIRST_VEHICLE; model <= LAST_VEHICLE; model++)
    {
        if (IsStreetVehicle(model) && predicate(model))
        {
            models[count++] = model;
        }
    }
    return count != 0 ? models[Random(count)] : -1;
}

static int PickLoadedVehicle()
{
    return PickVehicle([](int model) { return IsModelLoaded(model) && IsAllowedByScripts(model); });
}

// The police and the gangs need a real car: the game always creates a CAutomobile for them
static int PickLoadedCar()
{
    return PickVehicle([](int model)
        { return GetVehicleType(model) == VEHICLE_AUTOMOBILE && IsModelLoaded(model) && IsAllowedByScripts(model); });
}

static constexpr int CAR_TYPE_POLICE = 13;

static int __cdecl CCarCtrl__ChooseModel_Hook(int* pType)
{
    int original = plugin::CallAndReturn<int, 0x424CE0, int*>(pType);
    int model = *pType == CAR_TYPE_POLICE ? PickLoadedCar() : PickLoadedVehicle();
    return model != -1 ? model : original;
}

static int __cdecl CCarCtrl__ChoosePoliceCarModel_Hook(unsigned int)
{
    int model = PickLoadedCar();
    return model != -1 ? model : plugin::CallAndReturn<int, 0x407C50, unsigned int>(0);  // GetDefaultCopCarModel
}

// roadblocks, chases, ambulances and gang wars
static void* __fastcall CAutomobile__Constructor_Hook(
    void* This, SKIP_EDX, int model, char createdBy, char setupSuspensionLines)
{
    if (model != MODEL_AMBULAN && model != MODEL_FIRETRUK)
    {
        int newModel = PickLoadedCar();
        model = newModel != -1 ? newModel : model;
    }
    return plugin::CallMethodAndReturn<void*, 0x6B0A90, void*, int, char, char>(
        This, model, createdBy, setupSuspensionLines);
}

static int __cdecl CCarCtrl__ChooseCarModelToLoad_Hook(int)
{
    int loaded = 0;
    for (int model = FIRST_VEHICLE; model <= LAST_VEHICLE; model++)
    {
        loaded += IsModelLoaded(model);
    }
    if (loaded >= MAX_VEHICLES_TO_STREAM)
    {
        return -1;
    }
    return PickVehicle([](int model) { return !IsModelLoaded(model); });
}

// Parked vehicles. Rainbomizer asks for another model in every try, so it loads all of them in a while, and each player
// gets a different one. Choose it by the place, everybody has the same places
static bool IsWaterPlace(int model)
{
    return model == 447 || model == 460 || (model >= FIRST_VEHICLE && GetVehicleType(model) == VEHICLE_BOAT);
}

static void __fastcall CCarGenerator__DoInternalProcessing_Hook(CCarGenerator* This)
{
    short original = This->m_nModelId;
    bool isWater = original > 0 && IsWaterPlace(original);

    uint32_t hash = CChaosSync::Mix(CChaosSync::GetWorldSeed(), static_cast<uint16_t>(This->m_vecPosn.x));
    hash = CChaosSync::Mix(hash, static_cast<uint16_t>(This->m_vecPosn.y));
    hash = CChaosSync::Mix(hash, static_cast<uint16_t>(This->m_vecPosn.z));
    hash = CChaosSync::Mix(hash, static_cast<uint32_t>(g_serverTime / PARKED_CARS_CHANGE_MS));

    int models[LAST_VEHICLE - FIRST_VEHICLE + 1];
    int count = 0;
    for (int model = FIRST_VEHICLE; model <= LAST_VEHICLE; model++)
    {
        if (IsStreetVehicle(model) && (!isWater || IsWaterPlace(model)))
        {
            models[count++] = model;
        }
    }

    This->m_nModelId = static_cast<short>(models[hash % count]);
    plugin::CallMethod<0x6F34D0, CCarGenerator*>(This);
    This->m_nModelId = original;
}

// Pedestrians

static bool IsPedModelUsable(int model, bool isCop)
{
    // 7 means something else for CCopPed
    return model > 0 && model < 290 && !(isCop && model == 7) && IsModelLoaded(model);
}

// Whoever serves in a shop stays as he is: the food, the pizza, the clothes, the weapons, the barbers, the tattoos, the bars
static bool IsShopKeeper(int model)
{
    static constexpr int aModels[] = {155, 156, 167, 168, 176, 177, 178, 179, 180, 205, 209, 211, 217, 264};
    return std::find(std::begin(aModels), std::end(aModels), model) != std::end(aModels);
}

int CRainbomizerFix::PickPedModel(CPed* pPed, int model)
{
    static const int* pPedsLoaded = reinterpret_cast<const int*>(0x8E4C00);  // CStreaming::ms_pedsLoaded
    static constexpr int PEDS_LOADED_COUNT = 8;

    // the special ones belong to the missions
    if (model >= 290 || (IsShopKeeper(model) && IsModelLoaded(model)))
    {
        return model;
    }

    bool isCop = pPed->m_nPedType == PED_TYPE_COP;
    int models[std::size(aSkins) + PEDS_LOADED_COUNT];
    int count = 0;
    for (int i = 0; i < PEDS_LOADED_COUNT; i++)
    {
        if (IsPedModelUsable(pPedsLoaded[i], isCop))
        {
            models[count++] = pPedsLoaded[i];
        }
    }
    if (count > 1)
    {
        return models[Random(count)];
    }

    // CJ is what Rainbomizer uses when there isn't anybody else
    if (model != 0 && IsModelLoaded(model))
    {
        return model;
    }
    for (const SSkin& skin : aSkins)
    {
        if (IsPedModelUsable(skin.model, isCop))
        {
            models[count++] = skin.model;
        }
    }
    return count != 0 ? models[Random(count)] : model;
}

// Weapons of the pedestrians

struct SWeaponChance
{
    eWeaponType weapon;
    int chance;
};

// No cameras, goggles, parachutes, spray cans or extinguishers: they can't attack with them, and the goggles would change
// the screen of the player. The explosives are possible, but rare
static constexpr SWeaponChance aNpcWeapons[] = {
    {WEAPON_BRASSKNUCKLE, 4}, {WEAPON_GOLFCLUB, 5}, {WEAPON_NIGHTSTICK, 5}, {WEAPON_KNIFE, 5}, {WEAPON_BASEBALLBAT, 5},
    {WEAPON_SHOVEL, 5}, {WEAPON_POOLCUE, 5}, {WEAPON_KATANA, 5}, {WEAPON_CHAINSAW, 4}, {WEAPON_CANE, 4},
    {WEAPON_PISTOL, 8}, {WEAPON_PISTOL_SILENCED, 7}, {WEAPON_DESERT_EAGLE, 6}, {WEAPON_SHOTGUN, 6},
    {WEAPON_SAWNOFF, 5}, {WEAPON_SPAS12, 4}, {WEAPON_MICRO_UZI, 7}, {WEAPON_MP5, 6}, {WEAPON_TEC9, 7}, {WEAPON_AK47, 6},
    {WEAPON_M4, 5}, {WEAPON_COUNTRYRIFLE, 5}, {WEAPON_SNIPERRIFLE, 3}, {WEAPON_GRENADE, 2}, {WEAPON_MOLOTOV, 3},
    {WEAPON_RLAUNCHER, 1}, {WEAPON_FTHROWER, 2}, {WEAPON_MINIGUN, 1}};

static uintptr_t GiveWeapon_Rainbomizer = 0;
static uintptr_t GiveDelayedWeapon_Rainbomizer = 0;

static bool IsWeaponReady(const CWeaponInfo& info)
{
    bool isReady = true;
    for (int model : {info.m_nModelId1, info.m_nModelId2})
    {
        if (model > 0 && !IsModelLoaded(model))
        {
            CStreaming::RequestModel(model, 0);  // for the next one
            isReady = false;
        }
    }
    return isReady;
}

static int GiveNpcWeapon(CPed* pPed, unsigned int weapon, unsigned int ammo, bool likeUnused, uintptr_t previous)
{
    auto give = [&](unsigned int type)
    {
        return plugin::CallMethodAndReturn<int, 0x5E6080, CPed*, unsigned int, unsigned int, bool>(
            pPed, type, ammo, likeUnused);
    };

    bool isPlayer = pPed->m_nPedType <= PED_TYPE_PLAYER2;
    if (weapon == WEAPON_UNARMED || weapon >= WEAPON_DETONATOR || isPlayer || CChaosSync::ms_bCreatingNetworkPed)
    {
        return give(weapon);
    }
    if (pPed->m_nPedType == PED_TYPE_DEALER)
    {
        // its script asks the Rainbomizer which weapon it was
        return reinterpret_cast<int(__thiscall*)(CPed*, unsigned int, unsigned int, bool)>(previous)(
            pPed, weapon, ammo, likeUnused);
    }

    static const int totalChance = std::accumulate(std::begin(aNpcWeapons), std::end(aNpcWeapons), 0,
        [](int sum, const SWeaponChance& item) { return sum + item.chance; });

    for (int attempt = 0; attempt < 8; attempt++)
    {
        int value = Random(totalChance);
        const SWeaponChance* pChosen = aNpcWeapons;
        while (value >= pChosen->chance)
        {
            value -= pChosen->chance;
            pChosen++;
        }

        CWeaponInfo* pInfo = CWeaponInfo::GetWeaponInfo(pChosen->weapon, WEAPSKILL_STD);
        if (!IsWeaponReady(*pInfo))
        {
            continue;
        }

        // the game selects the slot of the original weapon after this, so the new one has to be there
        unsigned int slot = pInfo->m_nSlot;
        pInfo->m_nSlot = CWeaponInfo::GetWeaponInfo(static_cast<eWeaponType>(weapon), WEAPSKILL_STD)->m_nSlot;
        int result = give(pChosen->weapon);
        pInfo->m_nSlot = slot;
        return result;
    }
    return give(weapon);
}

static int __fastcall CPed__GiveWeapon_Hook(CPed* This, SKIP_EDX, unsigned int weapon, unsigned int ammo, bool likeUnused)
{ return GiveNpcWeapon(This, weapon, ammo, likeUnused, GiveWeapon_Rainbomizer); }

static int __fastcall CPed__GiveWeapon_Delayed_Hook(
    CPed* This, SKIP_EDX, unsigned int weapon, unsigned int ammo, bool likeUnused)
{ return GiveNpcWeapon(This, weapon, ammo, likeUnused, GiveDelayedWeapon_Rainbomizer); }

// Scripts

static uintptr_t IsCharInModel_CollectParameters_ptr = 0;
static uintptr_t IsCarModel_CollectParameters_ptr = 0;

// Rainbomizer looks at the model of the vehicle of the player without checking if there is any
static void CollectParametersSafely(CRunningScript* This, short count, uintptr_t previous)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    bool isInVehicle = pPed && pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle;
    if (!isInVehicle && _strnicmp(This->m_szName, "oddveh", sizeof(This->m_szName)) == 0)
    {
        plugin::CallMethod<0x464080, CRunningScript*, short>(This, count);
        return;
    }
    reinterpret_cast<void(__thiscall*)(CRunningScript*, short)>(previous)(This, count);
}

static void __fastcall IsCharInModel_CollectParameters_Hook(CRunningScript* This, SKIP_EDX, short count)
{ CollectParametersSafely(This, count, IsCharInModel_CollectParameters_ptr); }

static void __fastcall IsCarModel_CollectParameters_Hook(CRunningScript* This, SKIP_EDX, short count)
{ CollectParametersSafely(This, count, IsCarModel_CollectParameters_ptr); }

static uintptr_t AddVehicleUpgrade_ptr = 0;

// The missions put wheels and nitro on their cars, but now it can be anything
static void __fastcall CVehicle__AddVehicleUpgrade_Hook(CVehicle* This, SKIP_EDX, int model)
{
    if (This && This->m_nVehicleType == VEHICLE_AUTOMOBILE)
    {
        reinterpret_cast<void(__thiscall*)(CVehicle*, int)>(AddVehicleUpgrade_ptr)(This, model);
    }
}

// true if Rainbomizer has taken this call
static bool IsTaken(uintptr_t address, uintptr_t original)
{
    return injector::GetBranchDestination(address).as_int() != static_cast<int>(original);
}

void CRainbomizerFix::Init()
{
    if (!CChaosSync::IsRainbomizerLoaded())
    {
        return;
    }
    rng.seed(GetTickCount());

    // traffic
    if (IsTaken(0x43022A, 0x424CE0))
    {
        patch::RedirectCall(0x43022A, CCarCtrl__ChooseModel_Hook);
        patch::RedirectJump(0x421980, CCarCtrl__ChoosePoliceCarModel_Hook);
        patch::RedirectJump(0x421900, CCarCtrl__ChooseCarModelToLoad_Hook);
        for (uintptr_t address : {0x462217, 0x4998F0, 0x42B909})
        {
            patch::RedirectCall(address, CAutomobile__Constructor_Hook);
        }
    }

    // parked
    if (IsTaken(0x6F3EC1, 0x6F34D0))
    {
        patch::RedirectCall(0x6F3EC1, CCarGenerator__DoInternalProcessing_Hook);
    }

    // weapons
    if (IsTaken(0x5DDCC0, 0x5E6080))
    {
        GiveWeapon_Rainbomizer = injector::GetBranchDestination(0x5DDCC0).as_int();
        for (uintptr_t address : {0x43D577, 0x43D8ED, 0x444ECE, 0x49C1CF, 0x49C248, 0x56EC5E, 0x5B009C, 0x5DDCC0, 0x61390C,
                 0x62B3BC, 0x62B5C9, 0x68B8DF, 0x68E355, 0x68E39D, 0x68E3F2, 0x68E418, 0x69082D, 0x6D19E6, 0x6D1A24})
        {
            patch::RedirectCall(address, CPed__GiveWeapon_Hook);
        }
        GiveDelayedWeapon_Rainbomizer = injector::GetBranchDestination(0x5E899A).as_int();
        patch::RedirectCall(0x5E899A, CPed__GiveWeapon_Delayed_Hook);

        // the shooting range would give a camera and goggles, as it expects that the weapons of the player are random too
        patch::RedirectCall(0x476092, reinterpret_cast<void*>(0x464080));

        // CPed::ClearWeapon takes away only the weapon it was asked for again, not whatever is in its place
        patch::SetRaw(0x5E62D8, (void*)"\x39\x3B\x75\x3A", 4);
    }

    // missions
    if (IsTaken(0x469612, 0x464080))
    {
        IsCharInModel_CollectParameters_ptr = injector::GetBranchDestination(0x469612).as_int();
        IsCarModel_CollectParameters_ptr = injector::GetBranchDestination(0x47C12B).as_int();
        patch::RedirectCall(0x469612, IsCharInModel_CollectParameters_Hook);
        patch::RedirectCall(0x47C12B, IsCarModel_CollectParameters_Hook);

        AddVehicleUpgrade_ptr = injector::GetBranchDestination(0x4985DA).as_int();
        patch::RedirectCall(0x4985DA, CVehicle__AddVehicleUpgrade_Hook);
    }
}
