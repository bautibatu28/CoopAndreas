#include "stdafx.h"
#include "CIntoxication.h"
#include "CChaosEffects.h"

// how long it takes to get completely sober from the maximum
static constexpr float ALCOHOL_DURATION_MS = 240000.0f;
static constexpr float WEED_DURATION_MS = 200000.0f;

static constexpr float VISIBLE_LEVEL = 0.05f;
static constexpr int MAX_STEERING_DELAY = 6;  // frames, the buffer has 10
static constexpr int KEY_MAX = 128;

// CMBlur::SetDrunkBlur, the camera of the game sways according to this value. CMBlur::ClearDrunkBlur is not used,
// because it resets the time scale
static void SetCameraSway(float level)
{ plugin::Call<0x71D730, float>(level); }

void CIntoxication::Init()
{
    patch::RedirectCall(0x53BEE6, UpdatePads_Hook);  // CGame::Process -> CPad::UpdatePads
}

void CIntoxication::Reset()
{
    ms_fAlcohol = 0.0f;
    ms_fWeed = 0.0f;
}

void CIntoxication::AddAlcohol(float amount)
{ ms_fAlcohol = std::min(ms_fAlcohol + amount, 1.0f); }

void CIntoxication::AddWeed(float amount)
{ ms_fWeed = std::min(ms_fWeed + amount, 1.0f); }

void CIntoxication::Set(float alcohol, float weed)
{
    ms_fAlcohol = std::clamp(alcohol, 0.0f, 1.0f);
    ms_fWeed = std::clamp(weed, 0.0f, 1.0f);
}

void CIntoxication::Process()
{
    uint32_t now = GetTickCount();
    float elapsed = static_cast<float>(std::min<uint32_t>(now - ms_nLastProcessedAt, 1000));
    ms_nLastProcessedAt = now;

    ms_fAlcohol = std::max(ms_fAlcohol - elapsed / ALCOHOL_DURATION_MS, 0.0f);
    ms_fWeed = std::max(ms_fWeed - elapsed / WEED_DURATION_MS, 0.0f);

    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->m_pPlayerData)
    {
        return;
    }
    if (!pPed->IsAlive())
    {
        Reset();
    }

    // the mission has made the player drunk by itself
    if (pPed->m_pPlayerData->m_nDrunkenness != 0)
    {
        ms_bCameraAffected = false;
        return;
    }

    float sway = std::min(ms_fAlcohol + ms_fWeed * 0.35f, 1.0f);
    if (CCutsceneMgr::ms_running)
    {
        sway = 0.0f;
    }

    if (sway > 0.0f || ms_bCameraAffected)
    {
        SetCameraSway(sway);
        ms_bCameraAffected = sway > 0.0f;
    }
}

void __cdecl CIntoxication::UpdatePads_Hook()
{
    plugin::Call<0x541DD0>();  // CPad::UpdatePads
    Stagger();
    CChaosEffects::ModifyControls();
}

void CIntoxication::Stagger()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->m_pPlayerData)
    {
        return;
    }

    CPad* pPad = CPad::GetPad(0);
    bool isDrunk = ms_fAlcohol > VISIBLE_LEVEL && !CCutsceneMgr::ms_running;
    bool isDriving = pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle && pPed->m_pVehicle->m_pDriver == pPed;

    // drunk driving, the steering is late
    if (isDrunk && isDriving)
    {
        pPad->DrunkDrivingBufferUsed = static_cast<int>(ms_fAlcohol * MAX_STEERING_DELAY);
        ms_bSteeringAffected = true;
    }
    else if (ms_bSteeringAffected)
    {
        pPad->DrunkDrivingBufferUsed = 0;
        ms_bSteeringAffected = false;
    }

    if (!isDrunk || pPed->m_nPedFlags.bInVehicle)
    {
        return;
    }

    // can't walk straight
    CControllerState& state = pPad->NewState;
    bool isMoving = abs(state.LeftStickX) > 30 || abs(state.LeftStickY) > 30;
    if (isMoving && !state.RightShoulder1)
    {
        float time = GetTickCount() / 1000.0f;
        float wave = sinf(time * 1.7f) * 0.7f + sinf(time * 0.63f + 1.0f) * 0.5f;
        int shift = static_cast<int>(wave * ms_fAlcohol * 150.0f);

        // to the side of where the player is going
        if (abs(state.LeftStickY) >= abs(state.LeftStickX))
        {
            state.LeftStickX = static_cast<short>(std::clamp(state.LeftStickX + shift, -KEY_MAX, KEY_MAX));
        }
        else
        {
            state.LeftStickY = static_cast<short>(std::clamp(state.LeftStickY + shift, -KEY_MAX, KEY_MAX));
        }
    }
}

void CIntoxication::Draw()
{
    if (ms_fWeed < VISIBLE_LEVEL || CCutsceneMgr::ms_running || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }

    // the colours change slowly, from green to purple and orange
    float time = GetTickCount() / 1000.0f;
    auto channel = [&](float phase) { return static_cast<uint8_t>(127.5f + 127.5f * sinf(time * 0.45f + phase)); };
    float pulse = 0.8f + 0.2f * sinf(time * 1.3f);
    uint8_t alpha = static_cast<uint8_t>(70.0f * ms_fWeed * pulse);

    CSprite2d::DrawRect(CRect(0.0f, 0.0f, static_cast<float>(RsGlobal.maximumWidth),
                            static_cast<float>(RsGlobal.maximumHeight)),
        CRGBA(channel(0.0f), channel(2.1f), channel(4.2f), alpha));
}
