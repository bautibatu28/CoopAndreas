#include "stdafx.h"
#include "CHalfLife.h"
#include "CHalfCrowd.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CFirstPerson.h"
#include "CHalfMove.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include <CClumpModelInfo.h>
#include <deque>

using namespace ChaosTools;
using SpiderWalk::SVec;

static constexpr float UNIT = CHalfMove::UNIT;
static constexpr float UNITS_PER_SECOND = 50.0f;  // of m_vecMoveSpeed
static constexpr float FEET = 1.0f;               // m, below the position of a pedestrian
static constexpr uint32_t DURATION_MS = 60000;
static constexpr uint32_t RELOAD_MS = 750;
static constexpr float ROCKET_SPEED = 32.0f;    // m/s
static constexpr float ROCKET_LONGEST = 220.0f;  // m
static constexpr float BLAST_RADIUS = 6.35f;    // 250 units
static constexpr float BLAST_FORCE = 720.0f;    // units per second
static constexpr float BLAST_DAMAGE = 9.0f;     // to himself. In the original he would be dead after two
static constexpr float FALL_DAMAGE = 10.0f;

struct SHalfRocket
{
    uint32_t owner = 0;
    uint32_t number = 0;
    bool isMine = false;
    bool isFlying = true;
    CVector place;
    CVector way;
    float flown = 0.0f;
    uint32_t endedAt = 0;
    std::deque<std::pair<CVector, uint32_t>> aSmoke;
    int clip = 0;
};

static bool bActive = false;
static bool bMoving = false;  // he is moved here, not by the game
static CHalfMove move;
static CHalfMove::SInput input;
static bool bFiring = false;
static CVector vecSet;  // where he has been put
static uint32_t nFiredAt = 0;
static float fKick = 0.0f;
static float fShownSpeed = 0.0f;
static float fBest = 0.0f;
static float fHealth = 0.0f;  // of the last frame
static uint32_t nPainAt = 0;
static uint32_t nNumber = 0;
static std::vector<SHalfRocket> aRockets;

static int nWeaponBefore = 0;  // the heavy one that he had, and the one in his hand
static int nAmmoBefore = 0;
static int nHandBefore = 0;

// How he holds the launcher in front of his eyes. In m and radians, from where he looks
struct SHands
{
    float front = 0.0f;
    float right = 0.0f;
    float top = 0.0f;
    float down = 0.0f;  // where it points
    float left = 0.0f;
    float roll = 0.0f;  // its top goes to the left
};

static SHands hands;
static float fTaken = 0.0f;  // 0: it is still down there, 1: it is in his hands
static float fLanded = 0.0f;
static bool bLongJump = false;  // the last one
static float fLagLeft = 0.0f;  // it comes a bit later than his eyes
static float fLagDown = 0.0f;
static CVector vecLooked;
static float fQuiet = 0.0f;  // s

static RpClump* pLauncher = nullptr;
static bool bLauncherTried = false;
static uintptr_t DoFootLanded_ptr;

static CVector ToGame(const SVec& a)
{ return CVector(a.x, a.y, a.z); }

static float Dot(const CVector& a, const CVector& b)
{ return a.x * b.x + a.y * b.y + a.z * b.z; }

static SVec FromGame(const CVector& a)
{ return {a.x, a.y, a.z}; }

static bool CastLine(const SVec& from, const SVec& to, CHalfMove::SHit& hit)
{
    CColPoint point;
    CEntity* pEntity = nullptr;
    const CVector origin = ToGame(from);
    const CVector target = ToGame(to);
    if (!CWorld::ProcessLineOfSight(origin, target, point, pEntity, true, true, false, true, false, false, false, false))
    {
        return false;
    }
    hit.point = FromGame(point.m_vecPoint);
    hit.normal = SpiderWalk::Normal(FromGame(point.m_vecNormal), {0.0f, 0.0f, 1.0f});
    if (SpiderWalk::Dot(hit.normal, to - from) > 0.0f)
    {
        hit.normal = -hit.normal;
    }
    hit.surface = point.m_nSurfaceTypeB;
    hit.speed = {};
    if (pEntity && pEntity->m_nType == ENTITY_TYPE_VEHICLE)
    {
        hit.speed = FromGame(static_cast<CVehicle*>(pEntity)->m_vecMoveSpeed) * UNITS_PER_SECOND;
    }
    return true;
}

// The sounds of his feet, by what he walks on

static eChaosFile GetStepFile(int surface)
{
    const auto isIn = [&](int first, int last) { return surface >= first && surface <= last; };
    if (isIn(38, 39) || isIn(96, 100) || isIn(154, 157) || surface == 110 || surface == 126)
    {
        return FILE_HALF_WATER;
    }
    if (surface == 55 || surface == 52 || surface == 56 || surface == 162)
    {
        return FILE_HALF_GRATE;
    }
    if (isIn(50, 60) || isIn(63, 65) || surface == 164 || surface == 167 || surface == 168 || surface == 171)
    {
        return FILE_HALF_METAL;
    }
    if (isIn(9, 33) || isIn(40, 41) || isIn(74, 88) || isIn(109, 134) || isIn(143, 153) || surface == 160 || surface == 176)
    {
        return FILE_HALF_DIRT;
    }
    if (isIn(45, 47) || isIn(90, 95) || isIn(102, 108) || surface == 127)
    {
        return FILE_HALF_TILE;
    }
    return FILE_HALF_CONCRETE;
}

static void PlayFile(eChaosFile file, float volume)
{
    if (const ClipPtr pClip = CChaosFiles::GetClip(file))
    {
        CSound::PlayClip(pClip, volume);
    }
}

static void PlayEvents(CPlayerPed* pPed)
{
    static int nFoot = 0;
    for (const CHalfMove::SEvent& event : move.GetEvents())
    {
        const eChaosFile file = GetStepFile(move.GetSurface());
        // the left one and the right one, never twice the same
        nFoot = (nFoot + 1) % 2;
        const eChaosFile step = static_cast<eChaosFile>(file + nFoot + (rand() % 2) * 2);
        switch (event.event)
        {
            case CHalfMove::EVENT_STEP:
            case CHalfMove::EVENT_LAND:
                fLanded = std::max(fLanded, event.volume);
                [[fallthrough]];
            case CHalfMove::EVENT_JUMP:
            case CHalfMove::EVENT_LONG_JUMP:
                bLongJump = event.event == CHalfMove::EVENT_LONG_JUMP;
                PlayFile(step, event.volume);
                break;
            case CHalfMove::EVENT_PAIN:
                PlayFile(FILE_HALF_FALL, 1.0f);
                fLanded = 1.6f;
                if (pPed->m_fHealth > FALL_DAMAGE + 1.0f)
                {
                    pPed->m_fHealth -= FALL_DAMAGE;
                    fHealth = pPed->m_fHealth;
                }
                break;
        }
    }
}

// When it can be done

static bool CanMove(CPlayerPed* pPed)
{
    if (!pPed || IsInVehicle(pPed) || IsSwimming(pPed) || CCutsceneMgr::ms_running || CEmoteSync::IsActive() || CUtil::IsPedHasJetpack(pPed) ||
        TheCamera.m_bWideScreenOn || CPad::GetPad(0)->DisablePlayerControls != 0 || CWorld::PlayerInFocus != 0 || pPed->m_pAttachedTo)
    {
        return false;
    }
    // he falls, he goes into a car, somebody carries him: the game does it
    const auto& aTasks = pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks;
    return !aTasks[TASK_PRIMARY_PHYSICAL_RESPONSE] && !aTasks[TASK_PRIMARY_EVENT_RESPONSE_TEMP] && !aTasks[TASK_PRIMARY_EVENT_RESPONSE_NONTEMP] &&
           !aTasks[TASK_PRIMARY_PRIMARY];
}

// up to the waist he goes on, the rest is swum like always
static bool IsInDeepWater(const CVector& position)
{
    float water = 0.0f;
    float bigWaves = 0.0f;
    float smallWaves = 0.0f;
    return CWaterLevel::GetWaterLevelNoWaves(position.x, position.y, position.z, &water, &bigWaves, &smallWaves) && position.z + 0.1f < water;
}

static bool HasLauncher(CPlayerPed* pPed)
{ return pPed->m_aWeapons[pPed->m_nActiveWeaponSlot].m_eWeaponType == WEAPON_RLAUNCHER; }

// after CPad::UpdatePads. The game doesn't have to know about the keys which are ours now
void CHalfLife::ReadControls(CPad* pPad)
{
    input = CHalfMove::SInput();
    bFiring = false;
    CPlayerPed* pPed = GetPlayer();
    if (!bActive || !bMoving || !pPed || pPad->DisablePlayerControls != 0 || FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running)
    {
        return;
    }
    CControllerState& state = pPad->NewState;
    input.forward = std::clamp(-state.LeftStickY / 127.0f, -1.0f, 1.0f);
    input.side = std::clamp(state.LeftStickX / 127.0f, -1.0f, 1.0f);
    input.isJumping = state.ButtonSquare != 0;
    input.isDucking = state.ShockButtonL != 0;
    state.ButtonSquare = 0;
    state.ShockButtonL = 0;
    state.ButtonCross = 0;
    if (HasLauncher(pPed))
    {
        bFiring = state.ButtonCircle != 0;
        state.ButtonCircle = 0;
        state.RightShoulder1 = 0;
    }
    if (!move.IsOnGround())
    {
        state.LeftStickX = 0;  // the others don't see him running in the air
        state.LeftStickY = 0;
    }
}

// The rockets

static void SendRocket(uint32_t number, bool hasExploded, const CVector& position, const CVector& direction)
{
    Packets::Chaos::HalfRocket packet{};
    packet.number = number;
    packet.hasExploded = hasExploded;
    packet.position = position;
    packet.direction = direction;
    GetPacketFactory().Send(packet);
}

static void AddRocket(uint32_t owner, uint32_t number, bool isMine, const CVector& place, const CVector& way)
{
    if (aRockets.size() >= 40)
    {
        return;
    }
    SHalfRocket rocket;
    rocket.owner = owner;
    rocket.number = number;
    rocket.isMine = isMine;
    rocket.place = place;
    rocket.way = way;
    if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_HALF_ROCKET))
    {
        rocket.clip = CSound::PlayClip(pClip, 0.0f);
        CChaosActors::PlaceSound(rocket.clip, place, 90.0f, 1.0f);
    }
    aRockets.push_back(rocket);
}

static void Fire(CPlayerPed* pPed)
{
    nFiredAt = GetTickCount();
    fKick = 1.0f;
    CHalfCrowd::Shoot();
    const CMatrix& camera = TheCamera.m_mCameraMatrix;
    const CVector front = camera.up;
    CVector eyes = ToGame(move.GetEyes());
    if (!CFirstPerson::IsActive())
    {
        eyes = camera.pos + front * std::max(Dot(eyes - camera.pos, front), 0.0f);  // what is in the middle of the screen
    }
    CVector target = eyes + front * ROCKET_LONGEST;
    CColPoint point;
    CEntity* pEntity = nullptr;
    if (CWorld::ProcessLineOfSight(eyes, target, point, pEntity, true, true, false, true, false, false, false, false))
    {
        target = point.m_vecPoint;
    }
    // from next to his eye, unless there is something there
    CVector from = eyes + front * 0.45f + camera.right * 0.16f - camera.at * 0.12f;
    if (GetDistance(eyes, target) < 1.4f)
    {
        from = eyes;
    }
    CVector way = target - from;
    way.Normalise();
    nNumber++;
    AddRocket(CNetworkPlayerManager::m_localPlayerId.value(), nNumber, true, from, way);
    SendRocket(nNumber, false, from, way);
}

// everybody does it by himself, in the same place
static void Explode(const CVector& position, bool isMine)
{
    CPlayerPed* pPed = GetPlayer();
    if (pPed && !IsInVehicle(pPed))
    {
        const float distance = GetDistance(pPed->GetPosition(), position);
        if (bActive && bMoving)
        {
            const float part = move.Blast(FromGame(position), BLAST_RADIUS, BLAST_FORCE);
            if (part > 0.0f && isMine && pPed->m_fHealth > BLAST_DAMAGE + 4.0f)
            {
                pPed->m_fHealth -= BLAST_DAMAGE * part;
            }
        }
        else if (distance < BLAST_RADIUS)
        {
            // it isn't fair to kill somebody who has only been there
            ProtectFromBlasts(700);
            ProtectFromFall(2500);
            const CVector away = pPed->GetPosition() - position;
            const float part = (1.0f - distance / BLAST_RADIUS) * 0.3f / std::max(distance, 0.6f);
            pPed->m_vecMoveSpeed += CVector(away.x * part, away.y * part, std::max(away.z * part, 0.08f));
        }
    }
    ExplodeRocket(position);
}

void CHalfLife::HandlePacket(const Packets::Chaos::HalfRocket& packet)
{
    const uint32_t owner = packet.senderPlayerid.value.value();
    if (!packet.hasExploded)
    {
        CVector way = packet.direction;
        if (way.Magnitude() > 0.5f)
        {
            way.Normalise();
            AddRocket(owner, packet.number, false, packet.position, way);
        }
        return;
    }
    for (SHalfRocket& rocket : aRockets)
    {
        if (rocket.owner == owner && rocket.number == packet.number && rocket.isFlying)
        {
            rocket.isFlying = false;
            rocket.endedAt = GetTickCount();
        }
    }
    Explode(packet.position, false);
}

void CHalfLife::ProcessRockets()
{
    static constexpr uint32_t SMOKE_MS = 1300;
    const float step = std::min(CTimer::ms_fTimeStep / 50.0f, 0.1f);
    const uint32_t now = GetTickCount();
    for (SHalfRocket& rocket : aRockets)
    {
        while (!rocket.aSmoke.empty() && now - rocket.aSmoke.front().second > SMOKE_MS)
        {
            rocket.aSmoke.pop_front();
        }
        if (!rocket.isFlying)
        {
            continue;
        }
        const CVector before = rocket.place;
        CVector next = before + rocket.way * (ROCKET_SPEED * step);
        CColPoint point;
        CEntity* pEntity = nullptr;
        bool isHit = CWorld::ProcessLineOfSight(before, next, point, pEntity, true, true, rocket.flown > 1.5f, true, false, false, false, false);
        if (isHit)
        {
            next = point.m_vecPoint - rocket.way * 0.12f;
        }
        float water = 0.0f;
        float bigWaves = 0.0f;
        float smallWaves = 0.0f;
        if (!isHit && CWaterLevel::GetWaterLevelNoWaves(next.x, next.y, next.z, &water, &bigWaves, &smallWaves) && next.z < water && before.z >= water)
        {
            isHit = true;
        }
        rocket.flown += ROCKET_SPEED * step;
        rocket.place = next;
        for (float part = 0.0f; part < 1.0f; part += 0.34f)
        {
            rocket.aSmoke.emplace_back(before + (next - before) * part, now);
        }
        CChaosActors::PlaceSound(rocket.clip, next, 90.0f, 1.0f);
        if (isHit || rocket.flown > ROCKET_LONGEST)
        {
            rocket.isFlying = false;
            rocket.endedAt = now;
            if (rocket.isMine && isHit)
            {
                SendRocket(rocket.number, true, next, rocket.way);
                Explode(next, true);
            }
        }
    }
    aRockets.erase(std::remove_if(aRockets.begin(), aRockets.end(), [](const SHalfRocket& rocket) { return !rocket.isFlying && rocket.aSmoke.empty(); }),
        aRockets.end());
}

// The player

static void GiveLauncher(CPlayerPed* pPed)
{
    static constexpr int HEAVY_SLOT = 7;
    const CWeapon& weapon = pPed->m_aWeapons[HEAVY_SLOT];
    nHandBefore = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot].m_eWeaponType;
    nWeaponBefore = weapon.m_nTotalAmmo > 0 ? weapon.m_eWeaponType : 0;
    nAmmoBefore = weapon.m_nTotalAmmo;
    if (nWeaponBefore != WEAPON_RLAUNCHER)
    {
        GiveWeapon(pPed, WEAPON_RLAUNCHER, 50);
    }
    else
    {
        Command<Commands::SET_CURRENT_CHAR_WEAPON>(CPools::GetPedRef(pPed), static_cast<int>(WEAPON_RLAUNCHER));
    }
}

static void TakeLauncher(CPlayerPed* pPed)
{
    const int handle = CPools::GetPedRef(pPed);
    if (nWeaponBefore != WEAPON_RLAUNCHER)
    {
        Command<Commands::REMOVE_WEAPON_FROM_CHAR>(handle, static_cast<int>(WEAPON_RLAUNCHER));
        if (nWeaponBefore != 0)
        {
            GiveWeapon(pPed, nWeaponBefore, nAmmoBefore);
        }
    }
    Command<Commands::SET_CURRENT_CHAR_WEAPON>(handle, nHandBefore);
}

// Only the hands which are drawn are seen, like in the other game. His body has got another launcher
static bool bHidden = false;

static void HideBody(bool isHidden)
{
    CPlayerPed* pPed = GetPlayer();
    if (pPed && (isHidden || bHidden))
    {
        pPed->m_bIsVisible = !isHidden;  // every time: a new skin makes him visible again
        bHidden = isHidden;
    }
}

static float GetSmooth(float from, float to, float value)
{
    const float part = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return part * part * (3.0f - 2.0f * part);
}

// The movements of his hands: he takes it out, it follows his steps and his eyes, it kicks, he puts another rocket, and he looks at it
// when there is nothing to do
static void ProcessHands(float step)
{
    static constexpr float FIDGET_EVERY = 8.0f;
    static constexpr float FIDGET_LONG = 2.6f;
    static constexpr float MAX_LAG = 0.085f;

    const CMatrix& camera = TheCamera.m_mCameraMatrix;
    const CVector left = camera.right * -1.0f;
    const float time = CTimer::m_snTimeInMilliseconds / 1000.0f;
    const float walked = time * 7.85f;
    const float sway = std::min(move.GetFlatSpeed() / 320.0f, 1.0f) * (move.IsOnGround() ? 1.0f : 0.25f);
    const float sinceShot = (GetTickCount() - nFiredAt) / 1000.0f;

    fTaken = std::min(fTaken + step / 0.55f, 1.0f);
    fLanded = std::max(fLanded - step * 4.5f, 0.0f);
    const float turnedLeft = Dot(camera.up, CVector(-vecLooked.y, vecLooked.x, 0.0f));
    const float turnedDown = std::clamp(vecLooked.z - camera.up.z, -0.5f, 0.5f);
    const float fade = std::exp(-step * 9.0f);
    fLagLeft = std::clamp((fLagLeft - std::clamp(turnedLeft, -0.5f, 0.5f) * 0.35f) * fade, -MAX_LAG, MAX_LAG);
    fLagDown = std::clamp((fLagDown - turnedDown * 0.35f) * fade, -MAX_LAG, MAX_LAG);
    vecLooked = camera.up;

    hands = SHands();
    // he breathes, he walks
    hands.top += std::sin(time * 1.3f) * 0.0025f;
    hands.roll += std::sin(time * 0.8f) * 0.008f;
    hands.front += std::sin(walked) * 0.012f * sway;
    hands.right += std::sin(walked * 0.5f) * 0.007f * sway;
    hands.top -= std::fabs(std::cos(walked * 0.5f)) * 0.008f * sway;
    hands.roll += std::clamp(Dot(ToGame(move.GetSpeed() * UNIT), left) * 0.006f, -0.07f, 0.07f);
    if (!move.IsOnGround())
    {
        hands.top += std::clamp(-move.GetSpeed().z * UNIT * 0.0035f, -0.035f, 0.035f);  // it weighs
    }
    hands.top -= std::sin(std::min(fLanded, 1.0f) * 3.14f) * 0.035f * std::max(fLanded, 1.0f);
    hands.left += fLagLeft;
    hands.down += fLagDown;
    // the shot
    hands.front -= fKick * fKick * 0.15f;
    hands.top += fKick * 0.02f;
    hands.down -= fKick * fKick * 0.13f;
    // another rocket
    const float loading = GetSmooth(0.16f, 0.36f, sinceShot) * (1.0f - GetSmooth(0.5f, 0.78f, sinceShot));
    hands.top -= loading * 0.1f;
    hands.down += loading * 0.42f;
    hands.left += loading * 0.3f;
    hands.roll -= loading * 0.45f;
    // nothing to do
    fQuiet = sway < 0.05f && sinceShot > 2.0f && std::fabs(fLagLeft) + std::fabs(fLagDown) < 0.01f ? fQuiet + step : 0.0f;
    if (fQuiet > FIDGET_EVERY + FIDGET_LONG)
    {
        fQuiet = 0.0f;
    }
    const float looking = GetSmooth(FIDGET_EVERY, FIDGET_EVERY + 0.8f, fQuiet) * (1.0f - GetSmooth(FIDGET_EVERY + 1.7f, FIDGET_EVERY + FIDGET_LONG, fQuiet));
    hands.left += looking * 0.55f;
    hands.down -= looking * 0.22f;
    hands.roll += looking * 0.6f;
    hands.front += looking * 0.06f;
    // he takes it out
    const float missing = (1.0f - fTaken) * (1.0f - fTaken);
    hands.top -= missing * 0.38f;
    hands.down -= missing * 0.8f;
}

static void Stop()
{
    bMoving = false;
    fTaken = 0.0f;
    HideBody(false);
    CFirstPerson::SetEyes(nullptr);
}

static void BeginHalf(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    bActive = true;
    bMoving = false;
    fTaken = 0.0f;
    fBest = fShownSpeed = fHealth = 0.0f;
    CFirstPerson::SetForced(true, true);  // with P he sees his body
    if (pPed)
    {
        GiveLauncher(pPed);
    }
}

static void ProcessHalf(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    if (pPed)
    {
        if (pPed->m_fHealth < fHealth - 4.0f && GetTickCount() - nPainAt > 700)
        {
            nPainAt = GetTickCount();
            PlayFile(static_cast<eChaosFile>(FILE_HALF_PAIN + rand() % 4), 0.9f);
        }
        fHealth = pPed->m_fHealth;
    }
    if (!CanMove(pPed) || IsInDeepWater(pPed->GetPosition()))
    {
        if (bMoving)
        {
            Stop();
        }
        return;
    }
    const float step = CTimer::ms_fTimeStep / UNITS_PER_SECOND;
    const CVector position = pPed->GetPosition();
    const float speed = SpiderWalk::Length(move.GetSpeed()) * UNIT;
    if (!bMoving || GetDistance(position, vecSet) > 4.0f + speed * step * 2.5f)
    {
        // he begins, or something has taken him to another place
        bMoving = true;
        move.Reset(FromGame(position) - SVec{0.0f, 0.0f, FEET}, FromGame(pPed->m_vecMoveSpeed) * UNITS_PER_SECOND);
    }
    ProtectFromBlasts(400);

    const CVector front = TheCamera.m_mCameraMatrix.up;
    input.yaw = std::atan2(-front.x, front.y);
    move.Process(input, step, CastLine);
    PlayEvents(pPed);
    if (bFiring && GetTickCount() - nFiredAt > RELOAD_MS)
    {
        Fire(pPed);
    }

    vecSet = ToGame(move.GetFeet()) + CVector(0.0f, 0.0f, FEET);
    pPed->SetPosn(vecSet);
    pPed->UpdateRwMatrix();
    pPed->m_vecMoveSpeed = ToGame(move.GetSpeed() * (UNIT / UNITS_PER_SECOND));
    // otherwise the game thinks that he is falling, and doesn't let him do anything
    pPed->m_nPedFlags.bIsStanding = true;
    pPed->m_nPedFlags.bWasStanding = true;
    pPed->m_nPedFlags.bIsInTheAir = false;
    if (!move.IsOnGround())
    {
        pPed->m_fAimingRotation = pPed->m_fCurrentRotation = input.yaw;
    }

    const CVector eyes = ToGame(move.GetEyes());
    CFirstPerson::SetEyes(&eyes, move.GetRoll());
    HideBody(CFirstPerson::IsActive());
    fKick = std::max(fKick - step * 3.2f, 0.0f);
    if (!CFirstPerson::IsActive())
    {
        fTaken = 0.0f;
    }
    ProcessHands(step);
    CHalfBody::SState state;
    state.speed = move.GetSpeed() * UNIT;
    state.yaw = input.yaw;
    state.pitch = std::asin(std::clamp(front.z, -1.0f, 1.0f));
    state.isOnGround = move.IsOnGround();
    state.isDucked = move.IsDucked();
    state.isLongJump = bLongJump;
    CHalfCrowd::SetMine(state);
    fShownSpeed += (move.GetFlatSpeed() - fShownSpeed) * std::min(step * 14.0f, 1.0f);
    fBest = std::max(fBest, move.GetFlatSpeed());
}

static void EndHalf(SChaosRun&)
{
    Stop();
    bActive = false;
    CFirstPerson::SetForced(false);
    if (CPlayerPed* pPed = GetPlayer())
    {
        TakeLauncher(pPed);
        ProtectFromFall(4000);  // he may be very high
    }
}

bool CHalfLife::WndProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message != WM_KEYDOWN || wParam != KEY || (lParam & (1 << 30)) != 0 || !CNetwork::m_bAuthenticated || CChat::m_bInputActive ||
        FrontEndMenuManager.m_bMenuActive || !GetPlayer())
    {
        return false;
    }
    if (CChaosMode::StopPrivate(EFFECT))
    {
        return true;
    }
    if (!bActive)
    {
        CChaosMode::StartPrivate(EFFECT, OWN_MS);
        CChaosHud::Announce(L"F\u00EDsicas de Half-Life: 1 minuto. Con P ves tu cuerpo");
    }
    return true;
}

static bool IsMovedByUs(const CPed* pPed)
{ return bActive && bMoving && pPed == FindPlayerPed(0); }

bool CHalfLife::IsHidden(const CPed* pPed)
{ return IsMovedByUs(pPed) && CFirstPerson::IsActive(); }

// he doesn't walk like the game thinks
static void __fastcall CPed__DoFootLanded_Hook(CPed* This, SKIP_EDX, bool isLeft, unsigned char isJacking)
{
    if (!IsMovedByUs(This))
    {
        reinterpret_cast<void(__thiscall*)(CPed*, bool, unsigned char)>(DoFootLanded_ptr)(This, isLeft, isJacking);
    }
}

void CHalfLife::Init()
{
    // CPed::PlayFootSteps -> DoFootLanded
    DoFootLanded_ptr = injector::GetBranchDestination(0x5E5E64).as_int();
    patch::RedirectCall(0x5E5E64, CPed__DoFootLanded_Hook);
    patch::RedirectCall(0x5E5EB5, CPed__DoFootLanded_Hook);
}

// What can be seen

static void DrawRockets()
{
    static constexpr float SMOKE_MS = 1300.0f;
    const uint32_t now = GetTickCount();
    for (const SHalfRocket& rocket : aRockets)
    {
        for (const auto& smoke : rocket.aSmoke)
        {
            const float age = std::clamp((now - smoke.second) / SMOKE_MS, 0.0f, 1.0f);
            C3dShapes::AddGlow(smoke.first, 0.10f + age * 0.32f, {170.0f, 165.0f, 160.0f, 70.0f * (1.0f - age)});
        }
        if (rocket.isFlying)
        {
            C3dShapes::AddGlow(rocket.place, 0.55f, {255.0f, 170.0f, 70.0f, 200.0f});
            C3dShapes::AddGlow(rocket.place, 0.2f, {255.0f, 245.0f, 220.0f, 255.0f});
        }
    }
}

static RwObject* HideFlash(RwObject* pObject, void*)
{
    reinterpret_cast<RpAtomic*>(pObject)->object.object.flags = 0;
    return pObject;
}

// what he has in his hands, like in the other game
static void DrawLauncher(CPlayerPed* pPed)
{
    if (!HasLauncher(pPed) || TheCamera.m_aCams[TheCamera.m_nActiveCam].m_nMode != MODE_FOLLOWPED)
    {
        return;
    }
    if (!pLauncher && !bLauncherTried)
    {
        const int model = CUtil::GetWeaponModelById(static_cast<unsigned char>(WEAPON_RLAUNCHER));
        CBaseModelInfo* pInfo = model > 0 && CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED ? CModelInfo::GetModelInfo(model) : nullptr;
        if (!pInfo || !pInfo->m_pRwObject)
        {
            return;
        }
        bLauncherTried = true;
        RwObject* pObject = pInfo->CreateInstance();
        pLauncher = pObject && pObject->type == rpCLUMP ? reinterpret_cast<RpClump*>(pObject) : nullptr;
        if (pLauncher)
        {
            if (RwFrame* pFlash = CClumpModelInfo::GetFrameFromName(pLauncher, "gunflash"))
            {
                RwFrameForAllObjects(pFlash, HideFlash, nullptr);
            }
        }
    }
    if (!pLauncher)
    {
        return;
    }
    const CMatrix& camera = TheCamera.m_mCameraMatrix;
    const CVector front = camera.up;
    const CVector right = camera.right;
    const CVector top = camera.at;
    const CVector place = camera.pos + front * (0.34f + hands.front) + right * (0.17f + hands.right) - top * (0.19f - hands.top);
    // the weapons point along their x
    CVector ahead = front;
    CVector left = right * -1.0f;
    CVector above = top;
    const auto turn = [](CVector& from, CVector& to, float angle)
    {
        const CVector before = from;
        from = from * std::cos(angle) + to * std::sin(angle);
        to = to * std::cos(angle) - before * std::sin(angle);
    };
    turn(ahead, left, hands.left);
    turn(ahead, above, -hands.down);
    turn(above, left, hands.roll);
    RwMatrix matrix{};
    matrix.right = {ahead.x, ahead.y, ahead.z};
    matrix.up = {left.x, left.y, left.z};
    matrix.at = {above.x, above.y, above.z};
    matrix.pos = {place.x, place.y, place.z};
    RwMatrixUpdate(&matrix);
    RwFrameTransform(static_cast<RwFrame*>(pLauncher->object.parent), &matrix, rwCOMBINEREPLACE);
    RpClumpRender(pLauncher);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
}

void CHalfLife::DrawInWorld()
{
    DrawRockets();
    CPlayerPed* pPed = GetPlayer();
    if (pPed && IsHidden(pPed))  // otherwise his body is there, with the one in its hand
    {
        DrawLauncher(pPed);
    }
}

void CHalfLife::DrawScreen()
{
    CPlayerPed* pPed = GetPlayer();
    if (!bActive || !bMoving || !pPed || !CBigFont::IsReady() || !CBigFont::Begin())
    {
        return;
    }
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);
    const auto draw = [&](eBigFont font, const std::wstring& text, float x, float y, float scale, float alpha)
    {
        // the orange of the original
        SBigText params;
        params.x = x;
        params.y = y;
        params.scale = scale;
        params.red = 255;
        params.green = 160;
        params.blue = 0;
        params.alpha = alpha;
        CBigFont::Draw(font, text, params);
    };
    const float bottom = height - CBigFont::GetHeight(BIG_FONT_TITLE) * 0.9f;
    const int speed = static_cast<int>(fShownSpeed + 0.5f);
    draw(BIG_FONT_TITLE, std::to_wstring(speed), width * 0.5f, bottom, 0.85f, 0.95f);
    draw(BIG_FONT_SMALL, L"velocidad   m\u00E1x. " + std::to_wstring(static_cast<int>(fBest + 0.5f)), width * 0.5f,
        bottom + CBigFont::GetHeight(BIG_FONT_TITLE) * 0.6f, 1.0f, 0.8f);
    draw(BIG_FONT_TITLE, L"+" + std::to_wstring(static_cast<int>(std::ceil(pPed->m_fHealth))), width * 0.12f, bottom, 0.85f, pPed->m_fHealth < 25.0f ? 1.0f : 0.85f);
    // the point in the middle
    draw(BIG_FONT_SMALL, L"+", width * 0.5f, height * 0.5f, 1.1f, 0.8f);
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    {CHalfLife::EFFECT, L"F\u00EDsicas de Half-Life", DURATION_MS, CHAOS_GROUP_CAMERA, false, BeginHalf, ProcessHalf, EndHalf},
};

const SChaosEffect* CHalfLife::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
