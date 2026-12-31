#include "stdafx.h"
#include "CChaosCrew.h"
#include "CChaosActions.h"
#include "CChaosActors.h"
#include "CChaosTools.h"
#include "CModLog.h"

using namespace ChaosTools;

static constexpr uint32_t FAN_LIFETIME_MS = 150000;
static constexpr uint32_t GIRLS_LIFETIME_MS = 45000;
static constexpr uint32_t ORDER_MS = 1500;
static constexpr int GIRL_COUNT = 13;
static constexpr float FAR_AWAY = 160.0f;

struct SFan
{
    int ped = 0;  // handle
    bool isFriend = true;
    uint32_t createdAt = 0;
    uint32_t orderedAt = 0;
    int order = 0;
};

enum eCrewOrder
{
    ORDER_NONE,
    ORDER_FOLLOW,
    ORDER_GET_IN,
    ORDER_GET_OUT,
    ORDER_ATTACK,
};

static SFan fan;
static std::vector<int> aGirls;
static int nGirlsLeft = 0;
static uint32_t nGirlsAt = 0;
static uint32_t nNextGirlAt = 0;
static uint32_t nGirlsOrderedAt = 0;

static CPed* FindPerson(int handle)
{
    CPed* pPed = handle != 0 ? CPools::GetPed(handle) : nullptr;
    return IsRandomPed(pPed) ? pPed : nullptr;
}

static CPed* CreatePerson(int model, bool isWoman, float from, float to)
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || IsSwimming(pPlayer) || !LoadModel(model))
    {
        return nullptr;
    }
    const CVector position = pPlayer->GetPosition();
    for (int i = 0; i < 8; i++)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(from, to);
        const CVector ground = GetGround(CVector(position.x + cosf(angle) * distance, position.y + sinf(angle) * distance, position.z - 20.0f));
        if (fabsf(ground.z + 1.0f - position.z) > 4.0f)
        {
            continue;
        }
        return CPopulation::AddPed(isWoman ? PED_TYPE_CIVFEMALE : PED_TYPE_CIVMALE, model, CVector(ground.x, ground.y, ground.z + 1.0f), false);
    }
    return nullptr;
}

static void SendAway(int handle)
{
    CPed* pPed = FindPerson(handle);
    if (pPed && !IsInVehicle(pPed))
    {
        Command<Commands::REMOVE_ALL_CHAR_WEAPONS>(handle);
        Command<Commands::CLEAR_CHAR_TASKS>(handle);
        Command<Commands::TASK_WANDER_STANDARD>(handle);
    }
    else if (pPed)
    {
        Command<Commands::TASK_LEAVE_ANY_CAR>(handle);
    }
}

bool CChaosCrew::SendFan(bool isFriend)
{
    static constexpr int aModels[] = {60, 101, 170, 188, 240};  // young men with ordinary clothes
    SendAway(fan.ped);
    fan = SFan();
    CPed* pPed = CreatePerson(aModels[rand() % std::size(aModels)], false, 9.0f, 15.0f);
    if (!pPed)
    {
        return false;
    }
    fan.ped = CPools::GetPedRef(pPed);
    fan.isFriend = isFriend;
    fan.createdAt = GetTickCount();
    pPed->m_fMaxHealth = pPed->m_fHealth = 200.0f;
    GiveWeapon(pPed, WEAPON_BASEBALLBAT, 1);
    CChaosActors::Cast(pPed, ChaosShared::ACTOR_FAN);
    CModLog::Note("caos: llego el fan");
    return true;
}

void CChaosCrew::SendGirls()
{
    nGirlsLeft = GIRL_COUNT;
    nGirlsAt = std::max<uint32_t>(GetTickCount(), 1);
    nNextGirlAt = GetTickCount();
}

static void Order(int order, int target = 0)
{
    // the same one is repeated only from time to time, it would begin again
    if (order == fan.order && GetTickCount() - fan.orderedAt < (order == ORDER_FOLLOW ? 2500u : 6000u))
    {
        return;
    }
    if (GetTickCount() - fan.orderedAt < ORDER_MS)
    {
        return;
    }
    fan.order = order;
    fan.orderedAt = GetTickCount();
    CPlayerPed* pPlayer = GetPlayer();
    const int player = CPools::GetPedRef(pPlayer);
    switch (order)
    {
        case ORDER_FOLLOW:
            Command<Commands::TASK_GOTO_CHAR>(fan.ped, player, 12000, 2.2f);
            break;
        case ORDER_GET_IN:
            Command<Commands::TASK_ENTER_CAR_AS_PASSENGER>(fan.ped, target, 9000, -1);
            break;
        case ORDER_GET_OUT:
            Command<Commands::TASK_LEAVE_ANY_CAR>(fan.ped);
            break;
        case ORDER_ATTACK:
            Command<Commands::TASK_KILL_CHAR_ON_FOOT>(fan.ped, target);
            break;
        default:
            break;
    }
}

// whoever has just hurt the player
static CPed* FindEnemy(CPlayerPed* pPlayer)
{
    CEntity* pEntity = pPlayer->m_pLastEntityDamage;
    if (!pEntity || pEntity->m_nType != ENTITY_TYPE_PED || pEntity == pPlayer)
    {
        return nullptr;
    }
    CPed* pPed = static_cast<CPed*>(pEntity);
    const bool isReal = CPools::ms_pPedPool->IsObjectValid(pPed) && pPed->m_matrix && pPed->IsAlive();
    return isReal && GetDistance(pPed->GetPosition(), pPlayer->GetPosition()) < 35.0f ? pPed : nullptr;
}

static void ProcessFan()
{
    if (fan.ped == 0)
    {
        return;
    }
    CPed* pPed = FindPerson(fan.ped);
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPed)
    {
        fan = SFan();
        return;
    }
    if (!pPlayer)
    {
        if (fan.isFriend)
        {
            // he had said it
            CChaosActions::Explode(pPed->GetPosition());
        }
        SendAway(fan.ped);
        fan = SFan();
        return;
    }
    const float away = GetDistance(pPed->GetPosition(), pPlayer->GetPosition());
    if (GetTickCount() - fan.createdAt > FAN_LIFETIME_MS || (away > FAR_AWAY && !IsInVehicle(pPed)))
    {
        SendAway(fan.ped);
        fan = SFan();
        return;
    }
    if (!fan.isFriend)
    {
        Order(ORDER_ATTACK, CPools::GetPedRef(pPlayer));
        return;
    }
    if (IsInVehicle(pPlayer))
    {
        CVehicle* pVehicle = pPlayer->m_pVehicle;
        if (IsInVehicle(pPed))
        {
            if (pPed->m_pVehicle != pVehicle)
            {
                Order(ORDER_GET_OUT);
            }
        }
        else if (away < 28.0f && pVehicle->m_nMaxPassengers > pVehicle->m_nNumPassengers)
        {
            Order(ORDER_GET_IN, CPools::GetVehicleRef(pVehicle));
        }
        else
        {
            Order(ORDER_FOLLOW);
        }
        return;
    }
    if (IsInVehicle(pPed))
    {
        Order(ORDER_GET_OUT);
        return;
    }
    CPed* pEnemy = FindEnemy(pPlayer);
    if (pEnemy && pEnemy != pPed)
    {
        Order(ORDER_ATTACK, CPools::GetPedRef(pEnemy));
    }
    else if (away > 4.0f)
    {
        Order(ORDER_FOLLOW);
    }
}

static void ProcessGirls()
{
    static constexpr int aModels[] = {63, 64, 75, 85, 152, 207, 237, 238, 243, 245};
    static constexpr int aToys[] = {WEAPON_DILDO1, WEAPON_DILDO2, WEAPON_VIBE1, WEAPON_VIBE2};
    if (nGirlsAt == 0)
    {
        return;
    }
    const uint32_t now = GetTickCount();
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || now - nGirlsAt > GIRLS_LIFETIME_MS)
    {
        for (int handle : aGirls)
        {
            SendAway(handle);
        }
        aGirls.clear();
        nGirlsLeft = 0;
        nGirlsAt = 0;
        return;
    }
    if (nGirlsLeft > 0 && static_cast<int32_t>(now - nNextGirlAt) >= 0)
    {
        nGirlsLeft--;
        nNextGirlAt = now + 260;
        if (CPed* pPed = CreatePerson(aModels[rand() % std::size(aModels)], true, 11.0f, 20.0f))
        {
            GiveWeapon(pPed, aToys[rand() % std::size(aToys)], 1);
            MakeFearless(pPed);
            aGirls.push_back(CPools::GetPedRef(pPed));
            nGirlsOrderedAt = 0;
        }
    }
    if (now - nGirlsOrderedAt < 2500)
    {
        return;
    }
    nGirlsOrderedAt = now;
    for (size_t i = 0; i < aGirls.size();)
    {
        CPed* pPed = FindPerson(aGirls[i]);
        if (!pPed)
        {
            aGirls.erase(aGirls.begin() + i);
            continue;
        }
        if (!IsInVehicle(pPed) && !pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT))
        {
            Command<Commands::TASK_KILL_CHAR_ON_FOOT>(aGirls[i], CPools::GetPedRef(pPlayer));
        }
        i++;
    }
}

void CChaosCrew::Process()
{
    ProcessFan();
    ProcessGirls();
}

void CChaosCrew::Reset()
{
    SendAway(fan.ped);
    fan = SFan();
    for (int handle : aGirls)
    {
        SendAway(handle);
    }
    aGirls.clear();
    nGirlsLeft = 0;
    nGirlsAt = 0;
}
