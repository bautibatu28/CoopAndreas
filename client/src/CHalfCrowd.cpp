#include "stdafx.h"
#include "CHalfCrowd.h"
#include "CHalfLife.h"
#include <AnimBlendFrameData.h>

using SpiderWalk::SVec;

static constexpr uint32_t SEND_MS = 90;
static constexpr float GRAVITY = 20.3f;     // m/s2, in that game
static constexpr uint32_t GONE_MS = 1500;  // nothing has come from him

// the parents of the bones of every pedestrian: the movements of the game need the same ones
static constexpr std::pair<int, int> aParents[] = {{0, -1}, {1, 0}, {2, 1}, {3, 2}, {4, 3}, {5, 4}, {8, 5}, {6, 5}, {7, 5}, {31, 4}, {32, 31},
    {33, 32}, {34, 33}, {35, 34}, {36, 35}, {21, 4}, {22, 21}, {23, 22}, {24, 23}, {25, 24}, {26, 25}, {302, 3}, {301, 3}, {201, 2}, {41, 1},
    {42, 41}, {43, 42}, {44, 43}, {51, 1}, {52, 51}, {53, 52}, {54, 53}};

struct SHalfMember
{
    playerid_t player{};
    bool isMine = false;
    uint32_t heardAt = 0;
    bool isNew = true;
    CHalfBody body;
    CHalfBody::SState state;
    int shots = 0;
    int ammo = 0;
    int weapon = 0;
    float health = 0.0f;
};
static std::vector<SHalfMember> aMembers;
static uint32_t nSentAt = 0;
static int nSentFlags = -1;
static int nShots = 0;

static CPlayerPed* GetPed(const SHalfMember& member)
{
    if (member.isMine)
    {
        return FindPlayerPed(0);
    }
    CNetworkPlayer* pPlayer = CNetworkPlayerManager::GetPlayer(member.player);
    return pPlayer ? pPlayer->m_pPed : nullptr;
}

// The game gives something to do to whoever isn't on the ground, and it happens to the others each time that they jump
static bool IsOurs(CTask* pTask)
{
    if (!pTask)
    {
        return true;
    }
    switch (pTask->GetTaskType())
    {
        case TASK_SIMPLE_JUMP:
        case TASK_COMPLEX_JUMP:
        case TASK_COMPLEX_IN_AIR_AND_LAND:
        case TASK_SIMPLE_IN_AIR:
        case TASK_SIMPLE_LAND:
        case TASK_COMPLEX_STUCK_IN_AIR:
        case TASK_COMPLEX_HIT_RESPONSE:
        case TASK_COMPLEX_HIT_BY_GUN_RESPONSE:
        case TASK_SIMPLE_BE_DAMAGED:
            return true;
        default:
            return false;
    }
}

// the game does it when he falls down, swims, drives or is dead
static bool CanPose(CPed* pPed)
{
    if (!pPed || !pPed->m_pRwClump || !pPed->m_matrix || !pPed->m_pIntelligence || !pPed->IsAlive() || pPed->m_nPedFlags.bInVehicle ||
        pPed->m_pIntelligence->GetTaskSwim() || CCutsceneMgr::ms_running)
    {
        return false;
    }
    const auto& aTasks = pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks;
    return IsOurs(aTasks[TASK_PRIMARY_PHYSICAL_RESPONSE]) && IsOurs(aTasks[TASK_PRIMARY_EVENT_RESPONSE_TEMP]) && IsOurs(aTasks[TASK_PRIMARY_PRIMARY]);
}

static CHalfBody::eHold GetHold(int weapon)
{
    switch (weapon)
    {
        case WEAPON_RLAUNCHER:
        case WEAPON_RLAUNCHER_HS:
            return CHalfBody::HOLD_ROCKET;
        case WEAPON_SHOTGUN:
        case WEAPON_SPAS12:
        case WEAPON_MP5:
        case WEAPON_AK47:
        case WEAPON_M4:
        case WEAPON_COUNTRYRIFLE:
        case WEAPON_SNIPERRIFLE:
        case WEAPON_FTHROWER:
        case WEAPON_MINIGUN:
        case WEAPON_EXTINGUISHER:
        case WEAPON_CHAINSAW:
            return CHalfBody::HOLD_LONG;
        case WEAPON_PISTOL:
        case WEAPON_PISTOL_SILENCED:
        case WEAPON_DESERT_EAGLE:
        case WEAPON_SAWNOFF:
        case WEAPON_MICRO_UZI:
        case WEAPON_TEC9:
        case WEAPON_SPRAYCAN:
            return CHalfBody::HOLD_SHORT;
        default:
            return weapon > WEAPON_BRASSKNUCKLE && weapon < WEAPON_CHAINSAW ? CHalfBody::HOLD_MELEE : CHalfBody::HOLD_NOTHING;
    }
}

// Into the bones

static void Write(const SHalfMember& member, CPed* pPed)
{
    const auto* pData = *reinterpret_cast<const char* const*>(reinterpret_cast<const char*>(pPed->m_pRwClump) + *reinterpret_cast<const int*>(0xB5F878));
    if (!pData || *reinterpret_cast<const int*>(pData + 8) != CHalfBody::BONES)
    {
        return;
    }
    // the turn and the place of each one: x, y, z, w, x, y, z
    const auto* pFrames = *reinterpret_cast<const AnimBlendFrameData* const*>(pData + 16);
    CHalfBody::SRig rig;
    std::array<float*, CHalfBody::BONES> aFrames{};
    for (int i = 0; i < CHalfBody::BONES; i++)
    {
        const int id = static_cast<int>(pFrames[i].m_nNodeId);
        aFrames[i] = reinterpret_cast<float*>(pFrames[i].m_pIFrame);
        const auto parent = std::find_if(std::begin(aParents), std::end(aParents), [&](const auto& pair) { return pair.first == id; });
        if (!aFrames[i] || parent == std::end(aParents))
        {
            return;
        }
        rig.ids[i] = id;
        rig.parents[i] = -1;
        for (int j = 0; j < i; j++)
        {
            if (rig.ids[j] == parent->second)
            {
                rig.parents[i] = j;
            }
        }
        if (rig.parents[i] < 0 && parent->second >= 0)
        {
            return;
        }
        rig.offsets[i] = {aFrames[i][4], aFrames[i][5], aFrames[i][6]};
    }
    const CVector front = pPed->m_matrix->up;
    CHalfBody::SPose pose;
    member.body.Pose(rig, std::atan2(-front.x, front.y), pose);
    for (int i = 0; i < CHalfBody::BONES; i++)
    {
        if (!pose.isMoved[i])
        {
            continue;
        }
        const CHalfBody::SQuat& turn = pose.turns[i];
        aFrames[i][0] = turn.x;
        aFrames[i][1] = turn.y;
        aFrames[i][2] = turn.z;
        aFrames[i][3] = turn.w;
        if (rig.parents[i] < 0)
        {
            aFrames[i][4] = pose.root.x;
            aFrames[i][5] = pose.root.y;
            aFrames[i][6] = pose.root.z;
        }
    }
}

// CEntity::UpdateRpHAnim, the only place where the bones get their matrices
static int __cdecl RpHAnimHierarchyUpdateMatrices_Hook(RpHAnimHierarchy* pHierarchy)
{
    for (const SHalfMember& member : aMembers)
    {
        CPed* pPed = member.isNew ? nullptr : GetPed(member);
        if (CanPose(pPed) && !CHalfLife::IsHidden(pPed) && GetAnimHierarchyFromSkinClump(pPed->m_pRwClump) == pHierarchy)
        {
            Write(member, pPed);
            break;
        }
    }
    return plugin::CallAndReturn<int, 0x7C51D0, RpHAnimHierarchy*>(pHierarchy);
}

void CHalfCrowd::Init()
{ patch::RedirectCall(0x532B5B, RpHAnimHierarchyUpdateMatrices_Hook); }

// Who is one of them

static void Send(const SHalfMember& member, bool isActive)
{
    const CHalfBody::SState& state = member.state;
    const auto pack = [](float value, float scale, int limit) { return std::clamp(static_cast<int>(std::lround(value * scale)), -limit, limit); };
    Packets::Chaos::HalfBody packet{};
    packet.isActive = isActive;
    packet.isOnGround = state.isOnGround;
    packet.isDucked = state.isDucked;
    packet.isLongJump = state.isLongJump;
    packet.shots = nShots % (ChaosShared::MAX_HALF_SHOTS + 1);
    packet.yaw = pack(state.yaw, 100.0f, ChaosShared::MAX_HALF_TURN);
    packet.pitch = pack(state.pitch, 100.0f, ChaosShared::MAX_HALF_TURN);
    packet.speed[0] = pack(state.speed.x, 10.0f, ChaosShared::MAX_HALF_SPEED);
    packet.speed[1] = pack(state.speed.y, 10.0f, ChaosShared::MAX_HALF_SPEED);
    packet.speed[2] = pack(state.speed.z, 10.0f, ChaosShared::MAX_HALF_SPEED);
    GetPacketFactory().Send(packet);
    nSentAt = GetTickCount();
}

void CHalfCrowd::SetMine(const CHalfBody::SState& state)
{
    auto it = std::find_if(aMembers.begin(), aMembers.end(), [](const SHalfMember& member) { return member.isMine; });
    if (it == aMembers.end())
    {
        it = aMembers.emplace(aMembers.end());
        it->isMine = true;
        nSentFlags = -1;
    }
    it->state = state;
    it->heardAt = GetTickCount();
}

void CHalfCrowd::Shoot()
{ nShots++; }

void CHalfCrowd::HandlePacket(const Packets::Chaos::HalfBody& packet)
{
    const playerid_t player = packet.senderPlayerid.value;
    auto it = std::find_if(aMembers.begin(), aMembers.end(), [&](const SHalfMember& member) { return !member.isMine && member.player == player; });
    if (!packet.isActive)
    {
        if (it != aMembers.end())
        {
            aMembers.erase(it);
        }
        return;
    }
    if (it == aMembers.end())
    {
        it = aMembers.emplace(aMembers.end());
        it->player = player;
        it->shots = packet.shots;
    }
    it->heardAt = GetTickCount();
    it->state.isOnGround = packet.isOnGround;
    it->state.isDucked = packet.isDucked;
    it->state.isLongJump = packet.isLongJump;
    it->state.yaw = packet.yaw / 100.0f;
    it->state.pitch = packet.pitch / 100.0f;
    it->state.speed = {packet.speed[0] / 10.0f, packet.speed[1] / 10.0f, packet.speed[2] / 10.0f};
    if (packet.shots != it->shots)
    {
        it->shots = packet.shots;
        it->body.Shoot();
    }
}

void CHalfCrowd::Process()
{
    const uint32_t now = GetTickCount();
    const float step = CTimer::ms_fTimeStep / 50.0f;
    for (auto it = aMembers.begin(); it != aMembers.end();)
    {
        SHalfMember& member = *it;
        CPlayerPed* pPed = GetPed(member);
        if (!pPed || now - member.heardAt > (member.isMine ? 150u : GONE_MS))
        {
            if (member.isMine && pPed)
            {
                Send(member, false);
                nSentFlags = -1;
            }
            it = aMembers.erase(it);
            continue;
        }
        const CWeapon& weapon = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot];
        member.state.hold = GetHold(weapon.m_eWeaponType);
        if (member.isNew)
        {
            member.isNew = false;
            member.body.Reset(member.state.yaw);
            member.shots = member.isMine ? nShots : member.shots;
            member.health = pPed->m_fHealth;
        }
        if (member.isMine)
        {
            // the rockets are ours, the rest are shot by the game
            if (weapon.m_eWeaponType == member.weapon && weapon.m_eWeaponType != WEAPON_RLAUNCHER && weapon.m_nTotalAmmo < member.ammo)
            {
                nShots++;
            }
            member.weapon = weapon.m_eWeaponType;
            member.ammo = weapon.m_nTotalAmmo;
            if (member.shots != nShots)
            {
                member.shots = nShots;
                member.body.Shoot();
            }
            const int flags = (member.state.isOnGround ? 1 : 0) | (member.state.isDucked ? 2 : 0) | (member.state.isLongJump ? 4 : 0) |
                              (nShots % (ChaosShared::MAX_HALF_SHOTS + 1)) << 3;
            if (flags != nSentFlags || now - nSentAt >= SEND_MS)
            {
                nSentFlags = flags;
                Send(member, true);
            }
        }
        else if (!member.state.isOnGround)
        {
            member.state.speed.z -= GRAVITY * step;  // until the next one comes
        }
        if (pPed->m_fHealth < member.health - 3.0f)
        {
            member.body.Hurt();
        }
        member.health = pPed->m_fHealth;
        member.body.Process(member.state, step);
        ++it;
    }
}
