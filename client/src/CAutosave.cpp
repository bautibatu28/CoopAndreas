#include "stdafx.h"
#include "CAutosave.h"
#include "CModLog.h"
#include <C_PcSave.h>

static constexpr int SLOT = 1;  // the second one
static constexpr uint32_t DELAY_MS = 4000;  // after the script of the mission has ended
static constexpr uint32_t GIVE_UP_MS = 180000;

static bool bPassed = false;
static uint32_t nPassedAt = 0;
static uint32_t nQuietSince = 0;

void CAutosave::AfterCommand(int opcode)
{
    if (opcode == COMMAND_REGISTER_MISSION_PASSED && CNetwork::m_bAuthenticated && CLocalPlayer::m_bIsHost)
    {
        bPassed = true;
        nPassedAt = GetTickCount();
        nQuietSince = 0;
    }
}

static bool IsGoodMoment()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->IsAlive() || CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running || CCutsceneMgr::ms_cutsceneProcessing ||
        FrontEndMenuManager.m_bMenuActive || CDraw::FadeValue != 0 || TheCamera.m_bWideScreenOn || CPad::GetPad(0)->DisablePlayerControls != 0)
    {
        return false;
    }
    // where he can stand when the game is loaded
    if (pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle)
    {
        return pPed->m_pVehicle->m_vecMoveSpeed.Magnitude() < 1.5f && fabsf(pPed->m_pVehicle->m_vecMoveSpeed.z) < 0.05f;
    }
    return pPed->m_nPedFlags.bIsStanding && !CUtil::IsPedHasJetpack(pPed);
}

// what was in the slot before the first time stays next to it
static void KeepOldOne()
{
    const std::string path = std::string(reinterpret_cast<const char*>(0xC16F18)) + std::to_string(SLOT + 1) + ".b";
    CopyFileA(path.c_str(), (path + ".antes-del-autoguardado").c_str(), TRUE);
}

void CAutosave::Process()
{
    if (!bPassed)
    {
        return;
    }
    const uint32_t now = GetTickCount();
    if (!CLocalPlayer::m_bIsHost || now - nPassedAt > GIVE_UP_MS)
    {
        bPassed = false;
        return;
    }
    if (!IsGoodMoment())
    {
        nQuietSince = 0;
        return;
    }
    if (nQuietSince == 0)
    {
        nQuietSince = std::max<uint32_t>(now, 1);
        return;
    }
    if (now - nQuietSince < DELAY_MS)
    {
        return;
    }

    bPassed = false;
    KeepOldOne();
    const bool isSaved = plugin::CallMethodAndReturn<int, 0x619060, C_PcSave*, int>(&PcSaveHelper, SLOT) == 0;
    plugin::CallMethod<0x619140, C_PcSave*>(&PcSaveHelper);  // C_PcSave::PopulateSlotInfo, the menu shows it
    CModLog::Write(isSaved ? "Autoguardado: partida guardada en el lugar 2" : "Autoguardado: no se pudo guardar");
    CChat::AddMessage(isSaved ? "{9aff9a}Misi\xC3\xB3n superada: la partida se guard\xC3\xB3 sola en el lugar 2"
                              : "{f07878}No se pudo guardar la partida sola");
}
