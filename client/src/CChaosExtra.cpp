#include "stdafx.h"
#include "CChaosExtra.h"
#include "CChaosActions.h"
#include "CChaosHud.h"
#include "CChaosSync.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CSound.h"
#include "CUnicode.h"
#include "UI/CBigFont.h"
#include <CCoronas.h>
#include <Fx_c.h>
#include <cHandlingDataMgr.h>
#include <deque>
#include <map>

using namespace ChaosTools;

static constexpr float GRAVITY = 0.008f;
static constexpr float BURNING_HEALTH = 200.0f;  // it blows up some seconds later

static float GetStep()
{ return std::min(CTimer::ms_fTimeStep, 3.0f); }

static CControllerState controls{};  // of the player, without the changes of the other effects

// The messages in the middle of the screen

static std::wstring sMessage;
static uint32_t nMessageUntil = 0;

static void Say(const std::wstring& text, uint32_t durationMs)
{
    sMessage = text;
    nMessageUntil = GetTickCount() + durationMs;
}

// a countdown which can be heard
static void SayCountdown(const std::wstring& text, int seconds)
{
    static int nLast = 0;
    static uint32_t nLastAt = 0;
    if (seconds != nLast || GetTickCount() - nLastAt > 1500)
    {
        nLast = seconds;
        nLastAt = GetTickCount();
        CSound::Play(SOUND_TICK, 1.0f, seconds <= 1 ? 1.5f : 1.0f);
    }
    Say(text + L"{ffffff}" + std::to_wstring(seconds), 200);
}

// The shape of the vehicles

enum eVehicleLook
{
    LOOK_NORMAL,
    LOOK_GIANT,
    LOOK_TINY,
    LOOK_FLAT,
    LOOK_PAPER,
    LOOK_BIG_WHEELS,
};

struct SDeformedVehicle
{
    int vehicle;  // handle
    RpClump* pClump;
    std::vector<std::pair<RwFrame*, RwMatrix>> original;
};

static int nVehicleLook = LOOK_NORMAL;
static std::vector<SDeformedVehicle> aDeformed;
static uintptr_t CEntity__Render_ptr[2];

static void BeginVehicleLook(SChaosRun& run)
{ nVehicleLook = GetParam(run); }

static void EndVehicleLook(SChaosRun&)
{ nVehicleLook = LOOK_NORMAL; }

static void CollectFrames(RwFrame* pFrame, std::vector<RwFrame*>& aFrames)
{
    static constexpr size_t MAX_FRAMES = 256;

    aFrames.push_back(pFrame);
    for (RwFrame* pChild = pFrame->child; pChild && aFrames.size() < MAX_FRAMES; pChild = pChild->next)
    {
        CollectFrames(pChild, aFrames);
    }
}

static std::vector<RwFrame*> GetFrames(CVehicle* pVehicle)
{
    std::vector<RwFrame*> aFrames;
    RwFrame* pRoot = pVehicle->m_pRwClump ? static_cast<RwFrame*>(pVehicle->m_pRwClump->object.parent) : nullptr;
    if (pRoot)
    {
        CollectFrames(pRoot, aFrames);
    }
    return aFrames;
}

void CChaosExtra::RestoreVehicles()
{
    for (const SDeformedVehicle& deformed : aDeformed)
    {
        CVehicle* pVehicle = CPools::GetVehicle(deformed.vehicle);
        if (!pVehicle || pVehicle->m_pRwClump != deformed.pClump)
        {
            continue;
        }
        std::vector<RwFrame*> aFrames = GetFrames(pVehicle);
        for (const auto& [pFrame, matrix] : deformed.original)
        {
            if (std::find(aFrames.begin(), aFrames.end(), pFrame) != aFrames.end())
            {
                pFrame->ltm = matrix;
            }
        }
    }
    aDeformed.clear();
}

static void EnlargeWheels(CVehicle* pVehicle)
{
    static constexpr float SCALE = 2.1f;

    std::vector<RwFrame*> aWheels;
    if (pVehicle->m_nVehicleType == VEHICLE_AUTOMOBILE)
    {
        CAutomobile* pAutomobile = static_cast<CAutomobile*>(pVehicle);
        aWheels.assign(pAutomobile->m_aCarNodes + CAR_WHEEL_RF, pAutomobile->m_aCarNodes + CAR_WHEEL_LB + 1);
    }
    else if (pVehicle->m_nVehicleType == VEHICLE_BIKE)
    {
        CBike* pBike = static_cast<CBike*>(pVehicle);
        aWheels = {pBike->m_aBikeNodes[BIKE_WHEEL_FRONT], pBike->m_aBikeNodes[BIKE_WHEEL_REAR]};
    }
    for (RwFrame* pWheel : aWheels)
    {
        if (!pWheel)
        {
            continue;
        }
        CVector center(pWheel->ltm.pos.x, pWheel->ltm.pos.y, pWheel->ltm.pos.z);
        std::vector<RwFrame*> aFrames;
        CollectFrames(pWheel, aFrames);
        for (RwFrame* pFrame : aFrames)
        {
            Deform(&pFrame->ltm, *pVehicle->m_matrix, center, CVector(1.4f, SCALE, SCALE));
        }
    }
}

void CChaosExtra::DeformVehicle(CVehicle* pVehicle)
{
    if (nVehicleLook == LOOK_NORMAL || !pVehicle->m_matrix || !pVehicle->m_pRwClump)
    {
        return;
    }
    // it may be drawn more than once
    int handle = CPools::GetVehicleRef(pVehicle);
    if (std::any_of(aDeformed.begin(), aDeformed.end(), [&](const auto& deformed) { return deformed.vehicle == handle; }))
    {
        return;
    }

    std::vector<RwFrame*> aFrames = GetFrames(pVehicle);
    if (aFrames.empty())
    {
        return;
    }
    RwFrameGetLTM(aFrames[0]);  // now all of them are up to date, and nobody will calculate them again before they are drawn
    SDeformedVehicle deformed{handle, pVehicle->m_pRwClump, {}};
    for (RwFrame* pFrame : aFrames)
    {
        deformed.original.emplace_back(pFrame, pFrame->ltm);
    }
    aDeformed.push_back(std::move(deformed));

    CVector scale(1.0f, 1.0f, 1.0f);
    switch (nVehicleLook)
    {
        case LOOK_GIANT:
            scale = CVector(1.7f, 1.7f, 1.7f);
            break;
        case LOOK_TINY:
            scale = CVector(0.45f, 0.45f, 0.45f);
            break;
        case LOOK_FLAT:
            scale = CVector(1.15f, 1.15f, 0.25f);
            break;
        case LOOK_PAPER:
            scale = CVector(0.06f, 1.0f, 1.0f);
            break;
        case LOOK_BIG_WHEELS:
            EnlargeWheels(pVehicle);
            return;
    }

    // the wheels stay on the ground
    CColModel* pColModel = pVehicle->GetColModel();
    float bottom = pColModel ? pColModel->m_boundBox.m_vecMin.z : -0.8f;
    const CMatrix& matrix = *pVehicle->m_matrix;
    CVector center = pVehicle->GetPosition();
    center.x += matrix.at.x * bottom;
    center.y += matrix.at.y * bottom;
    center.z += matrix.at.z * bottom;
    for (RwFrame* pFrame : aFrames)
    {
        Deform(&pFrame->ltm, matrix, center, scale);
    }
}

static void __fastcall CVehicle__Render_Hook(CVehicle* This, SKIP_EDX)
{
    CChaosExtra::DeformVehicle(This);
    reinterpret_cast<void(__thiscall*)(CVehicle*)>(CEntity__Render_ptr[0])(This);
}

static void __fastcall CHeli__Render_Hook(CVehicle* This, SKIP_EDX)
{
    CChaosExtra::DeformVehicle(This);
    reinterpret_cast<void(__thiscall*)(CVehicle*)>(CEntity__Render_ptr[1])(This);
}

void CChaosExtra::Init()
{
    // CVehicle::Render ends with a jump to CEntity::Render, the helicopters call it by themselves
    CEntity__Render_ptr[0] = injector::GetBranchDestination(0x6D0E89).as_int();
    CEntity__Render_ptr[1] = injector::GetBranchDestination(0x6C4523).as_int();
    patch::RedirectJump(0x6D0E89, CVehicle__Render_Hook);
    patch::RedirectCall(0x6C4523, CHeli__Render_Hook);
}

// The physics of the vehicles

static std::vector<float> aTraction;

static void BeginIce(SChaosRun&)
{
    static constexpr float ICE = 0.22f;

    if (!aTraction.empty())
    {
        return;
    }
    for (tHandlingData& handling : gHandlingDataMgr.m_aVehicleHandling)
    {
        aTraction.push_back(handling.m_fTractionMultiplier);
        handling.m_fTractionMultiplier *= ICE;
    }
}

static void EndIce(SChaosRun&)
{
    for (size_t i = 0; i < aTraction.size(); i++)
    {
        gHandlingDataMgr.m_aVehicleHandling[i].m_fTractionMultiplier = aTraction[i];
    }
    aTraction.clear();
}

// Spinning tops, like the toys: they look for each other, bounce with sparks, push whoever stands in the way, lose their parts and
// in the end they blow up.
//
// The game turns a vehicle less than 90 degrees per frame, no matter how fast it is, and near that it would look as if it stood
// still. This is about eight turns per second, the fastest that is still seen as a blur
static constexpr float TOP_SPEED = 1.25f;
static constexpr float TOP_DISTANCE = 90.0f;
static constexpr float TOP_RUN = 0.36f;      // how fast it looks for the others, 50 is one meter per second
static constexpr float TOP_BOUNCE = 0.58f;
static constexpr int TOP_LIVES = 9;          // hits until it blows up

struct STop
{
    bool wasProof = false;
    int lives = TOP_LIVES;
    uint32_t hitAt = 0;  // GetTickCount
    CVector run;         // where it wants to go
};

static bool bTops = false;
static bool bTopCamera = false;
static CVector vecTopCamera;           // relative to the vehicle
static std::map<int, STop> aTops;      // by the handle
static uint32_t nTouchedByTopAt = 0;

static float GetRadius(CVehicle* pVehicle)
{
    const CColModel* pColModel = CModelInfo::ms_modelInfoPtrs[pVehicle->m_nModelIndex]->m_pColModel;
    return pColModel ? std::clamp(pColModel->m_boundSphere.m_fRadius, 1.0f, 7.0f) : 2.4f;
}

static CVector GetFlatDirection(const CVector& from, const CVector& to)
{
    CVector way(to.x - from.x, to.y - from.y, 0.0f);
    const float length = sqrtf(way.x * way.x + way.y * way.y);
    if (length < 0.05f)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        return CVector(cosf(angle), sinf(angle), 0.0f);
    }
    return CVector(way.x / length, way.y / length, 0.0f);
}

static void BounceTop(CVehicle* pVehicle, STop& top, const CVector& away, bool isDriven)
{
    top.hitAt = GetTickCount();
    pVehicle->m_vecMoveSpeed = CVector(away.x * TOP_BOUNCE, away.y * TOP_BOUNCE, 0.09f);
    top.run = CVector(away.x * TOP_RUN, away.y * TOP_RUN, 0.0f);

    const CVector position = pVehicle->GetPosition();
    const float radius = GetRadius(pVehicle);
    CVector place(position.x - away.x * radius * 0.8f, position.y - away.y * radius * 0.8f, position.z + 0.2f);
    CVector direction(-away.y, away.x, 0.5f);
    g_fx.AddSparks(place, direction, 12.0f, 26, CVector(0.0f, 0.0f, 0.0f), 0, 0.9f, 1.0f);
    const float distance = GetDistance(position, TheCamera.GetPosition());
    if (distance < 60.0f)
    {
        CSound::Play(SOUND_IMPACT, 0.7f * (1.0f - distance / 60.0f), GetRandom(1.1f, 1.5f));
    }

    // it breaks a bit more each time
    top.lives--;
    const int handle = CPools::GetVehicleRef(pVehicle);
    if (CUtil::GetVehicleType(pVehicle) == VEHICLE_AUTOMOBILE)
    {
        Command<Commands::POP_CAR_DOOR>(handle, rand() % 6, 1);
        Command<Commands::POP_CAR_PANEL>(handle, rand() % 7, 1);
    }
    pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - 65.0f, 300.0f);
    if (top.lives <= 0 && !isDriven)
    {
        CChaosActions::ExplodeVehicle(pVehicle);
    }
}

static void BeginSpinningTops(SChaosRun&)
{
    aTops.clear();
    bTops = true;
    bTopCamera = false;
    nTouchedByTopAt = 0;
    // they take off a bit, otherwise the ground would throw them away
    ForEachOwnVehicle(TOP_DISTANCE, [](CVehicle* pVehicle) { Launch(pVehicle, 0.05f); });
}

// where the one who drives it wants to go, as he sees it
static bool GetWantedWay(CVector& way)
{
    const CControllerState& state = controls;
    float ahead = (state.ButtonCross != 0 ? 1.0f : 0.0f) - (state.ButtonSquare != 0 ? 1.0f : 0.0f);
    float aside = state.LeftStickX / 128.0f;
    if (fabsf(ahead) < 0.1f && fabsf(aside) < 0.1f)
    {
        return false;
    }
    CVector front = TheCamera.m_mCameraMatrix.up;
    const float length = std::max(sqrtf(front.x * front.x + front.y * front.y), 0.01f);
    front = CVector(front.x / length, front.y / length, 0.0f);
    way = CVector(front.x * ahead + front.y * aside, front.y * ahead - front.x * aside, 0.0f);
    return true;
}

// the closest one to crash into: another vehicle or somebody who is walking
static CVector ChooseTopWay(CVehicle* pVehicle)
{
    const CVector position = pVehicle->GetPosition();
    CVector best = position;
    float bestDistance = 55.0f;
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pOther = pNetworkVehicle->m_pVehicle;
        if (pOther && pOther != pVehicle && pOther->m_matrix && !IsTrain(pOther) && pOther->m_nStatus != STATUS_WRECKED)
        {
            const float distance = GetDistance(pOther->GetPosition(), position);
            if (distance < bestDistance && fabsf(pOther->GetPosition().z - position.z) < 5.0f)
            {
                bestDistance = distance;
                best = pOther->GetPosition();
            }
        }
    }
    for (const auto& player : GetPlayers())
    {
        const float distance = GetDistance(player.second->GetPosition(), position) * 0.8f;
        if (!IsInVehicle(player.second) && IsOutside(player.second) && distance < bestDistance)
        {
            bestDistance = distance;
            best = player.second->GetPosition();
        }
    }
    return GetFlatDirection(position, best);
}

// true - it has just bounced
static bool CheckTopCrash(CVehicle* pVehicle, STop& top, bool isDriven)
{
    static constexpr uint32_t PAUSE_MS = 420;
    if (top.hitAt != 0 && GetTickCount() - top.hitAt < PAUSE_MS)
    {
        return false;
    }
    const CVector position = pVehicle->GetPosition();
    const float radius = GetRadius(pVehicle);
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pOther = pNetworkVehicle->m_pVehicle;
        if (!pOther || pOther == pVehicle || !pOther->m_matrix || IsTrain(pOther))
        {
            continue;
        }
        const CVector other = pOther->GetPosition();
        if (fabsf(other.z - position.z) < 2.5f && GetDistance(other, position) < (radius + GetRadius(pOther)) * 0.86f)
        {
            BounceTop(pVehicle, top, GetFlatDirection(other, position), isDriven);
            return true;
        }
    }
    // a wall has stopped it
    const float wanted = sqrtf(top.run.x * top.run.x + top.run.y * top.run.y);
    const CVector& speed = pVehicle->m_vecMoveSpeed;
    if (wanted > 0.12f && pVehicle->m_fDamageIntensity > 0.0f && speed.x * top.run.x + speed.y * top.run.y < wanted * wanted * 0.35f)
    {
        const float turn = GetRandom(-0.8f, 0.8f);
        const CVector back(-top.run.x / wanted, -top.run.y / wanted, 0.0f);
        BounceTop(pVehicle, top, CVector(back.x * cosf(turn) - back.y * sinf(turn), back.x * sinf(turn) + back.y * cosf(turn), 0.0f), isDriven);
        return true;
    }
    return false;
}

// this player is on foot and one of them has reached him
static void CheckTouchedByTop(CPlayerPed* pPlayer)
{
    if (IsInVehicle(pPlayer) || !IsOutside(pPlayer) || (nTouchedByTopAt != 0 && GetTickCount() - nTouchedByTopAt < 1300))
    {
        return;
    }
    const CVector position = pPlayer->GetPosition();
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pVehicle = pNetworkVehicle->m_pVehicle;
        if (!pVehicle || !pVehicle->m_matrix || IsTrain(pVehicle) || pVehicle->m_nStatus == STATUS_WRECKED ||
            fabsf(pVehicle->m_vecTurnSpeed.z) < 0.1f)
        {
            continue;
        }
        const CVector center = pVehicle->GetPosition();
        if (fabsf(center.z - position.z) > 2.5f || GetDistance(center, position) > GetRadius(pVehicle) * 0.8f + 0.7f)
        {
            continue;
        }
        nTouchedByTopAt = std::max<uint32_t>(GetTickCount(), 1);
        const CVector away = GetFlatDirection(center, position);
        ProtectFromFall(3000);
        Launch(pPlayer, 0.2f);
        pPlayer->m_vecMoveSpeed.x = away.x * 0.38f;
        pPlayer->m_vecMoveSpeed.y = away.y * 0.38f;
        pPlayer->m_fHealth = std::max(pPlayer->m_fHealth - 14.0f, 1.0f);
        CSound::Play(SOUND_IMPACT, 0.9f, 0.9f);
        return;
    }
}

static void ProcessSpinningTops(SChaosRun& run)
{
    const float step = GetStep();
    const float seconds = run.elapsed / 1000.0f;
    const float speed = std::min(0.12f + seconds * 0.8f, TOP_SPEED) * (Roll(run, 1) % 2 == 0 ? 1.0f : -1.0f);
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pDriven = pPlayer ? GetDrivenVehicle(pPlayer) : nullptr;
    ForEachOwnVehicle(TOP_DISTANCE,
        [&](CVehicle* pVehicle)
        {
            const bool isDriven = pVehicle == pDriven;
            const auto result = aTops.emplace(CPools::GetVehicleRef(pVehicle), STop());
            STop& top = result.first->second;
            if (result.second)
            {
                top.wasProof = pVehicle->m_nPhysicalFlags.bCollisionProof != 0;
            }
            WakeUp(pVehicle);
            pVehicle->m_nPhysicalFlags.bCollisionProof = 1;
            if (seconds > 1.2f)
            {
                CheckTopCrash(pVehicle, top, isDriven);
                if (pVehicle->m_nStatus == STATUS_WRECKED)
                {
                    return;
                }
            }
            pVehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, speed);

            CVector& move = pVehicle->m_vecMoveSpeed;
            const bool isFlying = top.hitAt != 0 && GetTickCount() - top.hitAt < 350;
            if (!isFlying && seconds > 0.8f)
            {
                CVector way;
                if (!isDriven || !GetWantedWay(way))
                {
                    way = ChooseTopWay(pVehicle);
                }
                const float part = 1.0f - expf(-0.045f * step);
                move.x += (way.x * TOP_RUN - move.x) * part;
                move.y += (way.y * TOP_RUN - move.y) * part;
                top.run = CVector(move.x, move.y, 0.0f);
            }
            move.z = std::clamp(move.z, -0.03f, 0.1f) + GRAVITY * step;
            move.z -= (move.z > 0.02f ? 0.006f : 0.0f) * step;  // what has jumped comes down
        });

    // the ones of the others, between two of their messages
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pVehicle = pNetworkVehicle->m_pVehicle;
        if (pPlayer && pVehicle && pVehicle->m_matrix && !pNetworkVehicle->m_bSyncing && !IsTrain(pVehicle) &&
            pVehicle->m_nStatus != STATUS_WRECKED && pVehicle->m_pDriver != pPlayer &&
            GetDistance(pVehicle->GetPosition(), pPlayer->GetPosition()) < TOP_DISTANCE)
        {
            pVehicle->m_vecTurnSpeed.z = speed;
        }
    }
    if (pPlayer && seconds > 1.2f)
    {
        CheckTouchedByTop(pPlayer);
    }
    ProtectFromFall(3000);
}

static void EndSpinningTops(SChaosRun&)
{
    for (const auto& top : aTops)
    {
        if (CVehicle* pVehicle = CPools::GetVehicle(top.first))
        {
            pVehicle->m_nPhysicalFlags.bCollisionProof = top.second.wasProof ? 1 : 0;
            pVehicle->m_vecTurnSpeed = pVehicle->m_vecTurnSpeed * 0.05f;
        }
    }
    aTops.clear();
    bTops = false;
}

// The camera of the game follows the back of the vehicle, so it would go around like crazy too. It stays where it was
static void HoldTopCamera(CCamera* pCamera, CPlayerPed* pPed)
{
    CMatrix& matrix = pCamera->m_mCameraMatrix;
    const CVector center = pPed->m_pVehicle->GetPosition();
    if (!bTopCamera)
    {
        bTopCamera = true;
        CVector front = matrix.up;
        front.z = std::clamp(front.z, -0.6f, 0.0f);
        vecTopCamera = matrix.pos - center;
        if (vecTopCamera.Magnitude() < 4.0f || vecTopCamera.Magnitude() > 25.0f || vecTopCamera.z < 0.5f)
        {
            vecTopCamera = front * -8.0f;
            vecTopCamera.z = 2.6f;
        }
    }
    CVector front = vecTopCamera * -1.0f;
    front.z += 0.7f;
    front.Normalise();
    CVector side(front.y, -front.x, 0.0f);  // to the right
    side.Normalise();
    matrix.right = side * -1.0f;  // to the left, as the game does it
    matrix.up = front;
    matrix.at = CVector(side.y * front.z - side.z * front.y, side.z * front.x - side.x * front.z, side.x * front.y - side.y * front.x);
    matrix.pos = center + vecTopCamera;
}

static void BeginWeightless(SChaosRun&)
{ ForEachOwnVehicle(100.0f, [](CVehicle* pVehicle) { Launch(pVehicle, 0.06f); }); }

static void ProcessWeightless(SChaosRun&)
{
    float lift = GRAVITY * 0.94f * GetStep();
    ForEachOwnVehicle(100.0f,
        [&](CVehicle* pVehicle)
        {
            if (!pVehicle->m_bIsStatic && pVehicle->m_vecMoveSpeed.z < 0.12f)
            {
                pVehicle->m_vecMoveSpeed.z += lift;
            }
        });
}

static void ProcessTurbo(SChaosRun&)
{
    const float maxSpeed = 1.5f * sqrtf(GetPower());  // 270 km/h, or more

    CPlayerPed* pPed = GetPlayer();
    CVehicle* pVehicle = pPed ? GetDrivenVehicle(pPed) : nullptr;
    if (!pVehicle || !HasWheels(pVehicle) || controls.ButtonCross < 100)
    {
        return;
    }
    CVector forward = pVehicle->m_matrix->up;
    CVector& speed = pVehicle->m_vecMoveSpeed;
    if (speed.x * forward.x + speed.y * forward.y + speed.z * forward.z < maxSpeed)
    {
        float push = 0.007f * GetPower() * GetStep();
        speed.x += forward.x * push;
        speed.y += forward.y * push;
    }
}

static void ProcessStuck(SChaosRun&)
{
    ForEachOwnVehicle(120.0f,
        [](CVehicle* pVehicle)
        {
            if (!pVehicle->m_bIsStatic)
            {
                pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, std::min(pVehicle->m_vecMoveSpeed.z, 0.0f));
                pVehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
            }
        });
}

static void BeginRepair(SChaosRun&)
{
    ForEachOwnVehicle(80.0f,
        [](CVehicle* pVehicle)
        {
            if (HasWheels(pVehicle))
            {
                Command<Commands::FIX_CAR>(CPools::GetVehicleRef(pVehicle));
            }
            pVehicle->m_fHealth = std::max(pVehicle->m_fHealth, 1000.0f);
        });
}

static std::map<int, float> glassHealth;  // vehicle -> what it had in the last frame

static void BeginGlass(SChaosRun&)
{ glassHealth.clear(); }

static void ProcessGlass(SChaosRun&)
{
    std::map<int, float> current;
    ForEachOwnVehicle(120.0f,
        [&](CVehicle* pVehicle)
        {
            int handle = CPools::GetVehicleRef(pVehicle);
            auto it = glassHealth.find(handle);
            if (it != glassHealth.end() && pVehicle->m_fHealth < it->second - 6.0f)
            {
                pVehicle->m_fHealth = std::min(pVehicle->m_fHealth, BURNING_HEALTH);
            }
            current[handle] = pVehicle->m_fHealth;
        });
    glassHealth.swap(current);
}

static void EndGlass(SChaosRun&)
{ glassHealth.clear(); }

// the driver has to go faster than 40 km/h
static void ProcessDontBrake(SChaosRun& run)
{
    static constexpr float MIN_SPEED = 0.22f;
    static constexpr float GRACE_MS = 5000.0f;
    static constexpr float MAX_SLOW_MS = 4000.0f;

    float elapsed = static_cast<float>(run.elapsed);
    float& fastAt = run.saved[0];  // when it was fast enough for the last time
    CPlayerPed* pPed = GetPlayer();
    CVehicle* pVehicle = pPed ? GetDrivenVehicle(pPed) : nullptr;
    if (!pVehicle || !HasWheels(pVehicle) || pVehicle->m_fHealth < 250.0f || elapsed < GRACE_MS)
    {
        fastAt = elapsed;
        return;
    }
    CVector speed = pVehicle->m_vecMoveSpeed;
    if (speed.Magnitude() >= MIN_SPEED)
    {
        fastAt = elapsed;
        return;
    }
    float left = MAX_SLOW_MS - (elapsed - fastAt);
    if (left > 0.0f)
    {
        SayCountdown(L"{ff5050}\u00A1ACELER\u00C1! ", static_cast<int>(left / 1000.0f) + 1);
        return;
    }
    pVehicle->m_fHealth = BURNING_HEALTH;
    Say(L"{ff5050}\u00A1Bajate que explota!", 3000);
    CSound::Play(SOUND_WRONG);
}

static void BeginEverybodyOut(SChaosRun&)
{
    static constexpr size_t MAX_PEDS = 8;

    std::vector<CPed*> aPeds = GetOwnPeds(60.0f, true);
    if (aPeds.size() > MAX_PEDS)
    {
        aPeds.resize(MAX_PEDS);
    }
    CPlayerPed* pPlayer = GetPlayer();
    if (pPlayer && IsInVehicle(pPlayer) && !IsTrain(pPlayer->m_pVehicle))
    {
        ProtectFromFall(3000);
        aPeds.push_back(pPlayer);
    }
    for (CPed* pPed : aPeds)
    {
        Command<Commands::TASK_LEAVE_ANY_CAR>(CPools::GetPedRef(pPed));
    }
}

// The players

static void ProcessBleeding(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    if (IsStep(run, 1000) && pPed && pPed->m_fHealth > 15.0f)
    {
        pPed->m_fHealth -= 2.5f * GetPower();
    }
}

static void Push(CPed* pPed, const CVector& speed)
{
    if (IsInVehicle(pPed) || IsSwimming(pPed) || pPed->m_nPhysicalFlags.bAttachedToEntity)
    {
        return;
    }
    Launch(pPed, speed.z);
    pPed->m_vecMoveSpeed.x = speed.x;
    pPed->m_vecMoveSpeed.y = speed.y;
}

static int nRecoilWeapon = 0;
static unsigned int nRecoilAmmo = 0;

static void BeginRecoil(SChaosRun&)
{ nRecoilWeapon = 0; }

// each shot throws the player back
static void ProcessRecoil(SChaosRun&)
{
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || pPed->m_nActiveWeaponSlot >= std::size(pPed->m_aWeapons))
    {
        return;
    }
    const CWeapon& weapon = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot];
    int type = static_cast<int>(weapon.m_eWeaponType);
    bool isGun = type >= WEAPON_PISTOL && type <= WEAPON_MINIGUN;
    if (isGun && type == nRecoilWeapon && weapon.m_nTotalAmmo < nRecoilAmmo)
    {
        CVector forward = pPed->m_matrix->up;
        const float power = GetPower();
        Push(pPed, CVector(-forward.x * 0.2f * power, -forward.y * 0.2f * power, 0.09f * power));
        ProtectFromFall(1500);
    }
    nRecoilWeapon = type;
    nRecoilAmmo = weapon.m_nTotalAmmo;
}

static void ProcessForcefield(SChaosRun&)
{
    static constexpr float VEHICLE_DISTANCE = 13.0f;
    static constexpr float PED_DISTANCE = 8.0f;

    float step = GetStep();
    ForEachOwnVehicle(80.0f,
        [&](CVehicle* pVehicle)
        {
            if (pVehicle->m_pDriver && pVehicle->m_pDriver->IsPlayer())
            {
                return;
            }
            CVector position = pVehicle->GetPosition();
            CPlayerPed* pPlayer = FindNearestPlayer(position, VEHICLE_DISTANCE, pVehicle);
            if (!pPlayer)
            {
                return;
            }
            CVector away = position - pPlayer->GetPosition();
            float distance = std::max(sqrtf(away.x * away.x + away.y * away.y), 0.5f);
            WakeUp(pVehicle);
            CVector& speed = pVehicle->m_vecMoveSpeed;
            const float power = GetPower();
            speed.x = std::clamp(speed.x + away.x / distance * 0.03f * power * step, -0.6f * power, 0.6f * power);
            speed.y = std::clamp(speed.y + away.y / distance * 0.03f * power * step, -0.6f * power, 0.6f * power);
            speed.z = std::min(speed.z + 0.006f * power * step, 0.25f * power);
        });
    ForEachOwnPed(60.0f,
        [&](CPed* pPed)
        {
            CVector position = pPed->GetPosition();
            CPlayerPed* pPlayer = pPed->m_nPedFlags.bIsStanding ? FindNearestPlayer(position, PED_DISTANCE) : nullptr;
            if (!pPlayer)
            {
                return;
            }
            CVector away = position - pPlayer->GetPosition();
            float distance = std::max(sqrtf(away.x * away.x + away.y * away.y), 0.5f);
            const float power = GetPower();
            Push(pPed, CVector(away.x / distance * 0.28f * power, away.y / distance * 0.28f * power, 0.13f * power));
        });
}

static CVector vecHole;
static bool bHole = false;

static void BeginBlackHole(SChaosRun&)
{
    // above the host, so it is in the same place for everybody
    CPlayerPed* pHost = CLocalPlayer::m_bIsHost ? GetPlayer() : nullptr;
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        if (!CLocalPlayer::m_bIsHost && pNetworkPlayer->m_bIsHost && pNetworkPlayer->m_pPed && pNetworkPlayer->m_pPed->m_matrix)
        {
            pHost = pNetworkPlayer->m_pPed;
        }
    }
    bHole = pHost && IsOutside(pHost);
    if (bHole)
    {
        vecHole = pHost->GetPosition();
        vecHole.z += 17.0f;
    }
}

// towards the hole and around it
static CVector GetPull(const CVector& position, float& distance)
{
    CVector direction = vecHole - position;
    distance = std::max(direction.Magnitude(), 0.5f);
    return CVector((direction.x - direction.y * 0.45f) / distance, (direction.y + direction.x * 0.45f) / distance,
        direction.z / distance);
}

static void PullPed(CPed* pPed)
{
    float distance = 0.0f;
    CVector pull = GetPull(pPed->GetPosition(), distance);
    if (distance > 60.0f)
    {
        return;
    }
    float t = std::min(0.08f * GetStep(), 1.0f);
    CVector speed = pPed->m_vecMoveSpeed;
    float strength = distance < 3.0f ? 0.1f : 0.33f;
    Push(pPed, CVector(speed.x + (pull.x * strength - speed.x) * t, speed.y + (pull.y * strength - speed.y) * t,
                   std::max(speed.z + (pull.z * strength - speed.z) * t, 0.02f)));
}

static void ProcessBlackHole(SChaosRun&)
{
    static constexpr unsigned int CORONA_ID = 0xCA05;

    if (!bHole)
    {
        return;
    }
    CCoronas::RegisterCorona(CORONA_ID, nullptr, 150, 40, 255, 255, vecHole, 9.0f, 300.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE,
        false, false, 0, 0.0f, false, 1.5f, 0, 15.0f, false, false);

    float step = GetStep();
    ForEachOwnVehicle(90.0f,
        [&](CVehicle* pVehicle)
        {
            float distance = 0.0f;
            CVector pull = GetPull(pVehicle->GetPosition(), distance);
            if (distance > 80.0f)
            {
                return;
            }
            WakeUp(pVehicle);
            CVector& speed = pVehicle->m_vecMoveSpeed;
            const float limit = 0.5f * sqrtf(GetPower());
            float force = 0.02f * GetPower() * step;
            speed.x = std::clamp(speed.x + pull.x * force, -limit, limit);
            speed.y = std::clamp(speed.y + pull.y * force, -limit, limit);
            speed.z = std::clamp(speed.z + pull.z * force, -limit, limit * 0.8f);
        });
    ForEachOwnPed(70.0f, PullPed);

    CPlayerPed* pPlayer = GetPlayer();
    if (pPlayer && IsOutside(pPlayer) && !IsInVehicle(pPlayer))
    {
        ProtectFromFall(4000);
        PullPed(pPlayer);
    }
}

// everything flies away
static void EndBlackHole(SChaosRun&)
{
    if (!bHole)
    {
        return;
    }
    bHole = false;
    auto getSpeed = [](const CVector& position, float strength)
    {
        CVector away = position - vecHole;
        float distance = std::max(away.Magnitude(), 0.5f);
        return CVector(away.x / distance * strength, away.y / distance * strength, 0.2f);
    };
    ForEachOwnVehicle(90.0f,
        [&](CVehicle* pVehicle)
        {
            if (!pVehicle->m_bIsStatic && GetDistance(pVehicle->GetPosition(), vecHole) < 30.0f)
            {
                pVehicle->m_vecMoveSpeed = getSpeed(pVehicle->GetPosition(), 0.45f * GetPower());
            }
        });
    auto pushPed = [&](CPed* pPed)
    {
        if (GetDistance(pPed->GetPosition(), vecHole) < 30.0f)
        {
            Push(pPed, getSpeed(pPed->GetPosition(), 0.3f));
        }
    };
    ForEachOwnPed(70.0f, pushPed);
    if (CPlayerPed* pPlayer = GetPlayer())
    {
        ProtectFromFall(5000);
        if (IsOutside(pPlayer))
        {
            pushPed(pPlayer);
        }
    }
}

static void ProcessWind(SChaosRun& run)
{
    float angle = Roll(run, 1, 0.0f, 6.28f);
    CVector wind(cosf(angle), sinf(angle), 0.0f);
    CPlayerPed* pPlayer = GetPlayer();
    float step = GetStep();
    const float power = GetPower();
    ForEachOwnVehicle(75.0f,
        [&](CVehicle* pVehicle)
        {
            bool isMine = pPlayer && pVehicle->m_pDriver == pPlayer;
            if (!isMine)
            {
                WakeUp(pVehicle);
                pVehicle->m_vecMoveSpeed.z += 0.003f * step;  // it would be stopped by its own brakes otherwise
            }
            float force = (isMine ? 0.0035f : 0.009f) * GetPower() * step;
            CVector& speed = pVehicle->m_vecMoveSpeed;
            if (speed.x * wind.x + speed.y * wind.y < 0.5f * GetPower())
            {
                speed.x += wind.x * force;
                speed.y += wind.y * force;
            }
        });
    if (IsStep(run, 1100))
    {
        ForEachOwnPed(75.0f, [&](CPed* pPed) { Push(pPed, CVector(wind.x * 0.2f * power, wind.y * 0.2f * power, 0.08f * power)); });
        if (pPlayer && IsOutside(pPlayer))
        {
            Push(pPlayer, CVector(wind.x * 0.15f * power, wind.y * 0.15f * power, 0.06f * power));
            ProtectFromFall(1500);
        }
    }
}

static void ProcessNoPolice(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    CWanted* pWanted = pPed ? FindPlayerWanted(0) : nullptr;
    if (IsStep(run, 500) && pWanted && pWanted->m_nWantedLevel != 0)
    {
        pPed->CheatWantedLevel(0);
    }
}

// The pedestrians

static std::vector<int> aFallenPeds;

static void BeginPedRain(SChaosRun&)
{ aFallenPeds.clear(); }

// they are the ones from around the corner
static void ProcessPedRain(SChaosRun& run)
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!IsStep(run, static_cast<uint32_t>(900.0f / GetPower())) || !pPlayer || !IsOutside(pPlayer))
    {
        return;
    }
    std::vector<CPed*> aPeds = GetOwnPeds(120.0f);
    aPeds.erase(std::remove_if(aPeds.begin(), aPeds.end(),
                    [](CPed* pPed)
                    {
                        int handle = CPools::GetPedRef(pPed);
                        return !IsOutside(pPed) || std::find(aFallenPeds.begin(), aFallenPeds.end(), handle) != aFallenPeds.end();
                    }),
        aPeds.end());
    if (aPeds.empty())
    {
        return;
    }
    CPed* pPed = aPeds[rand() % aPeds.size()];
    aFallenPeds.push_back(CPools::GetPedRef(pPed));

    float angle = GetRandom(0.0f, 6.28f);
    float distance = GetRandom(2.0f, 9.0f);
    CVector position = pPlayer->GetPosition() + CVector(cosf(angle) * distance, sinf(angle) * distance, 26.0f);
    pPed->Teleport(position, false);
    pPed->UpdateRwMatrix();
    pPed->m_nPedFlags.bIsStanding = false;
    pPed->m_nPedFlags.bWasStanding = false;
    pPed->m_vecMoveSpeed = CVector(0.0f, 0.0f, -0.1f);
}

static void EndPedRain(SChaosRun&)
{ aFallenPeds.clear(); }

static void BeginCrowd(SChaosRun&)
{
    static constexpr size_t MAX_PEDS = 14;

    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer))
    {
        return;
    }
    CVector center = pPlayer->GetPosition();
    std::vector<CPed*> aPeds = GetOwnPeds(120.0f);
    for (size_t i = 0; i < aPeds.size() && i < MAX_PEDS; i++)
    {
        float angle = 6.28f * i / std::min(aPeds.size(), MAX_PEDS);
        float distance = i % 2 == 0 ? 3.0f : 4.6f;
        CVector position = center + CVector(cosf(angle) * distance, sinf(angle) * distance, 0.0f);
        bool isFound = false;
        float ground = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 2.0f, &isFound, nullptr);
        if (!isFound || fabsf(ground - center.z) > 4.0f || !IsOutside(aPeds[i]))
        {
            continue;
        }
        position.z = ground + 1.0f;
        aPeds[i]->Teleport(position, false);
        aPeds[i]->UpdateRwMatrix();
    }
}

static void ProcessRichPeds(SChaosRun& run)
{
    static constexpr short MONEY = 3000;

    if (!IsStep(run, 1000))
    {
        return;
    }
    // the ones of the others too: the money appears where they die, in the game of each player
    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        CPed* pPed = pPool->GetAt(i);
        if (IsRandomPed(pPed))
        {
            pPed->m_nMoneyCount = MONEY;
        }
    }
}

static void ProcessBalloons(SChaosRun& run)
{
    static constexpr uint32_t RISING_MS = 6000;

    float speed = run.elapsed < RISING_MS ? 0.06f : GRAVITY * GetStep();
    ForEachOwnPed(80.0f,
        [&](CPed* pPed)
        {
            if (IsOutside(pPed))
            {
                pPed->m_nPedFlags.bIsStanding = false;
                pPed->m_nPedFlags.bWasStanding = false;
                pPed->m_vecMoveSpeed.z = std::max(pPed->m_vecMoveSpeed.z, speed);
            }
        });
}

// The places which the missions use, all of them are open from the beginning of the game
static const CVector aPlaces[] = {
    CVector(1528.2f, -1358.0f, 330.0f),  // the roof of the highest tower
    CVector(2319.8f, 61.7f, 25.5f),      // Palomino Creek
    CVector(1292.7f, 271.1f, 18.6f),     // Montgomery
    CVector(681.2f, -478.2f, 15.3f),     // Dillimore
    CVector(868.5f, -29.7f, 62.2f),      // the cabin of Catalina
    CVector(1038.2f, -1335.2f, 12.6f),   // the doughnuts
    CVector(2741.9f, -1993.2f, 12.4f),   // Playa del Seville
    CVector(1559.8f, 14.4f, 23.2f),      // the road in the hills
    CVector(1898.7f, -1996.1f, 12.5f),   // El Corona
};

static void BeginTrip(SChaosRun& run)
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer) || CGame::currArea != 0)
    {
        return;
    }
    // all of them to the same place, next to each other
    int index = 0;
    for (const auto& player : GetPlayers())
    {
        if (player.second == pPlayer)
        {
            break;
        }
        index++;
    }
    CVector position = aPlaces[Roll(run, 1) % std::size(aPlaces)];
    position.x += 1.3f * (index % 3);
    position.y += 1.3f * (index / 3);
    position.z += 1.2f;
    CEmoteSync::Stop();
    Command<Commands::LOAD_SCENE>(position.x, position.y, position.z);
    Teleport(pPlayer, position);
    ProtectFromFall(4000);
}

// The games

enum eExtraOrder
{
    ORDER_JUMP,
    ORDER_DUCK,
    ORDER_FREEZE,
    ORDER_GO,
    ORDER_HIT,
    ORDER_COUNT
};

static constexpr uint32_t ROUND_MS = 5500;
static constexpr uint32_t ORDER_FROM_MS = 900;
static constexpr uint32_t ORDER_UNTIL_MS = 4200;

struct SSimon
{
    int round = -1;
    bool isDriving = false;
    bool isPassenger = false;
    bool isDone = false;  // what the order says
    bool isMoved = false;
    bool isJudged = false;
};
static SSimon simon;

static bool IsSimonSaying(const SChaosRun& run, int round)
{ return Roll(run, 200 + round) % 4 != 0; }

static int GetOrder(const SChaosRun& run, int round)
{
    int order = static_cast<int>(Roll(run, 100 + round) % ORDER_COUNT);
    // it is easy to break these ones without wanting to
    bool isTricky = order == ORDER_FREEZE || order == ORDER_GO;
    return isTricky && !IsSimonSaying(run, round) ? ORDER_JUMP : order;
}

static bool IsOrderDone(int order, bool isDriving)
{
    switch (order)
    {
        case ORDER_JUMP:
            return isDriving ? controls.ShockButtonL != 0 : controls.ButtonSquare != 0;
        case ORDER_DUCK:
            return isDriving ? controls.ButtonSquare != 0 : controls.ShockButtonL != 0;
        case ORDER_GO:
            return isDriving ? controls.ButtonCross != 0 : abs(controls.LeftStickX) > 60 || abs(controls.LeftStickY) > 60;
        case ORDER_HIT:
            return isDriving ? abs(controls.LeftStickX) > 60 : controls.ButtonCircle != 0;
        default:
            return false;
    }
}

static bool IsAnythingPressed()
{
    return abs(controls.LeftStickX) > 40 || abs(controls.LeftStickY) > 40 || controls.ButtonSquare != 0 ||
           controls.ButtonCross != 0 || controls.ButtonCircle != 0 || controls.ButtonTriangle != 0 || controls.ShockButtonL != 0;
}

static void BeginSimon(SChaosRun&)
{ simon = SSimon(); }

static void ProcessSimon(SChaosRun& run)
{
    static constexpr const wchar_t* aOnFoot[ORDER_COUNT] = {
        L"SALT\u00C1", L"AGACHATE", L"NO TOQUES NADA", L"CORR\u00C9", L"PEG\u00C1 O DISPAR\u00C1"};
    static constexpr const wchar_t* aDriving[ORDER_COUNT] = {
        L"TOC\u00C1 BOCINA", L"FREN\u00C1", L"NO TOQUES NADA", L"ACELER\u00C1", L"DOBL\u00C1"};

    CPlayerPed* pPed = GetPlayer();
    int round = static_cast<int>(run.elapsed / ROUND_MS);
    uint32_t time = run.elapsed % ROUND_MS;
    if (!pPed)
    {
        simon.round = -1;
        return;
    }
    bool isDriving = GetDrivenVehicle(pPed) != nullptr;
    if (round != simon.round)
    {
        simon = SSimon();
        simon.round = round;
        simon.isDriving = isDriving;
        simon.isPassenger = IsInVehicle(pPed) && !isDriving;
        simon.isJudged = simon.isPassenger || time > ORDER_FROM_MS;  // too late for this one
        if (!simon.isJudged)
        {
            CSound::Play(SOUND_VOTE_CAST);
        }
    }
    if (simon.isPassenger)
    {
        return;
    }

    int order = GetOrder(run, round);
    bool isSimon = IsSimonSaying(run, round);
    if (!simon.isJudged && time < ORDER_UNTIL_MS)
    {
        std::wstring text = simon.isDriving ? aDriving[order] : aOnFoot[order];
        Say((isSimon ? L"{63c7e8}Sim\u00F3n dice: {ffffff}" : L"{ffffff}") + text, 200);
        if (time >= ORDER_FROM_MS)
        {
            simon.isDone = simon.isDone || IsOrderDone(order, simon.isDriving);
            simon.isMoved = simon.isMoved || IsAnythingPressed();
        }
        return;
    }
    if (simon.isJudged)
    {
        return;
    }
    simon.isJudged = true;
    if (isDriving != simon.isDriving || CPad::GetPad(0)->DisablePlayerControls != 0)
    {
        return;
    }

    bool isRight = order == ORDER_FREEZE ? !simon.isMoved : simon.isDone == isSimon;
    if (isRight)
    {
        Say(L"{9aff9a}\u00A1Bien!", 1100);
        CSound::Play(SOUND_RIGHT);
        return;
    }
    CSound::Play(SOUND_WRONG);
    Say(isSimon ? L"{ff5050}\u00A1Perdiste!" : L"{ff5050}\u00A1Perdiste! {ffffff}Sim\u00F3n no dijo nada", 1200);
    if (CVehicle* pVehicle = GetDrivenVehicle(pPed))
    {
        Launch(pVehicle, 0.42f * GetPower());
    }
    else
    {
        Launch(pPed, 0.75f * GetPower());
        ProtectFromFall(4000);
    }
}

static void BeginRoulette(SChaosRun& run)
{ run.saved[0] = 0.0f; }

// one out of six, and everybody sees who it was
static void ProcessRoulette(SChaosRun& run)
{
    static constexpr uint32_t SHOT_AT_MS = 4000;

    if (run.elapsed < SHOT_AT_MS)
    {
        SayCountdown(L"{ff5050}Ruleta rusa: ", static_cast<int>((SHOT_AT_MS - run.elapsed) / 1000 + 1));
        return;
    }
    if (run.saved[0] != 0.0f)
    {
        return;
    }
    run.saved[0] = 1.0f;
    CPlayerPed* pLocal = GetPlayer();
    if (!pLocal || run.elapsed > SHOT_AT_MS + 1500)
    {
        return;
    }
    bool isMe = false;
    for (const auto& player : GetPlayers())
    {
        if (Roll(run, player.first) % 6 != 0)
        {
            continue;
        }
        isMe = isMe || player.second == pLocal;
        if (GetDistance(player.second->GetPosition(), pLocal->GetPosition()) < 150.0f)
        {
            Explode(player.second->GetPosition());
        }
    }
    Say(isMe ? L"{ff5050}\u00A1PUM!" : L"{9aff9a}Clic... {ffffff}te salvaste", 2200);
    CSound::Play(isMe ? SOUND_BOOM : SOUND_CLICK);
}

static std::vector<std::wstring> aCredits;
static float fCredits = 0.0f;  // how much of them has passed, 0 - 1
static bool bCredits = false;

static void BeginCredits(SChaosRun& run)
{
    static const wchar_t* aRoles[] = {L"Protagonista", L"Doble de riesgo", L"El que choca todos los autos", L"Peat\u00F3n n\u00FAmero 3",
        L"Villano", L"Director de explosiones", L"El que se cae de la moto", L"Vestuario y peinados"};

    aCredits = {L"{ffc850}F I N", L"", L"Con la actuaci\u00F3n de", L""};
    std::vector<std::pair<uint32_t, std::string>> aNames{{CNetworkPlayerManager::m_localPlayerId.value(), CLocalPlayer::m_Name}};
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        aNames.emplace_back(pNetworkPlayer->m_playerId.value(), pNetworkPlayer->GetName());
    }
    std::sort(aNames.begin(), aNames.end());
    size_t role = Roll(run, 1) % std::size(aRoles);
    for (const auto& name : aNames)
    {
        aCredits.push_back(std::wstring(L"{63c7e8}") + aRoles[role++ % std::size(aRoles)]);
        aCredits.push_back(L"{ffffff}" + CUnicode::ConvertUtf8ToUtf16(name.second));
        aCredits.push_back(L"");
    }
    for (const wchar_t* line : {L"{63c7e8}Catering", L"{ffffff}El panchero de Grove Street", L"", L"{63c7e8}Sonido",
             L"{ffffff}Un tipo que grita en la vereda", L"", L"{ffffff}Ning\u00FAn peat\u00F3n fue lastimado", L"{ffffff}(mentira)", L"",
             L"{ffc850}Gracias por jugar"})
    {
        aCredits.push_back(line);
    }
    bCredits = true;
}

static void ProcessCredits(SChaosRun& run)
{
    const SChaosEffect* pEffect = CChaosEffects::Find(run.id);
    fCredits = static_cast<float>(run.elapsed) / static_cast<float>(pEffect->durationMs);
}

static void EndCredits(SChaosRun&)
{ bCredits = false; }

static void DrawCredits()
{
    float width = static_cast<float>(RsGlobal.maximumWidth);
    float height = static_cast<float>(RsGlobal.maximumHeight);
    DrawBox(0.0f, 0.0f, width, height, CRGBA(0, 0, 0, 120));
    if (!CBigFont::Begin())
    {
        return;
    }
    float line = CBigFont::GetHeight(BIG_FONT_MEDIUM) * 1.35f;
    float y = height - fCredits * (height + line * aCredits.size());
    for (const std::wstring& text : aCredits)
    {
        if (y > -line && y < height && !text.empty())
        {
            CBigFont::DrawSegments(BIG_FONT_MEDIUM, text, (width - CBigFont::GetSegmentsWidth(BIG_FONT_MEDIUM, text)) / 2.0f,
                y + line * 0.5f);
        }
        y += line;
    }
    CBigFont::End();
}

struct SExtraCell
{
    int x;
    int y;
    bool operator==(const SExtraCell& other) const { return x == other.x && y == other.y; }
};

static constexpr int SNAKE_WIDTH = 22;
static constexpr int SNAKE_HEIGHT = 14;
static constexpr size_t SNAKE_START = 4;
static constexpr int APPLE_MONEY = 200;

static std::deque<SExtraCell> aSnake;  // the head is the first one
static SExtraCell snakeDirection{1, 0};
static SExtraCell snakeTurn{1, 0};  // for the next step
static SExtraCell apple{0, 0};
static int nApples = 0;
static bool bSnake = false;

static bool IsSnakeAt(const SExtraCell& cell)
{ return std::find(aSnake.begin(), aSnake.end(), cell) != aSnake.end(); }

static void PlaceApple()
{
    do
    {
        apple = {rand() % SNAKE_WIDTH, rand() % SNAKE_HEIGHT};
    } while (IsSnakeAt(apple));
}

static void RestartSnake()
{
    aSnake.clear();
    for (size_t i = 0; i < SNAKE_START; i++)
    {
        aSnake.push_back({SNAKE_WIDTH / 2 - static_cast<int>(i), SNAKE_HEIGHT / 2});
    }
    snakeDirection = {1, 0};
    snakeTurn = snakeDirection;
    PlaceApple();
}

static void BeginSnake(SChaosRun&)
{
    bSnake = true;
    nApples = 0;
    RestartSnake();
}

// The same keys move the player and the snake, that is the joke
static void SteerSnake(bool isDriving)
{
    int x = abs(controls.LeftStickX) > 50 ? (controls.LeftStickX > 0 ? 1 : -1) : 0;
    int y = abs(controls.LeftStickY) > 50 ? (controls.LeftStickY > 0 ? 1 : -1) : 0;
    if (isDriving && y == 0)
    {
        y = controls.ButtonCross != 0 ? -1 : (controls.ButtonSquare != 0 ? 1 : 0);
    }
    // never straight back
    if (x != 0 && snakeDirection.x == 0)
    {
        snakeTurn = {x, 0};
    }
    else if (y != 0 && snakeDirection.y == 0)
    {
        snakeTurn = {0, y};
    }
}

static void ProcessSnake(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    SteerSnake(pPed && GetDrivenVehicle(pPed));
    if (!IsStep(run, 190))
    {
        return;
    }
    snakeDirection = snakeTurn;
    SExtraCell head{aSnake.front().x + snakeDirection.x, aSnake.front().y + snakeDirection.y};
    if (head.x < 0 || head.x >= SNAKE_WIDTH || head.y < 0 || head.y >= SNAKE_HEIGHT || IsSnakeAt(head))
    {
        CSound::Play(SOUND_WRONG, 0.7f);
        RestartSnake();
        return;
    }
    aSnake.push_front(head);
    if (!(head == apple))
    {
        aSnake.pop_back();
        return;
    }
    nApples++;
    CSound::Play(SOUND_COIN, 0.8f, 1.0f + 0.04f * std::min(nApples - 1, 15));
    CWorld::Players[0].m_nMoney += APPLE_MONEY;
    if (aSnake.size() > SNAKE_WIDTH * SNAKE_HEIGHT / 2)
    {
        RestartSnake();  // nobody will get here, but there has to be a place for the next one
        return;
    }
    PlaceApple();
}

static void EndSnake(SChaosRun&)
{ bSnake = false; }

static void DrawSnake()
{
    float cell = RsGlobal.maximumHeight * 0.021f;
    float left = cell * 1.5f;  // on the right there are the names of the effects
    float top = RsGlobal.maximumHeight * 0.42f;
    DrawBox(left - 3.0f, top - 3.0f, cell * SNAKE_WIDTH + 6.0f, cell * SNAKE_HEIGHT + 6.0f, CRGBA(255, 255, 255, 200));
    DrawBox(left, top, cell * SNAKE_WIDTH, cell * SNAKE_HEIGHT, CRGBA(12, 28, 12, 235));
    DrawBox(left + apple.x * cell, top + apple.y * cell, cell - 1.0f, cell - 1.0f, CRGBA(235, 60, 60, 255));
    for (size_t i = 0; i < aSnake.size(); i++)
    {
        DrawBox(left + aSnake[i].x * cell, top + aSnake[i].y * cell, cell - 1.0f, cell - 1.0f,
            i == 0 ? CRGBA(190, 255, 120, 255) : CRGBA(90, 200, 90, 255));
    }
    if (CBigFont::Begin())
    {
        std::wstring text = L"{ffffff}Manzanas: {ffc850}" + std::to_wstring(nApples) + L" {ffffff}($" +
                            std::to_wstring(APPLE_MONEY) + L" cada una)";
        CBigFont::DrawSegments(BIG_FONT_SMALL, text, left, top - CBigFont::GetHeight(BIG_FONT_SMALL) * 0.5f - 9.0f);
        CBigFont::End();
    }
}

// The camera

enum eView
{
    VIEW_NORMAL,
    VIEW_FROM_ABOVE,
    VIEW_FISH_EYE,
    VIEW_ZOOM,
};

static int nView = VIEW_NORMAL;
static float fViewHeight = 0.0f;
static float fFov = 0.0f;

static void BeginView(SChaosRun& run)
{
    nView = GetParam(run);
    fViewHeight = 4.0f;
    fFov = 70.0f;
}

static void EndView(SChaosRun&)
{ nView = VIEW_NORMAL; }

void CChaosExtra::MoveCamera(CCamera* pCamera)
{
    CPlayerPed* pPed = GetPlayer();
    if (bTops && pPed && IsInVehicle(pPed) && !CCutsceneMgr::ms_running && !TheCamera.m_bWideScreenOn)
    {
        HoldTopCamera(pCamera, pPed);
        return;
    }
    if (nView == VIEW_NORMAL || !pPed || CCutsceneMgr::ms_running)
    {
        return;
    }
    float t = std::min(CTimer::ms_fTimeStep * 0.06f, 1.0f);
    if (nView != VIEW_FROM_ABOVE)
    {
        // it is calculated again in each frame, so there is nothing to put back
        fFov += ((nView == VIEW_FISH_EYE ? 112.0f : 26.0f) - fFov) * t;
        CDraw::ms_fFOV = fFov;
        return;
    }
    if (!IsOutside(pPed) || CGame::currArea != 0)
    {
        return;  // only the roof would be seen
    }

    CVehicle* pVehicle = IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
    CVector speed = pVehicle ? pVehicle->m_vecMoveSpeed : CVector(0.0f, 0.0f, 0.0f);
    float height = pVehicle ? 24.0f + 22.0f * std::min(speed.Magnitude(), 1.0f) : 17.0f;
    fViewHeight += (height - fViewHeight) * t;

    // up on the screen is where the player would go with the key up
    CVector front = pCamera->m_aCams[pCamera->m_nActiveCam].m_vecFront;
    float length = sqrtf(front.x * front.x + front.y * front.y);
    CVector up = length > 0.05f ? CVector(front.x / length, front.y / length, 0.0f) : CVector(0.0f, 1.0f, 0.0f);

    CMatrix& matrix = pCamera->m_mCameraMatrix;
    matrix.right = CVector(-up.y, up.x, 0.0f);  // to the left, as the game does it
    matrix.up = CVector(0.0f, 0.0f, -1.0f);
    matrix.at = up;
    matrix.pos = pPed->GetPosition() + CVector(0.0f, 0.0f, fViewHeight);
}

void CChaosExtra::ReadControls(CPad* pPad)
{ controls = pPad->NewState; }

void CChaosExtra::Draw()
{
    if (bCredits)
    {
        DrawCredits();
    }
    if (bSnake)
    {
        DrawSnake();
    }
    if (static_cast<int32_t>(nMessageUntil - GetTickCount()) > 0)
    {
        CChaosHud::DrawMessage(sMessage, 0.36f);
    }
}

static constexpr uint32_t S = 1000;

static const SChaosEffect aEffects[] = {
    {78, L"Desde arriba, como en el GTA 2", 30 * S, CHAOS_GROUP_CAMERA, false, BeginView, nullptr, EndView, VIEW_FROM_ABOVE},
    {79, L"Ojo de pez", 30 * S, CHAOS_GROUP_CAMERA, false, BeginView, nullptr, EndView, VIEW_FISH_EYE},
    {80, L"Zoom pegado", 20 * S, CHAOS_GROUP_CAMERA, false, BeginView, nullptr, EndView, VIEW_ZOOM},
    {88, L"Cr\u00E9ditos finales", 28 * S, CHAOS_GROUP_SCREEN, false, BeginCredits, ProcessCredits, EndCredits},
    {89, L"Viborita", 45 * S, CHAOS_GROUP_SCREEN, false, BeginSnake, ProcessSnake, EndSnake},
    {96, L"Autos gigantes", 45 * S, CHAOS_GROUP_VEHICLE_LOOK, false, BeginVehicleLook, nullptr, EndVehicleLook, LOOK_GIANT},
    {97, L"Autos de juguete", 45 * S, CHAOS_GROUP_VEHICLE_LOOK, false, BeginVehicleLook, nullptr, EndVehicleLook, LOOK_TINY},
    {98, L"Autos aplastados", 45 * S, CHAOS_GROUP_VEHICLE_LOOK, false, BeginVehicleLook, nullptr, EndVehicleLook, LOOK_FLAT},
    {99, L"Ruedas gigantes", 45 * S, CHAOS_GROUP_VEHICLE_LOOK, false, BeginVehicleLook, nullptr, EndVehicleLook,
        LOOK_BIG_WHEELS},
    {100, L"Pista de hielo", 30 * S, CHAOS_GROUP_NONE, false, BeginIce, nullptr, EndIce},
    {101, L"\u00A1Beyblades!", 20 * S, CHAOS_GROUP_VEHICLES, true, BeginSpinningTops, ProcessSpinningTops, EndSpinningTops},
    {102, L"Autos sin peso", 18 * S, CHAOS_GROUP_VEHICLES, false, BeginWeightless, ProcessWeightless, nullptr},
    {103, L"Turbo a fondo", 35 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessTurbo, nullptr},
    {104, L"Se clavan todos los autos", 7 * S, CHAOS_GROUP_VEHICLES, false, nullptr, ProcessStuck, nullptr},
    {105, L"Taller gratis: autos como nuevos", 0, CHAOS_GROUP_NONE, false, BeginRepair, nullptr, nullptr},
    {106, L"Autos de cristal: un golpe y explotan", 35 * S, CHAOS_GROUP_VEHICLES, true, BeginGlass, ProcessGlass, EndGlass},
    {107, L"\u00A1No frenes! El auto explota", 35 * S, CHAOS_GROUP_VEHICLES, true, nullptr, ProcessDontBrake, nullptr},
    {108, L"\u00A1Todos abajo!", 0, CHAOS_GROUP_NONE, false, BeginEverybodyOut, nullptr, nullptr},
    {118, L"P\u00E9rdida de sangre", 30 * S, CHAOS_GROUP_NONE, false, nullptr, ProcessBleeding, nullptr},
    {119, L"Cada tiro te empuja", 40 * S, CHAOS_GROUP_NONE, false, BeginRecoil, ProcessRecoil, nullptr},
    {120, L"Campo de fuerza", 30 * S, CHAOS_GROUP_PLACE, false, nullptr, ProcessForcefield, nullptr},
    {121, L"Agujero negro", 18 * S, CHAOS_GROUP_PLACE, true, BeginBlackHole, ProcessBlackHole, EndBlackHole},
    {122, L"Viento huracanado", 25 * S, CHAOS_GROUP_PLACE, false, nullptr, ProcessWind, nullptr},
    {123, L"La polic\u00EDa est\u00E1 de paro", 60 * S, CHAOS_GROUP_NONE, false, nullptr, ProcessNoPolice, nullptr},
    {126, L"Llueven peatones", 18 * S, CHAOS_GROUP_PEDS, false, BeginPedRain, ProcessPedRain, EndPedRain},
    {127, L"Vienen todos los peatones", 0, CHAOS_GROUP_PEDS, false, BeginCrowd, nullptr, nullptr},
    {128, L"Peatones millonarios", 45 * S, CHAOS_GROUP_NONE, false, nullptr, ProcessRichPeds, nullptr},
    {129, L"Peatones globo", 14 * S, CHAOS_GROUP_PEDS, false, nullptr, ProcessBalloons, nullptr},
    {130, L"Viaje sorpresa", 0, CHAOS_GROUP_PLACE, false, BeginTrip, nullptr, nullptr},
    {132, L"Sim\u00F3n dice", 33 * S, CHAOS_GROUP_CONTROLS, false, BeginSimon, ProcessSimon, nullptr},
    {133, L"Ruleta rusa", 7 * S, CHAOS_GROUP_NONE, true, BeginRoulette, ProcessRoulette, nullptr},
    {134, L"Autos de papel", 45 * S, CHAOS_GROUP_VEHICLE_LOOK, false, BeginVehicleLook, nullptr, EndVehicleLook, LOOK_PAPER},
};

const SChaosEffect* CChaosExtra::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
