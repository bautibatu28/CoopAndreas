#include "stdafx.h"
#include "CBlackScreen.h"
#include "CCurse.h"
#include "CGuardScenes.h"
#include "CModLog.h"
#include <CEntryExitManager.h>

static constexpr int BLACK_VALUE = 245;
static constexpr uint32_t WAIT_MS = 7000;           // the game takes less than two seconds when it has been loaded
static constexpr uint32_t WAIT_MISSION_MS = 25000;  // a mission may want it for a while
static constexpr uint32_t WAIT_DOOR_MS = 15000;
static constexpr uint32_t AGAIN_MS = 2500;
static constexpr uint32_t LONGEST_FRAME_MS = 1500;  // it was loading something, that time doesn't count

// of the game, when it has just loaded something: it keeps the screen black for a while, and later it makes it visible
static uint8_t& IsJustLoaded()
{ return *reinterpret_cast<uint8_t*>(0xC16EDC); }

static uint8_t& IsStillBlack()
{ return *reinterpret_cast<uint8_t*>(0xC16EDD); }

static uint32_t nBlackFor = 0;
static uint32_t nLookedAt = 0;
static uint32_t nBlackTime = 0;  // the clock of the game when it began
static int nTries = 0;

static bool IsLoadingCutscene()
{ return CCutsceneMgr::ms_running || CCutsceneMgr::ms_cutsceneLoadStatus != 0; }

static void WriteState(const char* why)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    const CVector place = pPed && pPed->m_matrix ? pPed->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
    CModLog::Write("Pantalla negra: %s. Fundido %d (%s, %s), hace %u ms, reloj del juego +%u ms (x%.2f), recien cargado %d/%d", why, CDraw::FadeValue,
        TheCamera.m_bFading ? "moviendose" : "quieto", TheCamera.m_nFadeInOutFlag == 1 ? "aclarando" : "oscureciendo", nBlackFor,
        CTimer::m_snTimeInMilliseconds - nBlackTime, CTimer::ms_fTimeScale, IsJustLoaded(), IsStillBlack());
    CModLog::Write("Pantalla negra: puerta %d, interior %d, mision %d, controles %d, cine %d, barras %d, lugar %.0f %.0f %.0f, hora %d:%02d, maldicion %.1f, escena %d",
        CEntryExitManager::ms_exitEnterState, CGame::currArea, CTheScripts::IsPlayerOnAMission(), CPad::GetPad(0)->DisablePlayerControls,
        CCutsceneMgr::ms_running, TheCamera.m_bWideScreenOn, place.x, place.y, place.z, CClock::ms_nGameClockHours, CClock::ms_nGameClockMinutes,
        CCurse::GetPower(), CGuardScenes::IsHappening());
}

static void MakeVisible()
{
    IsJustLoaded() = 0;
    IsStillBlack() = 0;
    if (CTimer::ms_fTimeScale < 0.05f)
    {
        CTimer::ms_fTimeScale = 1.0f;
    }
    nTries++;
    if (nTries > 1)
    {
        // it doesn't want to
        TheCamera.m_bFading = false;
        TheCamera.m_fFadeAlpha = 0.0f;
        CDraw::FadeValue = 0;
    }
    Command<Commands::DO_FADE>(nTries > 1 ? 0 : 500, 1);
    if (!CTheScripts::IsPlayerOnAMission() && CPad::GetPad(0)->DisablePlayerControls != 0 && !CGuardScenes::IsHappening())
    {
        Command<Commands::SET_PLAYER_CONTROL>(0, true);
    }
}

void CBlackScreen::HandleRestart()
{
    CModLog::Write("Se cargo una partida");
    nBlackFor = 0;
    nTries = 0;
}

void CBlackScreen::Process()
{
    const uint32_t now = GetTickCount();
    const uint32_t step = now - nLookedAt;
    nLookedAt = now;
    if (CDraw::FadeValue < BLACK_VALUE)
    {
        if (nTries > 0)
        {
            CModLog::Write("Pantalla negra: ya se ve");
        }
        nBlackFor = 0;
        nTries = 0;
        return;
    }
    CPlayerPed* pPed = FindPlayerPed(0);
    if (FrontEndMenuManager.m_bMenuActive || CTimer::m_UserPause || CTimer::m_CodePause || IsLoadingCutscene() || !pPed || !pPed->IsAlive())
    {
        return;
    }
    if (nBlackFor == 0)
    {
        nBlackTime = CTimer::m_snTimeInMilliseconds;
    }
    nBlackFor += step < LONGEST_FRAME_MS ? std::max<uint32_t>(step, 1) : 1;
    const uint32_t wait = nTries > 0 ? AGAIN_MS : CTheScripts::IsPlayerOnAMission() ? WAIT_MISSION_MS : CEntryExitManager::ms_exitEnterState != 0 ? WAIT_DOOR_MS : WAIT_MS;
    if (nBlackFor < wait)
    {
        return;
    }
    WriteState(nTries > 0 ? "sigue" : "la aclaro");
    nBlackFor = 0;
    MakeVisible();
}

bool CBlackScreen::HandleChatMessage(const std::wstring& text)
{
    if (text != L"/negro")
    {
        return false;
    }
    WriteState("lo pidio el jugador");
    nTries = 1;
    MakeVisible();
    CChat::AddMessage("{63c7e8}[Pantalla] {ffffff}Aclarada, y qued\xC3\xB3 anotado en CoopAndreas_log.txt");
    return true;
}
