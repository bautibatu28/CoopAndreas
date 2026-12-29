#include "stdafx.h"
#include "CCurse.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosTools.h"
#include "CErrandCrew.h"
#include "CErrandPlaces.h"
#include "CLocalPeds.h"
#include "CSceneTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CVenues.h"
#include <CTimeCycle.h>

using namespace ChaosTools;
using SceneTools::Smooth;

static constexpr float COMES_IN = 7.0f;  // s
static constexpr float GOES_IN = 6.0f;
static constexpr float FROZEN_AT = 0.4f;  // the clock
static constexpr uint32_t BELL_MS = 21000;
static constexpr uint32_t HAUNT_MS = 38000;
static constexpr uint32_t STALL_MS = 95000;

static float fPower = 0.0f;
static uint32_t nLastAt = 0;
static int nDrone = 0;
static std::vector<int> aStaring;  // handles, of the ones this player moves

float CCurse::GetPower()
{ return fPower; }

int CCurse::GetFood()
{
    static int nFood = -2;
    if (nFood == -2)
    {
        nFood = CVenues::LoadModel(L"caos", L"milanesa");
    }
    return nFood;
}

static float GetClock()  // s, the same for everybody
{ return (g_serverTime % 3600000) / 1000.0f; }

// The colours

static void Mix(unsigned short& value, float target, float power)
{ value = static_cast<unsigned short>(std::clamp(value + (target - value) * power, 0.0f, 255.0f)); }

void CCurse::ChangeColours()
{
    if (fPower <= 0.0f || CGame::currArea != 0)
    {
        return;
    }
    const float power = Smooth(fPower);
    const float beat = 0.86f + 0.14f * sinf(GetClock() * 0.9f);  // slowly, like somebody who breathes
    CColourSet& colours = CTimeCycle::m_CurrentColours;
    Mix(colours.m_nSkyTopRed, 46.0f * beat, power);
    Mix(colours.m_nSkyTopGreen, 0.0f, power);
    Mix(colours.m_nSkyTopBlue, 4.0f, power);
    Mix(colours.m_nSkyBottomRed, 196.0f * beat, power);
    Mix(colours.m_nSkyBottomGreen, 18.0f, power);
    Mix(colours.m_nSkyBottomBlue, 8.0f, power);
    Mix(colours.m_nLowCloudsRed, 88.0f, power);
    Mix(colours.m_nLowCloudsGreen, 4.0f, power);
    Mix(colours.m_nLowCloudsBlue, 4.0f, power);
    Mix(colours.m_nFluffyCloudsBottomRed, 110.0f, power);
    Mix(colours.m_nFluffyCloudsBottomGreen, 8.0f, power);
    Mix(colours.m_nFluffyCloudsBottomBlue, 6.0f, power);

    const auto mix = [power](float& value, float target, float part) { value += (target - value) * power * part; };
    mix(colours.m_fWaterRed, 120.0f, 1.0f);
    mix(colours.m_fWaterGreen, 0.0f, 1.0f);
    mix(colours.m_fWaterBlue, 4.0f, 1.0f);
    // there has to be enough light to drive
    mix(colours.m_fAmbientRed, 0.34f, 0.8f);
    mix(colours.m_fAmbientGreen, 0.10f, 0.8f);
    mix(colours.m_fAmbientBlue, 0.10f, 0.8f);
    mix(colours.m_fAmbientRed_Obj, 0.62f, 0.75f);
    mix(colours.m_fAmbientGreen_Obj, 0.30f, 0.75f);
    mix(colours.m_fAmbientBlue_Obj, 0.28f, 0.75f);
    mix(colours.m_fDirectionalRed, 0.75f, 0.7f);
    mix(colours.m_fDirectionalGreen, 0.16f, 0.7f);
    mix(colours.m_fDirectionalBlue, 0.12f, 0.7f);
    mix(colours.m_fFarClip, std::min(colours.m_fFarClip, 430.0f), 1.0f);
    mix(colours.m_fFogStart, std::min(colours.m_fFogStart, 25.0f), 1.0f);
}

// The people

static bool IsDriver(CPed* pPed)
{ return pPed->m_nPedFlags.bInVehicle; }

static void Release()
{
    for (int handle : aStaring)
    {
        CPed* pPed = CPools::GetPed(handle);
        if (IsRandomPed(pPed) && !IsDriver(pPed))
        {
            Command<Commands::CLEAR_CHAR_TASKS>(handle);
            Command<Commands::TASK_WANDER_STANDARD>(handle);
        }
    }
    aStaring.clear();
}

static void Stare(CPlayerPed* pPlayer)
{
    static constexpr float SEES_FROM = 24.0f;
    static constexpr size_t MAX_STARING = 14;
    static uint32_t nLookedAt = 0;
    if (GetTickCount() - nLookedAt < 900)
    {
        return;
    }
    nLookedAt = GetTickCount();
    const int player = CPools::GetPedRef(pPlayer);
    for (size_t i = 0; i < aStaring.size();)
    {
        CPed* pPed = CPools::GetPed(aStaring[i]);
        const bool isHere = IsRandomPed(pPed) && !IsDriver(pPed);
        const float distance = isHere ? GetDistance(pPed->GetPosition(), pPlayer->GetPosition()) : 0.0f;
        if (isHere && distance < SEES_FROM * 1.5f)
        {
            Command<Commands::TASK_TURN_CHAR_TO_FACE_CHAR>(aStaring[i], player);
            i++;
            continue;
        }
        if (isHere)
        {
            Command<Commands::CLEAR_CHAR_TASKS>(aStaring[i]);
            Command<Commands::TASK_WANDER_STANDARD>(aStaring[i]);
        }
        aStaring.erase(aStaring.begin() + i);
    }
    for (CPed* pPed : GetOwnPeds(SEES_FROM))
    {
        const int handle = CPools::GetPedRef(pPed);
        const bool isBusy = pPed->m_nPedType == PED_TYPE_COP || pPed->m_nPedType == PED_TYPE_MEDIC || pPed->m_nPedType == PED_TYPE_FIREMAN ||
                            pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT);
        if (aStaring.size() >= MAX_STARING || isBusy || !IsRandomPed(pPed) || std::find(aStaring.begin(), aStaring.end(), handle) != aStaring.end())
        {
            continue;
        }
        Command<Commands::CLEAR_CHAR_TASKS>(handle);
        Command<Commands::TASK_TURN_CHAR_TO_FACE_CHAR>(handle, player);
        aStaring.push_back(handle);
    }
}

// red eyes, also the ones of the dead
static void DrawEyes(float power)
{
    static constexpr unsigned int HEAD = 5;
    static constexpr float SEEN_FROM = 42.0f;
    const CVector camera = TheCamera.GetPosition();
    int count = 0;
    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize && count < 26; i++)
    {
        CPed* pPed = pPool->GetAt(i);
        if (!pPed || !pPed->m_matrix || !pPed->m_pRwObject || pPed->IsPlayer() || !pPed->IsAlive() || IsDriver(pPed) || CLocalPeds::IsOurs(pPed) ||
            GetDistance(pPed->GetPosition(), camera) > SEEN_FROM || !pPed->IsVisible())
        {
            continue;
        }
        RwV3d head{};
        pPed->GetBonePosition(head, HEAD, false);
        const CVector centre(head.x, head.y, head.z);
        const CVector ahead(-std::sin(pPed->m_fCurrentRotation), std::cos(pPed->m_fCurrentRotation), 0.0f);
        const CVector side(ahead.y, -ahead.x, 0.0f);
        CVector way = camera - centre;
        const float distance = way.Magnitude();
        if (distance > SEEN_FROM || distance < 0.4f || (way.x * ahead.x + way.y * ahead.y) / distance < 0.15f || (centre - pPed->GetPosition()).Magnitude() > 1.6f)
        {
            continue;  // from behind they aren't seen
        }
        count++;
        const float size = 0.055f + 0.0022f * distance;
        for (float x : {-0.036f, 0.036f})
        {
            C3dShapes::AddGlow(centre + ahead * 0.125f + side * x + CVector(0.0f, 0.0f, 0.075f), size, {255.0f, 24.0f, 8.0f, 255.0f * power});
        }
    }
}

// What the dead have eaten goes up to the sky

static float GetHash(int a, int b, int c)
{
    uint32_t hash = static_cast<uint32_t>(a) * 73856093u ^ static_cast<uint32_t>(b) * 19349663u ^ static_cast<uint32_t>(c) * 83492791u;
    hash = (hash ^ hash >> 13) * 1274126177u;
    return ((hash ^ hash >> 16) & 0xFFFF) / 65535.0f;
}

static void ShowSouls(const CVector& viewer, float power)
{
    static constexpr float CELL = 17.0f;
    static constexpr float HIGHEST = 34.0f;
    static constexpr float PERIOD = 26.0f;
    const int food = CCurse::GetFood();
    if (food < 0)
    {
        return;
    }
    const float clock = GetClock();
    const int x0 = static_cast<int>(floorf(viewer.x / CELL));
    const int y0 = static_cast<int>(floorf(viewer.y / CELL));
    for (int x = x0 - 2; x <= x0 + 2; x++)
    {
        for (int y = y0 - 2; y <= y0 + 2; y++)
        {
            const float place = clock / PERIOD + GetHash(x, y, 1);
            const int round = static_cast<int>(place);
            const float part = place - round;
            if (GetHash(x, y, round * 7 + 2) > 0.55f)
            {
                continue;  // not everywhere
            }
            const float turn = clock * 0.7f + GetHash(x, y, 3) * 6.28f;
            CMatrix matrix;
            matrix.SetRotate(0.5f * sinf(turn * 0.6f), 0.4f, turn);
            const float size = 1.5f * Smooth(part * 8.0f) * Smooth((1.0f - part) * 6.0f) * power;
            if (size < 0.05f)
            {
                continue;
            }
            matrix.right *= size;
            matrix.up *= size;
            matrix.at *= size;
            matrix.pos = CVector((x + 0.15f + 0.7f * GetHash(x, y, round * 7 + 4)) * CELL, (y + 0.15f + 0.7f * GetHash(x, y, round * 7 + 5)) * CELL,
                viewer.z - 1.5f + HIGHEST * part);
            CVenues::ShowModel(food, matrix, 0.95f);
        }
    }
}

static CVector GetWayToMoon()
{
    const CVector& target = ErrandPlaces::aPlaces[ErrandShared::SITE_FIGHT].centre;
    const CVector camera = TheCamera.GetPosition();
    CVector way(target.x - camera.x, target.y - camera.y, 0.0f);
    const float distance = std::max(way.Magnitude(), 1.0f);
    const float height = distance < 700.0f ? 0.42f + 0.5f * (1.0f - distance / 700.0f) : 0.42f;
    way = CVector(way.x / distance, way.y / distance, height);
    way *= 1.0f / way.Magnitude();
    return way;
}

static float GetMoonDistance()
{
    RwCamera* pCamera = TheCamera.m_pRwCamera;
    return pCamera ? std::clamp(pCamera->farPlane * 0.82f, 60.0f, 340.0f) : 300.0f;
}

static void ShowMoon(float power)
{
    const int food = CCurse::GetFood();
    if (food < 0)
    {
        return;
    }
    const CVector way = GetWayToMoon();
    const float distance = GetMoonDistance();
    const float size = distance * 0.42f * Smooth(power * 1.4f - 0.4f);
    if (size < 1.0f)
    {
        return;
    }
    // its flat side looks at the player, and it turns slowly
    const float turn = GetClock() * 0.05f;
    CVector right(way.y, -way.x, 0.0f);
    right *= 1.0f / std::max(right.Magnitude(), 0.01f);
    const CVector up(-(right.y * way.z), right.x * way.z, right.y * way.x - right.x * way.y);
    CMatrix matrix;
    matrix.right = (right * std::cos(turn) + up * std::sin(turn)) * size;
    matrix.up = (up * std::cos(turn) - right * std::sin(turn)) * size;
    matrix.at = way * -size;
    matrix.pos = TheCamera.GetPosition() + way * distance;
    CVenues::ShowModel(food, matrix, 1.0f, true);
}

// What is heard

static void ProcessSounds(float power)
{
    static uint32_t nBell = 0;
    static uint32_t nWhisperAt = 0;
    if (nDrone == 0)
    {
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_CURSE))
        {
            nDrone = CSound::PlayClip(pClip, 0.0f, true);
        }
    }
    const float level = (CGame::currArea != 0 ? 0.25f : 0.5f) * power;
    CSound::SetClipVolume(nDrone, level, level);

    const uint32_t bell = g_serverTime / BELL_MS;
    if (bell != nBell)
    {
        if (nBell != 0 && power > 0.5f)
        {
            if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_CURSE_BELL))
            {
                CSound::PlayClip(pClip, 0.65f * power);
            }
        }
        nBell = bell;
    }
    const uint32_t now = GetTickCount();
    if (nWhisperAt == 0)
    {
        nWhisperAt = now + 9000;
    }
    else if (static_cast<int32_t>(now - nWhisperAt) >= 0)
    {
        nWhisperAt = now + 14000 + rand() % 16000;
        if (const ClipPtr pClip = CChaosFiles::GetClip(rand() % 2 == 0 ? FILE_CURSE_WHISPER : FILE_CURSE_WHISPER_2))
        {
            const int clip = CSound::PlayClip(pClip, 0.0f);
            const float side = rand() % 2 == 0 ? 1.0f : 0.25f;
            CSound::SetClipVolume(clip, 0.7f * power * side, 0.7f * power * (1.25f - side));
        }
    }
}

// The car dies for a moment, in the middle of the road

static uint32_t nStalledAt = 0;
static int nStalled = 0;

static void ProcessStall(CPlayerPed* pPlayer, bool canDisturb)
{
    static constexpr uint32_t STALL_LASTS_MS = 2600;
    static uint32_t nNextAt = 0;
    const uint32_t now = GetTickCount();
    CVehicle* pVehicle = nStalled != 0 ? CPools::GetVehicle(nStalled) : nullptr;
    if (nStalled != 0)
    {
        if (pVehicle && now - nStalledAt < STALL_LASTS_MS && canDisturb)
        {
            pVehicle->m_nVehicleFlags.bEngineOn = false;
            pVehicle->m_nVehicleFlags.bLightsOn = false;
            return;
        }
        if (pVehicle)
        {
            pVehicle->m_nVehicleFlags.bEngineOn = true;
        }
        nStalled = 0;
        return;
    }
    if (nNextAt == 0)
    {
        nNextAt = now + STALL_MS / 2;
    }
    CVehicle* pDriven = IsInVehicle(pPlayer) ? GetDrivenVehicle(pPlayer) : nullptr;
    if (!canDisturb || !pDriven || pDriven->m_nVehicleSubType != VEHICLE_AUTOMOBILE || !pDriven->m_nVehicleFlags.bEngineOn ||
        static_cast<int32_t>(now - nNextAt) < 0)
    {
        return;
    }
    nNextAt = now + STALL_MS + rand() % 40000;
    nStalled = CPools::GetVehicleRef(pDriven);
    nStalledAt = now;
    if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_CURSE_BELL))
    {
        CSound::PlayClip(pClip, 0.8f);
    }
}

static void Hush()
{
    CSound::StopClip(nDrone);
    nDrone = 0;
}

void CCurse::Process(float wanted, bool canDisturb)
{
    const uint32_t now = GetTickCount();
    const float step = std::min(now - nLastAt, 200u) / 1000.0f;
    nLastAt = now;
    const bool wasOn = fPower > 0.0f;
    fPower += std::clamp(wanted - fPower, -step / GOES_IN, step / COMES_IN);
    if (fPower <= 0.0f)
    {
        if (wasOn)
        {
            Release();
            Hush();
        }
        return;
    }
    ProcessSounds(fPower);
    if (fPower > FROZEN_AT && wanted > 0.0f)
    {
        CClock::ms_nGameClockHours = 0;
        CClock::ms_nGameClockMinutes = 0;
    }
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return;
    }
    ProcessStall(pPlayer, canDisturb && fPower > 0.9f);
    if (CGame::currArea != 0)
    {
        return;
    }
    Stare(pPlayer);
    ShowSouls(TheCamera.GetPosition(), Smooth(fPower));
    ShowMoon(fPower);

    static uint32_t nHauntAt = 0;
    if (nHauntAt == 0 || !canDisturb)
    {
        nHauntAt = now + HAUNT_MS;
    }
    else if (fPower > 0.9f && static_cast<int32_t>(now - nHauntAt) >= 0 && !IsInVehicle(pPlayer))
    {
        nHauntAt = now + HAUNT_MS + rand() % 20000;
        CErrandCrew::Haunt(pPlayer);
    }
}

void CCurse::DrawInWorld()
{
    if (fPower <= 0.05f || CGame::currArea != 0)
    {
        return;
    }
    const float power = Smooth(fPower);
    DrawEyes(power);
    if (GetFood() >= 0)
    {
        const CVector way = GetWayToMoon();
        const float distance = GetMoonDistance() * 1.02f;
        C3dShapes::AddGlow(TheCamera.GetPosition() + way * distance, distance * 0.2f, {255.0f, 120.0f, 40.0f, 90.0f * power});
    }
}

void CCurse::Reset()
{
    fPower = 0.0f;
    Release();
    Hush();
    nStalled = 0;
}

void CCurse::Forget()
{
    aStaring.clear();
    nStalled = 0;
}
