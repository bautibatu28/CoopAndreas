#include "stdafx.h"
#include "CGuardChase.h"
#include "CChaosActors.h"
#include "CChaosTools.h"
#include "CGuardScenes.h"
#include "CMissionHud.h"
#include "CModLog.h"
#include "CSceneTools.h"
#include <utility>

using namespace ChaosTools;

static constexpr int MAX_SEATS = 3;
static constexpr float FAR_AWAY = 210.0f;
static constexpr uint32_t ORDER_MS = 2200;
static constexpr uint32_t STUCK_MS = 7000;

struct SChaseTeam
{
    int vehicle = 0;  // handles, 0 - they came on foot
    int aPeds[MAX_SEATS]{};
    uint32_t aOrderedAt[MAX_SEATS]{};
    uint32_t createdAt = 0;
    uint32_t movedAt = 0;
    bool isOut = false;
    bool isBlock = false;  // they were waiting on the road
};

static std::vector<SChaseTeam> aTeams;
static uint32_t nNextCarAt = 0;
static int nWaitingOnFoot = 0;
static uint32_t nNextOnFootAt = 0;
static uint32_t nBlocksDone = 0;  // a bit for each one
static bool bNewBlock = false;

// where the road is closed. They are looked for on the nearest road
static const CVector aBlocks[] = {CVector(1057.0f, -1850.0f, 13.4f), CVector(612.0f, 345.0f, 18.5f), CVector(-72.0f, 1390.0f, 10.0f), CVector(-118.0f, 1770.0f, 17.0f)};

static CPed* FindPed(int handle)
{
    CPed* pPed = handle != 0 ? CPools::GetPed(handle) : nullptr;
    return IsRandomPed(pPed) ? pPed : nullptr;
}

static CPed* CreateFanatic(const CVector& place, int weapon)
{
    static constexpr int aModels[] = {72, 73, 95, 212, 230, 137};  // whoever has been told that they are coming
    static int nVariant = 0;
    const int model = aModels[rand() % std::size(aModels)];
    if (static_cast<int>(CPools::ms_pPedPool->GetNoOfFreeSpaces()) < 14 || !LoadModel(model))
    {
        return nullptr;
    }
    CPed* pPed = CPopulation::AddPed(PED_TYPE_CIVMALE, model, place, false);
    if (!pPed)
    {
        return nullptr;
    }
    GiveWeapon(pPed, weapon, 500);
    MakeFearless(pPed);
    pPed->m_nWeaponAccuracy = 24;
    pPed->m_fMaxHealth = pPed->m_fHealth = 120.0f;
    CChaosActors::Cast(pPed, ChaosShared::ACTOR_CULT, nVariant++ % 4);
    return pPed;
}

// On foot

static bool AddOnFoot(const CVector& around, float from, float to)
{
    static constexpr int aWeapons[] = {WEAPON_PISTOL, WEAPON_MICRO_UZI, WEAPON_SHOTGUN, WEAPON_PISTOL, WEAPON_BASEBALLBAT};
    for (int i = 0; i < 10; i++)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(from, to);
        const CVector spot(around.x + std::cos(angle) * distance, around.y + std::sin(angle) * distance, around.z);
        bool isFound = false;
        const float ground = CWorld::FindGroundZFor3DCoord(spot.x, spot.y, spot.z + 5.0f, &isFound, nullptr);
        if (!isFound || std::fabs(ground - around.z) > 8.0f || FindNearestPlayer(CVector(spot.x, spot.y, ground + 1.0f), 9.0f))
        {
            continue;
        }
        CPed* pPed = CreateFanatic(CVector(spot.x, spot.y, ground + 1.0f), aWeapons[rand() % std::size(aWeapons)]);
        if (!pPed)
        {
            return false;
        }
        SChaseTeam team;
        team.createdAt = GetTickCount();
        team.isOut = true;
        team.aPeds[0] = CPools::GetPedRef(pPed);
        aTeams.push_back(team);
        return true;
    }
    return false;
}

// In their cars

static bool FindRoadBehind(CVehicle* pCar, CVector& place, float& heading)
{
    const CVector position = pCar->GetPosition();
    CVector way = pCar->m_vecMoveSpeed;
    way.z = 0.0f;
    if (way.Magnitude() < 0.1f)
    {
        way = pCar->m_matrix->up;
        way.z = 0.0f;
    }
    way = way * (1.0f / std::max(way.Magnitude(), 0.01f));
    for (int i = 0; i < 7; i++)
    {
        // most of them come from behind, and some from the front
        const float back = i < 5 ? -GetRandom(55.0f, 85.0f) : GetRandom(90.0f, 120.0f);
        const float side = GetRandom(-18.0f, 18.0f);
        CVector road;
        float degrees = 0.0f;
        Command<Commands::GET_CLOSEST_CAR_NODE_WITH_HEADING>(position.x + way.x * back - way.y * side, position.y + way.y * back + way.x * side, position.z, &road.x,
            &road.y, &road.z, &degrees);
        const float away = GetDistance(road, position);
        if (away < 38.0f || away > 150.0f || std::fabs(road.z - position.z) > 22.0f || FindNearestPlayer(road, 25.0f))
        {
            continue;
        }
        place = road;
        heading = degrees * 0.0174533f;
        // to where he goes, not to where the road goes
        if (-std::sin(heading) * way.x + std::cos(heading) * way.y < 0.0f)
        {
            heading += 3.1415927f;
        }
        return true;
    }
    return false;
}

static bool SendCar(CVehicle* pCar)
{
    static constexpr struct
    {
        int model;
        int seats;
    } aCars[] = {{478, 2}, {422, 2}, {483, 3}, {489, 3}, {468, 2}, {567, 3}, {483, 3}};
    CVector place;
    float heading = 0.0f;
    if (!FindRoadBehind(pCar, place, heading))
    {
        return false;
    }
    const auto& kind = aCars[rand() % std::size(aCars)];
    CVehicle* pVehicle = CreateVehicle(kind.model, CVector(place.x, place.y, place.z + 1.0f), heading);
    if (!pVehicle)
    {
        return false;
    }
    pVehicle->m_nPrimaryColor = 86;  // green, all of them
    pVehicle->m_nSecondaryColor = 1;
    SChaseTeam team;
    team.vehicle = CPools::GetVehicleRef(pVehicle);
    team.createdAt = team.movedAt = GetTickCount();
    for (int seat = 0; seat < kind.seats; seat++)
    {
        CPed* pPed = CreateFanatic(CVector(place.x + 3.0f + seat, place.y, place.z + 1.0f), seat == 0 ? WEAPON_PISTOL : WEAPON_MICRO_UZI);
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
            Command<Commands::WARP_CHAR_INTO_CAR_AS_PASSENGER>(team.aPeds[seat], team.vehicle, seat - 1);
        }
    }
    if (!pVehicle->m_pDriver)
    {
        team.isOut = true;
    }
    else
    {
        pVehicle->m_nVehicleFlags.bEngineOn = true;
        pVehicle->m_nStatus = STATUS_PHYSICS;
        CCarCtrl::JoinCarWithRoadSystem(pVehicle);
        pVehicle->m_autoPilot.m_nCarMission = MISSION_RAMCAR_FARAWAY;
        pVehicle->m_autoPilot.m_nCarDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
        pVehicle->m_autoPilot.m_nCruiseSpeed = 46;
        pVehicle->m_autoPilot.m_pTargetCar = pCar;
        pCar->RegisterReference(reinterpret_cast<CEntity**>(&pVehicle->m_autoPilot.m_pTargetCar));
        // they were already coming
        const float speed = std::min(pCar->m_vecMoveSpeed.Magnitude(), 0.7f);
        pVehicle->m_vecMoveSpeed = CVector(-std::sin(heading) * speed, std::cos(heading) * speed, 0.0f);
    }
    aTeams.push_back(team);
    CModLog::Note("presidente: viene un auto de la secta");
    return true;
}

// Across the road

static void CloseRoad(int index, int players)
{
    static constexpr int aModels[] = {478, 483};
    CVector road;
    float degrees = 0.0f;
    Command<Commands::GET_CLOSEST_CAR_NODE_WITH_HEADING>(aBlocks[index].x, aBlocks[index].y, aBlocks[index].z, &road.x, &road.y, &road.z, &degrees);
    if (GetDistance(road, aBlocks[index]) > 60.0f)
    {
        CModLog::Write("Presidente: no hay ruta para el corte %d", index);
        return;
    }
    const float heading = degrees * 0.0174533f;
    const CVector side(std::cos(heading), std::sin(heading), 0.0f);
    for (int i = 0; i < 2; i++)
    {
        const float offset = i == 0 ? -3.0f : 3.0f;
        if (CVehicle* pVehicle = CreateVehicle(aModels[i], CVector(road.x + side.x * offset, road.y + side.y * offset, road.z + 1.0f), heading + 1.5707963f))
        {
            pVehicle->m_nPrimaryColor = 86;
            pVehicle->m_nSecondaryColor = 1;
        }
    }
    const int count = std::min(2 + players, 5);
    for (int i = 0; i < count; i++)
    {
        const float along = i % 2 == 0 ? 5.0f : -5.0f;
        const float out = (i - count * 0.5f) * 1.8f;
        const CVector spot(road.x + side.x * out - side.y * along, road.y + side.y * out + side.x * along, road.z);
        const CVector ground = SceneTools::FindFloor(spot);
        if (CPed* pPed = CreateFanatic(CVector(ground.x, ground.y, ground.z + 1.0f), i % 2 == 0 ? WEAPON_SHOTGUN : WEAPON_MICRO_UZI))
        {
            SChaseTeam team;
            team.createdAt = GetTickCount();
            team.isOut = team.isBlock = true;
            team.aPeds[0] = CPools::GetPedRef(pPed);
            aTeams.push_back(team);
        }
    }
    CModLog::Write("Presidente: corte %d en %.0f %.0f", index, road.x, road.y);
}

// What each one does

static void Order(SChaseTeam& team, int seat, CPed* pPed, CVehicle* pCar)
{
    if (GetTickCount() - team.aOrderedAt[seat] < ORDER_MS)
    {
        return;
    }
    const CVector position = pPed->GetPosition();
    if (IsInVehicle(pPed))
    {
        if (team.isOut)
        {
            Command<Commands::TASK_LEAVE_ANY_CAR>(team.aPeds[seat]);
        }
        else if (seat != 0 && pCar && GetDistance(position, pCar->GetPosition()) < 50.0f)
        {
            // out of the window, at the car of the president
            Command<Commands::TASK_DRIVE_BY>(team.aPeds[seat], -1, CPools::GetVehicleRef(pCar), 0.0f, 0.0f, 0.0f, 65.0f, 8, 1, 70);
        }
        else
        {
            return;
        }
        team.aOrderedAt[seat] = GetTickCount();
        return;
    }
    CPlayerPed* pTarget = FindNearestPlayer(position, team.isBlock ? 95.0f : 130.0f);
    if (pTarget && !pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT))
    {
        Command<Commands::TASK_KILL_CHAR_ON_FOOT>(team.aPeds[seat], CPools::GetPedRef(pTarget));
        team.aOrderedAt[seat] = GetTickCount();
    }
}

static void SendAway(SChaseTeam& team)
{
    for (int handle : team.aPeds)
    {
        if (CPed* pPed = FindPed(handle); pPed && !IsInVehicle(pPed))
        {
            Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(handle);
            Command<Commands::CLEAR_CHAR_TASKS>(handle);
        }
    }
    CVehicle* pVehicle = team.vehicle != 0 ? CPools::GetVehicle(team.vehicle) : nullptr;
    if (pVehicle && pVehicle->m_pDriver && !pVehicle->m_pDriver->IsPlayer())
    {
        pVehicle->m_autoPilot.m_nCarMission = MISSION_CRUISE;
        pVehicle->m_autoPilot.m_nCruiseSpeed = 20;
    }
}

// false - there is nobody left, or they are too far away
static bool ProcessTeam(SChaseTeam& team, CPlayerPed* pPlayer, CVehicle* pCar)
{
    const uint32_t now = GetTickCount();
    const CVector centre = pCar ? pCar->GetPosition() : pPlayer->GetPosition();
    CVehicle* pVehicle = team.vehicle != 0 ? CPools::GetVehicle(team.vehicle) : nullptr;
    if (!team.isOut)
    {
        if (!pVehicle || !pVehicle->m_matrix || pVehicle->m_nStatus == STATUS_WRECKED || !pVehicle->m_pDriver || !pVehicle->m_pDriver->IsAlive())
        {
            team.isOut = true;
        }
        else
        {
            team.movedAt = pVehicle->m_vecMoveSpeed.Magnitude() > 0.06f ? now : team.movedAt;
            const bool isNear = pCar && GetDistance(pVehicle->GetPosition(), centre) < 18.0f && pCar->m_vecMoveSpeed.Magnitude() < 0.12f;
            team.isOut = isNear || now - team.movedAt > STUCK_MS;
        }
    }
    bool isAnybodyLeft = false;
    for (int seat = 0; seat < MAX_SEATS; seat++)
    {
        CPed* pPed = FindPed(team.aPeds[seat]);
        if (pPed && pPed->IsAlive() && GetDistance(pPed->GetPosition(), centre) < (team.isBlock ? FAR_AWAY * 1.6f : FAR_AWAY))
        {
            isAnybodyLeft = true;
            Order(team, seat, pPed, pCar);
        }
    }
    if (!isAnybodyLeft)
    {
        SendAway(team);
    }
    return isAnybodyLeft;
}

// The players who are there, and which one of them this one is

static int GetRank(const CVector& around, int& count)
{
    int rank = -1;
    count = 0;
    for (const auto& player : GetPlayers())
    {
        if (GetDistance(player.second->GetPosition(), around) > 170.0f)
        {
            continue;
        }
        if (player.first == CNetworkPlayerManager::m_localPlayerId.value())
        {
            rank = count;
        }
        count++;
    }
    return rank;
}

void CGuardChase::Begin()
{
    static constexpr int FIRST = 5;
    static constexpr int FOR_EACH = 2;
    aTeams.clear();
    nBlocksDone = 0;
    bNewBlock = false;
    nNextCarAt = 0;
    int count = 0;
    const int rank = GetRank(CGuardScenes::PODIUM, count);
    const int all = FIRST + FOR_EACH * (count - 1);
    nWaitingOnFoot = rank < 0 ? 0 : all / count + (rank < all % count ? 1 : 0);
    nNextOnFootAt = GetTickCount() + 2500;
}

void CGuardChase::Process(CPlayerPed* pPlayer, CVehicle* pCar, bool hasLeft)
{
    static constexpr uint32_t FIRST_CAR_MS = 14000;
    static constexpr uint32_t PAUSE_MS = 11000;
    const uint32_t now = GetTickCount();
    for (size_t i = 0; i < aTeams.size();)
    {
        if (!ProcessTeam(aTeams[i], pPlayer, pCar))
        {
            aTeams.erase(aTeams.begin() + i);
            continue;
        }
        i++;
    }
    if (nWaitingOnFoot > 0 && static_cast<int32_t>(now - nNextOnFootAt) >= 0)
    {
        nNextOnFootAt = now + 900;
        if (hasLeft)
        {
            nWaitingOnFoot = 0;  // they are late
        }
        else if (AddOnFoot(CGuardScenes::PODIUM + CVector(42.0f, 0.0f, 0.0f), 4.0f, 26.0f))
        {
            nWaitingOnFoot--;
        }
    }
    if (!hasLeft || !pCar)
    {
        return;
    }

    const CVector position = pCar->GetPosition();
    for (size_t i = 0; i < std::size(aBlocks); i++)
    {
        const float distance = GetDistance(position, aBlocks[i]);
        if (nBlocksDone & 1u << i || distance > 230.0f || distance < 110.0f)
        {
            continue;
        }
        nBlocksDone |= 1u << i;
        bNewBlock = true;
        if (GetDrivenVehicle(pPlayer) == pCar)
        {
            CloseRoad(static_cast<int>(i), static_cast<int>(GetPlayers().size()));
        }
    }

    if (nNextCarAt == 0)
    {
        nNextCarAt = now + FIRST_CAR_MS;
    }
    int count = 0;
    const int rank = GetRank(position, count);
    const int wanted = std::min(2 + (count - 1), 5);  // of all of them
    const int mine = rank < 0 ? 0 : wanted / count + (rank < wanted % count ? 1 : 0);
    const int have = static_cast<int>(std::count_if(aTeams.begin(), aTeams.end(), [](const SChaseTeam& team) { return team.vehicle != 0 && !team.isOut; }));
    // not in front of the gate
    const bool isAlmostThere = GetDistance(position, CGuardScenes::HOME) < 160.0f;
    if (have < mine && !isAlmostThere && pCar->m_vecMoveSpeed.Magnitude() > 0.15f && static_cast<int32_t>(now - nNextCarAt) >= 0)
    {
        nNextCarAt = now + (SendCar(pCar) ? PAUSE_MS + rand() % 5000 : 1500);
    }
}

void CGuardChase::End()
{
    for (SChaseTeam& team : aTeams)
    {
        SendAway(team);
    }
    Forget();
}

void CGuardChase::Forget()
{
    aTeams.clear();
    nWaitingOnFoot = 0;
    bNewBlock = false;
}

int CGuardChase::CountCars(const CVector& around, float distance)
{
    std::vector<CVehicle*> aCars;
    for (CPed* pPed : CChaosActors::FindAll(ChaosShared::ACTOR_CULT))
    {
        CVehicle* pVehicle = IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
        if (pVehicle && GetDistance(pVehicle->GetPosition(), around) < distance && std::find(aCars.begin(), aCars.end(), pVehicle) == aCars.end())
        {
            aCars.push_back(pVehicle);
        }
    }
    return static_cast<int>(aCars.size());
}

bool CGuardChase::HasNewBlock()
{ return std::exchange(bNewBlock, false); }

void CGuardChase::DrawMarks()
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return;
    }
    std::vector<CVehicle*> aMarked;
    int id = 30;
    for (CPed* pPed : CChaosActors::FindAll(ChaosShared::ACTOR_CULT))
    {
        if (id >= 50 || GetDistance(pPed->GetPosition(), pPlayer->GetPosition()) > 160.0f)
        {
            continue;
        }
        CVehicle* pVehicle = IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
        if (!pVehicle)
        {
            MissionHud::MarkEnemy(id++, pPed);
        }
        else if (std::find(aMarked.begin(), aMarked.end(), pVehicle) == aMarked.end())
        {
            aMarked.push_back(pVehicle);
            MissionHud::MarkVehicle(id++, pVehicle, true);
        }
    }
}
