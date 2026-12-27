#include "stdafx.h"
#include "RadioHooks.h"
#include "CRadioSync.h"
#include "COwnRadio.h"

static void __fastcall CAERadioTrackManager__StartRadio_Hook(
    RadioEngine::SManager* This, SKIP_EDX, int8_t station, int8_t bassSetting, float bassGain, bool skipTrack)
{
    CRadioSync::StartRadio(*This, station, bassSetting, bassGain, skipTrack);
}

void RadioHooks::InjectHooks()
{
    // the function is replaced as a whole, it's the only place where the game chooses what a station plays
    patch::RedirectJump(0x4EB3C0, CAERadioTrackManager__StartRadio_Hook);
    COwnRadio::Init();
}
