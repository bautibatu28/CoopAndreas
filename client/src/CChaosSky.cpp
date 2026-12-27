#include "stdafx.h"
#include "CChaosSky.h"
#include "CChaosTools.h"
#include "CRainbowHud.h"
#include "CSound.h"
#include "UI/CShapes.h"
#include <CCoronas.h>
#include <CTimeCycle.h>

using namespace ChaosTools;
using Shapes::FromHue;

enum eSky
{
    SKY_NORMAL,
    SKY_RAINBOW,
    SKY_BLOOD,
    SKY_ALIEN,
    SKY_PSYCHEDELIC,
    SKY_FOG,
};

static int nSky = SKY_NORMAL;
static float fSkyTime = 0.0f;   // s, the same for everybody
static float fSkyPower = 0.0f;  // it comes and goes slowly
static bool bLens = false;
static float fLensTime = 0.0f;
static float fLensPower = 0.0f;
static uintptr_t CTimeCycle__Update_ptr;

static float GetPower(const SChaosRun& run)
{
    static constexpr float CHANGE_MS = 1500.0f;
    const SChaosEffect* pEffect = CChaosEffects::Find(run.id);
    const float left = static_cast<float>(pEffect->durationMs) - static_cast<float>(run.elapsed);
    return std::clamp(std::min(run.elapsed / CHANGE_MS, left / CHANGE_MS), 0.0f, 1.0f);
}

static void ProcessSky(SChaosRun& run)
{
    nSky = GetParam(run);
    fSkyTime = run.elapsed / 1000.0f;
    fSkyPower = GetPower(run);
}

static void EndSky(SChaosRun&)
{ nSky = SKY_NORMAL; }

static void ProcessLens(SChaosRun& run)
{
    bLens = true;
    fLensTime = run.elapsed / 1000.0f;
    fLensPower = GetPower(run);
}

static void EndLens(SChaosRun&)
{ bLens = false; }

static void Change(unsigned short& red, unsigned short& green, unsigned short& blue, const SShapeColor& color, float power)
{
    auto mix = [&](unsigned short& value, float target)
    { value = static_cast<unsigned short>(std::clamp(value + (target - value) * power, 0.0f, 255.0f)); };
    mix(red, color.red);
    mix(green, color.green);
    mix(blue, color.blue);
}

// `scale`: some of them are 0 - 1 and the others 0 - 255
static void Change(float& red, float& green, float& blue, const SShapeColor& color, float power, float scale)
{
    red += (color.red * scale - red) * power;
    green += (color.green * scale - green) * power;
    blue += (color.blue * scale - blue) * power;
}

static void ChangeColours()
{
    if (nSky == SKY_NORMAL || CGame::currArea != 0 || CCutsceneMgr::ms_running)
    {
        return;
    }

    SShapeColor top, bottom, clouds, water, light;
    float lightPower = 0.35f;
    switch (nSky)
    {
        case SKY_RAINBOW:
            top = FromHue(fSkyTime * 0.09f, 0.95f, 0.95f);
            bottom = FromHue(fSkyTime * 0.09f + 0.28f, 0.8f, 1.0f);
            clouds = FromHue(fSkyTime * 0.09f + 0.55f, 0.7f, 1.0f);
            water = FromHue(fSkyTime * 0.09f + 0.4f, 0.8f, 0.8f);
            light = FromHue(fSkyTime * 0.09f + 0.28f, 0.45f, 0.75f);
            break;
        case SKY_BLOOD:
        {
            const float pulse = 0.85f + 0.15f * sinf(fSkyTime * 1.4f);
            top = {70.0f * pulse, 0.0f, 0.0f};
            bottom = {215.0f * pulse, 28.0f, 8.0f};
            clouds = {120.0f, 10.0f, 10.0f};
            water = {140.0f, 0.0f, 0.0f};
            light = {190.0f * pulse, 50.0f, 40.0f};
            lightPower = 0.5f;
            break;
        }
        case SKY_ALIEN:
            top = {60.0f, 0.0f, 110.0f};
            bottom = FromHue(0.36f + 0.05f * sinf(fSkyTime * 0.7f), 0.85f, 0.95f);
            clouds = {225.0f, 60.0f, 215.0f};
            water = {150.0f, 20.0f, 190.0f};
            light = {110.0f, 190.0f, 130.0f};
            break;
        case SKY_PSYCHEDELIC:
            // the people, the vehicles and the ground too
            top = FromHue(fSkyTime * 0.16f, 1.0f, 0.9f);
            bottom = FromHue(fSkyTime * 0.16f + 0.5f, 1.0f, 1.0f);
            clouds = FromHue(fSkyTime * 0.16f + 0.25f, 1.0f, 1.0f);
            water = FromHue(fSkyTime * 0.16f + 0.75f, 1.0f, 0.9f);
            light = FromHue(fSkyTime * 0.16f + 0.5f, 0.95f, 1.0f);
            lightPower = 0.9f;
            break;
        case SKY_FOG:
            top = FromHue(fSkyTime * 0.07f, 0.6f, 0.85f);
            bottom = top;
            clouds = top;
            water = FromHue(fSkyTime * 0.07f, 0.7f, 0.5f);
            light = FromHue(fSkyTime * 0.07f, 0.3f, 0.75f);
            break;
        default:
            return;
    }

    CColourSet& colours = CTimeCycle::m_CurrentColours;
    Change(colours.m_nSkyTopRed, colours.m_nSkyTopGreen, colours.m_nSkyTopBlue, top, fSkyPower);
    Change(colours.m_nSkyBottomRed, colours.m_nSkyBottomGreen, colours.m_nSkyBottomBlue, bottom, fSkyPower);
    Change(colours.m_nLowCloudsRed, colours.m_nLowCloudsGreen, colours.m_nLowCloudsBlue, clouds, fSkyPower);
    Change(colours.m_nFluffyCloudsBottomRed, colours.m_nFluffyCloudsBottomGreen, colours.m_nFluffyCloudsBottomBlue, clouds,
        fSkyPower);
    Change(colours.m_fWaterRed, colours.m_fWaterGreen, colours.m_fWaterBlue, water, fSkyPower, 1.0f);

    static constexpr float LIGHT = 1.0f / 255.0f;
    const float power = fSkyPower * lightPower;
    Change(colours.m_fAmbientRed, colours.m_fAmbientGreen, colours.m_fAmbientBlue, light, power, LIGHT * 0.5f);
    Change(colours.m_fAmbientRed_Obj, colours.m_fAmbientGreen_Obj, colours.m_fAmbientBlue_Obj, light, power, LIGHT * 0.75f);
    Change(colours.m_fDirectionalRed, colours.m_fDirectionalGreen, colours.m_fDirectionalBlue, light, power, LIGHT);

    if (nSky == SKY_FOG)
    {
        // as in a very foggy day of San Fierro
        colours.m_fFarClip += (std::min(colours.m_fFarClip, 190.0f) - colours.m_fFarClip) * fSkyPower;
        colours.m_fFogStart += (std::min(colours.m_fFogStart, 4.0f) - colours.m_fFogStart) * fSkyPower;
    }
}

static void CTimeCycle__Update_Hook()
{
    plugin::CallDyn(CTimeCycle__Update_ptr);
    ChangeColours();
}

// The fireworks. Everybody has the same ones: around the host, or around himself if he is far away

static CVector vecFireworks;
static bool bFireworks = false;

static void BeginFireworks(SChaosRun&)
{
    CPlayerPed* pLocal = GetPlayer();
    bFireworks = pLocal != nullptr;
    if (!bFireworks)
    {
        return;
    }
    vecFireworks = pLocal->GetPosition();
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        if (pNetworkPlayer->m_bIsHost && pNetworkPlayer->m_pPed && pNetworkPlayer->m_pPed->m_matrix &&
            GetDistance(pNetworkPlayer->m_pPed->GetPosition(), vecFireworks) < 200.0f)
        {
            vecFireworks = pNetworkPlayer->m_pPed->GetPosition();
        }
    }
}

static void AddLight(unsigned int id, const CVector& position, const SShapeColor& color, float size)
{
    CCoronas::RegisterCorona(id, nullptr, static_cast<uint8_t>(color.red), static_cast<uint8_t>(color.green),
        static_cast<uint8_t>(color.blue), static_cast<uint8_t>(std::clamp(color.alpha, 0.0f, 1.0f) * 255.0f), position, size, 450.0f,
        CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
}

static void ProcessFireworks(SChaosRun& run)
{
    static constexpr unsigned int FIRST_ID = 0xCA0600;
    static constexpr uint32_t INTERVAL_MS = 800;
    static constexpr float RISE_S = 1.0f;
    static constexpr float BURN_S = 1.5f;
    static constexpr int SPARKS = 12;

    if (!bFireworks || CGame::currArea != 0)
    {
        return;
    }
    const uint32_t end = CChaosEffects::Find(run.id)->durationMs - static_cast<uint32_t>((RISE_S + BURN_S) * 1000.0f);
    const int last = static_cast<int>(run.elapsed / INTERVAL_MS);
    for (int i = std::max(last - 3, 0); i <= last; i++)
    {
        const uint32_t startedAt = i * INTERVAL_MS;
        const float time = (run.elapsed - startedAt) / 1000.0f;
        if (startedAt > end || time > RISE_S + BURN_S)
        {
            continue;
        }
        const uint32_t salt = i * 16;
        const float angle = Roll(run, salt, 0.0f, 6.28f);
        const float distance = Roll(run, salt + 1, 45.0f, 95.0f);
        const float height = Roll(run, salt + 2, 28.0f, 48.0f);
        const float hue = Roll(run, salt + 3, 0.0f, 1.0f);
        const unsigned int id = FIRST_ID + (i % 4) * 32;
        CVector top = vecFireworks + CVector(cosf(angle) * distance, sinf(angle) * distance, height);

        if (time < RISE_S)
        {
            const float left = 1.0f - time / RISE_S;
            top.z -= height * left * left;
            AddLight(id, top, FromHue(hue, 0.3f), 1.6f);
            continue;
        }

        if (run.stepCount <= i)
        {
            run.stepCount = i + 1;
            CPlayerPed* pPed = GetPlayer();
            const float away = pPed ? GetDistance(pPed->GetPosition(), top) : 400.0f;
            const float volume = std::clamp(1.0f - away / 260.0f, 0.0f, 1.0f) * 0.5f;
            if (volume > 0.02f)
            {
                CSound::Play(SOUND_BOOM, volume, 1.5f + 0.5f * hue);
            }
        }
        const float burning = time - RISE_S;
        const float part = burning / BURN_S;
        const float radius = 17.0f * (1.0f - expf(-3.2f * burning));
        for (int j = 0; j < SPARKS; j++)
        {
            // all over a sphere
            const float z = 1.0f - (2.0f * j + 1.0f) / SPARKS;
            const float around = j * 2.39996f + angle;
            const float side = sqrtf(1.0f - z * z);
            const CVector place(cosf(around) * side * radius, sinf(around) * side * radius, z * radius - 5.0f * burning * burning);
            AddLight(id + 1 + j, top + place, FromHue(hue + (j % 3) * 0.12f, 0.85f, 1.0f, 1.0f - part * part), 3.2f * (1.0f - part * 0.6f));
        }
    }
}

static void EndFireworks(SChaosRun&)
{ bFireworks = false; }

static void BeginRainbowHud(SChaosRun& run)
{ CRainbowHud::Show(CChaosEffects::Find(run.id)->durationMs - run.elapsed); }

static void EndRainbowHud(SChaosRun&)
{ CRainbowHud::Hide(); }

// the rainbow over the screen
void CChaosSky::Draw()
{
    static constexpr int BANDS = 10;
    if (!bLens)
    {
        return;
    }
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);
    const float lean = height * 0.6f;
    const float band = (width + lean) / BANDS;
    for (int i = 0; i < BANDS; i++)
    {
        const float left = i * band - lean;
        const float hue = static_cast<float>(i) / BANDS - fLensTime * 0.08f;
        const SShapeColor from = FromHue(hue, 1.0f, 1.0f, 0.34f * fLensPower);
        const SShapeColor to = FromHue(hue + 1.0f / BANDS, 1.0f, 1.0f, 0.34f * fLensPower);
        const Shapes::SPoint aPoints[4] = {{left + lean, 0.0f}, {left + band + lean, 0.0f}, {left + band, height}, {left, height}};
        const SShapeColor aColors[4] = {from, to, to, from};
        Shapes::Quad(aPoints, aColors);
    }
    Shapes::Flush();
}

static constexpr uint32_t S = 1000;

static const SChaosEffect aEffects[] = {
    {136, L"Cielo arco\u00EDris", 45 * S, CHAOS_GROUP_SKY, false, nullptr, ProcessSky, EndSky, SKY_RAINBOW},
    {137, L"Cielo de sangre", 40 * S, CHAOS_GROUP_SKY, false, nullptr, ProcessSky, EndSky, SKY_BLOOD},
    {138, L"Cielo de otro planeta", 45 * S, CHAOS_GROUP_SKY, false, nullptr, ProcessSky, EndSky, SKY_ALIEN},
    {139, L"Mundo psicod\u00E9lico", 35 * S, CHAOS_GROUP_SKY, false, nullptr, ProcessSky, EndSky, SKY_PSYCHEDELIC},
    {140, L"Niebla de colores", 35 * S, CHAOS_GROUP_SKY, false, nullptr, ProcessSky, EndSky, SKY_FOG},
    {141, L"Anteojos arco\u00EDris", 30 * S, CHAOS_GROUP_SCREEN, false, nullptr, ProcessLens, EndLens},
    {142, L"Fuegos artificiales", 30 * S, CHAOS_GROUP_NONE, false, BeginFireworks, ProcessFireworks, EndFireworks},
    {143, L"Vida multicolor", 50 * S, CHAOS_GROUP_NONE, false, BeginRainbowHud, nullptr, EndRainbowHud},
};

const SChaosEffect* CChaosSky::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}

void CChaosSky::Init()
{
    // CGame::Process -> CTimeCycle::Update
    CTimeCycle__Update_ptr = injector::GetBranchDestination(0x53C0DA).as_int();
    patch::RedirectCall(0x53C0DA, CTimeCycle__Update_Hook);

    CRainbowHud::Init();
}
