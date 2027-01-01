#include "stdafx.h"
#include "CFirstPerson.h"
#include "CChaosEffects.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include <CScene.h>

static constexpr unsigned int BONE_ID_HEAD = 5;

// The head bone is at the base of the skull. Everything that is closer than the near plane isn't drawn, this is what
// hides the player's own head
static constexpr float EYES_UP = 0.09f;
static constexpr float EYES_FORWARD = 0.06f;
static constexpr float NEAR_CLIP_ON_FOOT = 0.25f;
static constexpr float NEAR_CLIP_IN_VEHICLE = 0.2f;

static constexpr float SMOOTHING_SPEED = 14.0f;  // 1/s
static constexpr float TURN_START_ANGLE = 0.7f;
static constexpr float TURN_STOP_ANGLE = 0.1f;

// the bumper camera hides the vehicle
static constexpr int BUMPER_ZOOM = 0;
static constexpr int CLOSE_ZOOM = 1;

static constexpr float MAX_YAW = 2.6f;
static constexpr float MIN_PITCH = -0.9f;
static constexpr float MAX_PITCH = 1.0f;
static constexpr float SIDE_YAW = 1.4f;             // the keys to look to the sides
static constexpr uint32_t CENTER_AFTER_MS = 1500;  // without the mouse, it looks forward again if the vehicle is moving
static constexpr float MOVING_SPEED = 0.06f;
static constexpr float BIKE_LEAN = 0.45f;          // how much of the leaning of a bike is seen

// The head goes with the vehicle, so a vehicle that spins like a top would be only a flashing blur
static constexpr float DIZZY_TURN_SPEED = 0.11f;
static constexpr uint32_t DIZZY_MS = 900;

static const uintptr_t aFind3rdPersonTargetCalls[] = {
    0x60B703, 0x61F06D, 0x627E34, 0x628469, 0x62AD98, 0x73E8CC, 0x7403BE};

static float Dot(const CVector& a, const CVector& b)
{ return a.x * b.x + a.y * b.y + a.z * b.z; }

static CVector Cross(const CVector& a, const CVector& b)
{ return CVector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

static void __fastcall CCamera__CalculateDerivedValues_Hook(CCamera* This, SKIP_EDX, bool mirror, bool oriented)
{
    CFirstPerson::MoveCamera(This);
    CChaosEffects::MoveCamera(This);
    plugin::CallMethod<0x5150E0, CCamera*, bool, bool>(This, mirror, oriented);
}

// The bullets fly to the point under the crosshair, so it has to be looked for from where the player really looks
static void __fastcall CCamera__Find3rdPersonCamTargetVector_Hook(
    CCamera* This, SKIP_EDX, float range, float x, float y, float z, CVector* pSource, CVector* pTarget)
{
    CCam& cam = This->m_aCams[This->m_nActiveCam];
    CVector original = cam.m_vecSource;
    CVector eyes;
    if (CFirstPerson::GetAimSource(This, eyes))
    {
        cam.m_vecSource = eyes;
    }
    plugin::CallMethod<0x514970, CCamera*, float, float, float, float, CVector*, CVector*>(
        This, range, x, y, z, pSource, pTarget);
    cam.m_vecSource = original;
}

void CFirstPerson::Init()
{
    patch::RedirectCall(0x52C983, CCamera__CalculateDerivedValues_Hook);
    for (uintptr_t address : aFind3rdPersonTargetCalls)
    {
        patch::RedirectCall(address, CCamera__Find3rdPersonCamTargetVector_Hook);
    }
}

bool CFirstPerson::WndProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message != WM_KEYDOWN || wParam != TOGGLE_KEY || (lParam & (1 << 30)) != 0)
    {
        return false;
    }
    if ((!CNetwork::m_bAuthenticated && !ms_bEnabled) || CChat::m_bInputActive || FrontEndMenuManager.m_bMenuActive || !FindPlayerPed(0))
    {
        return false;
    }

    if (!ms_bForced || ms_bCanSwitch)
    {
        SetEnabled(!ms_bEnabled);
    }
    return true;
}

void CFirstPerson::SetEnabled(bool isEnabled)
{
    ms_bEnabled = isEnabled;
    ms_bWasInVehicle = false;  // choose the bumper camera if the player is in a vehicle
    if (!ms_bEnabled && ms_nSavedCarZoom >= 0)
    {
        TheCamera.m_nCarZoom = ms_nSavedCarZoom;
        ms_nSavedCarZoom = -1;
    }
}

void CFirstPerson::SetForced(bool isForced, bool canSwitch)
{
    ms_bCanSwitch = canSwitch;
    if (isForced == ms_bForced)
    {
        return;
    }
    ms_bForced = isForced;
    if (isForced)
    {
        ms_bEnabledBefore = ms_bEnabled;
    }
    SetEnabled(isForced || ms_bEnabledBefore);
}

void CFirstPerson::SetEyes(const CVector* pEyes, float roll)
{
    ms_bOwnEyes = pEyes != nullptr;
    ms_fOwnRoll = roll;
    if (pEyes)
    {
        ms_vecOwnEyes = *pEyes;
    }
}

bool CFirstPerson::IsUsable(CCamera* pCamera)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!ms_bEnabled || !pPed || !pPed->m_pRwObject || !pPed->m_pIntelligence || !pPed->IsAlive() ||
        CCutsceneMgr::ms_running || pCamera->m_bWideScreenOn || CEmoteSync::IsDancing() ||
        CWorld::PlayerInFocus != 0)
    {
        return false;
    }

    eCamMode mode = pCamera->m_aCams[pCamera->m_nActiveCam].m_nMode;
    if (pPed->m_nPedFlags.bInVehicle)
    {
        return IsUsableInVehicle(pPed, mode);
    }
    return (mode == MODE_FOLLOWPED || mode == MODE_AIMWEAPON || mode == MODE_AIMWEAPON_ATTACHED) &&
           !pPed->m_pIntelligence->GetTaskSwim();
}

bool CFirstPerson::IsUsableInVehicle(CPlayerPed* pPed, eCamMode mode)
{
    CVehicle* pVehicle = pPed->m_pVehicle;
    if (!pVehicle || !pVehicle->m_matrix || CWorld::Players[0].m_pRemoteVehicle)
    {
        return false;
    }
    switch (pVehicle->m_nModelIndex)
    {
        case MODEL_RHINO:  // the camera aims the cannon
        case MODEL_FIRETRUK:
        case MODEL_SWATVAN:
            return false;
    }

    uint32_t now = GetTickCount();
    if (pVehicle->m_vecTurnSpeed.Magnitude() > DIZZY_TURN_SPEED)
    {
        ms_nDizzyAt = std::max<uint32_t>(now, 1);
    }
    if (ms_nDizzyAt != 0 && now - ms_nDizzyAt < DIZZY_MS)
    {
        return false;
    }
    ms_nDizzyAt = 0;
    return mode == MODE_CAM_ON_A_STRING || mode == MODE_BEHINDCAR || mode == MODE_BEHINDBOAT || mode == MODE_1STPERSON ||
           mode == MODE_AIMWEAPON_FROMCAR;
}

CVector CFirstPerson::FindEyes(CPlayerPed* pPed, const CVector& front)
{
    RwV3d head{};
    pPed->GetBonePosition(head, BONE_ID_HEAD, true);

    CVector eyes(head.x, head.y, head.z + EYES_UP);
    float length = sqrtf(front.x * front.x + front.y * front.y);
    if (length > 0.01f)
    {
        eyes.x += front.x / length * EYES_FORWARD;
        eyes.y += front.y / length * EYES_FORWARD;
    }

    // take the shaking of the animations away
    CVector position = pPed->GetPosition();
    CVector offset(eyes.x - position.x, eyes.y - position.y, eyes.z - position.z);
    if (ms_bActive)
    {
        float t = std::min(CTimer::ms_fTimeStep / 50.0f * SMOOTHING_SPEED, 1.0f);
        ms_vecOffset.x += (offset.x - ms_vecOffset.x) * t;
        ms_vecOffset.y += (offset.y - ms_vecOffset.y) * t;
        ms_vecOffset.z += (offset.z - ms_vecOffset.z) * t;
    }
    else
    {
        ms_vecOffset = offset;
    }
    return CVector(position.x + ms_vecOffset.x, position.y + ms_vecOffset.y, position.z + ms_vecOffset.z);
}

// From the seat. Without the shaking of the animations, and never a frame behind the vehicle
CVector CFirstPerson::FindEyesInVehicle(CPlayerPed* pPed)
{
    const CMatrix& vehicle = *pPed->m_pVehicle->m_matrix;
    RwV3d head{};
    pPed->GetBonePosition(head, BONE_ID_HEAD, true);

    // plugin-sdk calls `up` the direction to the front, and `at` the one to the top
    CVector difference = CVector(head.x, head.y, head.z) - vehicle.pos;
    CVector offset(Dot(difference, vehicle.right), Dot(difference, vehicle.up) + EYES_FORWARD,
        Dot(difference, vehicle.at) + EYES_UP);
    if (ms_bActive && ms_pVehicle == pPed->m_pVehicle)
    {
        float t = std::min(CTimer::ms_fTimeStep / 50.0f * SMOOTHING_SPEED, 1.0f);
        ms_vecOffset = ms_vecOffset + (offset - ms_vecOffset) * t;
    }
    else
    {
        ms_vecOffset = offset;
    }
    return vehicle.pos + vehicle.right * ms_vecOffset.x + vehicle.up * ms_vecOffset.y + vehicle.at * ms_vecOffset.z;
}

// where the head is turned to, relative to the vehicle
void CFirstPerson::ProcessLook(CPlayerPed* pPed)
{
    CVehicle* pVehicle = pPed->m_pVehicle;
    CPad* pPad = CPad::GetPad(0);
    uint32_t now = GetTickCount();
    float seconds = std::min(CTimer::ms_fTimeStep / 50.0f, 0.1f);

    if (ms_pVehicle != pVehicle)
    {
        ms_fYaw = ms_fPitch = ms_fKeysYaw = 0.0f;
        ms_nMouseAt = 0;
    }

    bool isAircraft = pVehicle->m_nVehicleSubType == VEHICLE_PLANE || pVehicle->m_nVehicleSubType == VEHICLE_HELI;
    bool isMouseFree = isAircraft ? !CVehicle::m_bEnableMouseFlying : !CVehicle::m_bEnableMouseSteering;
    const CMouseControllerState& mouse = CPad::NewMouseControllerState;
    if ((isMouseFree || pVehicle->m_pDriver != pPed) && (mouse.x != 0.0f || mouse.y != 0.0f))
    {
        ms_fYaw = std::clamp(ms_fYaw - 3.0f * mouse.x * CCamera::m_fMouseAccelHorzntal, -MAX_YAW, MAX_YAW);
        ms_fPitch = std::clamp(ms_fPitch + 4.0f * mouse.y * CCamera::m_fMouseAccelVertical, MIN_PITCH, MAX_PITCH);
        ms_nMouseAt = now;
    }
    else if (now - ms_nMouseAt > CENTER_AFTER_MS && pVehicle->m_vecMoveSpeed.Magnitude() > MOVING_SPEED)
    {
        float t = std::min(seconds * 3.0f, 1.0f);
        ms_fYaw -= ms_fYaw * t;
        ms_fPitch -= ms_fPitch * t;
    }

    bool isLeft = pPad->GetLookLeft();
    bool isRight = pPad->GetLookRight();
    float target = 0.0f;
    if (pPad->GetLookBehindForCar() || (isLeft && isRight))
    {
        target = MAX_YAW;
    }
    else if (isLeft != isRight)
    {
        target = isLeft ? SIDE_YAW : -SIDE_YAW;
    }
    ms_fKeysYaw += (target - ms_fKeysYaw) * std::min(seconds * 12.0f, 1.0f);
}

void CFirstPerson::TurnWithVehicle(CCamera* pCamera, CVehicle* pVehicle)
{
    const CMatrix& vehicle = *pVehicle->m_matrix;
    CVector forward = vehicle.up;
    CVector top = vehicle.at;
    if (pVehicle->m_nVehicleType == VEHICLE_BIKE && top.z > 0.3f)
    {
        top = top * BIKE_LEAN + CVector(0.0f, 0.0f, 1.0f) * (1.0f - BIKE_LEAN);
        top = top - forward * Dot(top, forward);
        top.Normalise();
    }
    CVector side = Cross(forward, top);  // to the right

    float yaw = std::clamp(ms_fYaw + ms_fKeysYaw, -MAX_YAW, MAX_YAW);
    CVector level = forward * cosf(yaw) - side * sinf(yaw);
    CVector front = level * cosf(ms_fPitch) + top * sinf(ms_fPitch);
    CVector up = top * cosf(ms_fPitch) - level * sinf(ms_fPitch);
    front.Normalise();
    up.Normalise();

    CMatrix& matrix = pCamera->m_mCameraMatrix;
    // the matrix of the camera has the side the other way around
    CVector right = Cross(up, front);
    if (Dot(Cross(matrix.at, matrix.up), matrix.right) < 0.0f)
    {
        right = right * -1.0f;
    }
    matrix.right = right;
    matrix.up = front;
    matrix.at = up;
}

void CFirstPerson::MoveCamera(CCamera* pCamera)
{
    if (!IsUsable(pCamera))
    {
        ms_bActive = false;
        return;
    }

    CPlayerPed* pPed = FindPlayerPed(0);
    const CCam& cam = pCamera->m_aCams[pCamera->m_nActiveCam];
    if (pPed->m_nPedFlags.bInVehicle)
    {
        ms_vecEyes = FindEyesInVehicle(pPed);
        // while he aims, the camera of the game says where
        if (cam.m_nMode != MODE_AIMWEAPON_FROMCAR)
        {
            ProcessLook(pPed);
            TurnWithVehicle(pCamera, pPed->m_pVehicle);
        }
        ms_pVehicle = pPed->m_pVehicle;
    }
    else
    {
        ms_vecEyes = FindEyes(pPed, cam.m_vecFront);
        ms_pVehicle = nullptr;
        if (ms_bOwnEyes)
        {
            ms_vecEyes = ms_vecOwnEyes;
            // it leans around where it looks to
            CMatrix& matrix = pCamera->m_mCameraMatrix;
            const float c = cosf(ms_fOwnRoll);
            const float s = sinf(ms_fOwnRoll);
            const CVector right = matrix.right;
            const CVector top = matrix.at;
            matrix.right = right * c + top * s;
            matrix.at = top * c - right * s;
        }
    }
    ms_bActive = true;

    Widen(cam);
    pCamera->m_mCameraMatrix.pos = ms_vecEyes;
    RwCameraSetNearClipPlane(
        Scene.m_pRwCamera, pPed->m_nPedFlags.bInVehicle ? NEAR_CLIP_IN_VEHICLE : NEAR_CLIP_ON_FOOT);
}

// How much is seen. The one of the game is for a camera which is behind him, from the eyes everything looks too near

static constexpr float USUAL_FOV = 70.0f;
static constexpr float DEFAULT_FOV = 88.0f;
static constexpr float FORCED_FOV = 100.0f;  // the other game had 90, and there was no body to look at
static constexpr float MIN_FOV = 60.0f;
static constexpr float MAX_FOV = 120.0f;
static constexpr const char* FOV_FILE = "CoopAndreas_fov.txt";

float CFirstPerson::ReadFov()
{
    std::ifstream file(CModLog::GetGameDir() + FOV_FILE);
    float fov = 0.0f;
    return file >> fov && fov >= MIN_FOV && fov <= MAX_FOV ? fov : DEFAULT_FOV;
}

void CFirstPerson::Widen(const CCam& cam)
{
    if (ms_fFov == 0.0f)
    {
        ms_fFov = ReadFov();
    }
    // when he aims with a scope it still has to look nearer
    const bool isKnown = cam.m_fFOV > 5.0f && cam.m_fFOV < 150.0f;
    const float zoom = isKnown ? cam.m_fFOV / USUAL_FOV : 1.0f;
    const float fov = std::clamp((ms_bForced ? std::max(ms_fFov, FORCED_FOV) : ms_fFov) * zoom, 10.0f, MAX_FOV);

    // the fix for the wide screens has already made it wider than what the camera asks for, so this one has to be too
    static constexpr float HALF = static_cast<float>(M_PI) / 360.0f;
    static float wide = 1.0f;
    static float written = 0.0f;
    if (isKnown && CDraw::ms_fFOV != written)
    {
        wide = std::clamp(tanf(CDraw::ms_fFOV * HALF) / tanf(cam.m_fFOV * HALF), 1.0f, 1.8f);
    }
    written = std::min(atanf(tanf(fov * HALF) * wide) / HALF, 135.0f);
    CDraw::ms_fFOV = written;
}

bool CFirstPerson::HandleChatMessage(const std::wstring& text)
{
    if (text.compare(0, 4, L"/fov") != 0 || (text.size() > 4 && text[4] != L' '))
    {
        return false;
    }
    const float fov = text.size() > 5 ? static_cast<float>(_wtof(text.c_str() + 5)) : 0.0f;
    if (fov < MIN_FOV || fov > MAX_FOV)
    {
        CChat::AddMessage("{63c7e8}[Camara] {ffffff}/fov 90: lo que se ve en primera persona, de %d a %d. Ahora: %d", static_cast<int>(MIN_FOV),
            static_cast<int>(MAX_FOV), static_cast<int>(ms_fFov > 0.0f ? ms_fFov : ReadFov()));
        return true;
    }
    ms_fFov = fov;
    std::ofstream(CModLog::GetGameDir() + FOV_FILE, std::ios::trunc) << fov << '\n';
    CChat::AddMessage("{63c7e8}[Camara] {ffffff}Primera persona en %d", static_cast<int>(fov));
    return true;
}

bool CFirstPerson::GetAimSource(CCamera* pCamera, CVector& source)
{
    eCamMode mode = pCamera->m_aCams[pCamera->m_nActiveCam].m_nMode;
    if (!ms_bActive || CWorld::PlayerInFocus != 0 ||
        (mode != MODE_AIMWEAPON && mode != MODE_AIMWEAPON_FROMCAR && mode != MODE_AIMWEAPON_ATTACHED))
    {
        return false;
    }
    source = ms_vecEyes;
    return true;
}

// Otherwise the player could look at his own back
void CFirstPerson::TurnBody(CPlayerPed* pPed)
{
    const CCam& cam = TheCamera.m_aCams[TheCamera.m_nActiveCam];
    const CControllerState& state = CPad::GetPad(0)->NewState;

    if (cam.m_nMode != MODE_FOLLOWPED || abs(state.LeftStickX) > 30 || abs(state.LeftStickY) > 30 ||
        !pPed->m_nPedFlags.bIsStanding || pPed->m_nMoveState > PEDMOVE_TURN_R ||
        CPad::GetPad(0)->DisablePlayerControls != 0 ||
        pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks[TASK_PRIMARY_PRIMARY])
    {
        ms_bTurning = false;
        return;
    }

    float heading = atan2f(-cam.m_vecFront.x, cam.m_vecFront.y);
    float difference = remainderf(heading - pPed->m_fCurrentRotation, 2.0f * static_cast<float>(M_PI));
    if (fabsf(difference) > TURN_START_ANGLE)
    {
        ms_bTurning = true;
    }
    else if (fabsf(difference) < TURN_STOP_ANGLE)
    {
        ms_bTurning = false;
    }

    if (ms_bTurning)
    {
        pPed->m_fAimingRotation = heading;
    }
}

void CFirstPerson::Process()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!ms_bEnabled || !pPed || !pPed->m_pIntelligence)
    {
        return;
    }

    bool isInVehicle = pPed->m_nPedFlags.bInVehicle;
    if (isInVehicle && !ms_bWasInVehicle && TheCamera.m_nCarZoom == BUMPER_ZOOM)
    {
        ms_nSavedCarZoom = BUMPER_ZOOM;
        TheCamera.m_nCarZoom = CLOSE_ZOOM;
    }
    ms_bWasInVehicle = isInVehicle;

    if (ms_bActive && !isInVehicle)
    {
        TurnBody(pPed);
    }
}
