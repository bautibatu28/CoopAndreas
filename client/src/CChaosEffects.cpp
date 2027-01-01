#include "stdafx.h"
#include "CChaosEffects.h"
#include "CChaosShield.h"
#include "CAutoCoop.h"
#include "CChaosAbduction.h"
#include "CChaosActions.h"
#include "CChaosActors.h"
#include "CChaosGames.h"
#include "CChaosCall.h"
#include "CChaosChallenge.h"
#include "CChaosHunt.h"
#include "CChaosLobotomy.h"
#include "CChaosPong.h"
#include "CChaosStrike.h"
#include "CChaosWatch.h"
#include "CChaosExtra.h"
#include "CChaosSky.h"
#include "CChaosSync.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CFirstPerson.h"
#include "CIntoxication.h"
#include "CModLog.h"
#include "CHalfCrowd.h"
#include "CHalfLife.h"
#include "CNextbot.h"
#include "CSpider.h"
#include "CServerTime.h"
#include "CSkinSync.h"
#include "CSound.h"
#include "SkinList.h"
#include "UI/CBigFont.h"
#include "network/packets/scripts.h"
#include <Commands/Commands/CCommandTeleportPlayersToHostSafely.h>
#include <deque>

using namespace ChaosTools;

static constexpr float NORMAL_GRAVITY = 0.008f;
static constexpr uintptr_t GRAVITY_ADDRESS = 0x863984;
static constexpr uintptr_t CHEATS_ADDRESS = 0x969130;  // CCheat::m_aCheatsActive
static constexpr uintptr_t NIGHT_VISION_ADDRESS = 0xC402B8;
static constexpr uintptr_t INFRARED_VISION_ADDRESS = 0xC402B9;
static constexpr uintptr_t DISPLAY_HUD_ADDRESS = 0xA444A0;        // CTheScripts::bDisplayHud
static constexpr uintptr_t DONT_DISPLAY_RADAR_ADDRESS = 0xBAA3FB;  // CHud::bScriptDontDisplayRadar

enum eCheatFlag
{
    CHEAT_INVISIBLE_CARS = 27,
    CHEAT_AGGRESSIVE_DRIVERS = 31,
    CHEAT_CARS_ON_WATER = 34,
    CHEAT_CARS_FLY = 48,
    CHEAT_ALL_CARS_HAVE_NITRO = 53,
    CHEAT_CARS_FLOAT_AWAY = 54,
    CHEAT_MEGAJUMP = 60,
    CHEAT_MEGA_PUNCH = 67,
    CHEAT_RIOT = 69,
    CHEAT_INFINITE_AMMO = 72,
};

enum eControlsMode
{
    CONTROLS_NORMAL,
    CONTROLS_INVERTED,
    CONTROLS_NO_BRAKES,
    CONTROLS_NO_STOPPING,
    CONTROLS_ONLY_LEFT,
    CONTROLS_KANGAROO,
    CONTROLS_TRIGGER,
    CONTROLS_NONE,
    CONTROLS_TIRED,
    CONTROLS_LOCKED_WHEEL,
    CONTROLS_CRAZY_WHEEL,
    CONTROLS_HANDBRAKE,
    CONTROLS_FAULTY_PEDAL,
    CONTROLS_DELAYED,
    CONTROLS_PACIFIST,
    CONTROLS_LOOK_BACK,
};

enum eScreenMode
{
    SCREEN_NORMAL,
    SCREEN_PINK,
    SCREEN_YELLOW,
    SCREEN_DARK,
    SCREEN_PHONE,
    SCREEN_BOUNCING_BOX,
    SCREEN_NEGATIVE,
    SCREEN_SLEEPY,
    SCREEN_KEYHOLE,
    SCREEN_SLIT,
    SCREEN_DISCO,
    SCREEN_OLD_TV,
};

enum eBodyMode
{
    BODY_NORMAL,
    BODY_BIG_HEAD,
    BODY_GIANT,
    BODY_DWARF,
    BODY_WIDE,
    BODY_FLAT,
    BODY_PAPER,
    BODY_TALL,
    BODY_ON_HEAD,
    BODY_INVISIBLE,
};

static int nControls = CONTROLS_NORMAL;
static bool bHorn = false;
static int nScreen = SCREEN_NORMAL;
static int nBody = BODY_NORMAL;

static constexpr int ROLL_NONE = 0;
static constexpr int ROLL_UPSIDE_DOWN = 1;
static constexpr int ROLL_DIZZY = 2;
static constexpr int ROLL_SIDEWAYS = 3;
static constexpr int ROLL_SPINNING = 4;
static int nRoll = ROLL_NONE;
static float fRoll = 0.0f;

static bool& GetCheat(int cheat)
{ return *reinterpret_cast<bool*>(CHEATS_ADDRESS + cheat); }

// The effects

static void BeginCheat(SChaosRun& run)
{ run.saved[0] = GetCheat(GetParam(run)) ? 1.0f : 0.0f; }

static void ProcessCheat(SChaosRun& run)
{
    GetCheat(GetParam(run)) = true;
    if (GetParam(run) == CHEAT_MEGAJUMP)
    {
        ProtectFromFall(3000);
    }
}

static void EndCheat(SChaosRun& run)
{ GetCheat(GetParam(run)) = run.saved[0] != 0.0f; }

static void ProcessGravity(SChaosRun& run)
{
    const int percent = GetParam(run);
    float gravity = NORMAL_GRAVITY * (percent < 100 ? percent / GetPower() : 100.0f + (percent - 100) * std::min(GetPower(), 1.8f)) / 100.0f;
    if (*reinterpret_cast<const float*>(GRAVITY_ADDRESS) != gravity)
    {
        patch::SetFloat(GRAVITY_ADDRESS, gravity);
    }
    ProtectFromFall(4000);
}

// without a push nobody would leave the ground
static void BeginNoGravity(SChaosRun&)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        Launch(pPed, 0.12f);
    }
    ForEachOwnPed(80.0f, [](CPed* pOther) { Launch(pOther, GetRandom(0.06f, 0.16f)); });
    ForEachOwnVehicle(90.0f, [](CVehicle* pVehicle) { Launch(pVehicle, GetRandom(0.05f, 0.12f) * GetPower()); });
}

static void EndGravity(SChaosRun&)
{ patch::SetFloat(GRAVITY_ADDRESS, NORMAL_GRAVITY); }

static void ProcessTimeScale(SChaosRun& run)
{
    const float scale = GetParam(run) / 100.0f;
    // slower or faster, when it is harder
    CTimer::ms_fTimeScale = scale < 1.0f ? std::max(scale / GetPower(), 0.22f) : std::min(1.0f + (scale - 1.0f) * GetPower(), 2.2f);
}

static void EndTimeScale(SChaosRun&)
{ CTimer::ms_fTimeScale = 1.0f; }

struct SPastControls
{
    uint32_t time;
    CControllerState state;
};
static std::deque<SPastControls> aPastControls;

static void BeginControls(SChaosRun& run)
{
    nControls = GetParam(run);
    aPastControls.clear();
}

static void EndControls(SChaosRun&)
{ nControls = CONTROLS_NORMAL; }

static void BeginHorn(SChaosRun&)
{ bHorn = true; }

static void EndHorn(SChaosRun&)
{ bHorn = false; }

static void BeginScreen(SChaosRun& run)
{ nScreen = GetParam(run); }

static void EndScreen(SChaosRun&)
{ nScreen = SCREEN_NORMAL; }

static void BeginBody(SChaosRun& run)
{ nBody = GetParam(run); }

static void EndBody(SChaosRun&)
{ nBody = BODY_NORMAL; }

static void BeginRoll(SChaosRun& run)
{ nRoll = GetParam(run); }

static void EndRoll(SChaosRun&)
{ nRoll = ROLL_NONE; }

static void BeginFirstPerson(SChaosRun&)
{ CFirstPerson::SetForced(true); }

static void EndFirstPerson(SChaosRun&)
{ CFirstPerson::SetForced(false); }

static void ProcessVision(SChaosRun& run)
{ *reinterpret_cast<bool*>(GetParam(run)) = true; }

static void EndVision(SChaosRun& run)
{ *reinterpret_cast<bool*>(GetParam(run)) = false; }

static void ProcessNoHud(SChaosRun&)
{
    *reinterpret_cast<bool*>(DISPLAY_HUD_ADDRESS) = false;
    *reinterpret_cast<bool*>(DONT_DISPLAY_RADAR_ADDRESS) = true;
}

static void EndNoHud(SChaosRun&)
{
    *reinterpret_cast<bool*>(DISPLAY_HUD_ADDRESS) = true;
    *reinterpret_cast<bool*>(DONT_DISPLAY_RADAR_ADDRESS) = false;
}

static void BeginLaunchPeople(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    if (!pPed)
    {
        return;
    }
    if (CVehicle* pVehicle = GetDrivenVehicle(pPed))
    {
        Launch(pVehicle, 0.45f * GetPower());
    }
    else if (IsOutside(pPed))
    {
        Launch(pPed, 0.6f * GetPower());
        ProtectFromFall(3000);
    }
    ForEachOwnPed(80.0f, [](CPed* pOther) { Launch(pOther, GetRandom(0.35f, 0.65f) * GetPower()); });
}

static void BeginLaunchVehicles(SChaosRun&)
{ ForEachOwnVehicle(120.0f, [](CVehicle* pVehicle) { Launch(pVehicle, GetRandom(0.4f, 0.65f) * GetPower()); }); }

static void ProcessBouncing(SChaosRun& run)
{
    if (IsStep(run, 1100))
    {
        ForEachOwnVehicle(90.0f, [](CVehicle* pVehicle) { Launch(pVehicle, GetRandom(0.13f, 0.2f) * GetPower()); });
    }
}

static void ProcessEarthquake(SChaosRun& run)
{
    if (!IsStep(run, 250))
    {
        return;
    }
    CPlayerPed* pPed = GetPlayer();
    if (!pPed)
    {
        return;
    }
    CVector position = pPed->GetPosition();
    const float power = GetPower();
    TheCamera.CamShake(0.55f * power, position.x, position.y, position.z);

    ForEachOwnVehicle(90.0f,
        [&](CVehicle* pVehicle)
        {
            Launch(pVehicle, GetRandom(0.02f, 0.08f) * power);
            pVehicle->m_vecTurnSpeed.x += GetRandom(-0.012f, 0.012f) * power;
            pVehicle->m_vecTurnSpeed.y += GetRandom(-0.012f, 0.012f) * power;
        });
    if (run.stepCount % 6 == 0)
    {
        ForEachOwnPed(60.0f, [&](CPed* pOther) { Launch(pOther, GetRandom(0.06f, 0.14f) * power); });
        CSound::Play(SOUND_IMPACT, 0.55f, GetRandom(0.7f, 1.0f));
        if (power > 1.0f && !IsInVehicle(pPed) && IsOutside(pPed) && pPed->m_nPedFlags.bIsStanding)
        {
            Launch(pPed, 0.05f * power);  // the ground throws the player up too
            ProtectFromFall(1500);
        }
    }
}

// the vehicles without a player go after the nearest one
static void ProcessMagnet(SChaosRun&)
{
    float step = std::min(CTimer::ms_fTimeStep, 3.0f);
    ForEachOwnVehicle(75.0f,
        [&](CVehicle* pVehicle)
        {
            if (pVehicle->m_pDriver && pVehicle->m_pDriver->IsPlayer())
            {
                return;
            }
            CVector position = pVehicle->GetPosition();
            CPlayerPed* pTarget = FindNearestPlayer(position, 75.0f, pVehicle);
            if (!pTarget)
            {
                return;
            }
            CVector direction = pTarget->GetPosition() - position;
            float distance = direction.Magnitude();
            if (distance < 3.0f)
            {
                return;
            }
            WakeUp(pVehicle);
            const float limit = std::min(0.45f * GetPower(), 0.85f);
            float force = 0.011f * GetPower() * step / distance;
            pVehicle->m_vecMoveSpeed.x = std::clamp(pVehicle->m_vecMoveSpeed.x + direction.x * force, -limit, limit);
            pVehicle->m_vecMoveSpeed.y = std::clamp(pVehicle->m_vecMoveSpeed.y + direction.y * force, -limit, limit);
            pVehicle->m_vecMoveSpeed.z += 0.003f * step;  // it would be stopped by its own brakes otherwise
        });
}

struct SPaint
{
    int vehicle;  // handle
    unsigned char primary;
    unsigned char secondary;
};
static std::vector<SPaint> aPaints;

static void BeginDisco(SChaosRun&)
{ aPaints.clear(); }

static void ProcessDisco(SChaosRun& run)
{
    if (!IsStep(run, 300))
    {
        return;
    }
    ForEachOwnVehicle(150.0f,
        [](CVehicle* pVehicle)
        {
            int handle = CPools::GetVehicleRef(pVehicle);
            if (std::none_of(aPaints.begin(), aPaints.end(), [&](const SPaint& paint) { return paint.vehicle == handle; }))
            {
                aPaints.push_back({handle, pVehicle->m_nPrimaryColor, pVehicle->m_nSecondaryColor});
            }
            pVehicle->m_nPrimaryColor = static_cast<unsigned char>(rand() % 127);
            pVehicle->m_nSecondaryColor = static_cast<unsigned char>(rand() % 127);
        });
}

static void EndDisco(SChaosRun&)
{
    for (const SPaint& paint : aPaints)
    {
        if (CVehicle* pVehicle = CPools::GetVehicle(paint.vehicle))
        {
            pVehicle->m_nPrimaryColor = paint.primary;
            pVehicle->m_nSecondaryColor = paint.secondary;
        }
    }
    aPaints.clear();
}

static void BeginBurstTyres(SChaosRun&)
{
    ForEachOwnVehicle(60.0f,
        [](CVehicle* pVehicle)
        {
            if (!HasWheels(pVehicle))
            {
                return;
            }
            int handle = CPools::GetVehicleRef(pVehicle);
            int count = pVehicle->m_nVehicleType == VEHICLE_BIKE ? 2 : 4;
            for (int i = 0; i < count; i++)
            {
                Command<Commands::BURST_CAR_TYRE>(handle, i);
            }
        });
}

static void BeginFallApart(SChaosRun&)
{
    ForEachOwnVehicle(40.0f,
        [](CVehicle* pVehicle)
        {
            if (CUtil::GetVehicleType(pVehicle) != VEHICLE_AUTOMOBILE)
            {
                return;
            }
            int handle = CPools::GetVehicleRef(pVehicle);
            for (int door = 0; door < 6; door++)
            {
                Command<Commands::POP_CAR_DOOR>(handle, door, 1);
            }
        });
}

static void BeginTurnBack(SChaosRun&)
{
    ForEachOwnVehicle(100.0f,
        [](CVehicle* pVehicle)
        {
            if (!pVehicle->m_bIsStatic)
            {
                WakeUp(pVehicle);
                pVehicle->m_vecMoveSpeed.x *= -1.0f;
                pVehicle->m_vecMoveSpeed.y *= -1.0f;
            }
        });
}

// the vehicle burns for some seconds before it blows up, as always
static void BeginBurnVehicles(SChaosRun&)
{
    ForEachOwnVehicle(40.0f * GetPower(),
        [](CVehicle* pVehicle)
        {
            WakeUp(pVehicle);
            pVehicle->m_fHealth = std::min(pVehicle->m_fHealth, 200.0f);
        });
}

static void BeginDance(SChaosRun& run)
{
    nControls = CONTROLS_NONE;
    CEmoteSync::PutAwayItem();
    run.nextStepAt = 400;  // until the player stands still
}

static void ProcessDance(SChaosRun& run)
{
    if (run.elapsed >= run.nextStepAt)
    {
        run.nextStepAt = run.elapsed + 1000;
        if (!CEmoteSync::IsDancing())
        {
            CEmoteSync::Start(1 + static_cast<int>(Roll(run, 1) % 7));
        }
    }
}

static void EndDance(SChaosRun&)
{
    nControls = CONTROLS_NORMAL;
    if (CEmoteSync::IsDancing())
    {
        CEmoteSync::Stop();
    }
}

static void BeginDrunk(SChaosRun& run)
{
    run.saved[0] = CIntoxication::GetAlcohol();
    run.saved[1] = CIntoxication::GetWeed();
}

static void ProcessDrunk(SChaosRun& run)
{
    if (GetParam(run) == 0)
    {
        CIntoxication::Set(1.0f, CIntoxication::GetWeed());
    }
    else
    {
        CIntoxication::Set(CIntoxication::GetAlcohol(), 1.0f);
    }
}

static void EndDrunk(SChaosRun& run)
{
    if (GetParam(run) == 0)
    {
        CIntoxication::Set(run.saved[0], CIntoxication::GetWeed());
    }
    else
    {
        CIntoxication::Set(CIntoxication::GetAlcohol(), run.saved[1]);
    }
}

static void BeginInvincible(SChaosRun&)
{ SetInvincible(true); }

static void EndInvincible(SChaosRun&)
{ SetInvincible(false); }

static void BeginOneTouch(SChaosRun& run)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        run.saved[0] = pPed->m_fHealth;
        run.saved[1] = pPed->m_fArmour;
    }
}

static void ProcessOneTouch(SChaosRun&)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        pPed->m_fHealth = std::min(pPed->m_fHealth, 5.0f);
        pPed->m_fArmour = 0.0f;
    }
}

static void EndOneTouch(SChaosRun& run)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        pPed->m_fHealth = std::max(pPed->m_fHealth, run.saved[0]);
        pPed->m_fArmour = std::max(pPed->m_fArmour, run.saved[1]);
    }
}

static void BeginHeal(SChaosRun&)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        pPed->m_fHealth = std::max(pPed->m_fHealth, pPed->m_fMaxHealth);
        pPed->m_fArmour = 100.0f;
    }
}

static void BeginJetpack(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    if (pPed && !IsInVehicle(pPed) && !IsSwimming(pPed) && !CUtil::IsPedHasJetpack(pPed))
    {
        CEmoteSync::Stop();
        CCheat::JetpackCheat();
    }
}

static void BeginToTheSky(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || !IsOutside(pPed))
    {
        return;
    }
    CEmoteSync::Stop();
    CVector position = pPed->GetPosition();
    position.z += 220.0f;
    Teleport(pPed, position);
    GiveWeapon(pPed, WEAPON_PARACHUTE, 1);
    ProtectFromFall(5000);
}

static void BeginRandomSkin(SChaosRun& run)
{
    static constexpr int COUNT = static_cast<int>(std::size(aSkins));
    uint32_t salt = GetParam(run) == 0 ? CNetworkPlayerManager::m_localPlayerId.value() : 0;
    CEmoteSync::PutAwayItem();
    CSkinSync::SetTemporary(aSkins[1 + Roll(run, salt) % (COUNT - 1)].model);  // the first one is CJ
}

static void EndSkin(SChaosRun&)
{ CSkinSync::SetTemporary(CSkinSync::NO_TEMPORARY_SKIN); }

static void BeginWanted(SChaosRun&)
{
    CChaosActions::SetWanted(GetPower() > 2.0f ? 6 : 5);
}

static void EndWanted(SChaosRun&)
{
    CChaosActions::SetWanted(0);
}

struct SGift
{
    int weapon;
    int ammo;
};
static const SGift aGifts[] = {
    {WEAPON_CHAINSAW, 1},
    {WEAPON_RLAUNCHER, 15},
    {WEAPON_MINIGUN, 800},
    {WEAPON_DILDO1, 1},
    {WEAPON_EXTINGUISHER, 2000},
    {WEAPON_GRENADE, 20},
    {WEAPON_FTHROWER, 800},
    {WEAPON_SPAS12, 80},
    {WEAPON_MOLOTOV, 20},
    {WEAPON_KATANA, 1},
    {WEAPON_FLOWERS, 1},
    {WEAPON_DESERT_EAGLE, 100},
};

static void BeginGiveWeapon(SChaosRun& run)
{
    if (CPlayerPed* pPed = GetPlayer())
    {
        const SGift& gift = aGifts[Roll(run, 1) % std::size(aGifts)];
        CEmoteSync::Stop();
        GiveWeapon(pPed, gift.weapon, gift.ammo);
    }
}

static void BeginMoney(SChaosRun& run)
{
    int& money = CWorld::Players[0].m_nMoney;
    if (GetParam(run) > 0)
    {
        money += GetParam(run);
    }
    else if (money > 0)
    {
        money -= std::min(money / 10, 50000);
    }
}

static const int aFunVehicles[] = {432, 444, 539, 471, 522, 457, 571, 532, 486, 407, 437, 434, 481, 442, 409, 468, 572, 423,
    588, 583, 448, 574, 411, 525};

static void BeginGiveVehicle(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || !IsOutside(pPed) || CGame::currArea != 0 || IsInVehicle(pPed) || IsSwimming(pPed) || !CanCreateVehicle())
    {
        return;
    }
    int model = aFunVehicles[Roll(run, 1) % std::size(aFunVehicles)];
    if (LoadModel(model))  // the game doesn't check it
    {
        CCheat::VehicleCheat(model);
    }
}

static const int aRainVehicles[] = {457, 571, 572, 583, 574, 448, 485, 423, 588, 404, 549, 439};

static void ProcessVehicleRain(SChaosRun& run)
{
    if (!IsStep(run, static_cast<uint32_t>(1100.0f / GetPower())))
    {
        return;
    }
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || !IsOutside(pPed) || CGame::currArea != 0)
    {
        return;
    }
    if (GetPower() > 1.0f && run.stepCount % 3 == 0 &&
        CChaosStrike::DropVehicle(aRainVehicles[Roll(run, 1) % std::size(aRainVehicles)], CChaosStrike::Aim(pPed, 3.0f, 16.0f), true))
    {
        return;  // some of them explode
    }
    CVector position = pPed->GetPosition();
    float angle = GetRandom(0.0f, 6.28f);
    float distance = GetRandom(4.0f, 18.0f);
    position.x += cosf(angle) * distance;
    position.y += sinf(angle) * distance;
    position.z += 32.0f;
    int model = aRainVehicles[Roll(run, 1) % std::size(aRainVehicles)];
    if (CVehicle* pVehicle = CreateVehicle(model, position, GetRandom(0.0f, 6.28f)))
    {
        WakeUp(pVehicle);
        pVehicle->m_vecMoveSpeed.z = -0.25f;
        pVehicle->m_vecTurnSpeed.x = GetRandom(-0.03f, 0.03f);
    }
}

// everybody calculates the same places, so everybody sees all of them
static void ProcessBombing(SChaosRun& run)
{
    if (!IsStep(run, static_cast<uint32_t>(750.0f / GetPower())))
    {
        return;
    }
    CPlayerPed* pLocal = GetPlayer();
    if (!pLocal || !IsOutside(pLocal))
    {
        return;
    }
    for (const auto& player : GetPlayers())
    {
        CVector position = player.second->GetPosition();
        if (!IsOutside(player.second) || GetDistance(position, pLocal->GetPosition()) > 120.0f)
        {
            continue;
        }
        uint32_t salt = CChaosSync::Mix(player.first, run.stepCount);
        float angle = Roll(run, salt, 0.0f, 6.28f);
        float distance = Roll(run, salt + 1, 9.0f / GetPower(), 24.0f);
        position.x += cosf(angle) * distance;
        position.y += sinf(angle) * distance;

        bool isFound = false;
        float groundZ = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 15.0f, &isFound, nullptr);
        if (isFound)
        {
            position.z = groundZ;
        }
        Explode(position);
    }
}

// They are watched by everybody. When one dies, the explosion is where everybody sees it
static std::vector<int> aLivingPeds;

static void BeginExplosivePeds(SChaosRun&)
{ aLivingPeds.clear(); }

static void ProcessExplosivePeds(SChaosRun&)
{
    static constexpr size_t MAX_EXPLOSIONS = 2;  // in one frame, the others wait

    std::vector<CVector> aPlaces;
    for (size_t i = 0; i < aLivingPeds.size();)
    {
        CPed* pPed = CPools::GetPed(aLivingPeds[i]);
        if (pPed && (pPed->IsAlive() || !pPed->m_matrix || aPlaces.size() >= MAX_EXPLOSIONS))
        {
            i++;
            continue;
        }
        if (pPed)
        {
            aPlaces.push_back(pPed->GetPosition());
        }
        aLivingPeds.erase(aLivingPeds.begin() + i);
    }

    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        CPed* pPed = pPool->GetAt(i);
        if (!IsRandomPed(pPed))
        {
            continue;
        }
        int handle = CPools::GetPedRef(pPed);
        if (std::find(aLivingPeds.begin(), aLivingPeds.end(), handle) == aLivingPeds.end())
        {
            aLivingPeds.push_back(handle);
        }
    }

    for (const CVector& place : aPlaces)
    {
        Explode(place);
    }
}

static void EndExplosivePeds(SChaosRun&)
{ aLivingPeds.clear(); }

static std::vector<int> aAngryPeds;

static void BeginAngryPeds(SChaosRun&)
{ aAngryPeds.clear(); }

static void ProcessAngryPeds(SChaosRun& run)
{
    static constexpr float MAX_DISTANCE = 45.0f;
    const size_t maxAngryPeds = static_cast<size_t>(8 * GetPower());
    static const int aWeapons[] = {WEAPON_BASEBALLBAT, WEAPON_KATANA, WEAPON_CHAINSAW, WEAPON_PISTOL, WEAPON_TEC9};

    if (!IsStep(run, 1000))
    {
        return;
    }

    aAngryPeds.erase(std::remove_if(aAngryPeds.begin(), aAngryPeds.end(),
                         [](int handle)
                         {
                             CPed* pPed = CPools::GetPed(handle);
                             return !pPed || !pPed->IsAlive();
                         }),
        aAngryPeds.end());

    int weapon = GetParam(run) != 0 ? GetParam(run) : aWeapons[Roll(run, 1) % std::size(aWeapons)];
    ForEachOwnPed(MAX_DISTANCE * 2.0f,
        [&](CPed* pPed)
        {
            int handle = CPools::GetPedRef(pPed);
            bool isArmed = std::find(aAngryPeds.begin(), aAngryPeds.end(), handle) != aAngryPeds.end();
            CPlayerPed* pTarget = FindNearestPlayer(pPed->GetPosition(), MAX_DISTANCE);
            if (!pTarget || (!isArmed && aAngryPeds.size() >= maxAngryPeds))
            {
                return;
            }
            if (!isArmed)
            {
                if (!GiveWeapon(pPed, weapon, 200))
                {
                    return;
                }
                pPed->m_nWeaponAccuracy = weapon == WEAPON_MINIGUN ? 12 : 25;  // there has to be a chance
                aAngryPeds.push_back(handle);
            }
            if (!pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT))
            {
                Command<Commands::TASK_KILL_CHAR_ON_FOOT>(handle, CPools::GetPedRef(pTarget));
            }
        });
}

static void EndAngryPeds(SChaosRun&)
{
    for (int handle : aAngryPeds)
    {
        CPed* pPed = CPools::GetPed(handle);
        if (IsRandomPed(pPed) && !IsInVehicle(pPed))
        {
            Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(handle);
            Command<Commands::CLEAR_CHAR_TASKS>(handle);
        }
    }
    aAngryPeds.clear();
}

static void ProcessClock(SChaosRun& run)
{
    if (IsStep(run, 100))
    {
        int minutes = CClock::ms_nGameClockHours * 60 + CClock::ms_nGameClockMinutes + 6;
        minutes %= 24 * 60;
        CClock::ms_nGameClockHours = static_cast<unsigned char>(minutes / 60);
        CClock::ms_nGameClockMinutes = static_cast<unsigned char>(minutes % 60);
    }
}

static void BeginFakeMissionPassed(SChaosRun&)
{
    static char text[] = "MISION SUPERADA!~n~~w~RESPETO +";  // the game keeps the pointer
    CMessages::AddBigMessage(text, 5000, 0);
    Command<Commands::PLAY_MISSION_PASSED_TUNE>(1);
}

static void BeginFakeMissionFailed(SChaosRun&)
{
    static char text[] = "~r~MISION FALLADA!";
    CMessages::AddBigMessage(text, 5000, 0);
}

// The host tells everybody where to go

static void SendTo(uint32_t playerid, const CVector& position)
{
    if (playerid == CNetworkPlayerManager::m_localPlayerId.value())
    {
        if (CPlayerPed* pPed = GetPlayer())
        {
            CEmoteSync::Stop();
            Teleport(pPed, position);
        }
        return;
    }
    Packets::Scripts::TeleportPlayerScripted packet{};
    packet.playerid = playerid_t(playerid);
    packet.pos = position;
    packet.bSetArea = true;
    GetPacketFactory().Send(packet);
}

static std::vector<std::pair<uint32_t, CPlayerPed*>> GetPlayersOutside()
{
    auto aPlayers = GetPlayers();
    aPlayers.erase(std::remove_if(aPlayers.begin(), aPlayers.end(),
                       [](const auto& player) { return !IsOutside(player.second) || IsSwimming(player.second); }),
        aPlayers.end());
    return aPlayers;
}

static bool CanSwapPlaces()
{ return GetPlayersOutside().size() >= 2; }

static void BeginSwapPlaces(SChaosRun&)
{
    ProtectFromFall(3000);
    if (!CLocalPlayer::m_bIsHost)
    {
        return;
    }
    auto aPlayers = GetPlayersOutside();
    if (aPlayers.size() < 2)
    {
        return;
    }
    std::vector<CVector> aPlaces;
    for (const auto& player : aPlayers)
    {
        aPlaces.push_back(player.second->GetPosition());
    }
    for (size_t i = 0; i < aPlayers.size(); i++)
    {
        SendTo(aPlayers[i].first, aPlaces[(i + 1) % aPlaces.size()]);
    }
}

static bool CanMeet()
{
    CPlayerPed* pPed = GetPlayer();
    return pPed && IsOutside(pPed) && GetPlayers().size() >= 2 && CAutoCoop::IsSafePlace(pPed);
}

static void BeginMeet(SChaosRun&)
{
    if (!CLocalPlayer::m_bIsHost || !CanMeet())
    {
        return;
    }
    std::vector<CNetworkPlayer*> aPlayers;
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        if (pNetworkPlayer->m_pPed && pNetworkPlayer->m_pPed->IsAlive())
        {
            aPlayers.push_back(pNetworkPlayer);
        }
    }
    CCommandTeleportPlayersToHostSafely::Teleport(aPlayers, true);
}

static constexpr uint32_t S = 1000;

static const SChaosEffect aEffects[] = {
    {1, L"Gravedad lunar", 30 * S, CHAOS_GROUP_GRAVITY, false, nullptr, ProcessGravity, EndGravity, 25},
    {2, L"Super salto", 35 * S, CHAOS_GROUP_GRAVITY, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_MEGAJUMP},
    {3, L"Todos por el aire", 0, CHAOS_GROUP_PLACE, false, BeginLaunchPeople, nullptr, nullptr},
    {4, L"Autos por el aire", 0, CHAOS_GROUP_VEHICLES, false, BeginLaunchVehicles, nullptr, nullptr},
    {5, L"Terremoto", 15 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessEarthquake, nullptr},
    {6, L"C\u00E1mara lenta", 15 * S, CHAOS_GROUP_TIME, false, nullptr, ProcessTimeScale, EndTimeScale, 40},
    {7, L"C\u00E1mara r\u00E1pida", 20 * S, CHAOS_GROUP_TIME, false, nullptr, ProcessTimeScale, EndTimeScale, 160},
    {8, L"Los autos te persiguen", 20 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessMagnet, nullptr},
    {9, L"Autos saltarines", 25 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessBouncing, nullptr},
    {10, L"Autos voladores", 45 * S, CHAOS_GROUP_VEHICLES, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_CARS_FLY},
    {11, L"Autos globo: chocalos y vuelan", 40 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat,
        CHEAT_CARS_FLOAT_AWAY},
    {12, L"Autos que andan sobre el agua", 60 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat,
        CHEAT_CARS_ON_WATER},
    {13, L"Nitro para todos", 45 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_ALL_CARS_HAVE_NITRO},
    {14, L"Autos invisibles", 30 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_INVISIBLE_CARS},
    {16, L"Conductores locos", 45 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_AGGRESSIVE_DRIVERS},
    {17, L"Autos disco", 30 * S, CHAOS_GROUP_NONE, false, BeginDisco, ProcessDisco, EndDisco},
    {18, L"Gomas pinchadas", 0, CHAOS_GROUP_NONE, false, BeginBurstTyres, nullptr, nullptr},
    {19, L"Se desarman los autos", 0, CHAOS_GROUP_NONE, false, BeginFallApart, nullptr, nullptr},
    {20, L"\u00A1Media vuelta!", 0, CHAOS_GROUP_VEHICLES, false, BeginTurnBack, nullptr, nullptr},
    {21, L"Se prenden fuego los autos", 0, CHAOS_GROUP_VEHICLES, true, BeginBurnVehicles, nullptr, nullptr},
    {22, L"Controles al rev\u00E9s", 20 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_INVERTED},
    {23, L"Sin frenos", 25 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls, CONTROLS_NO_BRAKES},
    {24, L"No pod\u00E9s parar", 15 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_NO_STOPPING},
    {25, L"Solo se dobla a la izquierda", 25 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_ONLY_LEFT},
    {26, L"Todos canguros", 20 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls, CONTROLS_KANGAROO},
    {27, L"Dedo pegado al gatillo", 12 * S, CHAOS_GROUP_CONTROLS, true, BeginControls, nullptr, EndControls, CONTROLS_TRIGGER},
    {28, L"Bocinazo", 15 * S, CHAOS_GROUP_NONE, false, BeginHorn, nullptr, EndHorn},
    {29, L"\u00A1Todos a bailar!", 12 * S, CHAOS_GROUP_CONTROLS, false, BeginDance, ProcessDance, EndDance},
    {30, L"Cansados: nadie corre ni salta", 25 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_TIRED},
    {31, L"Borrachera", 40 * S, CHAOS_GROUP_NONE, false, BeginDrunk, ProcessDrunk, EndDrunk, 0},
    {32, L"Viaje astral", 40 * S, CHAOS_GROUP_NONE, false, BeginDrunk, ProcessDrunk, EndDrunk, 1},
    {33, L"Super pi\u00F1a", 60 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_MEGA_PUNCH},
    {34, L"Balas infinitas", 45 * S, CHAOS_GROUP_NONE, false, BeginCheat, ProcessCheat, EndCheat, CHEAT_INFINITE_AMMO},
    {35, L"Invencibles", 25 * S, CHAOS_GROUP_NONE, false, BeginInvincible, nullptr, EndInvincible},
    {36, L"Un toque y mor\u00EDs", 25 * S, CHAOS_GROUP_NONE, true, BeginOneTouch, ProcessOneTouch, EndOneTouch},
    {37, L"Jetpack para todos", 0, CHAOS_GROUP_PLACE, false, BeginJetpack, nullptr, nullptr},
    {38, L"Al cielo con paraca\u00EDdas", 0, CHAOS_GROUP_PLACE, false, BeginToTheSky, nullptr, nullptr},
    {39, L"Disfraces al azar", 60 * S, CHAOS_GROUP_SKIN, false, BeginRandomSkin, nullptr, EndSkin, 0},
    {40, L"Todos clones", 60 * S, CHAOS_GROUP_SKIN, false, BeginRandomSkin, nullptr, EndSkin, 1},
    {41, L"5 estrellas", 40 * S, CHAOS_GROUP_NONE, true, BeginWanted, nullptr, EndWanted},
    {42, L"Vida y chaleco llenos", 0, CHAOS_GROUP_NONE, false, BeginHeal, nullptr, nullptr},
    {43, L"Arma sorpresa", 0, CHAOS_GROUP_NONE, false, BeginGiveWeapon, nullptr, nullptr},
    {46, L"Llueve la plata: +$5000", 0, CHAOS_GROUP_NONE, false, BeginMoney, nullptr, nullptr, 5000},
    {47, L"Lleg\u00F3 la AFIP: -10% de la plata", 0, CHAOS_GROUP_NONE, false, BeginMoney, nullptr, nullptr, 0},
    {48, L"Cambiazo de lugar", 0, CHAOS_GROUP_PLACE, false, BeginSwapPlaces, nullptr, nullptr, 0, CanSwapPlaces},
    {49, L"Reuni\u00F3n con el anfitri\u00F3n", 0, CHAOS_GROUP_PLACE, false, BeginMeet, nullptr, nullptr, 0, CanMeet},
    {50, L"Lluvia de autos", 12 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessVehicleRain, nullptr},
    {51, L"Bombardeo", 15 * S, CHAOS_GROUP_PEDS, true, nullptr, ProcessBombing, nullptr},
    {52, L"Peatones explosivos", 40 * S, CHAOS_GROUP_PEDS, true, BeginExplosivePeds, ProcessExplosivePeds, EndExplosivePeds},
    {53, L"Peatones con bazooka", 30 * S, CHAOS_GROUP_PEDS, true, BeginAngryPeds, ProcessAngryPeds, EndAngryPeds,
        WEAPON_RLAUNCHER},
    {54, L"Peatones enojados", 35 * S, CHAOS_GROUP_PEDS, true, BeginAngryPeds, ProcessAngryPeds, EndAngryPeds, 0},
    {56, L"Veh\u00EDculo de regalo", 0, CHAOS_GROUP_NONE, false, BeginGiveVehicle, nullptr, nullptr},
    {57, L"Disturbios", 45 * S, CHAOS_GROUP_PEDS, true, BeginCheat, ProcessCheat, EndCheat, CHEAT_RIOT},
    {58, L"El tiempo vuela", 25 * S, CHAOS_GROUP_NONE, false, nullptr, ProcessClock, nullptr},
    {60, L"Cabezones", 45 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_BIG_HEAD},
    {61, L"Gigantes", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_GIANT},
    {62, L"Enanos", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_DWARF},
    {63, L"Patas para arriba", 20 * S, CHAOS_GROUP_CAMERA, false, BeginRoll, nullptr, EndRoll, ROLL_UPSIDE_DOWN},
    {64, L"C\u00E1mara mareada", 25 * S, CHAOS_GROUP_CAMERA, false, BeginRoll, nullptr, EndRoll, ROLL_DIZZY},
    {65, L"Primera persona obligada", 30 * S, CHAOS_GROUP_CAMERA, false, BeginFirstPerson, nullptr, EndFirstPerson},
    {66, L"Visi\u00F3n nocturna", 25 * S, CHAOS_GROUP_SCREEN, false, nullptr, ProcessVision, EndVision, NIGHT_VISION_ADDRESS},
    {67, L"Visi\u00F3n t\u00E9rmica", 25 * S, CHAOS_GROUP_SCREEN, false, nullptr, ProcessVision, EndVision,
        INFRARED_VISION_ADDRESS},
    {68, L"La vida en rosa", 30 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_PINK},
    {69, L"Filtro de pis", 30 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_YELLOW},
    {70, L"Apag\u00F3n", 12 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_DARK},
    {71, L"Pantalla de celular", 25 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_PHONE},
    {72, L"Cartel que rebota", 25 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_BOUNCING_BOX},
    {73, L"Sin mapa ni nada", 40 * S, CHAOS_GROUP_NONE, false, nullptr, ProcessNoHud, EndNoHud},
    {74, L"\u00A1Misi\u00F3n superada!", 0, CHAOS_GROUP_NONE, false, BeginFakeMissionPassed, nullptr, nullptr},
    {76, L"C\u00E1mara de costado", 25 * S, CHAOS_GROUP_CAMERA, false, BeginRoll, nullptr, EndRoll, ROLL_SIDEWAYS},
    {77, L"C\u00E1mara trompo", 15 * S, CHAOS_GROUP_CAMERA, false, BeginRoll, nullptr, EndRoll, ROLL_SPINNING},
    {81, L"Colores al rev\u00E9s", 25 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_NEGATIVE},
    {82, L"Se te cierran los ojos", 30 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_SLEEPY},
    {83, L"Mirando por el agujerito", 25 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_KEYHOLE},
    {84, L"Mirando por la rendija", 20 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_SLIT},
    {85, L"Luces de boliche", 30 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_DISCO},
    {86, L"Tele vieja", 30 * S, CHAOS_GROUP_SCREEN, false, BeginScreen, nullptr, EndScreen, SCREEN_OLD_TV},
    // 87 was the snow
    {90, L"Todos anchos", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_WIDE},
    {91, L"Todos aplastados", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_FLAT},
    {92, L"Todos de papel", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_PAPER},
    {93, L"Flacos y altos", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_TALL},
    {94, L"Gente invisible", 30 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_INVISIBLE},
    {95, L"Todos de cabeza", 40 * S, CHAOS_GROUP_SIZE, false, BeginBody, nullptr, EndBody, BODY_ON_HEAD},
    {109, L"Volante trabado", 8 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls, CONTROLS_LOCKED_WHEEL},
    {110, L"Volante loco", 20 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls, CONTROLS_CRAZY_WHEEL},
    {111, L"Freno de mano puesto", 8 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_HANDBRAKE},
    {112, L"Falla el acelerador", 25 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_FAULTY_PEDAL},
    {113, L"Controles con retraso", 15 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_DELAYED},
    {114, L"Pacifistas: nadie dispara", 25 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_PACIFIST},
    {115, L"\u00A1Mir\u00E1 atr\u00E1s!", 8 * S, CHAOS_GROUP_CONTROLS, false, BeginControls, nullptr, EndControls,
        CONTROLS_LOOK_BACK},
    {116, L"Gravedad cero", 12 * S, CHAOS_GROUP_GRAVITY, false, BeginNoGravity, ProcessGravity, EndGravity, 3},
    {117, L"Todo pesa el doble", 25 * S, CHAOS_GROUP_GRAVITY, false, nullptr, ProcessGravity, EndGravity, 200},
    {124, L"Peatones con matafuegos", 35 * S, CHAOS_GROUP_PEDS, false, BeginAngryPeds, ProcessAngryPeds, EndAngryPeds,
        WEAPON_EXTINGUISHER},
    {125, L"Peatones con minigun", 25 * S, CHAOS_GROUP_PEDS, true, BeginAngryPeds, ProcessAngryPeds, EndAngryPeds,
        WEAPON_MINIGUN},
    {131, L"Misi\u00F3n fallada", 0, CHAOS_GROUP_NONE, false, BeginFakeMissionFailed, nullptr, nullptr},
    {CChaosEffects::EFFECT_THREE_AT_ONCE, L"\u00A1Tres a la vez!", 0, CHAOS_GROUP_NONE, false, nullptr, nullptr, nullptr},
    {CChaosEffects::EFFECT_EXPLOSION, L"\u00A1Explosi\u00F3n de caos!", static_cast<uint32_t>(CSoundSynth::ALARM_SECONDS * S),
        CHAOS_GROUP_NONE, false, nullptr, nullptr, nullptr},
};

static const std::vector<SChaosEffect>& GetTable()
{
    static const std::vector<SChaosEffect> aAll = []
    {
        std::vector<SChaosEffect> aTable(std::begin(aEffects), std::end(aEffects));
        int count = 0;
        const SChaosEffect* pExtra = CChaosExtra::GetAll(count);
        aTable.insert(aTable.end(), pExtra, pExtra + count);
        for (auto getAll : {CChaosSky::GetAll, CChaosCall::GetAll, CNextbot::GetAll, CChaosWatch::GetAll, CChaosChallenge::GetAll,
                 CChaosPong::GetAll, CChaosLobotomy::GetAll, CChaosStrike::GetAll, CChaosHunt::GetAll,
                 CChaosGames::GetAll, CChaosAbduction::GetAll, CSpider::GetAll,
                 CHalfLife::GetAll})
        {
            const SChaosEffect* pMore = getAll(count);
            aTable.insert(aTable.end(), pMore, pMore + count);
        }
        return aTable;
    }();
    return aAll;
}

const SChaosEffect* CChaosEffects::GetAll(int& count)
{
    count = static_cast<int>(GetTable().size());
    return GetTable().data();
}

const SChaosEffect* CChaosEffects::Find(int id)
{
    for (const SChaosEffect& effect : GetTable())
    {
        if (effect.id == id)
        {
            return &effect;
        }
    }
    return nullptr;
}

// The size of the bodies. Only what is drawn is changed: the skeletons are put back before the game uses them again

struct SBody
{
    int ped;  // handle
    RpHAnimHierarchy* pHierarchy;
    RwMatrix* pMatrices;
    std::vector<RwMatrix> original;
};
static std::vector<SBody> aBodies;
static uintptr_t CEntity__Render_ptr[2];

static RpHAnimHierarchy* GetHierarchy(CPed* pPed)
{ return pPed->m_pRwClump ? GetAnimHierarchyFromSkinClump(pPed->m_pRwClump) : nullptr; }

static void RestoreBodies()
{
    for (const SBody& body : aBodies)
    {
        CPed* pPed = CPools::GetPed(body.ped);
        RpHAnimHierarchy* pHierarchy = pPed ? GetHierarchy(pPed) : nullptr;
        if (pHierarchy && pHierarchy == body.pHierarchy && RpHAnimHierarchyGetMatrixArray(pHierarchy) == body.pMatrices &&
            pHierarchy->numNodes == static_cast<int>(body.original.size()))
        {
            memcpy(body.pMatrices, body.original.data(), body.original.size() * sizeof(RwMatrix));
        }
    }
    aBodies.clear();
}

static void ScaleBone(RwMatrix* pMatrix, const RwV3d& center, float scale)
{
    RwV3d position = pMatrix->pos;
    RwV3d scale3d = {scale, scale, scale};
    RwMatrixScale(pMatrix, &scale3d, rwCOMBINEPRECONCAT);
    pMatrix->pos.x = center.x + (position.x - center.x) * scale;
    pMatrix->pos.y = center.y + (position.y - center.y) * scale;
    pMatrix->pos.z = center.z + (position.z - center.z) * scale;
}

// to the sides, forward and up
static CVector GetBodyScale()
{
    switch (nBody)
    {
        case BODY_GIANT:
            return CVector(1.8f, 1.8f, 1.8f);
        case BODY_DWARF:
            return CVector(0.5f, 0.5f, 0.5f);
        case BODY_WIDE:
            return CVector(2.3f, 1.5f, 1.0f);
        case BODY_FLAT:
            return CVector(1.35f, 1.35f, 0.3f);
        case BODY_PAPER:
            return CVector(1.0f, 0.05f, 1.0f);
        case BODY_TALL:
            return CVector(0.6f, 0.6f, 1.75f);
        case BODY_ON_HEAD:
            return CVector(-1.0f, 1.0f, -1.0f);
        default:
            return CVector(1.0f, 1.0f, 1.0f);
    }
}

static void ScaleBody(CPed* pPed)
{
    static constexpr int BONE_HEAD = 5;
    static constexpr int aHeadBones[] = {BONE_HEAD, 6, 7, 8};  // and what is on it: the eyebrows and the jaw
    static constexpr float HEAD_SCALE = 2.6f;
    static constexpr float FEET = 1.0f;  // how far the ground is from the center of the ped

    if (nBody == BODY_NORMAL || nBody == BODY_INVISIBLE || !pPed->m_matrix)
    {
        return;
    }
    RpHAnimHierarchy* pHierarchy = GetHierarchy(pPed);
    RwMatrix* pMatrices = pHierarchy ? RpHAnimHierarchyGetMatrixArray(pHierarchy) : nullptr;
    if (!pMatrices || pHierarchy->numNodes <= 0)
    {
        return;
    }

    // it may be drawn more than once, in a mirror or for its shadow
    int handle = CPools::GetPedRef(pPed);
    if (std::any_of(aBodies.begin(), aBodies.end(), [&](const SBody& body) { return body.ped == handle; }))
    {
        return;
    }
    aBodies.push_back({handle, pHierarchy, pMatrices, std::vector<RwMatrix>(pMatrices, pMatrices + pHierarchy->numNodes)});

    if (nBody == BODY_BIG_HEAD)
    {
        int head = RpHAnimIDGetIndex(pHierarchy, BONE_HEAD);
        if (head < 0)
        {
            return;
        }
        RwV3d center = pMatrices[head].pos;
        for (int bone : aHeadBones)
        {
            int index = RpHAnimIDGetIndex(pHierarchy, bone);
            if (index >= 0)
            {
                ScaleBone(&pMatrices[index], center, HEAD_SCALE);
            }
        }
        return;
    }

    CVector center = pPed->GetPosition();
    if (!IsInVehicle(pPed) && nBody != BODY_ON_HEAD)
    {
        center.z -= FEET;
    }
    CVector scale = GetBodyScale();
    for (int i = 0; i < pHierarchy->numNodes; i++)
    {
        Deform(&pMatrices[i], *pPed->m_matrix, center, scale);
    }
}

static void DrawBody(CPed* pPed, uintptr_t function)
{
    if (nBody == BODY_INVISIBLE)
    {
        return;
    }
    ScaleBody(pPed);
    reinterpret_cast<void(__thiscall*)(CPed*)>(function)(pPed);
}

static void __fastcall CPed__Render_NightVision_Hook(CPed* This, SKIP_EDX)
{ DrawBody(This, CEntity__Render_ptr[0]); }

static void __fastcall CPed__Render_Hook(CPed* This, SKIP_EDX)
{
    if (!CHalfLife::IsHidden(This))
    {
        DrawBody(This, CEntity__Render_ptr[1]);
    }
}

// The super punch sends the vehicles flying, in the moment when the hand touches them

static uintptr_t FightHitCar_ptr;

static void __fastcall CTaskSimpleFight__FightHitCar_Hook(
    void* This, SKIP_EDX, CPed* pPed, CVehicle* pVehicle, CVector* pPosition, CVector* pNormal, int part, int piece)
{
    reinterpret_cast<void(__thiscall*)(void*, CPed*, CVehicle*, CVector*, CVector*, int, int)>(FightHitCar_ptr)(
        This, pPed, pVehicle, pPosition, pNormal, part, piece);
    if (!GetCheat(CHEAT_MEGA_PUNCH) || !pPed || pPed != GetPlayer() || !pVehicle || !pVehicle->m_matrix)
    {
        return;
    }
    CVector away = pVehicle->GetPosition() - pPed->GetPosition();
    const float length = std::max(sqrtf(away.x * away.x + away.y * away.y), 0.1f);
    CChaosActions::PushVehicle(pVehicle, CVector(away.x / length * 0.95f, away.y / length * 0.95f, 0.5f),
        CVector(GetRandom(-0.09f, 0.09f), GetRandom(-0.09f, 0.09f), GetRandom(-0.06f, 0.06f)));

    const CVector position = pPed->GetPosition();
    TheCamera.CamShake(0.8f, position.x, position.y, position.z);
    CSound::Play(SOUND_BOOM, 0.6f, 1.35f);
}

void CChaosEffects::Init()
{
    // CTaskSimpleFight::FightStrike -> FightHitCar
    FightHitCar_ptr = injector::GetBranchDestination(0x624577).as_int();
    patch::RedirectCall(0x624577, CTaskSimpleFight__FightHitCar_Hook);

    // CPed::Render -> CEntity::Render, with the night vision and without it
    CEntity__Render_ptr[0] = injector::GetBranchDestination(0x5E77FC).as_int();
    CEntity__Render_ptr[1] = injector::GetBranchDestination(0x5E780A).as_int();
    patch::RedirectCall(0x5E77FC, CPed__Render_NightVision_Hook);
    patch::RedirectCall(0x5E780A, CPed__Render_Hook);

    CChaosShield::Init();
    CChaosExtra::Init();
    CChaosSky::Init();
    CNextbot::Init();
    CHalfLife::Init();
    CHalfCrowd::Init();
}

void CChaosEffects::BeginFrame()
{
    RestoreBodies();
    CChaosExtra::RestoreVehicles();
}

void CChaosEffects::EndFrame()
{ ProcessProofs(); }

// CCamera::CalculateDerivedValues, after the first person
void CChaosEffects::MoveCamera(CCamera* pCamera)
{
    CChaosExtra::MoveCamera(pCamera);
    CChaosWatch::MoveCamera(pCamera);
    CChaosLobotomy::MoveCamera(pCamera);

    float target = 0.0f;
    if (nRoll == ROLL_UPSIDE_DOWN)
    {
        target = static_cast<float>(M_PI);
    }
    else if (nRoll == ROLL_DIZZY)
    {
        target = 0.6f * std::min(GetPower(), 1.7f) * sinf(GetTickCount() / 1000.0f * 1.1f);
    }
    else if (nRoll == ROLL_SIDEWAYS)
    {
        target = static_cast<float>(M_PI) * 0.5f;
    }
    else if (nRoll == ROLL_SPINNING)
    {
        fRoll = remainderf(fRoll + CTimer::ms_fTimeStep * 0.03f, static_cast<float>(M_PI) * 2.0f);
        target = fRoll;  // when it ends, it goes back along the shortest way
    }
    fRoll += (target - fRoll) * std::min(CTimer::ms_fTimeStep * 0.09f, 1.0f);
    if (nRoll == ROLL_NONE && fabsf(fRoll) < 0.01f)
    {
        fRoll = 0.0f;
    }
    if (fRoll == 0.0f || CCutsceneMgr::ms_running)
    {
        return;
    }

    CMatrix& matrix = pCamera->m_mCameraMatrix;
    float c = cosf(fRoll);
    float s = sinf(fRoll);
    CVector right = matrix.right;
    CVector up = matrix.at;
    matrix.right = CVector(right.x * c + up.x * s, right.y * c + up.y * s, right.z * c + up.z * s);
    matrix.at = CVector(up.x * c - right.x * s, up.y * c - right.y * s, up.z * c - right.z * s);
}

static void DelayControls(CControllerState& state, uint32_t now)
{
    static constexpr uint32_t DELAY_MS = 450;

    aPastControls.push_back({now, state});
    CControllerState delayed{};  // there is nothing to repeat yet
    while (!aPastControls.empty() && now - aPastControls.front().time >= DELAY_MS)
    {
        delayed = aPastControls.front().state;
        if (aPastControls.size() < 2 || now - aPastControls[1].time < DELAY_MS)
        {
            break;  // it goes on until the next one
        }
        aPastControls.pop_front();
    }
    // the menu answers at once
    delayed.Start = state.Start;
    delayed.Select = state.Select;
    state = delayed;
}

// after CPad::UpdatePads
void CChaosEffects::ModifyControls()
{
    CPad* pPad = CPad::GetPad(0);
    CChaosExtra::ReadControls(pPad);
    CChaosChallenge::ReadControls(pPad);
    if (CChaosWatch::HoldControls(pPad) || CChaosPong::HoldControls(pPad) || CChaosGames::HoldControls(pPad) ||
        CChaosAbduction::HoldControls(pPad))
    {
        return;
    }
    CHalfLife::ReadControls(pPad);
    if (nControls == CONTROLS_NORMAL && !bHorn)
    {
        return;
    }
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || pPad->DisablePlayerControls != 0 || CCutsceneMgr::ms_running || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }
    bool isInVehicle = IsInVehicle(pPed);
    bool isDriving = GetDrivenVehicle(pPed) != nullptr;
    uint32_t now = GetTickCount();
    CControllerState& state = pPad->NewState;

    if (bHorn && isDriving)
    {
        state.ShockButtonL = now / 350 % 2 == 0 ? 255 : 0;
    }

    switch (nControls)
    {
        case CONTROLS_INVERTED:
            state.LeftStickX = static_cast<short>(-state.LeftStickX);
            state.LeftStickY = static_cast<short>(-state.LeftStickY);
            if (isDriving)
            {
                std::swap(state.ButtonCross, state.ButtonSquare);
            }
            break;
        case CONTROLS_NO_BRAKES:
            if (isDriving)
            {
                state.ButtonSquare = 0;
                state.RightShoulder1 = 0;
            }
            break;
        case CONTROLS_NO_STOPPING:
            if (isDriving)
            {
                state.ButtonSquare = 0;
                state.RightShoulder1 = 0;
                state.ButtonCross = 255;
            }
            else if (!isInVehicle)
            {
                state.LeftStickY = -128;
                state.ButtonCross = 255;
            }
            break;
        case CONTROLS_ONLY_LEFT:
            state.LeftStickX = std::min<short>(state.LeftStickX, 0);
            break;
        case CONTROLS_KANGAROO:
            if (!isInVehicle)
            {
                state.ButtonSquare = now % 900 < 150 ? 255 : 0;
            }
            break;
        case CONTROLS_TRIGGER:
            state.ButtonCircle = 255;
            break;
        case CONTROLS_NONE:
            if (!isInVehicle)
            {
                memset(&state, 0, sizeof(state));
            }
            break;
        case CONTROLS_TIRED:
            if (!isInVehicle)
            {
                state.ButtonCross = 0;
                state.ButtonSquare = 0;
            }
            break;
        case CONTROLS_LOCKED_WHEEL:
            if (isDriving)
            {
                state.LeftStickX = 0;
            }
            break;
        case CONTROLS_CRAZY_WHEEL:
            if (isDriving)
            {
                float time = now / 1000.0f;
                float push = 95.0f * sinf(time * 2.3f) + 55.0f * sinf(time * 5.1f);
                state.LeftStickX = static_cast<short>(std::clamp(state.LeftStickX * 0.6f + push, -128.0f, 127.0f));
            }
            break;
        case CONTROLS_HANDBRAKE:
            if (isDriving)
            {
                state.RightShoulder1 = 255;
            }
            break;
        case CONTROLS_FAULTY_PEDAL:
            if (isDriving && now % 1700 < 750)
            {
                state.ButtonCross = 0;
            }
            break;
        case CONTROLS_DELAYED:
            DelayControls(state, now);
            break;
        case CONTROLS_PACIFIST:
            state.ButtonCircle = 0;
            if (isInVehicle)
            {
                state.LeftShoulder1 = 0;
            }
            break;
        case CONTROLS_LOOK_BACK:
            if (isInVehicle)
            {
                state.LeftShoulder2 = 255;
                state.RightShoulder2 = 255;
            }
            else
            {
                state.ShockButtonR = 255;
            }
            break;
    }
}

static void DrawBouncingBox()
{
    static constexpr const wchar_t* LABEL = L"C A O S";
    static constexpr float MIN_SPEED = 0.16f;  // of the screen per second

    float width = RsGlobal.maximumWidth * 0.24f;
    float height = RsGlobal.maximumHeight * 0.2f;
    float time = GetTickCount() / 1000.0f;

    auto bounce = [](float value) { return fabsf(remainderf(value, 2.0f)); };  // 0 -> 1 -> 0
    float x = bounce(time * MIN_SPEED * 1.31f) * (RsGlobal.maximumWidth - width);
    float y = bounce(time * MIN_SPEED * 1.77f) * (RsGlobal.maximumHeight - height);

    auto channel = [&](float phase) { return static_cast<uint8_t>(140.0f + 110.0f * sinf(time * 0.9f + phase)); };
    CSprite2d::DrawRect(CRect(x, y, x + width, y + height), CRGBA(channel(0.0f), channel(2.1f), channel(4.2f), 255));
    if (CBigFont::Begin())
    {
        SBigText params;
        params.x = x + width * 0.5f;
        params.y = y + height * 0.5f;
        CBigFont::Draw(BIG_FONT_TITLE, LABEL, params);
        CBigFont::End();
    }
}

// what is drawn is taken away from white
static void DrawNegative(const CRect& whole)
{
    RwRenderStateSet(rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDINVDESTCOLOR));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDZERO));
    CSprite2d::DrawRect(whole, CRGBA(255, 255, 255, 254));  // with 255 the game turns the blending off
    RwRenderStateSet(rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA));
}

static void DrawSleepy(float width, float height, float time)
{
    static constexpr float PERIOD = 5.0f;

    // open for a while, then the eyelids fall slowly, and they open at once
    float phase = fmodf(time, PERIOD);
    float closed = phase < 1.6f ? 0.0f : (phase < 4.3f ? (phase - 1.6f) / 2.7f : 1.0f - (phase - 4.3f) / 0.7f);
    float lid = height * 0.5f * std::clamp(closed, 0.0f, 1.0f);
    DrawBox(0.0f, 0.0f, width, lid, CRGBA(0, 0, 0, 255));
    DrawBox(0.0f, height - lid, width, lid, CRGBA(0, 0, 0, 255));
}

static void DrawKeyhole(float width, float height)
{
    static constexpr int STRIPS = 60;

    float radius = height * 0.27f;
    float centerX = width * 0.5f;
    float centerY = height * 0.5f;
    DrawBox(0.0f, 0.0f, width, centerY - radius, CRGBA(0, 0, 0, 255));
    DrawBox(0.0f, centerY + radius, width, height - centerY - radius, CRGBA(0, 0, 0, 255));
    float strip = radius * 2.0f / STRIPS;
    for (int i = 0; i < STRIPS; i++)
    {
        float y = centerY - radius + strip * i;
        float distance = y + strip * 0.5f - centerY;
        float half = sqrtf(std::max(radius * radius - distance * distance, 0.0f));
        DrawBox(0.0f, y, centerX - half, strip + 1.0f, CRGBA(0, 0, 0, 255));
        DrawBox(centerX + half, y, width - centerX - half, strip + 1.0f, CRGBA(0, 0, 0, 255));
    }
}

static void DrawOldTv(float width, float height, float time)
{
    static constexpr int LINES = 180;

    float line = height / LINES;
    for (int i = 0; i < LINES; i++)
    {
        DrawBox(0.0f, line * i, width, line * 0.45f, CRGBA(0, 0, 0, 105));
    }
    float bar = height * 0.16f;
    DrawBox(0.0f, fmodf(time * height * 0.22f, height + bar) - bar, width, bar, CRGBA(255, 255, 255, 22));
    DrawBox(0.0f, 0.0f, width, height, CRGBA(120, 95, 40, 60));
}

void CChaosEffects::DrawScreen()
{
    // everything has been drawn, the game may use the skeletons again
    RestoreBodies();
    CChaosExtra::RestoreVehicles();
    if (!CCutsceneMgr::ms_running && !FrontEndMenuManager.m_bMenuActive)
    {
        CSpider::DrawScreen();
        CHalfLife::DrawScreen();
        CChaosSky::Draw();
        CChaosLobotomy::Draw();
        CChaosPong::Draw();
        CChaosGames::Draw();
        CChaosAbduction::Draw();
        CChaosActors::Draw();
        CChaosExtra::Draw();
        CChaosChallenge::Draw();
        CChaosHunt::Draw();
        CChaosCall::Draw();
        CChaosWatch::Draw();
    }

    if (nScreen == SCREEN_NORMAL || CCutsceneMgr::ms_running || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }

    float width = static_cast<float>(RsGlobal.maximumWidth);
    float height = static_cast<float>(RsGlobal.maximumHeight);
    float time = GetTickCount() % 3600000 / 1000.0f;
    CRect whole(0.0f, 0.0f, width, height);
    switch (nScreen)
    {
        case SCREEN_PINK:
            CSprite2d::DrawRect(whole, CRGBA(255, 60, 170, 105));
            break;
        case SCREEN_YELLOW:
            CSprite2d::DrawRect(whole, CRGBA(225, 190, 0, 100));
            break;
        case SCREEN_DARK:
            CSprite2d::DrawRect(whole, CRGBA(0, 0, 0, 232));
            break;
        case SCREEN_PHONE:
        {
            float visible = height * 9.0f / 16.0f;
            float side = std::max((width - visible) / 2.0f, 0.0f);
            CSprite2d::DrawRect(CRect(0.0f, 0.0f, side, height), CRGBA(0, 0, 0, 255));
            CSprite2d::DrawRect(CRect(width - side, 0.0f, width, height), CRGBA(0, 0, 0, 255));
            break;
        }
        case SCREEN_BOUNCING_BOX:
            DrawBouncingBox();
            break;
        case SCREEN_NEGATIVE:
            DrawNegative(whole);
            break;
        case SCREEN_SLEEPY:
            DrawSleepy(width, height, time);
            break;
        case SCREEN_KEYHOLE:
            DrawKeyhole(width, height);
            break;
        case SCREEN_SLIT:
        {
            float side = height * 0.39f;
            DrawBox(0.0f, 0.0f, width, side, CRGBA(0, 0, 0, 255));
            DrawBox(0.0f, height - side, width, side, CRGBA(0, 0, 0, 255));
            break;
        }
        case SCREEN_DISCO:
        {
            // slowly: the fast lights are bad for some people
            auto channel = [&](float phase) { return static_cast<uint8_t>(128.0f + 125.0f * sinf(time * 1.6f + phase)); };
            CSprite2d::DrawRect(whole, CRGBA(channel(0.0f), channel(2.1f), channel(4.2f), 75));
            break;
        }
        case SCREEN_OLD_TV:
            DrawOldTv(width, height, time);
            break;
    }
}
