#include "stdafx.h"
#include "CErrandCrew.h"
#include "CChaosActors.h"
#include "CChaosTools.h"
#include "CErrandPlaces.h"
#include "CErrandVoices.h"
#include "CMissionHud.h"
#include "CModLog.h"
#include "CSceneTools.h"

using namespace ChaosTools;
using namespace ErrandShared;
using ErrandPlaces::aPlaces;

static constexpr int NOWHERE = -1;  // he follows the player, the server doesn't know him
static constexpr int MAX_OWN = 5;
static constexpr int MAX_OWN_DEAD = 6;
static constexpr int MAX_HAUNTING = 3;
static constexpr uint32_t CLAIM_MS = 700;
static constexpr uint32_t BIRTH_MS = 220;
static constexpr uint32_t WATCH_MS = 250;
static constexpr uint32_t THIEF_MS = 70000;
static constexpr uint32_t HAVE_MS = 5000;
static constexpr uint32_t STILL_MS = 4500;   // whoever doesn't move for that long, and has nobody next to him, isn't well
static constexpr uint32_t DYING_MS = 1200;
static constexpr float COME_DISTANCE = 85.0f;
static constexpr float FAR_AWAY = 170.0f;
static constexpr float CATCH_DISTANCE = 1.5f;

enum eKind
{
    KIND_PRIEST,
    KIND_HELPER,
    KIND_HIPPIE,
    KIND_GUARD,
    KIND_SOY,
    KIND_DEAD,
    KIND_COUNT
};

struct SKind
{
    int aModels[5];
    int aWeapons[3];  // one after another
    float health;
    int accuracy;
    float sight;  // how far he sees the players from
};

static constexpr SKind aKinds[KIND_COUNT] = {
    {{68, 68, 68, 68, 68}, {WEAPON_CANE, WEAPON_CANE, WEAPON_CANE}, 170.0f, 10, 60.0f},
    {{58, 14, 236, 95, 58}, {WEAPON_SHOVEL, WEAPON_UNARMED, WEAPON_CANE}, 90.0f, 10, 60.0f},
    {{72, 73, 72, 73, 73}, {WEAPON_FLOWERS, WEAPON_FLOWERS, WEAPON_UNARMED}, 80.0f, 10, 60.0f},
    {{71, 253, 71, 253, 71}, {WEAPON_NIGHTSTICK, WEAPON_NIGHTSTICK, WEAPON_NIGHTSTICK}, 120.0f, 20, 0.0f},
    {{96, 97, 154, 96, 97}, {WEAPON_SHOVEL, WEAPON_BASEBALLBAT, WEAPON_SAWNOFF}, 110.0f, 14, 32.0f},
    {{77, 78, 137, 230, 212}, {WEAPON_UNARMED, WEAPON_UNARMED, WEAPON_UNARMED}, 130.0f, 10, 130.0f},
};

struct SMember
{
    int handle = 0;
    int place = NOWHERE;
    int kind = KIND_DEAD;
    int index = 0;
    uint32_t bornAt = 0;
    uint32_t orderedAt = 0;
    float health = 0.0f;
    bool isAngry = false;
    bool isThief = false;
    uint32_t stoleAt = 0;
    CVector anchor = CVector(0.0f, 0.0f, 0.0f);  // where he has been since `anchoredAt`
    uint32_t anchoredAt = 0;
    int pushes = 0;
    uint32_t emptyAt = 0;  // he has no health, but he hasn't fallen yet
};

struct SComing
{
    int place = NOWHERE;
    int index = 0;
    int tries = 0;
};

static std::vector<SMember> aMembers;
static std::vector<SComing> aComing;
static uint32_t aClaimedAt[PLACE_COUNT]{};
static uint32_t nBornAt = 0;
static uint32_t nWatchedAt = 0;
static bool bWasRecovered = false;  // the bag, they don't try it again

static void Tell(int event, int place, int value)
{
    Packets::Errand::ErrandEvent packet{};
    packet.event = event;
    packet.place = place;
    packet.value = std::clamp(value, 0, MAX_VALUE);
    GetPacketFactory().Send(packet);
}

static int GetKind(int place, int index)
{
    switch (place)
    {
        case SITE_BARRANCAS:
            return index == 0 ? KIND_PRIEST : KIND_HELPER;
        case SITE_SAN_FIERRO:
            return KIND_HIPPIE;
        case SITE_VINEWOOD:
            return KIND_GUARD;
        case SITE_PALOMINO:
            return KIND_SOY;
        default:
            return KIND_DEAD;
    }
}

int CErrandCrew::GetOwnCount(int place)
{
    return static_cast<int>(std::count_if(aMembers.begin(), aMembers.end(), [place](const SMember& member) { return member.place == place; }) +
                            std::count_if(aComing.begin(), aComing.end(), [place](const SComing& coming) { return coming.place == place; }));
}

void CErrandCrew::HandlePacket(const Packets::Errand::ErrandGrant& packet)
{
    for (int i = 0; i < packet.count; i++)
    {
        aComing.push_back({packet.place, packet.first + i, 0});
    }
}

void CErrandCrew::Haunt(CPlayerPed*)
{
    if (GetOwnCount(NOWHERE) < MAX_HAUNTING)
    {
        aComing.push_back({NOWHERE, rand() % 256, 0});
    }
}

// Where he comes out: on the ground, not in front of somebody's nose and not behind a wall

static bool IsGoodSpot(const CVector& from, CVector& spot, float maxStep)
{
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(spot.x, spot.y, from.z + 3.0f, &isFound, nullptr);
    if (!isFound || std::abs(ground - from.z) > maxStep || FindNearestPlayer(CVector(spot.x, spot.y, ground + 1.0f), 4.0f))
    {
        return false;
    }
    spot.z = ground;
    return CWorld::GetIsLineOfSightClear(CVector(from.x, from.y, from.z + 1.4f), CVector(spot.x, spot.y, spot.z + 1.2f), true, false, false, false, false,
        false, false);
}

static bool FindSpot(const SComing& coming, CVector& spot)
{
    if (coming.place == NOWHERE)
    {
        CPlayerPed* pPlayer = GetPlayer();
        if (!pPlayer || IsSwimming(pPlayer))
        {
            return false;
        }
        const CVector from = SceneTools::FindFloor(pPlayer->GetPosition() - CVector(0.0f, 0.0f, 1.0f));
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(13.0f, 24.0f);
        spot = from + CVector(std::cos(angle) * distance, std::sin(angle) * distance, 0.0f);
        return IsGoodSpot(from, spot, 3.0f);
    }
    const SErrandPlace& place = aPlaces[coming.place];
    if (coming.tries < 3)
    {
        spot = place.aSpots[(coming.index + coming.tries) % std::size(place.aSpots)];
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = coming.place == SITE_FIGHT ? GetRandom(0.6f, 2.2f) : GetRandom(0.0f, 1.2f);
        spot.x += std::cos(angle) * distance;
        spot.y += std::sin(angle) * distance;
        CVector from = SceneTools::FindFloor(spot);
        return IsGoodSpot(from, spot, 1.5f);
    }
    const CVector from = SceneTools::FindFloor(place.grave);
    const float angle = GetRandom(0.0f, 6.28f);
    const float distance = GetRandom(7.0f, 18.0f);
    spot = from + CVector(std::cos(angle) * distance, std::sin(angle) * distance, 0.0f);
    return IsGoodSpot(from, spot, 3.0f);
}

// he gets up from the ground
static void Rise(SMember& member)
{
    Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(member.handle, "getup_front", "PED", 1000.0f, false, false, false, false, -1);
    member.orderedAt = GetTickCount() + 600;
}

static void Face(CPed* pPed, const CVector& place)
{
    const CVector way = place - pPed->GetPosition();
    pPed->m_fCurrentRotation = pPed->m_fAimingRotation = std::atan2(-way.x, way.y);
    pPed->SetHeading(pPed->m_fCurrentRotation);
}

static bool Bear(const SComing& coming)
{
    const int kind = GetKind(coming.place, coming.index);
    const SKind& info = aKinds[kind];
    const int model = info.aModels[coming.index % std::size(info.aModels)];
    CVector spot;
    if (static_cast<int>(CPools::ms_pPedPool->GetNoOfFreeSpaces()) < 12 || !LoadModel(model) || !FindSpot(coming, spot))
    {
        return false;
    }
    CPed* pPed = CPopulation::AddPed(PED_TYPE_CIVMALE, model, spot + CVector(0.0f, 0.0f, 1.0f), false);
    if (!pPed)
    {
        return false;
    }
    SMember member;
    member.handle = CPools::GetPedRef(pPed);
    member.place = coming.place;
    member.kind = kind;
    member.index = coming.index;
    member.bornAt = GetTickCount();
    member.health = info.health;
    pPed->m_nCreatedBy = 2;  // the game doesn't throw him away by itself
    pPed->m_fMaxHealth = pPed->m_fHealth = info.health;
    pPed->m_nWeaponAccuracy = static_cast<unsigned char>(info.accuracy);
    const int weapon = info.aWeapons[coming.index % std::size(info.aWeapons)];
    if (weapon != WEAPON_UNARMED)
    {
        GiveWeapon(pPed, weapon, weapon == WEAPON_SAWNOFF ? 40 : 1);
    }
    Command<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(member.handle, kind != KIND_DEAD);
    Command<Commands::SET_CHAR_CANT_BE_DRAGGED_OUT>(member.handle, true);
    if (CPlayerPed* pPlayer = FindNearestPlayer(spot, 100.0f))
    {
        Face(pPed, pPlayer->GetPosition());
    }
    MakeFearless(pPed);
    static constexpr int aRoles[KIND_COUNT] = {ChaosShared::ACTOR_PRIEST, ChaosShared::ACTOR_PRIEST, ChaosShared::ACTOR_HIPPIE, ChaosShared::ACTOR_GUARD,
        ChaosShared::ACTOR_SOY, ChaosShared::ACTOR_DEAD};
    CChaosActors::Cast(pPed, aRoles[kind], kind == KIND_DEAD ? coming.index % 4 : kind == KIND_HELPER ? 1 : 0);
    if (kind == KIND_DEAD)
    {
        Rise(member);
    }
    aMembers.push_back(member);
    return true;
}

static void ProcessBirths()
{
    const uint32_t now = GetTickCount();
    if (aComing.empty() || now - nBornAt < BIRTH_MS)
    {
        return;
    }
    nBornAt = now;
    SComing coming = aComing.front();
    aComing.erase(aComing.begin());
    if (Bear(coming))
    {
        return;
    }
    if (++coming.tries < 14)
    {
        aComing.push_back(coming);
    }
    else if (coming.place != NOWHERE)
    {
        Tell(EVENT_RELEASE, coming.place, 1);
    }
}

// What they do

static void Attack(SMember& member, CPlayerPed* pTarget)
{ Command<Commands::TASK_KILL_CHAR_ON_FOOT>(member.handle, CPools::GetPedRef(pTarget)); }

static bool IsAttacking(CPed* pPed)
{ return pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT) != nullptr; }

static void Steal(SMember& member, CPed* pPed, CPlayerPed* pTarget)
{
    member.isThief = true;
    member.stoleAt = GetTickCount();
    Tell(EVENT_STOLEN, member.place, 0);
    CChaosActors::Cast(pPed, ChaosShared::ACTOR_THIEF);
    Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(member.handle);
    Command<Commands::CLEAR_CHAR_TASKS>(member.handle);
    Command<Commands::TASK_SMART_FLEE_CHAR>(member.handle, CPools::GetPedRef(pTarget), 200.0f, 60000);
}

static void DropBag(SMember& member, CPed* pPed)
{
    member.isThief = false;
    bWasRecovered = true;
    Tell(EVENT_RECOVERED, member.place, 0);
    if (pPed && pPed->IsAlive())
    {
        CChaosActors::Cast(pPed, ChaosShared::ACTOR_HIPPIE);
        Command<Commands::TASK_FALL_AND_GET_UP>(member.handle, false, 2500);
    }
}

static void OrderHippie(SMember& member, CPed* pPed, CPlayerPed* pTarget, const Packets::Errand::ErrandState& state)
{
    const bool isFree = !state.aPlaces[member.place].isStolen && !bWasRecovered;
    if (member.isThief)
    {
        if (CPlayerPed* pNearest = FindNearestPlayer(pPed->GetPosition(), 60.0f))
        {
            Command<Commands::TASK_SMART_FLEE_CHAR>(member.handle, CPools::GetPedRef(pNearest), 200.0f, 60000);
        }
    }
    else if (isFree)
    {
        Command<Commands::TASK_GOTO_CHAR>(member.handle, CPools::GetPedRef(pTarget), 8000, 0.9f);
    }
    else if (!IsAttacking(pPed))
    {
        Attack(member, pTarget);
    }
}

static void OrderGuard(SMember& member, CPed* pPed)
{
    const CVector position = pPed->GetPosition();
    if (member.isAngry)
    {
        CPlayerPed* pTarget = FindNearestPlayer(position, 45.0f);
        if (pTarget && !IsAttacking(pPed))
        {
            Attack(member, pTarget);
        }
        return;
    }
    // his round
    const SErrandPlace& place = aPlaces[member.place];
    const CVector& to = place.aSpots[rand() % std::size(place.aSpots)];
    Command<Commands::TASK_GO_STRAIGHT_TO_COORD>(member.handle, to.x, to.y, to.z, 4, 20000);
}

static void Order(SMember& member, CPed* pPed, const Packets::Errand::ErrandState& state)
{
    const uint32_t now = GetTickCount();
    const uint32_t pause = member.kind == KIND_GUARD && !member.isAngry ? 14000 : member.kind == KIND_HIPPIE ? 1500 : 2600;
    if (static_cast<int32_t>(now - member.orderedAt) < static_cast<int32_t>(pause))
    {
        return;
    }
    member.orderedAt = now;
    if (member.kind == KIND_GUARD)
    {
        OrderGuard(member, pPed);
        return;
    }
    CPlayerPed* pTarget = FindNearestPlayer(pPed->GetPosition(), member.isAngry ? 130.0f : aKinds[member.kind].sight);
    if (!pTarget)
    {
        return;
    }
    if (!member.isAngry)
    {
        member.isAngry = true;
        if (member.kind == KIND_SOY)
        {
            // all of them at the same time
            for (SMember& other : aMembers)
            {
                other.isAngry = other.isAngry || other.kind == KIND_SOY;
            }
        }
    }
    if (member.kind == KIND_HIPPIE)
    {
        OrderHippie(member, pPed, pTarget, state);
    }
    else if (!IsAttacking(pPed))
    {
        Attack(member, pTarget);
    }
}

// Whoever burns them with a flamethrower. The fire of the others isn't always seen here, so it is looked at where they aim
static void Fry(SMember& member, CPed* pPed)
{
    static constexpr float REACH = 8.5f;
    static constexpr float DAMAGE = 55.0f;  // in a second
    for (const auto& player : GetPlayers())
    {
        CPlayerPed* pPlayer = player.second;
        const CWeapon& weapon = pPlayer->GetWeapon();
        if (weapon.m_eWeaponType != WEAPON_FTHROWER || weapon.m_nState != WEAPONSTATE_FIRING || IsInVehicle(pPlayer))
        {
            continue;
        }
        CVector way = pPed->GetPosition() - pPlayer->GetPosition();
        const float distance = way.Magnitude();
        const CVector ahead(-std::sin(pPlayer->m_fCurrentRotation), std::cos(pPlayer->m_fCurrentRotation), 0.0f);
        if (distance < REACH && (distance < 1.2f || (way.x * ahead.x + way.y * ahead.y) / distance > 0.86f))
        {
            Command<Commands::DAMAGE_CHAR>(member.handle, static_cast<int>(DAMAGE * WATCH_MS / 1000.0f), true);
            return;
        }
    }
}

// Behind a wall, or with something else in his head

static void Anchor(SMember& member, const CVector& position)
{
    member.anchor = position;
    member.anchoredAt = GetTickCount();
}

// under the ground and out again, next to somebody
static bool ComeCloser(SMember& member, CPed* pPed, CPlayerPed* pTarget)
{
    const CVector from = SceneTools::FindFloor(pTarget->GetPosition() - CVector(0.0f, 0.0f, 1.0f));
    for (int i = 0; i < 8; i++)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(7.0f, 14.0f);
        CVector spot = from + CVector(std::cos(angle) * distance, std::sin(angle) * distance, 0.0f);
        if (IsGoodSpot(from, spot, 3.0f))
        {
            pPed->Teleport(spot + CVector(0.0f, 0.0f, 1.0f), false);
            Face(pPed, pTarget->GetPosition());
            pPed->UpdateRwMatrix();
            Rise(member);
            return true;
        }
    }
    return false;
}

static void ProcessStill(SMember& member, CPed* pPed)
{
    const CVector position = pPed->GetPosition();
    CPlayerPed* pTarget = FindNearestPlayer(position, 130.0f);
    if (!member.isAngry || member.isThief || member.kind == KIND_HIPPIE || !pTarget)
    {
        Anchor(member, position);
        return;
    }
    CVector way = pTarget->GetPosition() - position;
    const bool isNextToHim = way.Magnitude() < 3.0f && std::abs(way.z) < 1.6f;
    if (member.anchoredAt == 0 || isNextToHim || GetDistance(position, member.anchor) > 1.5f)
    {
        Anchor(member, position);
        member.pushes = isNextToHim ? 0 : member.pushes;
        return;
    }
    if (GetTickCount() - member.anchoredAt < STILL_MS)
    {
        return;
    }
    Anchor(member, position);
    member.pushes++;
    CTask* pTask = pPed->m_pIntelligence->m_TaskMgr.GetActiveTask();
    CModLog::Note("milanesas: quieto %d, tarea %d, vez %d", member.kind, pTask ? static_cast<int>(pTask->GetTaskType()) : -1, member.pushes);
    Command<Commands::CLEAR_CHAR_TASKS>(member.handle);
    if (member.pushes >= 2 && member.kind == KIND_DEAD && ComeCloser(member, pPed, pTarget))
    {
        Anchor(member, pPed->GetPosition());
        member.pushes = 0;
        return;
    }
    Attack(member, pTarget);
    member.orderedAt = GetTickCount();
}

// The game can forget that somebody has to fall. True - he has been waited for long enough
static bool ProcessEmpty(SMember& member, const CPed* pPed)
{
    const uint32_t now = GetTickCount();
    if (pPed->m_fHealth >= 1.0f)
    {
        member.emptyAt = 0;
        return false;
    }
    if (member.emptyAt == 0)
    {
        member.emptyAt = std::max<uint32_t>(now, 1);
    }
    else if (now - member.emptyAt > DYING_MS * 2)
    {
        return true;
    }
    else if (now - member.emptyAt > DYING_MS)
    {
        Command<Commands::CLEAR_CHAR_TASKS_IMMEDIATELY>(member.handle);
        Command<Commands::TASK_DIE>(member.handle);
    }
    return false;
}

// false - he isn't there any more, and it has already been told
static bool Watch(SMember& member, const Packets::Errand::ErrandState& state)
{
    CPed* pPed = CPools::GetPed(member.handle);
    const bool isCounted = member.place != NOWHERE;
    if (!pPed || !pPed->m_matrix || !pPed->m_pIntelligence)
    {
        if (isCounted)
        {
            Tell(EVENT_RELEASE, member.place, 1);
        }
        return false;
    }
    if (!pPed->IsAlive())
    {
        if (member.isThief)
        {
            DropBag(member, pPed);
        }
        pPed->m_nCreatedBy = 1;  // the game can take him away now
        if (isCounted)
        {
            Tell(EVENT_KILLED, member.place, 1);
        }
        return false;
    }
    if (ProcessEmpty(member, pPed))
    {
        CModLog::Note("milanesas: no se caia, tipo %d", member.kind);
        if (member.isThief)
        {
            DropBag(member, nullptr);
        }
        Command<Commands::DELETE_CHAR>(member.handle);
        if (isCounted)
        {
            Tell(EVENT_KILLED, member.place, 1);
        }
        return false;
    }
    const CVector position = pPed->GetPosition();
    CPlayerPed* pMe = GetPlayer();
    const bool isLost = pPed->m_nPhysicalFlags.bSubmergedInWater || (isCounted && position.z < aPlaces[member.place].centre.z - 40.0f);
    if (isLost || !pMe || GetDistance(pMe->GetPosition(), position) > FAR_AWAY)
    {
        if (member.isThief)
        {
            DropBag(member, nullptr);
        }
        Command<Commands::DELETE_CHAR>(member.handle);
        if (isCounted)
        {
            Tell(EVENT_RELEASE, member.place, 1);
        }
        return false;
    }
    if (pPed->m_fHealth < member.health - 0.5f)
    {
        member.isAngry = true;
        member.health = pPed->m_fHealth;
    }
    if (member.kind == KIND_DEAD)
    {
        Fry(member, pPed);
    }
    if (member.kind == KIND_HIPPIE)
    {
        CPlayerPed* pNearest = FindNearestPlayer(position, CATCH_DISTANCE);
        if (member.isThief && (GetTickCount() - member.stoleAt > THIEF_MS || (pNearest && GetTickCount() - member.stoleAt > 2500)))
        {
            DropBag(member, pPed);
        }
        else if (!member.isThief && pNearest && !IsInVehicle(pNearest) && !state.aPlaces[member.place].isStolen && !bWasRecovered &&
                 std::none_of(aMembers.begin(), aMembers.end(), [](const SMember& other) { return other.isThief; }))
        {
            Steal(member, pPed, pNearest);
        }
    }
    if (member.emptyAt == 0)
    {
        ProcessStill(member, pPed);
        Order(member, pPed, state);
    }
    return true;
}

// It is over for them
static void Dismiss(const SMember& member)
{
    CPed* pPed = CPools::GetPed(member.handle);
    if (!pPed || !pPed->m_matrix || !pPed->m_pIntelligence || !pPed->IsAlive())
    {
        return;
    }
    if (member.kind == KIND_DEAD)
    {
        Command<Commands::DELETE_CHAR>(member.handle);
        return;
    }
    pPed->m_nCreatedBy = 1;  // like anybody in the street, the game deletes him when nobody sees him
    Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(member.handle);
    Command<Commands::CLEAR_CHAR_TASKS>(member.handle);
    Command<Commands::TASK_WANDER_STANDARD>(member.handle);
}

static bool IsOpen(const Packets::Errand::ErrandState& state, int place)
{
    if (place == NOWHERE)
    {
        return state.stage == STAGE_CURSED;
    }
    return place == SITE_FIGHT ? state.stage == STAGE_FIGHT : state.stage == STAGE_DELIVER && !(state.done & 1 << place);
}

// The server counts them, and waits until all of them have been killed
static void TellWhatIHave(const Packets::Errand::ErrandState& state)
{
    static uint32_t nToldAt = 0;
    if (GetTickCount() - nToldAt < HAVE_MS)
    {
        return;
    }
    nToldAt = GetTickCount();
    for (int place = 0; place < PLACE_COUNT; place++)
    {
        if (state.aPlaces[place].alive > 0 && IsOpen(state, place))
        {
            Tell(EVENT_HAVE, place, CErrandCrew::GetOwnCount(place));
        }
    }
}

void CErrandCrew::Process(const Packets::Errand::ErrandState& state, bool mayCome)
{
    const uint32_t now = GetTickCount();
    for (size_t i = 0; i < aComing.size();)
    {
        i = IsOpen(state, aComing[i].place) ? i + 1 : (aComing.erase(aComing.begin() + i), i);
    }
    for (size_t i = 0; i < aMembers.size();)
    {
        if (IsOpen(state, aMembers[i].place))
        {
            i++;
            continue;
        }
        Dismiss(aMembers[i]);
        aMembers.erase(aMembers.begin() + i);
    }
    if (state.stage != STAGE_DELIVER)
    {
        bWasRecovered = false;
    }
    if (now - nWatchedAt >= WATCH_MS)
    {
        nWatchedAt = now;
        for (size_t i = 0; i < aMembers.size();)
        {
            i = Watch(aMembers[i], state) ? i + 1 : (aMembers.erase(aMembers.begin() + i), i);
        }
    }
    TellWhatIHave(state);

    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        // the others can have them
        for (const SComing& coming : aComing)
        {
            if (coming.place != NOWHERE)
            {
                Tell(EVENT_RELEASE, coming.place, 1);
            }
        }
        aComing.clear();
        return;
    }
    if (!mayCome || CGame::currArea != 0)
    {
        return;
    }
    ProcessBirths();
    for (int place = 0; place < PLACE_COUNT; place++)
    {
        const int waiting = state.aPlaces[place].waiting;
        const int limit = place == SITE_FIGHT ? MAX_OWN_DEAD : MAX_OWN;
        const int own = GetOwnCount(place);
        if (waiting <= 0 || own >= limit || !IsOpen(state, place) || now - aClaimedAt[place] < CLAIM_MS ||
            GetDistance(pPlayer->GetPosition(), aPlaces[place].centre) > COME_DISTANCE)
        {
            continue;
        }
        aClaimedAt[place] = now;
        Tell(EVENT_CLAIM, place, std::min({waiting, limit - own, 3}));  // the others want some of them too
    }
}

bool CErrandCrew::IsWatched(const CVector& place, float maxDistance)
{
    for (CPed* pPed : CChaosActors::FindAll(ChaosShared::ACTOR_GUARD))
    {
        const CVector position = pPed->GetPosition();
        if (GetDistance(position, place) < maxDistance &&
            CWorld::GetIsLineOfSightClear(position + CVector(0.0f, 0.0f, 0.7f), place + CVector(0.0f, 0.0f, 0.7f), true, false, false, false, false, false, false))
        {
            return true;
        }
    }
    return false;
}

void CErrandCrew::CallGuards(CPlayerPed*)
{
    for (SMember& member : aMembers)
    {
        if (member.kind == KIND_GUARD && !member.isAngry)
        {
            member.isAngry = true;
            member.orderedAt = 0;
        }
    }
}

float CErrandCrew::ChangeDamage(const CPed* pPed, float amount, int weapon)
{
    const auto it = std::find_if(aMembers.begin(), aMembers.end(), [pPed](const SMember& member) { return CPools::GetPed(member.handle) == pPed; });
    if (!pPed || it == aMembers.end() || it->kind != KIND_DEAD)
    {
        return amount;
    }
    if (weapon == WEAPON_FTHROWER || weapon == WEAPON_MOLOTOV)
    {
        return amount * 1.7f;
    }
    if (weapon <= WEAPON_CANE)
    {
        return amount * 0.5f;
    }
    // the bullets go through them: it takes more than a magazine for each one of them. They have to be fried
    static constexpr float BULLET = 0.09f;
    static constexpr float MAX_BULLET = 3.5f;
    static constexpr int EXPLOSION = 51;
    const bool isExplosion = weapon == WEAPON_GRENADE || weapon == WEAPON_RLAUNCHER || weapon == WEAPON_RLAUNCHER_HS || weapon == WEAPON_SATCHEL_CHARGE ||
                             weapon == EXPLOSION;
    if (weapon > EXPLOSION)
    {
        return amount;
    }
    return isExplosion ? amount * 0.5f : std::min(amount * BULLET, MAX_BULLET);
}

void CErrandCrew::Reset(bool isTold)
{
    for (const SMember& member : aMembers)
    {
        if (isTold && member.place != NOWHERE)
        {
            Tell(EVENT_RELEASE, member.place, 1);
        }
        Dismiss(member);
    }
    aMembers.clear();
    aComing.clear();
    bWasRecovered = false;
}

void CErrandCrew::Forget()
{
    for (const SMember& member : aMembers)
    {
        if (member.place != NOWHERE)
        {
            Tell(EVENT_RELEASE, member.place, 1);
        }
    }
    aMembers.clear();
    aComing.clear();
}

void CErrandCrew::DrawMarks()
{
    struct SRole
    {
        int actor;
        float distance;  // the ones who haven't seen them yet aren't marked
    };
    static constexpr SRole aRoles[] = {{ChaosShared::ACTOR_DEAD, 90.0f}, {ChaosShared::ACTOR_PRIEST, 60.0f}, {ChaosShared::ACTOR_SOY, 38.0f},
        {ChaosShared::ACTOR_HIPPIE, 60.0f}, {ChaosShared::ACTOR_THIEF, 200.0f}};
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return;
    }
    int id = 1;  // 0 is of the mountain
    for (const SRole& role : aRoles)
    {
        for (CPed* pPed : CChaosActors::FindAll(role.actor))
        {
            if (id < 20 && GetDistance(pPed->GetPosition(), pPlayer->GetPosition()) < role.distance)
            {
                MissionHud::MarkEnemy(id++, pPed);
            }
        }
    }
}
