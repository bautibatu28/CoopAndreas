#include "stdafx.h"
#include "CRainbowHud.h"
#include "UI/CShapes.h"
#include <CHudColours.h>
#include "CWeaponIcons.h"
#include "CBodyGuns.h"
#include "CGunHandling.h"

using Shapes::FromHue;

static uint32_t nUntil = 0;  // GetTickCount
static bool bShown = false;
static bool bAlways = false;
static float fPower = 0.0f;  // 0 - as always, 1 - all the colours
static uint32_t nLastProcess = 0;
static bool bSaved = false;
static CHudColour aSaved[HUD_COLOUR_NUM_COLOURS];

static uintptr_t DrawBarChart_ptr[3];
static uintptr_t RadarDisc_Draw_ptr;

static float GetPhase()
{ return static_cast<float>(GetTickCount() % 600000) / 1000.0f; }

struct SChangedColour
{
    eHudColours id;
    float hue;
};

static void ChangeColours()
{
    static constexpr SChangedColour aChanged[] = {{HUD_COLOUR_RED, 0.0f}, {HUD_COLOUR_GREEN, 0.35f}, {HUD_COLOUR_BLUELIGHT, 0.6f}, {HUD_COLOUR_WHITE, 0.8f},
        {HUD_COLOUR_ORANGE, 0.15f}};

    if (!bSaved)
    {
        std::copy(std::begin(HudColour.m_aColours), std::end(HudColour.m_aColours), aSaved);
        bSaved = true;
    }
    for (const SChangedColour& changed : aChanged)
    {
        const CHudColour& from = aSaved[changed.id];
        const SShapeColor original = {static_cast<float>(from.red), static_cast<float>(from.green), static_cast<float>(from.blue)};
        const SShapeColor color = original.Mix(FromHue(GetPhase() * 0.14f + changed.hue, 0.72f), fPower);
        CHudColour& to = HudColour.m_aColours[changed.id];
        to.red = static_cast<uint8_t>(color.red);
        to.green = static_cast<uint8_t>(color.green);
        to.blue = static_cast<uint8_t>(color.blue);
    }
}

static void RestoreColours()
{
    if (bSaved)
    {
        std::copy(std::begin(aSaved), std::end(aSaved), HudColour.m_aColours);
        bSaved = false;
    }
}

// over what the game has drawn, without its border
static void DrawBarRainbow(float left, float top, float width, float height, float progress, float hue)
{
    static constexpr int PIECES = 8;
    const float borderX = 2.0f * RsGlobal.maximumWidth / 640.0f;
    const float borderY = 2.0f * RsGlobal.maximumHeight / 448.0f;
    const float from = left + borderX;
    const float to = std::min(left + width * std::clamp(progress, 0.0f, 100.0f) / 100.0f, left + width - borderX);
    const float innerHeight = height - borderY * 2.0f;
    if (to <= from || innerHeight <= 0.0f)
    {
        return;
    }
    const float whole = width - borderX * 2.0f;
    const float piece = whole / PIECES;
    const float time = GetPhase() * 0.25f;
    for (int i = 0; i < PIECES; i++)
    {
        const float pieceLeft = from + piece * i;
        const float visible = std::min(to - pieceLeft, piece);
        if (visible <= 0.0f)
        {
            break;
        }
        const SShapeColor a = FromHue(hue + static_cast<float>(i) / PIECES * 0.8f - time, 0.85f, 1.0f, fPower);
        const SShapeColor b = FromHue(hue + (i + visible / piece) / PIECES * 0.8f - time, 0.85f, 1.0f, fPower);
        const SShapeColor white = {255.0f, 255.0f, 255.0f, fPower};
        // lighter at the top, like something round
        Shapes::Box(pieceLeft, top + borderY, visible, innerHeight, a.Mix(white, 0.35f), b.Mix(white, 0.35f), b.Darker(0.8f),
            a.Darker(0.8f));
    }
    Shapes::Flush();
}

using DrawBarChart_t = void(__cdecl*)(float, float, uint32_t, uint32_t, float, int, int, int, uint32_t, uint32_t);

static void DrawBar(int index, float x, float y, uint32_t width, uint32_t height, float progress, int progressAdd,
    int drawPercentage, int drawBorder, uint32_t color, uint32_t addColor)
{
    reinterpret_cast<DrawBarChart_t>(DrawBarChart_ptr[index])(
        x, y, width, height, progress, progressAdd, drawPercentage, drawBorder, color, addColor);
    if (fPower > 0.0f)
    {
        DrawBarRainbow(x, y, static_cast<float>(width & 0xFFFF), static_cast<float>(height & 0xFF), progress, index * 0.33f);
    }
}

static void __cdecl Health_DrawBarChart_Hook(float x, float y, uint32_t width, uint32_t height, float progress, int progressAdd,
    int drawPercentage, int drawBorder, uint32_t color, uint32_t addColor)
{ DrawBar(0, x, y, width, height, progress, progressAdd, drawPercentage, drawBorder, color, addColor); }

static void __cdecl Armour_DrawBarChart_Hook(float x, float y, uint32_t width, uint32_t height, float progress, int progressAdd,
    int drawPercentage, int drawBorder, uint32_t color, uint32_t addColor)
{ DrawBar(1, x, y, width, height, progress, progressAdd, drawPercentage, drawBorder, color, addColor); }

static void __cdecl Breath_DrawBarChart_Hook(float x, float y, uint32_t width, uint32_t height, float progress, int progressAdd,
    int drawPercentage, int drawBorder, uint32_t color, uint32_t addColor)
{ DrawBar(2, x, y, width, height, progress, progressAdd, drawPercentage, drawBorder, color, addColor); }

// the ring of the game is black in its texture, so this one goes over it
static void DrawRadarRing(float centreX, float centreY, float radiusX, float radiusY)
{
    static constexpr int PIECES = 48;
    static constexpr float FULL_TURN = 6.2831853f;
    static constexpr float aPlaces[] = {0.885f, 0.905f, 0.955f, 0.978f};  // a part of the radius
    static constexpr float aAlphas[] = {0.0f, 1.0f, 1.0f, 0.0f};
    static constexpr float aLights[] = {0.75f, 1.0f, 0.85f, 0.7f};

    const float time = GetPhase() * 0.18f;
    for (int i = 0; i < PIECES; i++)
    {
        const float part = static_cast<float>(i) / PIECES;
        const float nextPart = static_cast<float>(i + 1) / PIECES;
        const float c = cosf(part * FULL_TURN);
        const float s = sinf(part * FULL_TURN);
        const float nextC = cosf(nextPart * FULL_TURN);
        const float nextS = sinf(nextPart * FULL_TURN);
        const SShapeColor color = FromHue(part - time, 0.8f);
        const SShapeColor nextColor = FromHue(nextPart - time, 0.8f);
        for (int j = 0; j < 3; j++)
        {
            const float inner = aPlaces[j];
            const float outer = aPlaces[j + 1];
            const Shapes::SPoint aPoints[4] = {{centreX + c * inner * radiusX, centreY + s * inner * radiusY},
                {centreX + nextC * inner * radiusX, centreY + nextS * inner * radiusY},
                {centreX + nextC * outer * radiusX, centreY + nextS * outer * radiusY},
                {centreX + c * outer * radiusX, centreY + s * outer * radiusY}};
            const SShapeColor aColors[4] = {color.Darker(aLights[j]).WithAlpha(aAlphas[j] * fPower),
                nextColor.Darker(aLights[j]).WithAlpha(aAlphas[j] * fPower),
                nextColor.Darker(aLights[j + 1]).WithAlpha(aAlphas[j + 1] * fPower),
                color.Darker(aLights[j + 1]).WithAlpha(aAlphas[j + 1] * fPower)};
            Shapes::Quad(aPoints, aColors);
        }
    }
    Shapes::Flush();
}

// the last one of the four parts of the ring: the lower right one. Its rectangle goes from the corner to the centre, and what
// the SDK calls `bottom` is the first height, the one of the centre
static void __fastcall RadarDisc_Draw_Hook(CSprite2d* This, SKIP_EDX, const CRect& rect, const CRGBA& color)
{
    reinterpret_cast<void(__thiscall*)(CSprite2d*, const CRect&, const CRGBA&)>(RadarDisc_Draw_ptr)(This, rect, color);
    if (fPower > 0.0f)
    {
        DrawRadarRing(rect.right, rect.bottom, fabsf(rect.left - rect.right), fabsf(rect.bottom - rect.top));
    }
}

// The picture of the weapon in the hand: the ones of the models, and the fist

static uintptr_t RenderOneXLUSprite_ptr;
static uintptr_t FistSprite_Draw_ptr;

static SShapeColor GetWeaponColour()
{
    const SShapeColor white;
    return white.Mix(FromHue(GetPhase() * 0.22f, 0.78f), fPower);
}

static void __cdecl WeaponIcon_RenderOneXLUSprite_Hook(float x, float y, float z, float halfWidth, float halfHeight, int red, int green,
    int blue, int intensity, float recipNearZ, int alpha, int uDirection, int vDirection)
{
    if (fPower > 0.0f)
    {
        const SShapeColor color = GetWeaponColour();
        red = static_cast<int>(color.red);
        green = static_cast<int>(color.green);
        blue = static_cast<int>(color.blue);
    }
    reinterpret_cast<void(__cdecl*)(float, float, float, float, float, int, int, int, int, float, int, int, int)>(
        RenderOneXLUSprite_ptr)(x, y, z, halfWidth, halfHeight, red, green, blue, intensity, recipNearZ, alpha, uDirection, vDirection);
}

static void __fastcall WeaponIcon_Draw_Hook(CSprite2d* This, SKIP_EDX, const CRect& rect, const CRGBA& color)
{
    CRGBA changed = color;
    if (fPower > 0.0f)
    {
        const SShapeColor rainbow = GetWeaponColour();
        changed = CRGBA(static_cast<uint8_t>(rainbow.red), static_cast<uint8_t>(rainbow.green), static_cast<uint8_t>(rainbow.blue), color.a);
    }
    RwTexture* pBefore = This->m_pTexture;
    if (RwTexture* pFist = CWeaponIcons::GetFist())
    {
        This->m_pTexture = pFist;
    }
    reinterpret_cast<void(__thiscall*)(CSprite2d*, const CRect&, const CRGBA&)>(FistSprite_Draw_ptr)(This, rect, changed);
    This->m_pTexture = pBefore;
}

void CRainbowHud::SetAlways(bool isAlways)
{ bAlways = isAlways; }

void CRainbowHud::Show(uint32_t durationMs)
{
    nUntil = GetTickCount() + durationMs;
    bShown = true;
}

void CRainbowHud::Hide()
{ bShown = false; }

void CRainbowHud::Reset()
{
    bShown = false;
    bAlways = false;
    fPower = 0.0f;
    RestoreColours();
}

void CRainbowHud::Process()
{
    static constexpr float CHANGE_MS = 1200.0f;
    const uint32_t now = GetTickCount();
    const float step = std::min(static_cast<float>(now - nLastProcess), 100.0f) / CHANGE_MS;
    nLastProcess = now;

    bShown = bShown && static_cast<int32_t>(nUntil - now) > 0;
    fPower = std::clamp(fPower + (bShown || bAlways ? step : -step), 0.0f, 1.0f);
    if (fPower > 0.0f)
    {
        ChangeColours();
    }
    else
    {
        RestoreColours();
    }
}

void CRainbowHud::Init()
{
    // CHud::PrintHealthForPlayer, PrintArmourForPlayer and PrintBreathForPlayer -> CSprite2d::DrawBarChart
    DrawBarChart_ptr[0] = injector::GetBranchDestination(0x589395).as_int();
    DrawBarChart_ptr[1] = injector::GetBranchDestination(0x58917A).as_int();
    DrawBarChart_ptr[2] = injector::GetBranchDestination(0x589252).as_int();
    patch::RedirectCall(0x589395, Health_DrawBarChart_Hook);
    patch::RedirectCall(0x58917A, Armour_DrawBarChart_Hook);
    patch::RedirectCall(0x589252, Breath_DrawBarChart_Hook);

    // CHud::DrawRadar -> CSprite2d::Draw
    RadarDisc_Draw_ptr = injector::GetBranchDestination(0x58AA25).as_int();
    patch::RedirectCall(0x58AA25, RadarDisc_Draw_Hook);

    // CHud::DrawWeaponIcon -> CSprite::RenderOneXLUSprite, or CSprite2d::Draw for the fist
    RenderOneXLUSprite_ptr = injector::GetBranchDestination(0x58D8FD).as_int();
    FistSprite_Draw_ptr = injector::GetBranchDestination(0x58D988).as_int();
    patch::RedirectCall(0x58D8FD, WeaponIcon_RenderOneXLUSprite_Hook);
    patch::RedirectCall(0x58D988, WeaponIcon_Draw_Hook);
    CWeaponIcons::Init();
    CBodyGuns::Init();
    CGunHandling::Init();
}
