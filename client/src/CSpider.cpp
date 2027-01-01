#include "stdafx.h"
#include "CSpider.h"
#include "C3dStates.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CConfigLoader.h"
#include "CModLog.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CSpiderMind.h"
#include "CSpiderSkin.h"
#include <CShadows.h>
#include <Fx_c.h>
#include <FxPrtMult_c.h>
#include <map>

using namespace ChaosTools;
using namespace SpiderWalk;

static constexpr uint32_t OUT_MS = 65000;
static constexpr uint32_t OUT_MORE_MS = 55000;
static constexpr uint32_t DURATION_MS = OUT_MS + OUT_MORE_MS + 15000;  // it has gone away before that
static constexpr uint32_t LAST_MS = 2600;  // it goes away by itself
static constexpr uint32_t SEND_MS = 80;
static constexpr uint32_t SILENCE_MS = 3000;  // whoever moved it has gone
static constexpr float UNITS_PER_SECOND = 50.0f;  // of m_vecMoveSpeed
static constexpr float DRAW_DISTANCE = 230.0f;
static constexpr float HAIR_DISTANCE = 38.0f;
static constexpr int SKIN_POINTS = 2000;  // which are drawn at once

static CVector ToGame(const SVec& a)
{ return CVector(a.x, a.y, a.z); }

static SVec FromGame(const CVector& a)
{ return {a.x, a.y, a.z}; }

// a part of it which is drawn at once, the game cannot take all of it
struct SChunk
{
    std::vector<uint16_t> aPoints;
    std::vector<RwImVertexIndex> aIndices;
    bool isHair = false;
};

struct SSpider
{
    bool isActive = false;
    uint32_t startedAt = 0;  // server time
    bool isBorn = false;
    bool isMine = false;  // this computer moves it
    int turn = 0;
    playerid_t owner{};
    uint32_t takenAt = 0;
    uint32_t heardAt = 0;
    uint32_t sentAt = 0;
    uint32_t givenAt = 0;  // to another one, who hasn't answered yet
    bool isOver = false;

    CSpiderMind mind;
    CWalker walker;
    bool isWalking = false;  // the walker knows where it is
    CSpiderMind::eState state = CSpiderMind::STATE_GONE;
    CSpiderMind::eState heard = CSpiderMind::STATE_GONE;  // the last one which has been shown
    float stateTime = 0.0f;
    SVec place;
    SVec front{0.0f, 1.0f, 0.0f};
    SVec up{0.0f, 0.0f, 1.0f};

    // what the others say
    SVec goal;
    SVec goalFront{0.0f, 1.0f, 0.0f};
    SVec goalUp{0.0f, 0.0f, 1.0f};
    SVec goalSpeed;
    uint32_t goalAt = 0;

    bool isSlammed = false;
    uint32_t awayAt = 0;    // since when he is dead or inside of something
    bool hasWaited = false;  // in front of the door
    uint32_t doorAt = 0;
    uint32_t placeAt = 0;
    int arrivals = 0;
    int clicks = 0;  // while it turns around
    uint32_t spokenAt = 0;
    bool hasGreeted = false;
    float shots = 0.0f;  // of this player, which haven't been told yet
    SVec shotPlace;
    uint32_t shotAt = 0;
    uint32_t bittenAt = 0;
    uint32_t stalkingAt = 0;
    uint32_t scaredAt = 0;
    uint32_t stepAt = 0;
    std::map<CVehicle*, uint32_t> aPushed;

    int voice = 0;
    SVec voicePlace;
    int running = 0;
    int dark = 0;
    float runningLevel = 0.0f;
    float darkLevel = 0.0f;
};

static SSpider spider;
static CSpiderSkin skin;
static bool bSkinTried = false;
static std::vector<SChunk> aChunks;

static uint32_t GetSeed()
{ return spider.startedAt ^ static_cast<uint32_t>(spider.turn) * 7919u ^ GetTickCount(); }

// What the lines hit

static bool Cast(const SVec& from, const SVec& to, SHit& hit, bool isSight)
{
    CColPoint point;
    CEntity* pEntity = nullptr;
    const CVector origin = ToGame(from);
    const CVector target = ToGame(to);
    bool isHit = CWorld::ProcessLineOfSight(origin, target, point, pEntity, true, false, false, false, false, isSight, false, false);
    if (isHit)
    {
        hit.point = FromGame(point.m_vecPoint);
        hit.normal = Normal(FromGame(point.m_vecNormal), {0.0f, 0.0f, 1.0f});
        if (Dot(hit.normal, to - from) > 0.0f)
        {
            hit.normal = -hit.normal;
        }
    }
    if (!isSight && from.z > to.z + 0.3f)
    {
        // it walks on the water too
        const float low = isHit ? hit.point.z : to.z;
        float water = 0.0f;
        float bigWaves = 0.0f;
        float smallWaves = 0.0f;
        if (CWaterLevel::GetWaterLevelNoWaves(to.x, to.y, from.z, &water, &bigWaves, &smallWaves) && water > low && water < from.z)
        {
            hit.point = Mix(from, to, (from.z - water) / (from.z - to.z));
            hit.normal = {0.0f, 0.0f, 1.0f};
            isHit = true;
        }
    }
    return isHit;
}

static bool GroundRay(const SVec& from, const SVec& to, SHit& hit)
{ return Cast(from, to, hit, false); }

static bool SightRay(const SVec& from, const SVec& to, SHit& hit)
{ return Cast(from, to, hit, true); }

// Whose it is

static bool CanBeChased(const std::pair<uint32_t, CPlayerPed*>& player)
{ return IsOutside(player.second) && player.second->IsAlive(); }

static bool AmIThere()
{
    CPlayerPed* pPed = GetPlayer();
    return pPed && IsOutside(pPed) && pPed->IsAlive();
}

static void Send(bool isNow)
{
    if (!isNow && GetTickCount() - spider.sentAt < SEND_MS)
    {
        return;
    }
    spider.sentAt = GetTickCount();
    Packets::Chaos::ChaosSpider packet{};
    packet.startedAt = spider.startedAt;
    packet.owner = spider.owner;
    packet.turn = std::min(spider.turn, ChaosShared::MAX_SPIDER_TURN);
    packet.state = spider.state;
    packet.isBorn = spider.isBorn;
    packet.position = ToGame(spider.place);
    packet.front = ToGame(spider.front);
    packet.up = ToGame(spider.up);
    GetPacketFactory().Send(packet);
}

// Where it comes out

static bool IsOnScreen(const SVec& place, float radius)
{
    const CVector centre = ToGame(place);
    if (!TheCamera.IsSphereVisible(centre, radius))
    {
        return false;
    }
    SHit hit;
    const SVec camera = FromGame(TheCamera.GetPosition());
    return !SightRay(camera, place, hit) || !SightRay(camera, place + SVec{0.0f, 0.0f, 1.2f}, hit);
}

// around him, `middle` and `width` - rad
static bool FindPlace(float middle, float width, float from, float to, bool isUnseen, SVec& place)
{
    const CVector me = GetPlayer()->GetPosition();
    float best = -1000.0f;
    for (int i = 0; i < 16; i++)
    {
        const float angle = middle + GetRandom(-width, width);
        const float distance = GetRandom(from, to);
        const SVec top{me.x + std::cos(angle) * distance, me.y + std::sin(angle) * distance, me.z + 9.0f};
        SHit hit;
        if (!GroundRay(top, top - SVec{0.0f, 0.0f, 45.0f}, hit) || hit.normal.z < 0.75f || (isUnseen && IsOnScreen(hit.point + SVec{0.0f, 0.0f, 1.3f}, 3.5f)))
        {
            continue;
        }
        const float score = -static_cast<float>(i) * 0.2f - std::fabs(hit.point.z - (me.z - 1.0f)) * 1.5f;
        if (score > best)
        {
            best = score;
            place = hit.point;
        }
    }
    return best > -1000.0f;
}

static void BeBorn()
{
    const CVector me = GetPlayer()->GetPosition();
    const CVector look = TheCamera.m_mCameraMatrix.up;
    const float behind = std::atan2(-look.y, -look.x);
    SVec place;
    if (!FindPlace(behind, 1.3f, 30.0f, 44.0f, false, place) && !FindPlace(0.0f, 3.1f, 12.0f, 40.0f, false, place))
    {
        place = FromGame(GetGround(CVector(me.x, me.y, me.z + 1.0f)));
    }
    spider.mind.Reset(place, FromGame(me) - place, GetSeed());
    spider.isBorn = true;
    spider.isWalking = false;
}

// it has been nowhere, and now it is next to him
static void Arrive()
{
    if (GetTickCount() - spider.placeAt < 250)
    {
        return;
    }
    spider.placeAt = GetTickCount();
    CPlayerPed* pPed = GetPlayer();
    const SVec me = FromGame(pPed->GetPosition());
    const CVector look = TheCamera.m_mCameraMatrix.up;
    const float ahead = std::atan2(look.y, look.x);
    const float behind = ahead + 3.1416f;
    SVec place;
    const auto arrive = [&](CSpiderMind::eArrival arrival)
    {
        spider.mind.Appear(place, me - place, arrival);
        spider.isWalking = false;
        spider.hasWaited = false;
        spider.arrivals++;
    };
    const CVector speed = IsInVehicle(pPed) ? pPed->m_pVehicle->m_vecMoveSpeed * UNITS_PER_SECOND : CVector();
    if (std::sqrt(speed.x * speed.x + speed.y * speed.y) > 9.0f)
    {
        // on the road, in front of him
        const float way = std::atan2(speed.y, speed.x);
        if (spider.arrivals % 2 == 0 && FindPlace(way, 0.2f, 52.0f, 75.0f, false, place))
        {
            arrive(CSpiderMind::ARRIVE_STANDING);
        }
        else if (FindPlace(way, 1.1f, 28.0f, 48.0f, false, place))
        {
            arrive(CSpiderMind::ARRIVE_FROM_GROUND);
        }
    }
    else if (spider.hasWaited && FindPlace(ahead, 1.0f, 13.0f, 23.0f, false, place))
    {
        arrive(CSpiderMind::ARRIVE_STILL);  // it has been there all the time
    }
    else if (GetRandom(0.0f, 1.0f) < 0.6f && FindPlace(behind, 1.2f, 13.0f, 24.0f, true, place))
    {
        arrive(CSpiderMind::ARRIVE_STILL);
    }
    else if (FindPlace(behind, 2.0f, 16.0f, 34.0f, false, place) || FindPlace(behind, 3.1f, 7.0f, 20.0f, false, place))
    {
        arrive(CSpiderMind::ARRIVE_FROM_GROUND);
    }
}

// does he see it?
static bool IsWatched()
{
    static constexpr float SEEN_FROM = 95.0f;
    if (CSpiderMind::IsHidden(spider.state) || !spider.isWalking)
    {
        return false;
    }
    const SVec place = spider.walker.GetBody().place;
    return GetDistance(ToGame(place), TheCamera.GetPosition()) < SEEN_FROM && IsOnScreen(place, 1.2f);
}

static void TakeIt()
{
    spider.isMine = true;
    spider.owner = CNetworkPlayerManager::m_localPlayerId;
    spider.takenAt = GetTickCount();
    spider.givenAt = 0;
    if (spider.isBorn)
    {
        spider.mind.Take(spider.place, spider.front, spider.up, spider.state, GetSeed());
    }
    else if (AmIThere())
    {
        BeBorn();
    }
}

static void GiveTo(uint32_t player)
{
    spider.isMine = false;
    spider.turn++;
    spider.owner = playerid_t(player);
    spider.givenAt = std::max<uint32_t>(GetTickCount(), 1);
    spider.heardAt = GetTickCount();
    spider.goal = spider.place;
    spider.goalFront = spider.front;
    spider.goalUp = spider.up;
    spider.goalSpeed = {};
    Send(true);
}

// somebody else who is closer, or who is still there. 0 - nobody
static uint32_t FindOther(float maxDistance)
{
    uint32_t best = 0;
    for (const auto& player : GetPlayers())
    {
        const float distance = GetDistance(player.second->GetPosition(), ToGame(spider.place));
        if (player.first != CNetworkPlayerManager::m_localPlayerId.value() && CanBeChased(player) && distance < maxDistance)
        {
            maxDistance = distance;
            best = player.first;
        }
    }
    return best;
}

static void ShowHit(const SVec& place, float strength);

void CSpider::HandlePacket(const Packets::Chaos::ChaosSpider& packet)
{
    if (!spider.isActive || packet.startedAt != spider.startedAt)
    {
        return;
    }
    if (packet.hits > 0)
    {
        ShowHit(FromGame(packet.position), static_cast<float>(packet.hits));
        if (spider.isMine)
        {
            spider.mind.OnShot(static_cast<float>(packet.hits));
        }
        return;
    }
    if (packet.turn < spider.turn || packet.state >= CSpiderMind::STATE_COUNT)
    {
        return;
    }
    if (packet.turn == spider.turn && spider.isMine)
    {
        // two of them believe that it is theirs
        if (packet.senderPlayerid.value.value() > CNetworkPlayerManager::m_localPlayerId.value())
        {
            return;
        }
        spider.isMine = false;
    }
    const uint32_t now = GetTickCount();
    spider.turn = packet.turn;
    spider.owner = packet.owner;
    spider.heardAt = now;
    spider.givenAt = 0;
    const CSpiderMind::eState state = static_cast<CSpiderMind::eState>(packet.state);
    if (packet.isBorn)
    {
        const SVec place = FromGame(packet.position);
        const float passed = (now - spider.goalAt) / 1000.0f;
        if (!spider.isBorn || CSpiderMind::IsHidden(spider.state) || Length(place - spider.place) > 25.0f)
        {
            spider.place = place;
            spider.front = FromGame(packet.front);
            spider.up = FromGame(packet.up);
            spider.goalSpeed = {};
            spider.isWalking = false;
        }
        else if (passed > 0.02f && passed < 0.5f)
        {
            spider.goalSpeed = Mix(spider.goalSpeed, (place - spider.goal) * (1.0f / passed), 0.6f);
            if (Length(spider.goalSpeed) > 55.0f)
            {
                spider.goalSpeed = {};  // a corner
            }
        }
        spider.goal = place;
        spider.goalFront = FromGame(packet.front);
        spider.goalUp = FromGame(packet.up);
        spider.goalAt = now;
        if (spider.state != state)
        {
            spider.state = state;
            spider.stateTime = 0.0f;
        }
        spider.isBorn = true;
    }
    if (IsMe(packet.owner) && !spider.isMine)
    {
        TakeIt();
    }
}

// What it does to the others

static float GetMouthDistance(const CVector& position)
{
    const SVec mouth = spider.place + spider.front * 1.6f + spider.up * 0.8f;
    const CVector away = position - ToGame(mouth);
    return std::fabs(away.z) > 2.8f ? 1000.0f : std::sqrt(away.x * away.x + away.y * away.y);
}

static void Say(eChaosFile file, float volume)
{
    CSound::StopClip(spider.voice);
    const ClipPtr pClip = CChaosFiles::GetClip(file);
    spider.voice = pClip ? CSound::PlayClip(pClip, 0.0f) : 0;
    CChaosActors::PlaceSound(spider.voice, ToGame(spider.place), 130.0f, volume);
}

static bool Bite(CPlayerPed* pPed)
{
    if (GetTickCount() - spider.bittenAt < 1800 && spider.bittenAt != 0)
    {
        return false;
    }
    CVehicle* pVehicle = IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
    if (GetMouthDistance(pPed->GetPosition()) > (pVehicle ? 3.4f : 2.2f))
    {
        return false;
    }
    spider.bittenAt = std::max<uint32_t>(GetTickCount(), 1);
    const CVector position = pPed->GetPosition();
    TheCamera.CamShake(0.7f, position.x, position.y, position.z);
    CSound::Play(SOUND_IMPACT, 0.8f);
    const SVec way = Normal(FromGame(position) - spider.place, spider.front);
    const CVector push(way.x * 0.22f, way.y * 0.22f, 0.13f);
    if (pVehicle)
    {
        if (pVehicle->m_pDriver == pPed)
        {
            pVehicle->m_vecMoveSpeed += push * 1.3f;
            pVehicle->m_vecTurnSpeed.z += 0.03f;
            pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - 180.0f, 260.0f);
        }
        return true;
    }
    ProtectFromFall(2500);
    const int handle = CPools::GetPedRef(pPed);
    const float damage = std::max(pPed->m_fMaxHealth * (0.22f + 0.05f * GetPower()), 20.0f);
    Command<Commands::DAMAGE_CHAR>(handle, static_cast<int>(damage), true);
    if (pPed->m_fHealth > 0.0f)
    {
        Command<Commands::TASK_FALL_AND_GET_UP>(handle, false, 1500);
        pPed->m_vecMoveSpeed += push;
    }
    else
    {
        CChaosHud::Announce(L"Te comi\u00F3 la ara\u00F1a");
    }
    return true;
}

static void AddDust(const SVec& place, int count, float size)
{
    if (!g_fx.m_pPrtSmokeII3expand || GetDistance(ToGame(place), TheCamera.GetPosition()) > 70.0f)
    {
        return;
    }
    for (int i = 0; i < count; i++)
    {
        FxPrtMult_c look(0.33f, 0.27f, 0.2f, 0.45f, size * GetRandom(0.7f, 1.3f), 1.0f, GetRandom(0.35f, 0.7f));
        RwV3d from{place.x + GetRandom(-size, size) * 1.2f, place.y + GetRandom(-size, size) * 1.2f, place.z + 0.1f};
        RwV3d speed{GetRandom(-1.6f, 1.6f) * size, GetRandom(-1.6f, 1.6f) * size, GetRandom(0.3f, 1.7f) * size};
        g_fx.m_pPrtSmokeII3expand->AddParticle(&from, &speed, 0.0f, &look, -1.0f, 1.2f, 0.6f, 0);
    }
}

// The shots. They go through it, but it feels them

static void ShowHit(const SVec& place, float strength)
{
    spider.walker.Flinch(std::min(0.25f + strength * 0.12f, 1.0f));
    if (!g_fx.m_pPrtSmokeII3expand || GetDistance(ToGame(place), TheCamera.GetPosition()) > 90.0f)
    {
        return;
    }
    for (int i = 0; i < 4; i++)
    {
        FxPrtMult_c look(0.16f, 0.19f, 0.05f, 0.75f, GetRandom(0.12f, 0.35f), 1.0f, GetRandom(0.25f, 0.5f));
        RwV3d from{place.x, place.y, place.z};
        RwV3d speed{GetRandom(-2.5f, 2.5f), GetRandom(-2.5f, 2.5f), GetRandom(0.5f, 3.0f)};
        g_fx.m_pPrtSmokeII3expand->AddParticle(&from, &speed, 0.0f, &look, -1.0f, 1.2f, 0.6f, 0);
    }
}

static float GetDistanceToLine(const SVec& place, const SVec& from, const SVec& way, float longest)
{
    const float along = std::clamp(Dot(place - from, way), 0.0f, longest);
    return Length(from + way * along - place);
}

// what this player shoots
static void WatchShots()
{
    static constexpr float RANGE = 110.0f;
    static constexpr uint32_t TELL_MS = 90;
    static int nWeaponBefore = 0;
    static unsigned int nAmmoBefore = 0;
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || !pPed->IsAlive() || !IsOutside(pPed))
    {
        nWeaponBefore = 0;
        return;
    }
    const CWeapon& weapon = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot];
    const int type = weapon.m_eWeaponType;
    const bool hasFired = type >= WEAPON_PISTOL && type <= WEAPON_MINIGUN && type == nWeaponBefore && weapon.m_nTotalAmmo < nAmmoBefore;
    nWeaponBefore = type;
    nAmmoBefore = weapon.m_nTotalAmmo;
    if (hasFired && !CSpiderMind::IsHidden(spider.state) && spider.isWalking)
    {
        const CCam& cam = TheCamera.m_aCams[TheCamera.m_nActiveCam];
        CVector source = TheCamera.GetPosition();
        CVector aim = source + TheCamera.m_mCameraMatrix.up * RANGE;
        const bool isAiming = !IsInVehicle(pPed) && cam.m_nMode != MODE_FOLLOWPED;
        if (isAiming)
        {
            TheCamera.Find3rdPersonCamTargetVector(RANGE, pPed->GetPosition(), &source, &aim);
        }
        const SVec from = FromGame(source);
        const SVec way = Normal(FromGame(aim) - from, {0.0f, 1.0f, 0.0f});
        const float more = isAiming ? 0.0f : 1.3f;  // nobody knows exactly where he aims
        const SVec front = spider.walker.GetBody().place;
        const SVec back = front - spider.walker.GetBody().front * 1.7f;
        const bool isFront = GetDistanceToLine(front, from, way, RANGE) < 1.2f + more;
        SHit wall;
        if ((isFront || GetDistanceToLine(back, from, way, RANGE) < 1.4f + more) && !SightRay(from, isFront ? front : back, wall))
        {
            const CWeaponInfo* pInfo = CWeaponInfo::GetWeaponInfo(weapon.m_eWeaponType, WEAPSKILL_STD);
            const bool isRocket = type == WEAPON_RLAUNCHER || type == WEAPON_RLAUNCHER_HS;
            spider.shots += isRocket ? 6.0f : type == WEAPON_FTHROWER ? 0.25f : std::clamp((pInfo ? pInfo->m_nDamage : 25) / 25.0f, 0.7f, 5.0f);
            spider.shotPlace = isFront ? front : back;
        }
    }
    if (spider.shots < 1.0f || GetTickCount() - spider.shotAt < TELL_MS)
    {
        return;
    }
    spider.shotAt = GetTickCount();
    const int hits = std::min(static_cast<int>(spider.shots + 0.5f), ChaosShared::MAX_SPIDER_HITS);
    spider.shots = 0.0f;
    ShowHit(spider.shotPlace, static_cast<float>(hits));
    if (spider.isMine)
    {
        spider.mind.OnShot(static_cast<float>(hits));
    }
    Packets::Chaos::ChaosSpider packet{};
    packet.startedAt = spider.startedAt;
    packet.hits = hits;
    packet.position = ToGame(spider.shotPlace);
    GetPacketFactory().Send(packet);
}

// the cars which are in its way, only the ones which are moved here
static void PushVehicles(float speed)
{
    if (speed < 4.0f && spider.state != CSpiderMind::STATE_LEAP)
    {
        return;
    }
    const uint32_t now = GetTickCount();
    const CVector place = ToGame(spider.place);
    ForEachOwnVehicle(60.0f,
        [&](CVehicle* pVehicle)
        {
            const CVector away = pVehicle->GetPosition() - place;
            const float flat = std::sqrt(away.x * away.x + away.y * away.y);
            uint32_t& pushedAt = spider.aPushed[pVehicle];
            if (flat > 3.6f || std::fabs(away.z) > 2.5f || IsTrain(pVehicle) || (pushedAt != 0 && now - pushedAt < 900))
            {
                return;
            }
            pushedAt = std::max<uint32_t>(now, 1);
            WakeUp(pVehicle);
            const float part = 0.17f / std::max(flat, 0.8f);
            pVehicle->m_vecMoveSpeed += CVector(away.x * part, away.y * part, 0.09f);
            pVehicle->m_vecTurnSpeed.x += GetRandom(-0.02f, 0.02f);
            pVehicle->m_vecTurnSpeed.y += GetRandom(-0.02f, 0.02f);
            pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - 60.0f, 260.0f);
        });
    if (spider.aPushed.size() > 60)
    {
        spider.aPushed.clear();
    }
}

static void ScarePeds()
{
    if (GetTickCount() - spider.scaredAt < 1300 || CSpiderMind::IsHidden(spider.state))
    {
        return;
    }
    spider.scaredAt = GetTickCount();
    static std::map<CPed*, uint32_t> aScared;
    if (aScared.size() > 80)
    {
        aScared.clear();
    }
    ForEachOwnPed(70.0f,
        [](CPed* pPed)
        {
            uint32_t& scaredAt = aScared[pPed];
            if (!IsRandomPed(pPed) || !pPed->IsAlive() || GetDistance(pPed->GetPosition(), ToGame(spider.place)) > 24.0f ||
                (scaredAt != 0 && GetTickCount() - scaredAt < 7000))
            {
                return;
            }
            scaredAt = std::max<uint32_t>(GetTickCount(), 1);
            Command<Commands::TASK_SMART_FLEE_POINT>(CPools::GetPedRef(pPed), spider.place.x, spider.place.y, spider.place.z, 70.0f, 9000);
        });
}

// Every computer

static void OnState(CSpiderMind::eState state)
{
    spider.clicks = 0;
    spider.hasGreeted = false;
    switch (state)
    {
        case CSpiderMind::STATE_STALK:
            Say(FILE_SPIDER_STALK, 0.8f);
            spider.stalkingAt = GetTickCount();
            break;
        case CSpiderMind::STATE_THREAT:
            Say(FILE_SPIDER_THREAT, 1.0f);
            spider.isSlammed = false;
            break;
        case CSpiderMind::STATE_LEAP:
            Say(FILE_SPIDER_LEAP, 1.0f);
            break;
        case CSpiderMind::STATE_BITE:
            Say(FILE_SPIDER_BITE, 1.0f);
            break;
        case CSpiderMind::STATE_MISS:
            AddDust(spider.place, 14, 1.3f);
            CSound::Play(SOUND_IMPACT, std::clamp(1.0f - GetDistance(ToGame(spider.place), TheCamera.GetPosition()) / 60.0f, 0.0f, 0.8f), 0.7f);
            TheCamera.CamShake(0.6f, spider.place.x, spider.place.y, spider.place.z);
            break;
        case CSpiderMind::STATE_LEAVE:
            Say(FILE_SPIDER_STALK, 0.7f);
            break;
        case CSpiderMind::STATE_DEAD:
            Say(FILE_SPIDER_SHRIEK, 1.0f);
            break;
        case CSpiderMind::STATE_JERK:
            Say(FILE_SPIDER_CRACK, 1.0f);
            break;
        case CSpiderMind::STATE_STATUE:
        case CSpiderMind::STATE_TWIST:
        case CSpiderMind::STATE_HIDDEN:
            CSound::StopClip(spider.voice);  // from one moment to the next nothing can be heard
            break;
        default:
            break;
    }
}

// It is there for a while, and then it goes away. Everybody knows when, because it only depends on the seed
static bool IsEnding(const SChaosRun& run)
{
    const uint32_t dice = (run.seed | 1) * 1664525u + 1013904223u;
    return run.elapsed >= OUT_MS + (dice >> 8) % OUT_MORE_MS;
}

static void ProcessMine(float step, uint32_t left, bool isEnding)
{
    CPlayerPed* pPed = GetPlayer();
    const uint32_t now = GetTickCount();
    const bool isOutside = pPed && IsOutside(pPed);
    const bool isDead = pPed && !pPed->IsAlive();
    if (isOutside && !isDead)
    {
        spider.awayAt = 0;
    }
    else if (spider.awayAt == 0)
    {
        spider.awayAt = std::max<uint32_t>(now, 1);
    }
    // another one, wherever he is
    if (spider.awayAt != 0 && now - spider.awayAt > (isDead ? 6000u : 1500u) && spider.state != CSpiderMind::STATE_GONE)
    {
        if (const uint32_t other = FindOther(100000.0f))
        {
            GiveTo(other);
            return;
        }
    }
    if (!spider.isBorn)
    {
        if (isOutside && !isDead && !isEnding)
        {
            BeBorn();
        }
        else
        {
            Send(false);
            return;
        }
    }
    if (isOutside && !isDead && now - spider.takenAt > 6000 &&
        (spider.state == CSpiderMind::STATE_CHASE || spider.state == CSpiderMind::STATE_STALK || spider.state == CSpiderMind::STATE_RETREAT))
    {
        const float mine = GetDistance(pPed->GetPosition(), ToGame(spider.place));
        const uint32_t other = mine > 12.0f ? FindOther(std::min(mine * 0.5f, 60.0f)) : 0;
        if (other != 0)
        {
            GiveTo(other);
            return;
        }
    }
    // when he doesn't look, or into the ground in front of him, and that was all
    spider.mind.SetResting(isEnding);
    if (left < LAST_MS || (isEnding && CSpiderMind::IsHidden(spider.mind.GetState())))
    {
        spider.mind.Leave();
    }
    if (!isOutside && spider.state != CSpiderMind::STATE_GONE)
    {
        // it waits for him
        if (!CSpiderMind::IsHidden(spider.state))
        {
            spider.mind.Hide(0.0f);
        }
        if (pPed && !spider.hasWaited)
        {
            spider.hasWaited = true;
            spider.doorAt = now + 5000;
        }
        else if (pPed && !isEnding && static_cast<int32_t>(now - spider.doorAt) > 0)
        {
            spider.doorAt = now + static_cast<uint32_t>(GetRandom(13000.0f, 26000.0f));
            if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_SPIDER_DOOR))
            {
                CSound::PlayClip(pClip, 0.5f);
            }
        }
    }

    CSpiderMind::STarget target;
    target.place = spider.place;
    target.isDead = isDead;
    if (isOutside)
    {
        CPhysical* pMoving = IsInVehicle(pPed) ? static_cast<CPhysical*>(pPed->m_pVehicle) : static_cast<CPhysical*>(pPed);
        target.place = FromGame(pPed->GetPosition()) - SVec{0.0f, 0.0f, 0.95f};
        target.speed = FromGame(pMoving->m_vecMoveSpeed) * UNITS_PER_SECOND;
        target.isInVehicle = IsInVehicle(pPed);
        target.isLooking = IsWatched();
    }
    spider.mind.Process(target, GetPower(), step, GroundRay, SightRay);
    if (spider.mind.NeedsPlace() && isOutside && !isDead)
    {
        Arrive();
    }
    const CCrawler& body = spider.mind.GetBody();
    spider.place = body.GetPlace();
    spider.front = body.GetFront();
    spider.up = body.GetUp();
    if (isOutside && !isDead && spider.mind.CanBite() && Bite(pPed))
    {
        spider.mind.OnBitten();
    }
    const bool isNew = spider.state != spider.mind.GetState();
    if (isNew)
    {
        spider.state = spider.heard = spider.mind.GetState();
        OnState(spider.state);
    }
    spider.stateTime = spider.mind.GetStateTime();
    Send(isNew);
}

static void ProcessTheirs(float step)
{
    const uint32_t now = GetTickCount();
    if (spider.givenAt != 0)
    {
        Send(false);  // until he answers
        if (now - spider.givenAt > 2500)  // he doesn't, so somebody has to do it
        {
            spider.turn++;
            TakeIt();
            return;
        }
    }
    else if (CLocalPlayer::m_bIsHost && now - spider.heardAt > SILENCE_MS && !spider.isOver)
    {
        spider.turn++;
        TakeIt();
        return;
    }
    if (!spider.isBorn)
    {
        return;
    }
    spider.goal += spider.goalSpeed * (now - spider.goalAt < 400 ? step : 0.0f);
    const float part = 1.0f - std::exp(-step * 13.0f);
    spider.place = Mix(spider.place, spider.goal, part);
    spider.front = Normal(Mix(spider.front, spider.goalFront, part), spider.goalFront);
    spider.up = Normal(Mix(spider.up, spider.goalUp, part), spider.goalUp);

    if (spider.heard != spider.state)
    {
        spider.heard = spider.state;
        OnState(spider.state);
    }
    spider.stateTime += step;
    // it can also fall on somebody else
    CPlayerPed* pPed = GetPlayer();
    if (pPed && IsOutside(pPed) && (spider.state == CSpiderMind::STATE_LEAP || (spider.state == CSpiderMind::STATE_MISS && spider.stateTime < 0.2f)))
    {
        Bite(pPed);
    }
}

static void PlaySteps(float speed)
{
    const float away = GetDistance(ToGame(spider.place), TheCamera.GetPosition());
    if (CSpiderMind::IsSilent(spider.state))
    {
        return;
    }
    for (const SStep& foot : spider.walker.GetSteps())
    {
        if (away < 85.0f)
        {
            // it doesn't move while it is heard, so its place is set only once
            const ClipPtr pClip = CChaosFiles::GetClip(static_cast<eChaosFile>(FILE_SPIDER_STEP_1 + (GetTickCount() / 7 + foot.leg) % 6));
            if (pClip)
            {
                CChaosActors::PlaceSound(CSound::PlayClip(pClip, 0.0f), ToGame(foot.place), 85.0f, 0.45f + foot.strength * 0.5f);
            }
        }
        if (speed > 6.0f && away < 45.0f && foot.normal.z > 0.6f)
        {
            AddDust(foot.place, 1, 0.45f);
        }
        if (away < 16.0f && speed > 5.0f && GetTickCount() - spider.stepAt > 180)
        {
            spider.stepAt = GetTickCount();
            TheCamera.CamShake(0.12f * (1.0f - away / 16.0f), foot.place.x, foot.place.y, foot.place.z);
        }
    }
}

static void UpdateLoops(float speed, float step)
{
    const CVector place = ToGame(spider.place);
    CChaosActors::PlaceSound(spider.voice, place, 130.0f, 1.0f);
    const auto keep = [](int& handle, eChaosFile file)
    {
        if (CSound::GetClipTime(handle) < 0.0f)
        {
            const ClipPtr pClip = CChaosFiles::GetClip(file);
            handle = pClip ? CSound::PlayClip(pClip, 0.0f, true) : 0;
        }
    };
    // when it does something strange there is no sound at all, not even the one of fear
    const bool isSilent = CSpiderMind::IsSilent(spider.state);
    const bool isUnder = isSilent || spider.state == CSpiderMind::STATE_EMERGE;
    const float wantedRunning = isUnder ? 0.0f : std::clamp((speed - 1.5f) / 7.0f, 0.0f, 1.0f);
    spider.runningLevel += (wantedRunning - spider.runningLevel) * (1.0f - std::exp(-step * (isSilent ? 22.0f : 7.0f)));
    keep(spider.running, FILE_SPIDER_RUN);
    CChaosActors::PlaceSound(spider.running, place, 95.0f, spider.runningLevel * 0.75f);

    // the closer it is, the more it is heard. It isn't anywhere, it is inside of his head
    const float away = GetDistance(place, TheCamera.GetPosition());
    const bool isAway = isSilent || spider.state == CSpiderMind::STATE_LEAVE || CGame::currArea != 0 || away > 160.0f;
    const float wantedDark = isAway ? 0.0f : std::clamp(1.15f - away / 60.0f, 0.12f, 1.0f);
    spider.darkLevel += (wantedDark - spider.darkLevel) * (1.0f - std::exp(-step * (isSilent ? 7.0f : 1.6f)));
    keep(spider.dark, FILE_SPIDER_DARK);
    CSound::SetClipVolume(spider.dark, spider.darkLevel * 0.75f, spider.darkLevel * 0.75f);
}

// What it does when it isn't like a spider

static void PlayTricks()
{
    const uint32_t now = GetTickCount();
    const auto whisper = [&](eChaosFile file, float volume)
    {
        spider.spokenAt = now;
        Say(file, volume);
    };
    if (spider.state == CSpiderMind::STATE_TWIST)
    {
        const int clicks = std::min(static_cast<int>(spider.stateTime / CWalker::TWIST_CLICK), CWalker::TWIST_CLICKS);
        if (clicks > spider.clicks)
        {
            spider.clicks = clicks;
            Say(FILE_SPIDER_CRACK, 1.0f);
        }
    }
    else if (spider.state == CSpiderMind::STATE_STAND)
    {
        if (!spider.hasGreeted && spider.stateTime > CWalker::GREETS_FROM + 0.25f)
        {
            spider.hasGreeted = true;
            whisper(FILE_SPIDER_HELLO, 1.0f);
        }
    }
    else if ((spider.state == CSpiderMind::STATE_STATUE || spider.state == CSpiderMind::STATE_SNEAK || spider.state == CSpiderMind::STATE_COPY) &&
             now - spider.spokenAt > 14000 && spider.stateTime > 1.2f && GetDistance(ToGame(spider.place), TheCamera.GetPosition()) < 30.0f)
    {
        whisper(static_cast<eChaosFile>(FILE_SPIDER_VOICE + rand() % (FILE_SPIDER_VOICE_LAST - FILE_SPIDER_VOICE + 1)), 0.9f);
    }
}

static void AddShadows()
{
    const float depth = CSpiderMind::GetDepth(spider.state, spider.stateTime);
    if (depth > 2.5f || GetDistance(ToGame(spider.place), TheCamera.GetPosition()) > 80.0f || spider.up.z < 0.4f)
    {
        return;
    }
    const auto add = [](const SVec& place, float size, float front, int strength)
    {
        const CVector position(place.x, place.y, place.z + 0.6f);
        CShadows::StoreShadowToBeRendered(1, gpShadowPedTex, &position, spider.front.x * front, spider.front.y * front, spider.front.y * size, -spider.front.x * size,
            static_cast<short>(strength), static_cast<unsigned char>(strength), static_cast<unsigned char>(strength), static_cast<unsigned char>(strength), 5.0f, false, 1.0f, nullptr, false);
    };
    const SFrame& body = spider.walker.GetBody();
    add(body.place, 2.3f, 3.4f, 150);
    for (int i = 0; i < LEGS; i++)
    {
        if (!spider.walker.IsStepping(i))
        {
            add(spider.walker.GetFoot(i), 0.42f, 0.42f, 130);
        }
    }
}

static bool LoadSkin()
{
    if (!bSkinTried && CChaosFiles::IsReady())
    {
        bSkinTried = true;
        const std::vector<uint8_t>& aData = CChaosFiles::GetData(FILE_SPIDER);
        if (!aData.empty() && skin.Load(aData))
        {
            // the points of each part, in the order in which its triangles need them
            const std::vector<uint16_t>& aTriangles = skin.GetTriangles();
            const size_t body = skin.GetTriangleCount(false);
            std::vector<int> aPlaces(skin.GetPoints().size(), -1);
            for (size_t i = 0; i < aTriangles.size() / 3; i++)
            {
                const bool isHair = i >= body;
                if (aChunks.empty() || aChunks.back().isHair != isHair || aChunks.back().aPoints.size() + 3 > SKIN_POINTS)
                {
                    aChunks.emplace_back();
                    aChunks.back().isHair = isHair;
                    std::fill(aPlaces.begin(), aPlaces.end(), -1);
                }
                SChunk& chunk = aChunks.back();
                for (int k = 0; k < 3; k++)
                {
                    const uint16_t point = aTriangles[i * 3 + k];
                    if (aPlaces[point] < 0)
                    {
                        aPlaces[point] = static_cast<int>(chunk.aPoints.size());
                        chunk.aPoints.push_back(point);
                    }
                    chunk.aIndices.push_back(static_cast<RwImVertexIndex>(aPlaces[point]));
                }
            }
            CModLog::Write("La arania: %d puntos, %d triangulos, %d partes", static_cast<int>(aPlaces.size()), static_cast<int>(aTriangles.size() / 3),
                static_cast<int>(aChunks.size()));
        }
        else
        {
            CModLog::Write("La arania: no esta su modelo en CoopAndreas\\caos");
        }
    }
    return skin.IsLoaded();
}

static void StopSounds()
{
    CSound::StopClip(spider.voice);
    CSound::StopClip(spider.running);
    CSound::StopClip(spider.dark);
}

static void BeginSpider(SChaosRun& run)
{
    StopSounds();
    spider = SSpider();
    spider.isActive = true;
    spider.startedAt = run.startedAt;
    spider.heardAt = GetTickCount();
    LoadSkin();
    if (!CLocalPlayer::m_bIsHost)
    {
        return;
    }
    // it chooses one of them
    std::vector<uint32_t> aIds;
    for (const auto& player : GetPlayers())
    {
        if (CanBeChased(player))
        {
            aIds.push_back(player.first);
        }
    }
    const uint32_t chosen = aIds.empty() ? CNetworkPlayerManager::m_localPlayerId.value() : aIds[Roll(run, 5) % aIds.size()];
    if (chosen == CNetworkPlayerManager::m_localPlayerId.value())
    {
        spider.turn = 1;
        TakeIt();
    }
    else
    {
        GiveTo(chosen);
    }
}

static void ProcessSpider(SChaosRun& run)
{
    const float step = std::min(CTimer::ms_fTimeStep / 50.0f, 0.1f);
    LoadSkin();
    WatchShots();
    const uint32_t duration = CChaosEffects::Find(run.id)->durationMs;
    if (spider.isMine)
    {
        ProcessMine(step, duration > run.elapsed ? duration - run.elapsed : 0, IsEnding(run));
    }
    else
    {
        ProcessTheirs(step);
    }
    if (!spider.isBorn)
    {
        return;
    }
    if (!spider.isWalking)
    {
        spider.isWalking = true;
        spider.walker.Reset(skin.IsLoaded() ? skin.GetPlan() : SPlan::GetDefault(), spider.place, spider.front, spider.up, GroundRay);
    }
    const float speedBefore = spider.walker.GetSpeed();
    const float depth = CSpiderMind::GetDepth(spider.state, spider.stateTime);
    spider.walker.Process(spider.place, spider.front, spider.up, CSpiderMind::GetPose(spider.state, speedBefore > 1.0f), spider.stateTime, depth, step, GroundRay);
    const float speed = spider.walker.GetSpeed();

    if ((spider.state == CSpiderMind::STATE_EMERGE || spider.state == CSpiderMind::STATE_LEAVE) && IsStep(run, 70))
    {
        AddDust(spider.place, 3, 1.3f);
        const float away = GetDistance(ToGame(spider.place), TheCamera.GetPosition());
        if (away < 40.0f)
        {
            TheCamera.CamShake(0.15f, spider.place.x, spider.place.y, spider.place.z);
        }
    }
    if (spider.state == CSpiderMind::STATE_STALK && GetTickCount() - spider.stalkingAt > 6500)
    {
        spider.stalkingAt = GetTickCount();
        Say(FILE_SPIDER_STALK, 0.8f);
    }
    if (spider.state == CSpiderMind::STATE_THREAT && !spider.isSlammed && spider.stateTime > 1.7f)
    {
        // it hits the ground with the front legs
        spider.isSlammed = true;
        const SVec slam = spider.place + spider.front * 3.6f;
        AddDust(slam, 12, 1.0f);
        TheCamera.CamShake(0.5f, slam.x, slam.y, slam.z);
        if (GetDistance(ToGame(slam), TheCamera.GetPosition()) < 60.0f)
        {
            CSound::Play(SOUND_IMPACT, 0.6f, 0.6f);
        }
    }
    PlaySteps(speed);
    PlayTricks();
    UpdateLoops(speed, step);
    PushVehicles(speed);
    ScarePeds();
    AddShadows();

    if (spider.state == CSpiderMind::STATE_GONE)
    {
        spider.isOver = true;
        if (CLocalPlayer::m_bIsHost && spider.stateTime > 0.6f)
        {
            CChaosMode::FinishEarly(run.id, run.startedAt);
        }
    }
}

static void EndSpider(SChaosRun& run)
{
    StopSounds();
    spider = SSpider();
}

// What can be seen

void CSpider::DrawInWorld()
{
    if (!spider.isActive || !spider.isWalking || CSpiderMind::IsHidden(spider.state) || !skin.IsLoaded() || CGame::currArea != 0)
    {
        return;
    }
    const CVector camera = TheCamera.GetPosition();
    const float away = GetDistance(ToGame(spider.place), camera);
    CVector centre = ToGame(spider.walker.GetBody().place);
    if (away > DRAW_DISTANCE || !TheCamera.IsSphereVisible(centre, 8.0f))
    {
        return;
    }
    RwRaster* pPicture = CChaosFiles::GetPicture(FILE_SPIDER, away * 0.45f);
    const bool isHairy = away < HAIR_DISTANCE;
    const float night = std::clamp(*reinterpret_cast<float*>(0x8D12C0), 0.0f, 1.0f);  // CCustomBuildingDNPipeline::m_fDNBalanceParam

    CSpiderSkin::SLight light;
    light.sun = Normal(SVec{0.45f, -0.35f, 0.82f}, {});
    light.sunColor = Mix(SVec{0.95f, 0.9f, 0.8f}, SVec{0.13f, 0.15f, 0.22f}, night);
    light.skyColor = Mix(SVec{0.52f, 0.54f, 0.58f}, SVec{0.24f, 0.25f, 0.33f}, night);
    light.viewer = FromGame(camera);
    light.eyes = 0.3f + night * 0.7f;
    skin.Bend(spider.walker, light, isHairy);

    C3dStates states;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pPicture);
    static std::vector<RwIm3DVertex> aVertices;
    const std::vector<CSpiderSkin::SPoint>& aPoints = skin.GetPoints();
    for (SChunk& chunk : aChunks)
    {
        if (chunk.isHair && !isHairy)
        {
            continue;
        }
        aVertices.assign(chunk.aPoints.size(), RwIm3DVertex{});
        for (size_t i = 0; i < chunk.aPoints.size(); i++)
        {
            const CSpiderSkin::SPoint& point = aPoints[chunk.aPoints[i]];
            RwIm3DVertex& vertex = aVertices[i];
            vertex.objVertex.x = point.place.x;
            vertex.objVertex.y = point.place.y;
            vertex.objVertex.z = point.place.z;
            vertex.color = point.color;
            vertex.u = point.u;
            vertex.v = point.v;
        }
        if (RwIm3DTransform(aVertices.data(), static_cast<RwUInt32>(aVertices.size()), nullptr, rwIM3D_VERTEXUV | rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA))
        {
            RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, chunk.aIndices.data(), static_cast<RwInt32>(chunk.aIndices.size()));
            RwIm3DEnd();
        }
    }
}

// the closer it is, the less can be seen around, and it beats with the heart
void CSpider::DrawScreen()
{
    if (!spider.isActive || spider.darkLevel < 0.05f || CGame::currArea != 0)
    {
        return;
    }
    static constexpr int SIDES = 24;
    const float place = std::fmod(std::max(CSound::GetClipTime(spider.dark), 0.0f), 1.0f);  // the heart of the sound beats every second
    const float beat = std::exp(-place * 6.0f) + (place > 0.27f ? 0.7f * std::exp(-(place - 0.27f) * 6.0f) : 0.0f);
    const float strength = std::clamp(spider.darkLevel * spider.darkLevel * (0.62f + 0.2f * beat), 0.0f, 0.85f);
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);
    RwIm2DVertex aVertices[SIDES * 6]{};
    const auto set = [&](RwIm2DVertex& vertex, int side, bool isOutside)
    {
        const float angle = side * 6.2831853f / SIDES;
        const float size = isOutside ? 0.78f : 0.40f - 0.05f * beat * spider.darkLevel;
        vertex.x = width * (0.5f + std::cos(angle) * size);
        vertex.y = height * (0.5f + std::sin(angle) * size);
        vertex.z = CSprite2d::NearScreenZ;
        vertex.rhw = CSprite2d::RecipNearClip;
        vertex.emissiveColor = D3DCOLOR_ARGB(isOutside ? static_cast<int>(strength * 255.0f) : 0, 0, 0, 0);
    };
    for (int i = 0; i < SIDES; i++)
    {
        RwIm2DVertex* pQuad = aVertices + i * 6;
        set(pQuad[0], i, false);
        set(pQuad[1], i, true);
        set(pQuad[2], i + 1, true);
        set(pQuad[3], i, false);
        set(pQuad[4], i + 1, true);
        set(pQuad[5], i + 1, false);
    }
    C3dStates states;
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, aVertices, SIDES * 6);
}

static int nSpiderAllowed = -1;  // not read yet

bool CSpider::IsAllowed()
{
    if (nSpiderAllowed < 0)
    {
        nSpiderAllowed = CConfigLoader::LoadNumber("chaos-spider", 1) != 0;
    }
    return nSpiderAllowed != 0;
}

void CSpider::SetAllowed(bool isAllowed)
{
    nSpiderAllowed = isAllowed;
    CConfigLoader::SaveNumber("chaos-spider", nSpiderAllowed);
}

bool CSpider::CanStart()
{ return IsAllowed() && LoadSkin() && AmIThere(); }

static const SChaosEffect aEffects[] = {
    {CSpider::EFFECT, L"Algo viene por vos", DURATION_MS, CHAOS_GROUP_NONE, true, BeginSpider, ProcessSpider, EndSpider, 0, CSpider::CanStart},
};

const SChaosEffect* CSpider::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
