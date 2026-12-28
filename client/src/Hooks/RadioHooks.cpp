#include "stdafx.h"
#include "RadioHooks.h"
#include "CRadioSync.h"
#include "COwnRadio.h"

static void __fastcall CAERadioTrackManager__StartRadio_Hook(
    RadioEngine::SManager* This, SKIP_EDX, int8_t station, int8_t bassSetting, float bassGain, bool skipTrack)
{
    CRadioSync::StartRadio(*This, station, bassSetting, bassGain, skipTrack);
}

// Only these two know that it was the player and not the game who wants another station
static uintptr_t NextStation_ptr;
static uintptr_t PreviousStation_ptr;

static bool __fastcall CPad__NextStationJustUp_Hook(CPad* This, SKIP_EDX)
{
    const bool isPressed = reinterpret_cast<bool(__thiscall*)(CPad*)>(NextStation_ptr)(This);
    if (isPressed)
    {
        CRadioVehicleSync::OnButton();
    }
    return isPressed;
}

static bool __fastcall CPad__PreviousStationJustUp_Hook(CPad* This, SKIP_EDX)
{
    const bool isPressed = reinterpret_cast<bool(__thiscall*)(CPad*)>(PreviousStation_ptr)(This);
    if (isPressed)
    {
        CRadioVehicleSync::OnButton();
    }
    return isPressed;
}

void RadioHooks::InjectHooks()
{
    // CAERadioTrackManager::CheckForStationRetune
    NextStation_ptr = injector::GetBranchDestination(0x4EB72A).as_int();
    PreviousStation_ptr = injector::GetBranchDestination(0x4EB753).as_int();
    patch::RedirectCall(0x4EB72A, CPad__NextStationJustUp_Hook);
    patch::RedirectCall(0x4EB753, CPad__PreviousStationJustUp_Hook);

    // the function is replaced as a whole, it's the only place where the game chooses what a station plays
    patch::RedirectJump(0x4EB3C0, CAERadioTrackManager__StartRadio_Hook);
    COwnRadio::Init();
}
