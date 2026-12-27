#include "stdafx.h"
#include "CChaosWatch.h"
#include "CAimSync.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CUnicode.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"

using namespace ChaosTools;

static constexpr uintptr_t DISPLAY_HUD_ADDRESS = 0xA444A0;        // CTheScripts::bDisplayHud
static constexpr uintptr_t DONT_DISPLAY_RADAR_ADDRESS = 0xBAA3FB;  // CHud::bScriptDontDisplayRadar

static constexpr uint32_t DURATION_MS = 20000;
static constexpr float FAR_AWAY = 200.0f;  // the map around him isn't loaded here
static constexpr float FALLING_SPEED = 0.25f;

static bool bIsOnAir = false;
static bool bWasWatching = false;
static playerid_t streamer{};
static uint32_t nEndsAt = 0;
static CVector vecFront;
static CVector vecTarget;
static float fDistance = 4.0f;

static float Dot(const CVector& a, const CVector& b)
{ return a.x * b.x + a.y * b.y + a.z * b.z; }

static CVector Cross(const CVector& a, const CVector& b)
{ return CVector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

static bool IsMe()
{ return streamer.valid() && streamer == CNetworkPlayerManager::m_localPlayerId; }

static CPlayerPed* GetStreamer()
{
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(streamer);
    CPlayerPed* pPed = pNetworkPlayer ? pNetworkPlayer->m_pPed : nullptr;
    return pPed && pPed->m_matrix && pPed->m_pRwObject ? pPed : nullptr;
}

// Everybody chooses the same one, so also the ones who are dead now are counted
static playerid_t ChooseStreamer(const SChaosRun& run)
{
    std::vector<playerid_t> aIds = {CNetworkPlayerManager::m_localPlayerId};
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        aIds.push_back(pNetworkPlayer->m_playerId);
    }
    std::sort(aIds.begin(), aIds.end(), [](const playerid_t& a, const playerid_t& b) { return a.value() < b.value(); });
    return aIds[Roll(run, 5) % aIds.size()];
}

// a pilot would crash without looking, and somebody who falls would never see the ground
static bool IsFlying(CPlayerPed* pPed)
{
    if (!IsInVehicle(pPed))
    {
        return !pPed->m_nPedFlags.bIsStanding && fabsf(pPed->m_vecMoveSpeed.z) > FALLING_SPEED;
    }
    CVehicle* pVehicle = pPed->m_pVehicle;
    return pVehicle->m_nVehicleSubType == VEHICLE_PLANE || pVehicle->m_nVehicleSubType == VEHICLE_HELI;
}

static bool IsWatching()
{
    if (!bIsOnAir || IsMe() || CCutsceneMgr::ms_running || TheCamera.m_bWideScreenOn || CPad::GetPad(0)->DisablePlayerControls != 0)
    {
        return false;
    }
    CPlayerPed* pPed = GetPlayer();
    return pPed && GetStreamer() && !IsFlying(pPed);
}

static void SetHud(bool isVisible)
{
    *reinterpret_cast<bool*>(DISPLAY_HUD_ADDRESS) = isVisible;
    *reinterpret_cast<bool*>(DONT_DISPLAY_RADAR_ADDRESS) = !isVisible;
}

static void LookFrom(CPlayerPed* pWho, CPlayerPed* pOther)
{
    if (CGame::currArea != pWho->m_nAreaCode)
    {
        Command<Commands::SET_AREA_VISIBLE>(static_cast<int>(pWho->m_nAreaCode));
    }
    CVector position = pWho->GetPosition();
    if (GetDistance(position, pOther->GetPosition()) > FAR_AWAY)
    {
        Command<Commands::LOAD_SCENE>(position.x, position.y, position.z);
    }
}

static void StopWatching()
{
    if (!bWasWatching)
    {
        return;
    }
    bWasWatching = false;
    SetHud(true);
    SetInvincible(false);
    if (CPlayerPed* pPed = GetPlayer())
    {
        CPlayerPed* pStreamer = GetStreamer();
        LookFrom(pPed, pStreamer ? pStreamer : pPed);
    }
}

static bool CanWatch()
{ return !CNetworkPlayerManager::m_pPlayers.empty() && !CCutsceneMgr::ms_running && !TheCamera.m_bWideScreenOn; }

static void BeginWatch(SChaosRun& run)
{
    if (CNetworkPlayerManager::m_pPlayers.empty())
    {
        return;
    }
    streamer = ChooseStreamer(run);
    bIsOnAir = true;
    nEndsAt = GetTickCount() + DURATION_MS - std::min(run.elapsed, DURATION_MS);
    CAimSync::ms_bWatched = IsMe();
}

static void ProcessWatch(SChaosRun&)
{
    if (!IsWatching())
    {
        StopWatching();
        return;
    }
    CPlayerPed* pPed = GetPlayer();
    CPlayerPed* pStreamer = GetStreamer();
    if (!bWasWatching)
    {
        bWasWatching = true;
        vecFront = CVector(0.0f, 0.0f, 0.0f);
        LookFrom(pStreamer, pPed);
    }
    else if (CGame::currArea != pStreamer->m_nAreaCode)
    {
        Command<Commands::SET_AREA_VISIBLE>(static_cast<int>(pStreamer->m_nAreaCode));  // he has gone through a door
    }
    SetHud(false);
    SetInvincible(true);

    CVector position = pStreamer->GetPosition();
    plugin::Call<0x4045B0, const CVector*>(&position);  // CIplStore::AddIplsNeededAtPosn, it has to be asked for in each frame
}

static void EndWatch(SChaosRun&)
{
    StopWatching();
    bIsOnAir = false;
    streamer = playerid_t();
    CAimSync::ms_bWatched = false;
}

bool CChaosWatch::HoldControls(CPad* pPad)
{
    if (!bWasWatching || !IsWatching() || FrontEndMenuManager.m_bMenuActive)
    {
        return false;
    }
    short start = pPad->NewState.Start;
    pPad->NewState = CControllerState{};
    pPad->NewState.Start = start;
    CPlayerPed* pPed = GetPlayer();
    if (pPed && GetDrivenVehicle(pPed))
    {
        pPad->NewState.RightShoulder1 = 255;  // the handbrake
    }
    return true;
}

void CChaosWatch::MoveCamera(CCamera* pCamera)
{
    if (!bWasWatching || !IsWatching())
    {
        return;
    }
    CPlayerPed* pPed = GetStreamer();
    const auto& snapshot = CNetworkPlayerManager::GetPlayer(streamer)->m_cameraSnapshot;
    bool isAiming = snapshot.cameraMode == MODE_AIMWEAPON || snapshot.cameraMode == MODE_AIMWEAPON_FROMCAR ||
                    snapshot.cameraMode == MODE_AIMWEAPON_ATTACHED;
    bool isInVehicle = IsInVehicle(pPed);

    // Only the direction is taken from his camera. The place comes from where he is seen here, otherwise it would shake
    CVector front(snapshot.front.x, snapshot.front.y, snapshot.front.z);
    if (!(front.Magnitude() > 0.5f))
    {
        front = CVector(-sinf(pPed->m_fCurrentRotation), cosf(pPed->m_fCurrentRotation), -0.15f);
    }
    front.Normalise();
    front.z = std::clamp(front.z, -0.93f, 0.93f);
    CVector target = isInVehicle ? pPed->m_pVehicle->GetPosition() : pPed->GetPosition();
    target.z += isInVehicle ? 1.0f : 0.65f;
    float distance = isAiming ? 2.3f : 3.6f;
    if (isInVehicle)
    {
        CColModel* pColModel = pPed->m_pVehicle->GetColModel();
        distance = std::clamp(pColModel ? pColModel->m_boundSphere.m_fRadius * 2.4f : 7.0f, 4.0f, 30.0f);
    }

    float t = std::min(CTimer::ms_fTimeStep * 0.16f, 1.0f);
    if (vecFront.Magnitude() < 0.5f || GetDistance(vecTarget, target) > 40.0f)
    {
        vecFront = front;
        fDistance = distance;
    }
    vecTarget = target;
    vecFront = vecFront + (front - vecFront) * t;
    if (vecFront.Magnitude() < 0.05f)
    {
        vecFront = front;  // he has turned around at once
    }
    vecFront.Normalise();
    fDistance += (distance - fDistance) * t;

    CVector place = target - vecFront * fDistance;
    CColPoint point{};
    CEntity* pWall = nullptr;
    if (CWorld::ProcessLineOfSight(target, place, point, pWall, true, false, false, false, false, true, true, false))
    {
        float free = std::max((point.m_vecPoint - target).Magnitude() - 0.3f, 0.6f);
        place = target - vecFront * std::min(free, fDistance);
    }

    CVector side = Cross(vecFront, CVector(0.0f, 0.0f, 1.0f));
    side.Normalise();
    CVector up = Cross(side, vecFront);
    CMatrix& matrix = pCamera->m_mCameraMatrix;
    matrix.right = side * -1.0f;  // to the left, as the game does it
    matrix.up = vecFront;
    matrix.at = up;
    matrix.pos = place;
    CDraw::ms_fFOV = 70.0f;
}

static SBigText Text(float x, float y, const SShapeColor& color, float scale)
{
    SBigText text;
    text.x = x;
    text.y = y;
    text.scale = scale;
    text.red = static_cast<uint8_t>(color.red);
    text.green = static_cast<uint8_t>(color.green);
    text.blue = static_cast<uint8_t>(color.blue);
    return text;
}

// a small sign with a red light in the upper part of the screen, and the time that is left
void CChaosWatch::Draw()
{
    if (!bIsOnAir || !CBigFont::IsReady())
    {
        return;
    }
    bool isMe = IsMe();
    if (!isMe && !bWasWatching)
    {
        return;
    }

    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float left = std::clamp(static_cast<float>(static_cast<int32_t>(nEndsAt - GetTickCount())) / DURATION_MS, 0.0f, 1.0f);
    std::wstring title = L"EN VIVO";
    std::wstring line;
    if (isMe)
    {
        size_t count = CNetworkPlayerManager::m_pPlayers.size();
        line = count == 1 ? L"Te est\u00E1 mirando 1 jugador" : L"Te est\u00E1n mirando " + std::to_wstring(count) + L" jugadores";
    }
    else
    {
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(streamer);
        line = (pNetworkPlayer ? CUnicode::ConvertUtf8ToUtf16(pNetworkPlayer->GetName()) : L"?") + L" te invit\u00F3 a ver su partida";
    }

    const float titleWidth = CBigFont::GetWidth(BIG_FONT_NORMAL, title);
    const float lineWidth = CBigFont::GetWidth(BIG_FONT_NORMAL, line);
    const float height = 52.0f * unit;
    const float lean = 12.0f * unit;
    const float badge = titleWidth + 74.0f * unit;
    const float width = badge + lineWidth + 60.0f * unit;
    const float x = (RsGlobal.maximumWidth - width) * 0.5f;
    const float y = RsGlobal.maximumHeight * (isMe ? 0.205f : 0.045f);

    // it only breathes slowly, it never flashes
    const float light = 0.7f + 0.3f * sinf(GetTickCount() % 100000 / 1000.0f * 3.0f);
    Shapes::Leaning(x + 4.0f * unit, y + 5.0f * unit, width, height, lean, {0.0f, 0.0f, 0.0f, 0.4f}, {0.0f, 0.0f, 0.0f, 0.4f});
    Shapes::Leaning(x, y, width, height, lean, {18.0f, 20.0f, 32.0f, 0.92f}, {36.0f, 18.0f, 44.0f, 0.92f});
    Shapes::Leaning(x, y, badge, height, lean, {196.0f, 24.0f, 44.0f, 1.0f}, {232.0f, 46.0f, 62.0f, 1.0f});
    Shapes::Turned(x + 32.0f * unit, y + height * 0.5f, 15.0f * unit, 15.0f * unit, 0.785f, {255.0f, 255.0f, 255.0f, light});
    Shapes::Box(x, y + height - 4.0f * unit, width * left, 4.0f * unit, {255.0f, 255.0f, 255.0f, 0.85f});
    Shapes::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    CBigFont::Draw(BIG_FONT_NORMAL, title, Text(x + 50.0f * unit + titleWidth * 0.5f, y + height * 0.47f, {255.0f, 255.0f, 255.0f}, 1.0f));
    CBigFont::Draw(BIG_FONT_NORMAL, line, Text(x + badge + 26.0f * unit + lineWidth * 0.5f, y + height * 0.47f, {255.0f, 240.0f, 214.0f}, 1.0f));
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    {150, L"\u00A1Te invitaron a ver!", DURATION_MS, CHAOS_GROUP_CAMERA, false, BeginWatch, ProcessWatch, EndWatch, 0, CanWatch},
};

const SChaosEffect* CChaosWatch::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
