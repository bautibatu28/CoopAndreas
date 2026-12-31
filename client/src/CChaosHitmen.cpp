#include "stdafx.h"
#include "CChaosHitmen.h"
#include "CChaosTools.h"
#include "CModLog.h"

using namespace ChaosTools;

static constexpr int SEATS = 2;
static constexpr size_t MAX_TEAMS = 3;
static constexpr uint32_t PAUSE_MS = 15000;       // between one team and the next one
static constexpr uint32_t FIRST_PAUSE_MS = 1500;
static constexpr uint32_t ORDER_MS = 2500;        // an order isn't repeated before
static constexpr uint32_t LONGEST_RIDE_MS = 25000;
static constexpr float NEAR_ENOUGH = 16.0f;
static constexpr float FAR_AWAY = 130.0f;
static constexpr float CRUISE_SPEED = 38.0f;

struct SHitmenTeam
{
    int vehicle = 0;  // handles, 0 - they came on foot
    int aPeds[SEATS]{};
    uint32_t aOrderedAt[SEATS]{};
    uint32_t createdAt = 0;
    uint32_t movedAt = 0;  // when the car was seen moving for the last time
    bool isOut = false;
};

static std::vector<SHitmenTeam> aTeams;
static uint32_t nNextAt = 0;

static bool IsTimeFor(uint32_t time)
{ return static_cast<int32_t>(GetTickCount() - time) >= 0; }

static CPed* FindHitman(int handle)
{
    CPed* pPed = handle != 0 ? CPools::GetPed(handle) : nullptr;
    return IsRandomPed(pPed) ? pPed : nullptr;
}

static CPed* CreateHitman(const CVector& place, int seat)
{
    static constexpr int aModels[] = {124, 125, 126, 127};  // the Italians, with their suits
    static constexpr int aWeapons[SEATS] = {WEAPON_PISTOL, WEAPON_MICRO_UZI};
    const int model = aModels[rand() % std::size(aModels)];
    if (!LoadModel(model))
    {
        return nullptr;
    }
    CPed* pPed = CPopulation::AddPed(PED_TYPE_CIVMALE, model, place, false);
    if (!pPed)
    {
        return nullptr;
    }
    GiveWeapon(pPed, aWeapons[seat], 400);
    MakeFearless(pPed);
    pPed->m_nWeaponAccuracy = static_cast<unsigned char>(18.0f + 6.0f * GetPower());  // there has to be a chance
    return pPed;
}

// a road which isn't right in front of him
static bool FindRoad(CPlayerPed* pPlayer, CVector& place, float& heading)
{
    const CVector position = pPlayer->GetPosition();
    for (int i = 0; i < 6; i++)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(50.0f, 75.0f);
        CVector road;
        float degrees = 0.0f;
        Command<Commands::GET_CLOSEST_CAR_NODE_WITH_HEADING>(position.x + cosf(angle) * distance, position.y + sinf(angle) * distance,
            position.z, &road.x, &road.y, &road.z, &degrees);
        const float away = GetDistance(road, position);
        if (away > 32.0f && away < 100.0f && fabsf(road.z - position.z) < 14.0f)
        {
            place = road;
            heading = degrees * 0.0174533f;
            return true;
        }
    }
    return false;
}

static bool SendCar(CPlayerPed* pPlayer)
{
    static constexpr int aModels[] = {426, 421, 405, 560, 551};  // dark and serious ones
    CVector place;
    float heading = 0.0f;
    if (!FindRoad(pPlayer, place, heading))
    {
        return false;
    }
    CVehicle* pVehicle = CreateVehicle(aModels[rand() % std::size(aModels)], CVector(place.x, place.y, place.z + 1.0f), heading);
    if (!pVehicle)
    {
        return false;
    }
    pVehicle->m_nPrimaryColor = 0;
    pVehicle->m_nSecondaryColor = 0;

    SHitmenTeam team;
    team.vehicle = CPools::GetVehicleRef(pVehicle);
    team.createdAt = team.movedAt = GetTickCount();
    for (int seat = 0; seat < SEATS; seat++)
    {
        CPed* pPed = CreateHitman(CVector(place.x + 3.0f + seat, place.y, place.z + 1.0f), seat);
        if (!pPed)
        {
            continue;
        }
        team.aPeds[seat] = CPools::GetPedRef(pPed);
        if (seat == 0)
        {
            Command<Commands::WARP_CHAR_INTO_CAR>(team.aPeds[seat], team.vehicle);
        }
        else
        {
            Command<Commands::WARP_CHAR_INTO_CAR_AS_PASSENGER>(team.aPeds[seat], team.vehicle, 0);
        }
    }
    if (!pVehicle->m_pDriver)
    {
        // whoever there is has to walk
        team.isOut = true;
    }
    else
    {
        pVehicle->m_nVehicleFlags.bEngineOn = true;
        pVehicle->m_nStatus = STATUS_PHYSICS;
        CCarCtrl::JoinCarWithRoadSystem(pVehicle);
        pVehicle->m_autoPilot.m_nCarMission = MISSION_RAMPLAYER_FARAWAY;
        pVehicle->m_autoPilot.m_nCarDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
        pVehicle->m_autoPilot.m_nCruiseSpeed = static_cast<char>(CRUISE_SPEED);
    }
    aTeams.push_back(team);
    return true;
}

static void SendOnFoot(CPlayerPed* pPlayer)
{
    SHitmenTeam team;
    team.createdAt = GetTickCount();
    team.isOut = true;
    const float angle = GetRandom(0.0f, 6.28f);
    for (int seat = 0; seat < SEATS; seat++)
    {
        CVector place = pPlayer->GetPosition();
        place.x += cosf(angle + 0.12f * seat) * 26.0f;
        place.y += sinf(angle + 0.12f * seat) * 26.0f;
        const CVector ground = GetGround(place);
        if (fabsf(ground.z - pPlayer->GetPosition().z) > 6.0f)
        {
            continue;
        }
        if (CPed* pPed = CreateHitman(CVector(ground.x, ground.y, ground.z + 1.0f), seat))
        {
            team.aPeds[seat] = CPools::GetPedRef(pPed);
        }
    }
    aTeams.push_back(team);
}

static void Order(SHitmenTeam& team, int seat, CPed* pPed, CPlayerPed* pPlayer)
{
    if (GetTickCount() - team.aOrderedAt[seat] < ORDER_MS)
    {
        return;
    }
    const int player = CPools::GetPedRef(pPlayer);
    if (IsInVehicle(pPed))
    {
        if (team.isOut)
        {
            Command<Commands::TASK_LEAVE_ANY_CAR>(team.aPeds[seat]);
        }
        else if (seat != 0 && GetDistance(pPed->GetPosition(), pPlayer->GetPosition()) < 45.0f)
        {
            // out of the window
            Command<Commands::TASK_DRIVE_BY>(team.aPeds[seat], player, -1, 0.0f, 0.0f, 0.0f, 60.0f, 8, 1, 60);
        }
        else
        {
            return;
        }
    }
    else if (!pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT))
    {
        Command<Commands::TASK_KILL_CHAR_ON_FOOT>(team.aPeds[seat], player);
    }
    else
    {
        return;
    }
    team.aOrderedAt[seat] = GetTickCount();
}

// false - there is nobody left, or they are too far away
static bool ProcessTeam(SHitmenTeam& team, CPlayerPed* pPlayer)
{
    const uint32_t now = GetTickCount();
    const CVector target = pPlayer->GetPosition();
    CVehicle* pVehicle = team.vehicle != 0 ? CPools::GetVehicle(team.vehicle) : nullptr;
    if (!team.isOut)
    {
        if (!pVehicle || !pVehicle->m_matrix || pVehicle->m_nStatus == STATUS_WRECKED || !pVehicle->m_pDriver)
        {
            team.isOut = true;
        }
        else
        {
            const float speed = pVehicle->m_vecMoveSpeed.Magnitude();
            team.movedAt = speed > 0.06f ? now : team.movedAt;
            const bool isNear = GetDistance(pVehicle->GetPosition(), target) < NEAR_ENOUGH;
            // they stay inside while he drives away
            const bool isStanding = pPlayer->m_vecMoveSpeed.Magnitude() < 0.2f || !IsInVehicle(pPlayer);
            team.isOut = (isNear && isStanding) || now - team.movedAt > 5000 || now - team.createdAt > LONGEST_RIDE_MS;
        }
    }
    bool isAnybodyLeft = false;
    for (int seat = 0; seat < SEATS; seat++)
    {
        CPed* pPed = FindHitman(team.aPeds[seat]);
        if (pPed && GetDistance(pPed->GetPosition(), target) < FAR_AWAY)
        {
            isAnybodyLeft = true;
            Order(team, seat, pPed, pPlayer);
        }
    }
    return isAnybodyLeft;
}

void CChaosHitmen::Begin()
{
    aTeams.clear();
    nNextAt = GetTickCount() + FIRST_PAUSE_MS;
}

void CChaosHitmen::Process()
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer) || CGame::currArea != 0)
    {
        return;
    }
    for (size_t i = 0; i < aTeams.size();)
    {
        if (!ProcessTeam(aTeams[i], pPlayer))
        {
            aTeams.erase(aTeams.begin() + i);
            nNextAt = std::min<uint32_t>(nNextAt, GetTickCount() + 4000);
            continue;
        }
        i++;
    }
    if (aTeams.size() >= MAX_TEAMS || !IsTimeFor(nNextAt))
    {
        return;
    }
    nNextAt = GetTickCount() + static_cast<uint32_t>(PAUSE_MS / GetPower());
    const bool isCar = SendCar(pPlayer);
    if (!isCar && !IsSwimming(pPlayer))
    {
        SendOnFoot(pPlayer);
    }
    CModLog::Note("caos: vienen sicarios %s", isCar ? "en auto" : "a pie");
}

void CChaosHitmen::End()
{
    for (const SHitmenTeam& team : aTeams)
    {
        for (int handle : team.aPeds)
        {
            CPed* pPed = FindHitman(handle);
            if (pPed && !IsInVehicle(pPed))
            {
                Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(handle);
                Command<Commands::CLEAR_CHAR_TASKS>(handle);
            }
        }
        CVehicle* pVehicle = team.vehicle != 0 ? CPools::GetVehicle(team.vehicle) : nullptr;
        if (pVehicle && pVehicle->m_pDriver && !pVehicle->m_pDriver->IsPlayer())
        {
            // they go away like anybody else
            pVehicle->m_autoPilot.m_nCarMission = MISSION_CRUISE;
            pVehicle->m_autoPilot.m_nCruiseSpeed = 20;
        }
    }
    aTeams.clear();
}
