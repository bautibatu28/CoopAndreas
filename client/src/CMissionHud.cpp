#include "stdafx.h"
#include "CMissionHud.h"
#include "CChaosTools.h"
#include "CSceneTools.h"
#include "CWallet.h"
#include <C3dMarkers.h>
#include <CFont.h>
#include <CHud.h>
#include <CHudColours.h>
#include <CMessages.h>
#include <CUserDisplay.h>

using SceneTools::GetGameText;

static constexpr unsigned int FIRST_MARK = 0x4D480000;
static constexpr int MAX_MARK = 100;

void MissionHud::Help(const std::wstring& text)
{ CHud::SetHelpMessage(GetGameText(text), false, false, false); }

void MissionHud::Prompt(const std::wstring& text)
{
    static std::wstring sShown;
    static uint32_t nShownAt = 0;
    const uint32_t now = GetTickCount();
    if (text.empty())
    {
        if (!sShown.empty() && strncmp(CHud::m_pHelpMessage, GetGameText(sShown), 399) == 0)
        {
            CHud::SetHelpMessage(nullptr, true, false, false);  // like the scripts do it
        }
        sShown.clear();
        return;
    }
    // something else may have been written over it
    const bool isThere = text == sShown && strncmp(CHud::m_pHelpMessage, GetGameText(text), 399) == 0;
    if (!isThere && (text != sShown || now - nShownAt > 3000))
    {
        sShown = text;
        nShownAt = now;
        CHud::SetHelpMessage(GetGameText(text), true, true, false);
    }
}

void MissionHud::Tell(const std::wstring& text, float seconds)
{ SceneTools::ShowSubtitle(text, seconds); }

void MissionHud::Passed(int money)
{
    std::wstring text = L"\u00A1Misi\u00F3n superada!";
    if (money > 0)
    {
        text += L"~n~~w~" + CWallet::GetText(money);
    }
    CMessages::AddBigMessage(GetGameText(text), 5000, 0);
    Command<Commands::PLAY_MISSION_PASSED_TUNE>(1);
}

void MissionHud::Failed(const std::wstring& why)
{
    CMessages::AddBigMessage(GetGameText(L"~r~\u00A1Misi\u00F3n fallida!"), 5000, 0);
    Tell(why, 5.0f);
}

bool MissionHud::IsHidden()
{
    return FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running || !FrontEndMenuManager.m_bPrefsShowHud || TheCamera.m_bWideScreenOn ||
           CHud::bScriptDontDisplayRadar;
}

// The same numbers as in CHud::DrawMissionTimers. What a point of the screen measures is asked to the game, so the bars go where
// the money goes also if somebody has changed the screen
static float GetUnitX()
{ return RsGlobal.maximumWidth * plugin::patch::GetFloat(0x859520, false); }

static float GetUnitY()
{ return RsGlobal.maximumHeight * plugin::patch::GetFloat(0x859524, false); }

static constexpr float FIRST_LINE = 148.0f;
static constexpr float LINE_HEIGHT = 20.0f;
static constexpr float RIGHT_EDGE = 32.0f;
static constexpr float VALUE_WIDTH = 90.0f;
static constexpr float BAR_WIDTH = 61.0f;
static constexpr float BAR_HEIGHT = 9.0f;

static float GetLine(int line)
{
    // the ones of a mission of the game are over them
    const int taken = CUserDisplay::OnscnTimer.m_bDisplay ? 2 : 0;
    return (FIRST_LINE + LINE_HEIGHT * (line + taken)) * GetUnitY();
}

static void BeginText(int color)
{
    CFont::SetProportional(true);
    CFont::SetBackground(false, false);
    CFont::SetScale(GetUnitX() * 0.5f, GetUnitY());
    CFont::SetOrientation(ALIGN_RIGHT);
    CFont::SetRightJustifyWrap(0.0f);
    CFont::SetFontStyle(FONT_MENU);
    CFont::SetWrapx(static_cast<float>(RsGlobal.maximumWidth));
    CFont::SetEdge(2);
    CFont::SetDropColor(CRGBA(0, 0, 0, 255));
    CFont::SetColor(HudColour.GetRGB(static_cast<unsigned char>(color), 255));
}

static void EndText()
{
    CFont::DrawFonts();
    CFont::SetEdge(0);
    CFont::SetOrientation(ALIGN_LEFT);
}

void MissionHud::DrawBar(int line, const std::wstring& name, float part, int color)
{
    const float right = RsGlobal.maximumWidth - RIGHT_EDGE * GetUnitX();
    const float y = GetLine(line);
    BeginText(color);
    CFont::PrintString(right - VALUE_WIDTH * GetUnitX(), y, GetGameText(name));
    EndText();
    const float width = BAR_WIDTH * GetUnitX();
    CSprite2d::DrawBarChart(right - width, y + 6.0f * GetUnitY(), static_cast<unsigned short>(width), static_cast<unsigned char>(BAR_HEIGHT * GetUnitY()),
        std::clamp(part, 0.0f, 1.0f) * 100.0f, 0, false, true, HudColour.GetRGB(static_cast<unsigned char>(color), 255), CRGBA(0, 0, 0, 0));
}

void MissionHud::DrawValue(int line, const std::wstring& name, const std::wstring& value, int color)
{
    const float right = RsGlobal.maximumWidth - RIGHT_EDGE * GetUnitX();
    const float y = GetLine(line);
    BeginText(color);
    CFont::PrintString(right, y, GetGameText(value));
    CFont::PrintString(right - VALUE_WIDTH * GetUnitX(), y, GetGameText(name));
    EndText();
}

// The arrows

static CRGBA GetColor(int color)
{
    const unsigned int all = CRadar::GetRadarTraceColour(color, true, false);
    return CRGBA(static_cast<unsigned char>(all >> 24), static_cast<unsigned char>(all >> 16), static_cast<unsigned char>(all >> 8), 255);
}

static void PlaceArrow(int id, CVector place, float size, const CRGBA& color)
{
    if (id >= 0 && id < MAX_MARK && (place - TheCamera.GetPosition()).Magnitude() < 250.0f)
    {
        C3dMarkers::PlaceMarkerCone(FIRST_MARK + id, place, size, color.r, color.g, color.b, 255, 1024, 0.2f, 5, 1);
    }
}

static void MarkPed(int id, CPed* pPed, float higher, int color)
{
    static constexpr float OVER_HIM = 2.7f;
    if (!pPed || !pPed->m_matrix || !pPed->IsAlive())
    {
        return;
    }
    CEntity* pEntity = ChaosTools::IsInVehicle(pPed) && pPed->m_pVehicle ? static_cast<CEntity*>(pPed->m_pVehicle) : pPed;
    CVector place = pEntity->GetPosition();
    place.z += OVER_HIM + higher;
    PlaceArrow(id, place, 1.2f, GetColor(color));
}

void MissionHud::MarkEnemy(int id, CPed* pPed, float higher)
{ MarkPed(id, pPed, higher, BLIP_COLOUR_RED); }

void MissionHud::MarkFriend(int id, CPed* pPed)
{ MarkPed(id, pPed, 0.0f, BLIP_COLOUR_BLUE); }

void MissionHud::MarkVehicle(int id, CVehicle* pVehicle, bool isEnemy)
{
    if (!pVehicle || !pVehicle->m_matrix)
    {
        return;
    }
    CVector place = pVehicle->GetPosition();
    place.z += pVehicle->GetColModel()->m_boundBox.m_vecMax.z + 2.3f;
    PlaceArrow(id, place, 2.0f, GetColor(isEnemy ? BLIP_COLOUR_RED : BLIP_COLOUR_BLUE));
}

void MissionHud::MarkPlace(int id, const CVector& place, float size)
{
    const CRGBA color = GetColor(BLIP_COLOUR_DESTINATION);
    if (id >= 0 && id < MAX_MARK && (place - TheCamera.GetPosition()).Magnitude() < 300.0f)
    {
        CVector there = place;
        C3dMarkers::PlaceMarkerSet(FIRST_MARK + id, MARKER3D_CYLINDER, there, size, color.r, color.g, color.b, 228, 2048, 0.2f, 0);
    }
}

void MissionHud::DrawDot(const CVector& place, int color)
{
    CVector2D radar;
    CRadar::TransformRealWorldPointToRadarSpace(radar, CVector2D(place.x, place.y));
    CRadar::LimitRadarPoint(radar);
    CVector2D screen;
    CRadar::TransformRadarPointToScreenSpace(screen, radar);
    const float height = place.z - FindPlayerCentreOfWorld_NoInteriorShift(0).z;
    // higher, lower, or more or less where he is
    const unsigned char type = height > 2.0f ? RADAR_TRACE_LOW : height < -4.0f ? RADAR_TRACE_HIGH : RADAR_TRACE_NORMAL;
    const CRGBA paint = GetColor(color);
    CRadar::ShowRadarTraceWithHeight(screen.x, screen.y, 2, paint.r, paint.g, paint.b, 255, type);
}
