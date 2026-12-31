#include "stdafx.h"
#include "CSkyLook.h"
#include "CModLog.h"
#include <CClock.h>
#include <CTimeCycle.h>
#include <CWeather.h>

struct SSkyTint
{
    float red;
    float green;
    float blue;
};

struct SSkyHour
{
    float hour;
    SSkyTint top;
    SSkyTint bottom;  // the haze has got this colour too
    SSkyTint clouds;
    SSkyTint sun;
    SSkyTint water;
    SSkyTint light;  // it multiplies
    SSkyTint grade;  // it multiplies the filter of the whole picture
};

static constexpr SSkyHour aHours[] = {
    {0.0f, {5, 9, 26}, {17, 27, 54}, {24, 32, 54}, {255, 200, 150}, {8, 20, 38}, {0.95f, 1.02f, 1.22f}, {0.86f, 0.97f, 1.22f}},
    {4.0f, {6, 11, 32}, {24, 32, 62}, {28, 36, 60}, {255, 180, 130}, {10, 24, 44}, {0.98f, 1.02f, 1.2f}, {0.88f, 0.97f, 1.2f}},
    {5.0f, {30, 40, 92}, {206, 118, 92}, {150, 92, 96}, {255, 150, 80}, {44, 52, 74}, {1.08f, 1.0f, 1.08f}, {1.08f, 0.98f, 1.02f}},
    {6.0f, {66, 112, 188}, {255, 172, 104}, {238, 150, 112}, {255, 170, 80}, {78, 98, 112}, {1.18f, 1.06f, 0.96f}, {1.16f, 1.0f, 0.86f}},
    {7.5f, {48, 118, 206}, {214, 208, 190}, {240, 222, 200}, {255, 214, 140}, {58, 112, 130}, {1.14f, 1.1f, 1.04f}, {1.06f, 1.02f, 0.96f}},
    {12.0f, {24, 88, 188}, {164, 200, 226}, {226, 236, 244}, {255, 244, 214}, {28, 102, 128}, {1.12f, 1.12f, 1.1f}, {0.98f, 1.0f, 1.08f}},
    {17.0f, {34, 94, 184}, {206, 198, 178}, {240, 222, 198}, {255, 222, 150}, {44, 102, 122}, {1.16f, 1.1f, 1.02f}, {1.08f, 1.02f, 0.94f}},
    {19.0f, {62, 88, 160}, {255, 158, 78}, {246, 142, 92}, {255, 140, 50}, {92, 84, 92}, {1.24f, 1.06f, 0.9f}, {1.2f, 1.0f, 0.8f}},
    {20.0f, {54, 48, 112}, {232, 96, 66}, {190, 84, 88}, {255, 96, 40}, {74, 50, 78}, {1.18f, 1.0f, 1.0f}, {1.16f, 0.96f, 0.92f}},
    {21.5f, {14, 18, 48}, {52, 42, 82}, {54, 44, 74}, {255, 150, 100}, {18, 24, 46}, {1.0f, 1.0f, 1.18f}, {0.94f, 0.96f, 1.18f}},
    {24.0f, {5, 9, 26}, {17, 27, 54}, {24, 32, 54}, {255, 200, 150}, {8, 20, 38}, {0.95f, 1.02f, 1.22f}, {0.86f, 0.97f, 1.22f}},
};

static constexpr float SKY_PART = 0.8f;
static constexpr float WATER_PART = 0.6f;
static constexpr float SUN_PART = 0.6f;
static constexpr float SHADOWS = 1.25f;
static constexpr float GREY_DAY = 0.25f;  // when it is cloudy or it rains there is only a little of it
static constexpr const char* LOOK_FILE = "CoopAndreas_colores.txt";

static float fLook = -1.0f;  // 0..1, it is read the first time

static std::string GetLookPath()
{ return CModLog::GetGameDir() + LOOK_FILE; }

static float ReadLook()
{
    std::ifstream file(GetLookPath());
    float percent = 0.0f;
    return file >> percent && percent >= 0.0f && percent <= 100.0f ? percent / 100.0f : 0.0f;  // only for whoever asks for them
}

// 1 - a clear day, 0 - it isn't a sky: the sandstorm, under the water and the lights of the interiors
static float GetClearness(int weather)
{
    switch (weather)
    {
        case 4: case 7: case 8: case 9: case 12: case 15: case 16:
            return GREY_DAY;
        default:
            return weather >= 0 && weather <= 18 ? 1.0f : 0.0f;
    }
}

static SSkyTint MixTints(const SSkyTint& a, const SSkyTint& b, float part)
{ return {a.red + (b.red - a.red) * part, a.green + (b.green - a.green) * part, a.blue + (b.blue - a.blue) * part}; }

template <typename T>
static void Near(T& red, T& green, T& blue, const SSkyTint& tint, float part)
{
    const auto change = [part](T& value, float target)
    { value = static_cast<T>(std::clamp(static_cast<float>(value) + (target - static_cast<float>(value)) * part, 0.0f, 255.0f)); };
    change(red, tint.red);
    change(green, tint.green);
    change(blue, tint.blue);
}

static void Multiply(float& red, float& green, float& blue, const SSkyTint& tint, float part, float limit)
{
    const auto change = [part, limit](float& value, float times)
    { value = std::min(value * (1.0f + (times - 1.0f) * part), std::max(value, limit)); };
    change(red, tint.red);
    change(green, tint.green);
    change(blue, tint.blue);
}

void CSkyLook::ChangeColours()
{
    if (fLook < 0.0f)
    {
        fLook = ReadLook();
    }
    if (fLook == 0.0f || CGame::currArea != 0 || CTimeCycle::m_bExtraColourOn)
    {
        return;
    }
    const float change = std::clamp(CWeather::InterpolationValue, 0.0f, 1.0f);
    const float clear = GetClearness(CWeather::OldWeatherType) * (1.0f - change) + GetClearness(CWeather::NewWeatherType) * change;
    const float part = fLook * clear * (1.0f - std::clamp(CWeather::UnderWaterness, 0.0f, 1.0f));
    if (part <= 0.0f)
    {
        return;
    }

    const float hour = std::clamp(CClock::ms_nGameClockHours + (CClock::ms_nGameClockMinutes + CClock::ms_nGameClockSeconds / 60.0f) / 60.0f,
        0.0f, 23.999f);
    int next = 1;
    while (aHours[next].hour <= hour)
    {
        next++;
    }
    const SSkyHour& a = aHours[next - 1];
    const SSkyHour& b = aHours[next];
    const float t = (hour - a.hour) / (b.hour - a.hour);

    CColourSet& colours = CTimeCycle::m_CurrentColours;
    Near(colours.m_nSkyTopRed, colours.m_nSkyTopGreen, colours.m_nSkyTopBlue, MixTints(a.top, b.top, t), part * SKY_PART);
    Near(colours.m_nSkyBottomRed, colours.m_nSkyBottomGreen, colours.m_nSkyBottomBlue, MixTints(a.bottom, b.bottom, t), part * SKY_PART);
    const SSkyTint clouds = MixTints(a.clouds, b.clouds, t);
    Near(colours.m_nLowCloudsRed, colours.m_nLowCloudsGreen, colours.m_nLowCloudsBlue, clouds, part * SKY_PART);
    Near(colours.m_nFluffyCloudsBottomRed, colours.m_nFluffyCloudsBottomGreen, colours.m_nFluffyCloudsBottomBlue, clouds, part * SKY_PART);
    const SSkyTint sun = MixTints(a.sun, b.sun, t);
    Near(colours.m_nSunCoreRed, colours.m_nSunCoreGreen, colours.m_nSunCoreBlue, sun, part * SUN_PART);
    Near(colours.m_nSunCoronaRed, colours.m_nSunCoronaGreen, colours.m_nSunCoronaBlue, sun, part * SUN_PART);
    Near(colours.m_fWaterRed, colours.m_fWaterGreen, colours.m_fWaterBlue, MixTints(a.water, b.water, t), part * WATER_PART);

    const SSkyTint light = MixTints(a.light, b.light, t);
    Multiply(colours.m_fAmbientRed, colours.m_fAmbientGreen, colours.m_fAmbientBlue, light, part, 1.0f);
    Multiply(colours.m_fAmbientRed_Obj, colours.m_fAmbientGreen_Obj, colours.m_fAmbientBlue_Obj, light, part, 1.0f);
    const SSkyTint grade = MixTints(a.grade, b.grade, t);
    Multiply(colours.m_fPostFx1Red, colours.m_fPostFx1Green, colours.m_fPostFx1Blue, grade, part, 255.0f);
    Multiply(colours.m_fPostFx2Red, colours.m_fPostFx2Green, colours.m_fPostFx2Blue, grade, part, 255.0f);

    colours.m_nShadowStrength =
        static_cast<unsigned short>(std::min(colours.m_nShadowStrength * (1.0f + (SHADOWS - 1.0f) * part), 255.0f));
}

bool CSkyLook::HandleChatMessage(const std::wstring& text)
{
    if (text.compare(0, 8, L"/colores") != 0 || (text.size() > 8 && text[8] != L' '))
    {
        return false;
    }
    if (fLook < 0.0f)
    {
        fLook = ReadLook();
    }
    // without a number it goes from one to the other, to compare them
    static float before = 1.0f;
    if (text.size() > 9 && iswdigit(text[9]))
    {
        fLook = std::clamp(static_cast<float>(_wtof(text.c_str() + 9)) / 100.0f, 0.0f, 1.0f);
        before = fLook > 0.0f ? fLook : before;
    }
    else if (fLook > 0.0f)
    {
        before = fLook;
        fLook = 0.0f;
    }
    else
    {
        fLook = before;
    }
    const int percent = static_cast<int>(fLook * 100.0f + 0.5f);
    std::ofstream(GetLookPath(), std::ios::trunc) << percent << '\n';
    if (percent == 0)
    {
        CChat::AddMessage("{63c7e8}[Colores] {ffffff}Los de siempre. /colores para los nuevos");
    }
    else
    {
        CChat::AddMessage("{63c7e8}[Colores] {ffffff}Los nuevos, al %d%%. /colores para los de siempre", percent);
    }
    return true;
}
