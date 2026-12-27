#include "stdafx.h"
#include "CFirstPerson.h"
#include "CChaosEffects.h"
#include "CEmoteSync.h"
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

static constexpr int BUMPER_ZOOM = 0;

static const uintptr_t aFind3rdPersonTargetCalls[] = {
    0x60B703, 0x61F06D, 0x627E34, 0x628469, 0x62AD98, 0x73E8CC, 0x7403BE};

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

    if (!ms_bForced)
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

void CFirstPerson::SetForced(bool isForced)
{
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
        return mode == MODE_1STPERSON;
    }
    return (mode == MODE_FOLLOWPED || mode == MODE_AIMWEAPON) && !pPed->m_pIntelligence->GetTaskSwim();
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

    if (pPed->m_nPedFlags.bInVehicle)
    {
        return eyes;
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

void CFirstPerson::MoveCamera(CCamera* pCamera)
{
    if (!IsUsable(pCamera))
    {
        ms_bActive = false;
        return;
    }

    CPlayerPed* pPed = FindPlayerPed(0);
    ms_vecEyes = FindEyes(pPed, pCamera->m_aCams[pCamera->m_nActiveCam].m_vecFront);
    ms_bActive = true;

    pCamera->m_mCameraMatrix.pos = ms_vecEyes;
    RwCameraSetNearClipPlane(
        Scene.m_pRwCamera, pPed->m_nPedFlags.bInVehicle ? NEAR_CLIP_IN_VEHICLE : NEAR_CLIP_ON_FOOT);
}

bool CFirstPerson::GetAimSource(CCamera* pCamera, CVector& source)
{
    if (!ms_bActive || CWorld::PlayerInFocus != 0 ||
        pCamera->m_aCams[pCamera->m_nActiveCam].m_nMode != MODE_AIMWEAPON)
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
    if (isInVehicle && !ms_bWasInVehicle)
    {
        // the player can still choose another camera with the usual key
        if (ms_nSavedCarZoom < 0)
        {
            ms_nSavedCarZoom = static_cast<int>(TheCamera.m_nCarZoom);
        }
        TheCamera.m_nCarZoom = BUMPER_ZOOM;
    }
    ms_bWasInVehicle = isInVehicle;

    if (ms_bActive && !isInVehicle)
    {
        TurnBody(pPed);
    }
}
