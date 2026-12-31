#include "stdafx.h"
#include "CBeastFight.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosTools.h"
#include "CLocalPeds.h"
#include "CMissionHud.h"
#include "CModLog.h"
#include "CSceneTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CStoneThrow.h"
#include "CVenues.h"
#include <CHudColours.h>
#include <CPickups.h>
#include <map>
#include <CShadows.h>
#include <Fx_c.h>
#include <FxPrtMult_c.h>

using namespace ChaosTools;
using namespace StoryShared;
using Act = Packets::Story::StoryAct;

static constexpr float BEATEN = 0.09f;  // see CMountain: he falls with this much
static constexpr float SIGHT = 160.0f;
static constexpr uint32_t QUIET_MS = 6000;   // nobody has told anything about him for so long: it is over
static constexpr uint32_t LIFT_MS = 1150;
static constexpr uint32_t CHARGE_WAIT_MS = 650;
static constexpr uint32_t CHARGE_MS = 1700;
static constexpr float CHARGE_SPEED = 13.5f;  // m/s
static constexpr float STOMP_RADIUS = 8.0f;
static constexpr float STONE_RADIUS = 0.6f;

static float GetNoise(float from, float to)
{ return from + (to - from) * (rand() % 10001) / 10000.0f; }

// What everybody knows

static float fHealth = 1.0f;
static uint32_t nHeardAt = 0;    // GetTickCount, 0 - they aren't fighting
static uint32_t nChargeAt = 0;   // server time
static uint32_t nLiftAt = 0;     // server time
static CVector place;            // where he is

bool CBeastFight::HasBegun()
{ return nHeardAt != 0 && GetTickCount() - nHeardAt < QUIET_MS; }

// 0, 1, 2: the less health he has the angrier he is
static int GetPhase()
{ return fHealth > 0.68f ? 0 : fHealth > 0.36f ? 1 : 2; }

float CBeastFight::GetFury()
{
    static constexpr float aFury[] = {1.0f, 1.2f, 1.45f};
    return aFury[GetPhase()];
}

float CBeastFight::GetStrength()
{
    static constexpr float aStrength[] = {1.0f, 1.12f, 1.25f};
    return aStrength[GetPhase()];
}

// Whoever has fallen has time to get up and to move before he can be hurt again

static uint32_t nDownAt = 0;  // GetTickCount
static uint32_t nUpAt = 0;

static bool IsOnTheFloor(CPlayerPed* pPlayer)
{
    if (!pPlayer || !pPlayer->m_pIntelligence)
    {
        return false;
    }
    CTaskManager& tasks = pPlayer->m_pIntelligence->m_TaskMgr;
    for (eTaskType task : {TASK_COMPLEX_FALL_AND_GET_UP, TASK_SIMPLE_FALL, TASK_COMPLEX_GET_UP_AND_STAND_STILL, TASK_SIMPLE_GET_UP})
    {
        if (tasks.FindActiveTaskByType(task))
        {
            return true;
        }
    }
    return false;
}

static void ProcessFloor(CPlayerPed* pPlayer)
{
    if (nDownAt != 0 && IsOnTheFloor(pPlayer))
    {
        nUpAt = GetTickCount();
    }
}

bool CBeastFight::IsSafe()
{
    static constexpr uint32_t FALL_MS = 1500;
    static constexpr uint32_t STANDING_MS = 2200;
    static constexpr uint32_t LONGEST_MS = 9000;
    const uint32_t now = GetTickCount();
    return nDownAt != 0 && now - nDownAt < LONGEST_MS && (now - nDownAt < FALL_MS || now - nUpAt < STANDING_MS);
}

void CBeastFight::KnockDown(CPlayerPed* pPlayer, float part, const CVector& push)
{
    static constexpr int ON_THE_FLOOR_MS = 300;
    if (IsSafe())
    {
        return;
    }
    nDownAt = nUpAt = std::max<uint32_t>(GetTickCount(), 1);
    ProtectFromFall(2500);
    const int handle = CPools::GetPedRef(pPlayer);
    Command<Commands::DAMAGE_CHAR>(handle, static_cast<int>(std::max(pPlayer->m_fMaxHealth * part, 8.0f)), true);
    if (pPlayer->m_fHealth > 0.0f)
    {
        Command<Commands::TASK_FALL_AND_GET_UP>(handle, false, ON_THE_FLOOR_MS);
        pPlayer->m_vecMoveSpeed += push;
    }
}

static int32_t GetAge(uint32_t at)
{ return at == 0 ? -1000000 : static_cast<int32_t>(g_serverTime - at); }

bool CBeastFight::IsCharging()
{ return nChargeAt != 0 && GetAge(nChargeAt) >= 0 && GetAge(nChargeAt) < static_cast<int32_t>(CHARGE_WAIT_MS + CHARGE_MS); }

// The stones

struct SStone
{
    CVector from;
    CVector speed;
    uint32_t at = 0;
    float time = 0.0f;  // s, up to where it has already been looked at
    float turn = 0.0f;
    bool hasHitMe = false;
};

struct SBeastPiece
{
    CVector place;
    CVector speed;
    float size = 0.2f;
    float turn = 0.0f;
    float left = 0.0f;
};

static std::vector<SStone> aStones;
static std::vector<SBeastPiece> aPieces;
static int nModel = -2;

static CVector GetStonePlace(const SStone& stone, float time)
{ return StoneThrow::GetPlace(stone.from, stone.speed, time); }

static CMatrix GetStoneMatrix(const CVector& where, float turn, float size)
{
    CMatrix matrix;
    matrix.SetRotate(turn * 1.3f, turn, turn * 0.6f);
    matrix.right *= size;
    matrix.up *= size;
    matrix.at *= size;
    matrix.pos = where;
    return matrix;
}

static void ShowStone(const CVector& where, float turn, float size)
{
    if (nModel == -2)
    {
        nModel = CVenues::LoadModel(L"caos", L"piedra");
    }
    const bool isNight = CClock::ms_nGameClockHours >= 21 || CClock::ms_nGameClockHours < 6;
    CVenues::ShowModel(nModel, GetStoneMatrix(where, turn, size), isNight ? 0.62f : 1.0f);
}

static void AddDust(const CVector& where, int count, float size)
{
    if (!g_fx.m_pPrtSmokeII3expand || GetDistance(where, TheCamera.GetPosition()) > 110.0f)
    {
        return;
    }
    for (int i = 0; i < count; i++)
    {
        FxPrtMult_c look(0.36f, 0.31f, 0.24f, 0.5f, size * GetNoise(0.7f, 1.3f), 1.0f, GetNoise(0.5f, 1.0f));
        RwV3d from{where.x + GetNoise(-size, size), where.y + GetNoise(-size, size), where.z + 0.15f};
        RwV3d speed{GetNoise(-2.4f, 2.4f) * size, GetNoise(-2.4f, 2.4f) * size, GetNoise(0.4f, 2.2f) * size};
        g_fx.m_pPrtSmokeII3expand->AddParticle(&from, &speed, 0.0f, &look, -1.0f, 1.2f, 0.6f, 0);
    }
}

// from somewhere, so it isn't as loud far away
static void PlayThere(eSound sound, const CVector& where, float reach, float volume)
{
    const float level = 1.0f - GetDistance(where, TheCamera.GetPosition()) / reach;
    if (level > 0.03f)
    {
        CSound::Play(sound, level * volume);
    }
}

static void PlayThere(eChaosFile file, const CVector& where, float reach, float volume)
{
    const ClipPtr pClip = CChaosFiles::GetClip(file);
    if (const int clip = pClip ? CSound::PlayClip(pClip, 0.0f) : 0)
    {
        CChaosActors::PlaceSound(clip, where, reach, volume);
    }
}

// Whoever is on foot falls, and whoever drives is pushed. `part` - of all his health
static void HurtMe(CPlayerPed* pPlayer, const CVector& from, float part, float push)
{
    CVector way = pPlayer->GetPosition() - from;
    way.z = 0.0f;
    const float length = std::max(way.Magnitude(), 0.3f);
    way = way * (push / length);
    if (CVehicle* pVehicle = GetDrivenVehicle(pPlayer))
    {
        const int handle = CPools::GetVehicleRef(pVehicle);
        const float weight = std::clamp(1500.0f / std::max(pVehicle->m_fMass, 200.0f), 0.25f, 1.6f);
        pVehicle->m_vecMoveSpeed += CVector(way.x, way.y, push * 0.35f) * weight;
        pVehicle->m_vecTurnSpeed += CVector(GetNoise(-0.03f, 0.03f), GetNoise(-0.03f, 0.03f), GetNoise(-0.05f, 0.05f)) * weight;
        // it can burn, but not because of one stone
        pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - 1100.0f * part, std::min(pVehicle->m_fHealth, 255.0f));
        if (pVehicle->m_nVehicleSubType == VEHICLE_AUTOMOBILE && part > 0.2f)
        {
            Command<Commands::DAMAGE_CAR_PANEL>(handle, rand() % 7);
            Command<Commands::DAMAGE_CAR_DOOR>(handle, rand() % 4);
        }
        return;
    }
    if (IsInVehicle(pPlayer))
    {
        return;  // whoever drives is pushed
    }
    CBeastFight::KnockDown(pPlayer, part, CVector(way.x, way.y, push * 0.5f));
}

static void Shake(const CVector& where, float strength)
{
    if (GetDistance(where, TheCamera.GetPosition()) < 60.0f)
    {
        TheCamera.CamShake(strength, where.x, where.y, where.z);
    }
}

static void Break(const SStone& stone, const CVector& where, CPlayerPed* pPlayer)
{
    static constexpr float SPLASH = 3.6f;
    AddDust(where, 16, 1.2f);
    PlayThere(SOUND_IMPACT, where, 130.0f, 1.0f);
    Shake(where, 0.22f);
    for (int i = 0; i < 6 && aPieces.size() < 40; i++)
    {
        SBeastPiece piece;
        piece.place = where + CVector(GetNoise(-0.4f, 0.4f), GetNoise(-0.4f, 0.4f), 0.4f);
        piece.speed = CVector(GetNoise(-4.0f, 4.0f), GetNoise(-4.0f, 4.0f), GetNoise(2.0f, 5.5f)) + stone.speed * 0.12f;
        piece.size = GetNoise(0.16f, 0.38f);
        piece.turn = GetNoise(0.0f, 6.0f);
        piece.left = GetNoise(1.1f, 1.8f);
        aPieces.push_back(piece);
    }
    const float distance = GetDistance(pPlayer->GetPosition(), where);
    if (!stone.hasHitMe && distance < SPLASH)
    {
        HurtMe(pPlayer, where, 0.12f * (1.0f - 0.5f * distance / SPLASH) * CBeastFight::GetStrength(), 0.16f);
    }
}

// false - it isn't there any more
static bool Fly(SStone& stone, CPlayerPed* pPlayer)
{
    static constexpr float STEP = 0.02f;
    static constexpr float END = 7.0f;
    const float now = GetAge(stone.at) / 1000.0f;
    CVehicle* pVehicle = GetDrivenVehicle(pPlayer);
    const CVector me = pVehicle ? pVehicle->GetPosition() : pPlayer->GetPosition();
    const float reach = STONE_RADIUS + (pVehicle ? std::clamp(pVehicle->GetColModel()->m_boundSphere.m_fRadius * 0.62f, 0.7f, 3.2f) : 0.65f);
    // somebody whose computer has been thinking about something else doesn't get all of them at the same time
    for (int i = 0; stone.time + STEP <= now && i < 60; i++)
    {
        const CVector begin = GetStonePlace(stone, stone.time);
        stone.time += STEP;
        const CVector end = GetStonePlace(stone, stone.time);
        if (!stone.hasHitMe && StoneThrow::GetDistanceToWay(begin, end, me) < reach)
        {
            stone.hasHitMe = true;
            HurtMe(pPlayer, begin, 0.22f * CBeastFight::GetStrength(), 0.30f);
            PlayThere(SOUND_IMPACT, me, 100.0f, 1.0f);
            if (pVehicle)
            {
                Break(stone, end, pPlayer);
                return false;
            }
        }
        CColPoint point;
        CEntity* pEntity = nullptr;
        // it leaves from between his hands, which can be inside of a tree
        if (stone.time > 0.12f && CWorld::ProcessLineOfSight(begin, end, point, pEntity, true, false, false, true, false, false, false, false))
        {
            Break(stone, point.m_vecPoint, pPlayer);
            return false;
        }
    }
    return stone.time < END;
}

static void MovePieces(float step)
{
    for (SBeastPiece& piece : aPieces)
    {
        piece.left -= step;
        piece.speed.z -= StoneThrow::GRAVITY * step;
        piece.place += piece.speed * step;
        piece.turn += step * 9.0f;
        bool isFound = false;
        const float ground = piece.speed.z < 0.0f ? CWorld::FindGroundZFor3DCoord(piece.place.x, piece.place.y, piece.place.z + 1.0f, &isFound, nullptr) : 0.0f;
        if (isFound && piece.place.z < ground + piece.size * 0.4f)
        {
            piece.place.z = ground + piece.size * 0.4f;
            piece.speed = CVector(piece.speed.x * 0.45f, piece.speed.y * 0.45f, -piece.speed.z * 0.35f);
        }
        ShowStone(piece.place, piece.turn, piece.size * std::min(piece.left * 3.0f, 1.0f));
    }
    aPieces.erase(std::remove_if(aPieces.begin(), aPieces.end(), [](const SBeastPiece& piece) { return piece.left <= 0.0f; }), aPieces.end());
}

// where it is going to fall, so whoever looks at the ground has time to go away
static void AddShadow(const SStone& stone)
{
    const CVector now = GetStonePlace(stone, stone.time);
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(now.x, now.y, now.z, &isFound, nullptr);
    const float height = now.z - ground;
    if (isFound && height < 30.0f)
    {
        const CVector position(now.x, now.y, ground + 0.6f);
        const float size = 0.8f + height * 0.03f;
        const short strength = static_cast<short>(170.0f * (1.0f - height / 34.0f));
        CShadows::StoreShadowToBeRendered(1, gpShadowPedTex, &position, size, 0.0f, 0.0f, -size, strength, static_cast<unsigned char>(strength),
            static_cast<unsigned char>(strength), static_cast<unsigned char>(strength), 5.0f, false, 1.0f, nullptr, false);
    }
}

// while he has got it in his hands
static void ShowInHands(CPed* pBeast)
{
    static constexpr unsigned int RIGHT_HAND = 24;
    static constexpr unsigned int LEFT_HAND = 34;
    const int32_t age = GetAge(nLiftAt);
    if (!pBeast || !pBeast->m_pRwObject || nLiftAt == 0 || age < 150 || age > static_cast<int32_t>(LIFT_MS) + 60)
    {
        return;
    }
    RwV3d right;
    RwV3d left;
    pBeast->GetBonePosition(right, RIGHT_HAND, true);
    pBeast->GetBonePosition(left, LEFT_HAND, true);
    const float part = std::min((age - 150) / 350.0f, 1.0f);
    ShowStone(CVector((right.x + left.x) * 0.5f, (right.y + left.y) * 0.5f, (right.z + left.z) * 0.5f + 0.25f * part), 1.0f + age * 0.0004f, 0.35f + 0.65f * part);
}

// What helps them: it is around there while they are fighting, and each one has got his own ones

struct SSupply
{
    CVector place;
    bool isArmour = false;
    int handle = -1;
    uint32_t backAt = 0;  // GetTickCount
};

static std::vector<SSupply> aSupplies;

static bool IsThere(const SSupply& supply)
{ return supply.handle != -1 && CPickups::GetActualPickupIndex(supply.handle) != -1; }

static void RemoveSupplies()
{
    for (SSupply& supply : aSupplies)
    {
        if (IsThere(supply))
        {
            CPickups::RemovePickUp(supply.handle);
        }
    }
    aSupplies.clear();
}

static void AddSupplies(const CVector& centre)
{
    static constexpr int COUNT = 5;
    static constexpr int ARMOURS = 2;
    for (int i = 0; i < COUNT; i++)
    {
        for (int tries = 0; tries < 12; tries++)
        {
            const float angle = 6.28f * (i + GetNoise(-0.3f, 0.3f)) / COUNT + tries * 0.21f;
            const float distance = GetNoise(11.0f, 25.0f);
            const CVector spot(centre.x + std::cos(angle) * distance, centre.y + std::sin(angle) * distance, centre.z);
            bool isFound = false;
            const float ground = CWorld::FindGroundZFor3DCoord(spot.x, spot.y, spot.z + 6.0f, &isFound, nullptr);
            if (!isFound || std::fabs(ground - centre.z) > 9.0f)
            {
                continue;
            }
            SSupply supply;
            supply.place = CVector(spot.x, spot.y, ground + 0.8f);
            supply.isArmour = i < ARMOURS;
            aSupplies.push_back(supply);
            break;
        }
    }
    CModLog::Write("Bigfoot: %d ayudas en el suelo", static_cast<int>(aSupplies.size()));
}

static void ProcessSupplies(CPlayerPed* pPlayer, bool isFighting)
{
    static constexpr int MODEL_HEART = 1240;
    static constexpr int MODEL_ARMOUR = 1242;
    static constexpr int TYPE_ONCE = 3;
    static constexpr uint32_t BACK_MS = 60000;
    const uint32_t now = GetTickCount();
    if (!isFighting || GetDistance(pPlayer->GetPosition(), place) > 260.0f)
    {
        RemoveSupplies();
        return;
    }
    if (aSupplies.empty())
    {
        AddSupplies(place);
    }
    for (SSupply& supply : aSupplies)
    {
        if (IsThere(supply))
        {
            continue;
        }
        if (supply.handle != -1)
        {
            supply.handle = -1;
            supply.backAt = now + BACK_MS;
        }
        if (static_cast<int32_t>(now - supply.backAt) >= 0 || supply.backAt == 0)
        {
            supply.handle = CPickups::GenerateNewOne(supply.place, supply.isArmour ? MODEL_ARMOUR : MODEL_HEART, TYPE_ONCE, 0, 0, false, nullptr);
            supply.backAt = now + 5000;  // there was no room for it
        }
    }
}

// What he does

static void PlayOn(CPed* pBeast, const char* name, const char* file)
{
    if (pBeast && pBeast->IsAlive() && pBeast->m_pRwObject)
    {
        CLocalPeds::PlayAnim(pBeast, name, file, 6.0f, false, false);
    }
}

static void Apply(const Act& act, CPed* pBeast, CPlayerPed* pPlayer)
{
    if (!CBeastFight::HasBegun() && pPlayer && pBeast && GetDistance(pPlayer->GetPosition(), pBeast->GetPosition()) < 90.0f)
    {
        MissionHud::Tell(L"Derrot\u00E1 a ~r~Bigfoot~w~.");
        static uint32_t nHelpedAt = 0;
        if (nHelpedAt == 0 || GetTickCount() - nHelpedAt > 10 * 60 * 1000)
        {
            nHelpedAt = std::max<uint32_t>(GetTickCount(), 1);
            MissionHud::Help(L"Si le dispar\u00E1s de lejos o desde arriba te tira piedras. Mirale las manos y mov\u00E9te. Despu\u00E9s de tirar a alguien se aleja: ah\u00ED dale. En la zona hay chalecos y vida.");
        }
    }
    nHeardAt = std::max<uint32_t>(GetTickCount(), 1);
    fHealth = std::clamp(act.health, 0.0f, 1.0f);
    switch (act.act)
    {
        case ACT_LIFT:
            nLiftAt = std::max<uint32_t>(act.at, 1);
            PlayOn(pBeast, "liftup", "CARRY");
            PlayThere(FILE_BEAST_GRUNT, act.from, 150.0f, 1.0f);
            break;
        case ACT_STONE:
        {
            nLiftAt = 0;
            SStone stone;
            stone.from = act.from;
            stone.speed = act.speed;
            stone.at = act.at;
            stone.turn = GetNoise(0.0f, 6.0f);
            if (aStones.size() < 12)
            {
                aStones.push_back(stone);
            }
            PlayOn(pBeast, "WEAPON_throw", "GRENADE");
            PlayThere(FILE_BEAST_ROARS, act.from, 190.0f, 1.0f);
            break;
        }
        case ACT_STOMP:
        {
            AddDust(act.from, 34, 1.9f);
            PlayThere(SOUND_IMPACT, act.from, 120.0f, 1.0f);
            PlayThere(FILE_BEAST_HIT, act.from, 120.0f, 1.0f);
            Shake(act.from, 0.5f);
            if (!pPlayer)
            {
                break;
            }
            // whoever jumps at the right moment doesn't feel it
            const float distance = GetDistance(pPlayer->GetPosition(), act.from);
            const bool isOnTheGround = IsInVehicle(pPlayer) || pPlayer->m_nPedFlags.bIsStanding;
            if (distance < STOMP_RADIUS && isOnTheGround)
            {
                HurtMe(pPlayer, act.from, 0.17f * (1.0f - 0.55f * distance / STOMP_RADIUS) * CBeastFight::GetStrength(), 0.24f);
            }
            break;
        }
        case ACT_CHARGE:
            nChargeAt = std::max<uint32_t>(act.at, 1);
            PlayThere(FILE_BEAST_ROARS, act.from, 190.0f, 1.0f);
            break;
        default:
            break;
    }
}

void CBeastFight::HandlePacket(const Act& packet)
{ Apply(packet, CChaosActors::Find(ChaosShared::ACTOR_BEAST), GetPlayer()); }

// Whoever moves him

enum eDoing
{
    DOING_NOTHING,
    DOING_LIFT,
    DOING_THROW,
    DOING_JUMP,
    DOING_CHARGE,
    DOING_REST,
};

static eDoing nDoing = DOING_NOTHING;
static uint32_t nDoingAt = 0;
static uint32_t nNextStoneAt = 0;
static uint32_t nNextStompAt = 0;
static uint32_t nNextChargeAt = 0;
static uint32_t nToldAt = 0;
static uint32_t nHurtAt = 0;
static float fTold = 1.0f;
static int nTarget = 0;  // handle
static int nLeftToThrow = 0;
static bool bWasInAir = false;
static bool bIsRunning = false;
static uint32_t nStruckAt = 0;  // when somebody has been within his reach
static uint32_t nRestMs = 0;
static CVector chargeWay;
static std::map<const CEntity*, uint32_t> aShooters;  // when each one has hurt him. The pointers are only compared

static void TellAct(int act, CPed* pBeast, uint32_t at, const CVector& from, const CVector& speed)
{
    Act packet{};
    packet.act = act;
    packet.health = pBeast->m_fHealth / std::max(pBeast->m_fMaxHealth, 1.0f);
    packet.at = at;
    packet.from = from;
    packet.speed = speed;
    nToldAt = GetTickCount();
    fTold = packet.health;
    GetPacketFactory().Send(packet);
    Apply(packet, pBeast, GetPlayer());
}

float CBeastFight::ChangeDamage(const CPed* pBeast, float amount, const CEntity* pDamager)
{
    nHurtAt = GetTickCount();
    if (!pDamager)
    {
        return amount * 0.5f;
    }
    aShooters[pDamager] = nHurtAt;
    // his skin is thick, and whoever comes closer hurts him more
    const float distance = GetDistance(pBeast->GetPosition(), pDamager->GetPosition());
    return amount * (distance < 12.0f ? 0.8f : distance < 40.0f ? 0.55f : 0.3f);
}

static void FaceTo(CPed* pBeast, const CVector& there)
{
    const CVector way = there - pBeast->GetPosition();
    pBeast->m_fAimingRotation = std::atan2(-way.x, way.y);
}

// They can be hit from there: with a low throw or with a high one
static bool FindThrow(const CVector& from, const CVector& to, const CVector& hisSpeed, CVector& speed)
{
    static constexpr float aLead[] = {0.35f, 0.6f, 0.8f};
    const float distance = GetDistance(from, to);
    for (float arc : {1.0f, 1.5f, 2.1f})
    {
        const float time = StoneThrow::GetTime(distance, arc);
        const float error = 0.4f + distance * 0.012f;
        const CVector there = to + hisSpeed * (time * aLead[GetPhase()]) + CVector(GetNoise(-error, error), GetNoise(-error, error), 0.0f);
        speed = StoneThrow::GetSpeed(from, there, time);
        bool isFree = true;
        CVector begin = StoneThrow::GetPlace(from, speed, time * 0.06f);
        for (int i = 1; i <= 8 && isFree; i++)
        {
            const CVector end = StoneThrow::GetPlace(from, speed, time * (0.06f + 0.86f * i / 8.0f));
            isFree = CWorld::GetIsLineOfSightClear(begin, end, true, false, false, false, false, false, false);
            begin = end;
        }
        if (isFree)
        {
            return true;
        }
    }
    return false;
}

static CVector GetHands(const CPed* pBeast)
{
    const CVector position = pBeast->GetPosition();
    const float heading = pBeast->m_fCurrentRotation;
    return CVector(position.x - std::sin(heading) * 0.7f, position.y + std::cos(heading) * 0.7f, position.z + 1.7f);
}

static CPlayerPed* FindStoneTarget(CPed* pBeast)
{
    const CVector position = pBeast->GetPosition();
    CPlayerPed* pBest = nullptr;
    float best = 0.0f;
    for (const auto& player : GetPlayers())
    {
        CPlayerPed* pPed = player.second;
        CVector way = pPed->GetPosition() - position;
        const float distance = way.Magnitude();
        if (distance < 7.0f || distance > SIGHT || !IsOutside(pPed))
        {
            continue;
        }
        const auto shooter = aShooters.find(IsInVehicle(pPed) ? static_cast<CEntity*>(pPed->m_pVehicle) : pPed);
        const auto himself = aShooters.find(pPed);
        const uint32_t now = GetTickCount();
        const bool isShooting = (shooter != aShooters.end() && now - shooter->second < 7000) || (himself != aShooters.end() && now - himself->second < 7000);
        const bool isFar = distance > 15.0f || way.z > 2.6f || IsInVehicle(pPed);
        const float value = (isShooting ? 4.0f : 0.0f) + (isFar ? 2.0f : 0.0f) + (way.z > 2.6f ? 1.5f : 0.0f) + GetNoise(0.0f, 1.5f);
        // the ones who are only looking from far away aren't interesting
        if ((isShooting || (isFar && distance < 60.0f)) && value > best)
        {
            best = value;
            pBest = pPed;
        }
    }
    return pBest;
}

static void Begin(eDoing doing)
{
    nDoing = doing;
    nDoingAt = GetTickCount();
}

static void End(int handle)
{
    nDoing = DOING_NOTHING;
    if (CPlayerPed* pTarget = FindNearestPlayer(place, 60.0f))
    {
        Command<Commands::TASK_KILL_CHAR_ON_FOOT>(handle, CPools::GetPedRef(pTarget));
    }
}

// He goes some steps away and roars, so whoever is on the ground isn't hit again and again. It is the moment to shoot him
static void Rest(CPed* pBeast, int handle)
{
    static constexpr uint32_t aRest[] = {4600, 4000, 3400};
    static constexpr float AWAY = 7.0f;
    const uint32_t now = GetTickCount();
    const CVector position = pBeast->GetPosition();
    Command<Commands::CLEAR_CHAR_TASKS>(handle);
    if (CPlayerPed* pNear = FindNearestPlayer(position, 12.0f))
    {
        CVector way = position - pNear->GetPosition();
        way.z = 0.0f;
        const float length = way.Magnitude();
        way = length > 0.3f ? way * (1.0f / length) : CVector(0.0f, 1.0f, 0.0f);
        // straight behind him, or a little to one of the sides if there is a wall or a hole
        for (float angle : {0.0f, 0.7f, -0.7f, 1.4f, -1.4f})
        {
            const CVector there(position.x + (way.x * std::cos(angle) - way.y * std::sin(angle)) * AWAY,
                position.y + (way.x * std::sin(angle) + way.y * std::cos(angle)) * AWAY, position.z);
            bool isFound = false;
            const float ground = CWorld::FindGroundZFor3DCoord(there.x, there.y, there.z + 3.0f, &isFound, nullptr);
            const CVector end(there.x, there.y, ground + 1.0f);
            if (isFound && std::fabs(end.z - position.z) < 2.5f &&
                CWorld::GetIsLineOfSightClear(position, end, true, false, false, true, false, false, false))
            {
                Command<Commands::TASK_GO_STRAIGHT_TO_COORD>(handle, end.x, end.y, end.z, 6, 2500);
                break;
            }
        }
    }
    nRestMs = aRest[GetPhase()];
    // nothing comes flying as soon as he has finished
    nNextStoneAt = std::max(nNextStoneAt, now + nRestMs + 1500);
    nNextStompAt = std::max(nNextStompAt, now + nRestMs + 2500);
    nNextChargeAt = std::max(nNextChargeAt, now + nRestMs + 4000);
    Begin(DOING_REST);
}

// The same thing that each one looks at by himself to know whether he has been hit: see CMountain
static bool HasStruck(CPed* pBeast)
{
    const uint32_t now = GetTickCount();
    const CVector position = pBeast->GetPosition();
    const CVector ahead(-std::sin(pBeast->m_fCurrentRotation), std::cos(pBeast->m_fCurrentRotation), 0.0f);
    for (const auto& player : GetPlayers())
    {
        CVector way = player.second->GetPosition() - position;
        const float distance = way.Magnitude();
        if (distance < 2.1f && std::fabs(way.z) < 2.0f && way.x * ahead.x + way.y * ahead.y > 0.2f * distance && !IsInVehicle(player.second))
        {
            nStruckAt = nStruckAt == 0 ? std::max<uint32_t>(now, 1) : nStruckAt;
        }
    }
    return nStruckAt != 0 && now - nStruckAt > 180;
}

static bool IsAlone()  // only one player is fighting
{
    int count = 0;
    for (const auto& player : GetPlayers())
    {
        count += GetDistance(player.second->GetPosition(), place) < SIGHT ? 1 : 0;
    }
    return count < 2;
}

static bool BeginLift(CPed* pBeast, int handle, CPlayerPed* pTarget)
{
    CVector speed;
    if (!FindThrow(GetHands(pBeast), pTarget->GetPosition(), CVector(0.0f, 0.0f, 0.0f), speed))
    {
        return false;
    }
    nTarget = CPools::GetPedRef(pTarget);
    Command<Commands::CLEAR_CHAR_TASKS>(handle);
    FaceTo(pBeast, pTarget->GetPosition());
    Begin(DOING_LIFT);
    TellAct(ACT_LIFT, pBeast, g_serverTime, pBeast->GetPosition(), CVector(0.0f, 0.0f, 0.0f));
    return true;
}

static void Throw(CPed* pBeast, CPlayerPed* pTarget)
{
    const CVector from = GetHands(pBeast);
    CEntity* pEntity = IsInVehicle(pTarget) && pTarget->m_pVehicle ? static_cast<CEntity*>(pTarget->m_pVehicle) : pTarget;
    const CVector hisSpeed = static_cast<CPhysical*>(pEntity)->m_vecMoveSpeed * 50.0f;
    CVector speed;
    if (!FindThrow(from, pEntity->GetPosition(), hisSpeed, speed))
    {
        // it goes against whatever he is behind
        speed = StoneThrow::GetSpeed(from, pEntity->GetPosition(), StoneThrow::GetTime(GetDistance(from, pEntity->GetPosition()), 1.0f));
    }
    TellAct(ACT_STONE, pBeast, g_serverTime, from, speed);
}

static void ChooseWhatToDo(CPed* pBeast, int handle)
{
    static constexpr uint32_t aStonePause[] = {5200, 3800, 2600};
    static constexpr uint32_t aStompPause[] = {11000, 8000, 5500};
    static constexpr uint32_t aChargePause[] = {17000, 11000, 7500};
    const uint32_t now = GetTickCount();
    const int phase = GetPhase();
    const CVector position = pBeast->GetPosition();
    // when there is nobody else to look after him
    const float calm = IsAlone() ? 1.4f : 1.0f;
    if (static_cast<int32_t>(now - nNextStompAt) >= 0)
    {
        int around = 0;
        for (const auto& player : GetPlayers())
        {
            CVector way = player.second->GetPosition() - position;
            around += way.Magnitude() < 6.0f && std::fabs(way.z) < 3.0f ? 1 : 0;
        }
        if (around > (phase == 0 ? 1 : 0))
        {
            nNextStompAt = now + static_cast<uint32_t>(aStompPause[phase] * calm);
            Command<Commands::CLEAR_CHAR_TASKS>(handle);
            Command<Commands::TASK_JUMP>(handle, true);
            bWasInAir = false;
            Begin(DOING_JUMP);
            return;
        }
    }
    if (static_cast<int32_t>(now - nNextChargeAt) >= 0)
    {
        CPlayerPed* pTarget = FindNearestPlayer(position, 30.0f);
        CVector way = pTarget ? pTarget->GetPosition() - position : CVector(0.0f, 0.0f, 0.0f);
        if (pTarget && way.Magnitude() > 9.0f && std::fabs(way.z) < 3.5f &&
            CWorld::GetIsLineOfSightClear(position, pTarget->GetPosition(), true, false, false, false, false, false, false))
        {
            nNextChargeAt = now + static_cast<uint32_t>(aChargePause[phase] * calm);
            nTarget = CPools::GetPedRef(pTarget);
            chargeWay = way * (1.0f / way.Magnitude());
            Command<Commands::CLEAR_CHAR_TASKS>(handle);
            FaceTo(pBeast, pTarget->GetPosition());
            bIsRunning = false;
            Begin(DOING_CHARGE);
            TellAct(ACT_CHARGE, pBeast, g_serverTime, position, CVector(0.0f, 0.0f, 0.0f));
            return;
        }
    }
    if (static_cast<int32_t>(now - nNextStoneAt) >= 0)
    {
        CPlayerPed* pTarget = FindStoneTarget(pBeast);
        nNextStoneAt = now + 600;
        if (pTarget && BeginLift(pBeast, handle, pTarget))
        {
            nNextStoneAt = now + LIFT_MS + static_cast<uint32_t>(aStonePause[phase] * calm);
            nLeftToThrow = phase == 2 && rand() % 2 == 0 ? 2 : 1;
        }
    }
}

// the ones who go to the hospital, or away, give him time
static void GetWell(CPed* pBeast)
{
    static constexpr uint32_t ALONE_MS = 10000;
    static constexpr float IN_A_SECOND = 0.006f;
    if (GetTickCount() - nHurtAt > ALONE_MS)
    {
        const float step = CTimer::ms_fTimeStep / 50.0f;
        pBeast->m_fHealth = std::min(pBeast->m_fHealth + pBeast->m_fMaxHealth * IN_A_SECOND * step, pBeast->m_fMaxHealth);
    }
}

bool CBeastFight::Order(CPed* pBeast, int handle)
{
    const uint32_t now = GetTickCount();
    const CVector position = pBeast->GetPosition();
    place = position;
    const float health = pBeast->m_fHealth / std::max(pBeast->m_fMaxHealth, 1.0f);
    if (!HasBegun())
    {
        if (!FindNearestPlayer(position, 44.0f) && now - nHurtAt > 3000)
        {
            return false;
        }
        nNextStoneAt = now + 5000;
        nNextStompAt = now + 4000;
        nNextChargeAt = now + 9000;
        nHurtAt = now;
        TellAct(ACT_HEALTH, pBeast, 0, position, CVector(0.0f, 0.0f, 0.0f));
        CModLog::Write("Bigfoot: empieza la pelea, le queda %.0f%%", health * 100.0f);
    }
    GetWell(pBeast);
    const bool isSomebodyThere = FindNearestPlayer(position, SIGHT) != nullptr;
    if (isSomebodyThere && ((std::fabs(health - fTold) > 0.004f && now - nToldAt > 350) || now - nToldAt > 2000))
    {
        TellAct(ACT_HEALTH, pBeast, 0, position, CVector(0.0f, 0.0f, 0.0f));
    }

    const uint32_t time = now - nDoingAt;
    CPed* pTarget = nTarget != 0 ? CPools::GetPed(nTarget) : nullptr;
    CPlayerPed* pTargetPlayer = pTarget && pTarget->IsPlayer() && pTarget->IsAlive() && pTarget->m_matrix ? static_cast<CPlayerPed*>(pTarget) : nullptr;
    switch (nDoing)
    {
        case DOING_LIFT:
            if (pTargetPlayer)
            {
                FaceTo(pBeast, pTargetPlayer->GetPosition());
            }
            if (time > LIFT_MS)
            {
                if (pTargetPlayer)
                {
                    Throw(pBeast, pTargetPlayer);
                }
                nLeftToThrow--;
                Begin(DOING_THROW);
            }
            return true;
        case DOING_THROW:
            if (time > 700)
            {
                if (nLeftToThrow > 0 && pTargetPlayer && BeginLift(pBeast, handle, pTargetPlayer))
                {
                    return true;
                }
                End(handle);
            }
            return true;
        case DOING_JUMP:
        {
            const bool isStanding = pBeast->m_nPedFlags.bIsStanding;
            if (!isStanding && !bWasInAir)
            {
                bWasInAir = true;
                pBeast->m_vecMoveSpeed.z = std::max(pBeast->m_vecMoveSpeed.z, 0.15f);  // higher than anybody
            }
            else if (isStanding && bWasInAir && time > 350)
            {
                TellAct(ACT_STOMP, pBeast, g_serverTime, CVector(position.x, position.y, position.z - 0.95f), CVector(0.0f, 0.0f, 0.0f));
                Rest(pBeast, handle);
            }
            else if (time > 3000)
            {
                End(handle);
            }
            return true;
        }
        case DOING_CHARGE:
        {
            if (time < CHARGE_WAIT_MS)
            {
                if (pTargetPlayer)
                {
                    CVector way = pTargetPlayer->GetPosition() - position;
                    chargeWay = way * (1.0f / std::max(way.Magnitude(), 0.5f));
                    FaceTo(pBeast, pTargetPlayer->GetPosition());
                }
                return true;
            }
            const float speed = CHARGE_SPEED / 50.0f;
            pBeast->m_fAimingRotation = pBeast->m_fCurrentRotation = std::atan2(-chargeWay.x, chargeWay.y);
            pBeast->m_vecMoveSpeed.x = chargeWay.x * speed;
            pBeast->m_vecMoveSpeed.y = chargeWay.y * speed;
            if (!bIsRunning)
            {
                bIsRunning = true;  // so his legs move
                const CVector there = position + chargeWay * 40.0f;
                Command<Commands::TASK_GO_STRAIGHT_TO_COORD>(handle, there.x, there.y, there.z, 7, 3000);
            }
            const bool hasStruck = HasStruck(pBeast);
            if (time > CHARGE_WAIT_MS + CHARGE_MS)
            {
                nStruckAt = 0;
                if (hasStruck)
                {
                    Rest(pBeast, handle);
                }
                else
                {
                    End(handle);
                }
            }
            return true;
        }
        case DOING_REST:
            if (time > 1700)
            {
                if (CPlayerPed* pNear = FindNearestPlayer(position, SIGHT))
                {
                    FaceTo(pBeast, pNear->GetPosition());
                }
            }
            if (time > nRestMs)
            {
                nStruckAt = 0;
                End(handle);
            }
            return true;
        default:
            break;
    }
    if (HasStruck(pBeast))
    {
        nStruckAt = 0;
        Rest(pBeast, handle);
        return true;
    }
    ChooseWhatToDo(pBeast, handle);
    return nDoing != DOING_NOTHING;
}

// Everybody

// There is no police on the mountain while they fight with him, not even the one which was already after them
static void KeepPoliceAway(CPlayerPed* pPlayer)
{
    const CWanted* pWanted = pPlayer->IsAlive() ? FindPlayerWanted(0) : nullptr;
    if (pWanted && pWanted->m_nWantedLevel != 0)
    {
        pPlayer->CheatWantedLevel(0);
    }
}

void CBeastFight::Process(CPlayerPed* pPlayer, CPed* pBeast)
{
    const uint32_t now = GetTickCount();
    if (HasBegun() && GetDistance(pPlayer->GetPosition(), place) < SIGHT)
    {
        KeepPoliceAway(pPlayer);
    }
    static uint32_t nLastAt = 0;
    const float step = std::clamp((now - nLastAt) / 1000.0f, 0.0f, 0.1f);
    nLastAt = now;
    if (pBeast && pBeast->m_matrix)
    {
        place = pBeast->GetPosition();
    }
    for (const char* file : {"CARRY", "GRENADE"})
    {
        // they are needed at once when he takes the first one
        if (HasBegun() && !Command<Commands::HAS_ANIMATION_LOADED>(file))
        {
            Command<Commands::REQUEST_ANIMATION>(file);
        }
    }
    ProcessFloor(pPlayer);
    ShowInHands(pBeast);
    for (size_t i = 0; i < aStones.size();)
    {
        SStone& stone = aStones[i];
        if (!Fly(stone, pPlayer))
        {
            aStones.erase(aStones.begin() + i);
            continue;
        }
        stone.turn += step * 5.0f;
        ShowStone(GetStonePlace(stone, stone.time), stone.turn, 1.0f);
        AddShadow(stone);
        i++;
    }
    MovePieces(step);
    ProcessSupplies(pPlayer, HasBegun() && pBeast);
}

void CBeastFight::Reset()
{
    RemoveSupplies();
    Forget();
}

void CBeastFight::Forget()
{
    aSupplies.clear();
    aStones.clear();
    aPieces.clear();
    aShooters.clear();
    nHeardAt = nChargeAt = nLiftAt = 0;
    nDownAt = nUpAt = nStruckAt = 0;
    fHealth = 1.0f;
    nDoing = DOING_NOTHING;
}

void CBeastFight::Draw()
{
    CPed* pBeast = CChaosActors::Find(ChaosShared::ACTOR_BEAST);
    CPlayerPed* pPlayer = GetPlayer();
    if (!HasBegun() || !pBeast || !pPlayer || MissionHud::IsHidden() || GetDistance(pPlayer->GetPosition(), pBeast->GetPosition()) > SIGHT)
    {
        return;
    }
    MissionHud::DrawBar(0, L"Bigfoot", (fHealth - BEATEN) / (1.0f - BEATEN), HUD_COLOUR_RED);
    MissionHud::MarkEnemy(0, pBeast, 0.35f);
}

void CBeastFight::DrawOnMap()
{
    CPed* pBeast = CChaosActors::Find(ChaosShared::ACTOR_BEAST);
    if (HasBegun() && pBeast && pBeast->m_matrix && GetDistance(pBeast->GetPosition(), TheCamera.GetPosition()) < SIGHT)
    {
        MissionHud::DrawDot(pBeast->GetPosition(), BLIP_COLOUR_RED);
    }
}
