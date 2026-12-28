#include "stdafx.h"
#include "CChaosLobotomy.h"
#include "CChaosFiles.h"
#include "CChaosTools.h"
#include "CConfigLoader.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CMenuIcons.h"
#include "UI/CShapes.h"

using namespace ChaosTools;
using Shapes::FromHue;

static constexpr uint32_t DURATION_MS = 40000;
static constexpr uint32_t FIRST_MS = 700;
static constexpr float MIN_LIFE_MS = 3000.0f;
static constexpr float MAX_LIFE_MS = 5000.0f;
static constexpr size_t MAX_NOISES = 5;
static constexpr uint32_t MAX_NOISE_MS = 4500;

// a picture which covers the whole screen
struct SPop
{
    int picture = 0;
    int word = 0;
    uint32_t startedAt = 0;  // `elapsed`
    uint32_t life = 0;       // 0 - there is none
    float phase = 0.0f;
};

struct SPlayingNoise
{
    int handle = 0;
    uint32_t endsAt = 0;  // GetTickCount
};

static bool bActive = false;
static SChaosRun current;
static SPop shown;
static int nNextPop = 0;
static uint32_t nNextPopAt = 0;    // `elapsed`
static uint32_t nNextNoiseAt = 0;  // the same
static int nNoiseCount = 0;
static int nLastNoise = -1;
static float fWhite = 0.0f;
static float fPunch = 0.0f;
static std::vector<SPlayingNoise> aPlaying;
static int nFlashes = -1;  // it hasn't been read yet

bool CChaosLobotomy::HasFlashes()
{
    if (nFlashes < 0)
    {
        nFlashes = CConfigLoader::LoadNumber("chaos-flashes", 1) != 0;
    }
    return nFlashes != 0;
}

void CChaosLobotomy::SetFlashes(bool isEnabled)
{
    nFlashes = isEnabled;
    CConfigLoader::SaveNumber("chaos-flashes", nFlashes);
}

static int FindNoise(const wchar_t* word)
{
    for (int i = 0; i < CChaosFiles::GetNoiseCount(); i++)
    {
        if (CChaosFiles::GetNoiseName(i).find(word) != std::wstring::npos)
        {
            return i;
        }
    }
    return -1;
}

static void PlayNoise(int index, uint32_t maxMs, float volume)
{
    const ClipPtr pClip = CChaosFiles::GetNoise(index);
    if (!pClip || aPlaying.size() >= MAX_NOISES)
    {
        return;
    }
    SPlayingNoise noise;
    noise.handle = CSound::PlayClip(pClip, volume);
    noise.endsAt = GetTickCount() + std::min(maxMs, static_cast<uint32_t>(pClip->GetLength() * 1000.0f) + 100);
    aPlaying.push_back(noise);
}

static void PlayRandomNoise(uint32_t salt, float volume)
{
    const int noises = CChaosFiles::GetNoiseCount();
    if (noises == 0)
    {
        CSound::Play(SOUND_POP, volume, Roll(current, salt, 0.5f, 1.7f));
        return;
    }
    nLastNoise = noises > 1 ? (nLastNoise + 1 + static_cast<int>(Roll(current, salt) % (noises - 1))) % noises : 0;  // not the same one
    PlayNoise(nLastNoise, MAX_NOISE_MS, volume);
}

// all of them are shown before one of them comes again
static int GetPicture(int index, int count)
{
    if (count <= 1)
    {
        return 0;
    }
    std::vector<int> aOrder(count);
    for (int i = 0; i < count; i++)
    {
        aOrder[i] = i;
    }
    for (int i = count - 1; i > 0; i--)
    {
        std::swap(aOrder[i], aOrder[Roll(current, 9000 + i) % (i + 1)]);
    }
    return aOrder[index % count];
}

// Everybody goes through all of them, also the one who has just joined, so everybody sees the same
static void NextPop(bool isVisible)
{
    const uint32_t salt = 100 + nNextPop * 16;
    const int count = CChaosFiles::GetFlashCount();
    shown.picture = GetPicture(nNextPop, count);
    shown.word = static_cast<int>(Roll(current, salt + 1) % 6);
    shown.startedAt = nNextPopAt;
    shown.life = static_cast<uint32_t>(Roll(current, salt + 2, MIN_LIFE_MS, MAX_LIFE_MS));
    shown.life = std::min(shown.life, DURATION_MS - std::min(shown.startedAt, DURATION_MS));
    shown.phase = Roll(current, salt + 3, 0.0f, 6.28f);
    nNextPop++;
    nNextPopAt = shown.startedAt + shown.life + static_cast<uint32_t>(Roll(current, salt + 4, 250.0f, 900.0f) / GetPower());
    if (!isVisible)
    {
        return;
    }

    fPunch = 1.0f;
    if (CChaosLobotomy::HasFlashes())
    {
        fWhite = 0.85f;
        if (CPlayerPed* pPed = GetPlayer())
        {
            const CVector position = pPed->GetPosition();
            TheCamera.CamShake(1.0f, position.x, position.y, position.z);
        }
    }
    CSound::Play(SOUND_IMPACT);
    if (nNextPop > 1)
    {
        PlayRandomNoise(salt + 5, 1.0f);
    }
    nNextNoiseAt = shown.startedAt + 1100;
}

static void BeginLobotomy(SChaosRun& run)
{
    current = run;
    bActive = true;
    shown = SPop();
    aPlaying.clear();
    nLastNoise = 0;
    nNextPop = 0;
    nNextPopAt = FIRST_MS;
    nNextNoiseAt = 0;
    nNoiseCount = 0;
    fWhite = 0.0f;
    fPunch = 0.0f;
    // the one that gives it its name lasts longer than the others
    const int main = FindNoise(L"lobotom");
    if (main >= 0 && run.elapsed < 3000)
    {
        PlayNoise(main, 12000, 1.0f);
    }
}

static void ProcessLobotomy(SChaosRun& run)
{
    const float step = std::min(CTimer::ms_fTimeStepNonClipped / 50.0f, 0.1f);
    current.elapsed = run.elapsed;
    fWhite = std::max(fWhite - step * 1.5f, 0.0f);
    fPunch = std::max(fPunch - step * 2.2f, 0.0f);

    while (run.elapsed >= nNextPopAt && nNextPopAt + 1000 < DURATION_MS)
    {
        NextPop(run.elapsed < nNextPopAt + 1500);
    }
    // and more noises while it is there
    if (shown.life != 0 && run.elapsed >= nNextNoiseAt && run.elapsed + 500 < shown.startedAt + shown.life)
    {
        const uint32_t salt = 3000 + nNextPop * 32 + nNoiseCount % 32;
        nNoiseCount++;
        nNextNoiseAt = run.elapsed + static_cast<uint32_t>(Roll(current, salt, 900.0f, 1900.0f) / GetPower());
        PlayRandomNoise(salt + 7000, 0.85f);
    }
    for (size_t i = 0; i < aPlaying.size();)
    {
        if (static_cast<int32_t>(GetTickCount() - aPlaying[i].endsAt) >= 0)
        {
            CSound::StopClip(aPlaying[i].handle);
            aPlaying.erase(aPlaying.begin() + i);
            continue;
        }
        CSound::SetClipVolume(aPlaying[i].handle, 1.0f, 1.0f);
        i++;
    }
}

static void EndLobotomy(SChaosRun&)
{
    bActive = false;
    for (const SPlayingNoise& noise : aPlaying)
    {
        CSound::StopClip(noise.handle);
    }
    aPlaying.clear();
    shown = SPop();
}

void CChaosLobotomy::MoveCamera(CCamera*)
{
    if (!bActive || CCutsceneMgr::ms_running)
    {
        return;
    }
    const float time = current.elapsed / 1000.0f;
    CDraw::ms_fFOV = std::clamp(CDraw::ms_fFOV + 9.0f * sinf(time * 2.1f) - 20.0f * fPunch * fPunch, 25.0f, 130.0f);
}

static void DrawPop(bool hasFlashes)
{
    static constexpr const wchar_t* aWords[] = {L"LOBOTOM\u00CDA", L"???", L"AAAAA", L"BZZZT", L"NO PIENSES", L"JAJAJA"};
    static constexpr float MARGIN = 1.07f;  // the edges mustn't be seen when it shakes
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);
    const float time = static_cast<float>(current.elapsed - shown.startedAt);
    const float enter = std::clamp(time / (hasFlashes ? 110.0f : 600.0f), 0.0f, 1.0f);
    const float leave = std::clamp((shown.life - time) / (hasFlashes ? 120.0f : 600.0f), 0.0f, 1.0f);
    const float slam = hasFlashes ? 1.0f + 0.6f * (1.0f - enter) * (1.0f - enter) : 1.0f;
    const float zoom = 1.0f + 0.16f * time / shown.life;
    const float shake = hasFlashes ? 9.0f * height / 1080.0f : 0.0f;
    const float x = width * 0.5f + sinf(time * 0.071f + shown.phase) * shake;
    const float y = height * 0.5f + sinf(time * 0.083f + shown.phase * 2.0f) * shake;

    float stretch = 1.0f;
    RwRaster* pPicture = CChaosFiles::GetFlash(shown.picture, stretch);
    if (!pPicture)
    {
        Shapes::Box(0.0f, 0.0f, width, height, FromHue(shown.phase, 0.8f, 0.35f, enter * leave));
        Shapes::Flush();
        if (CBigFont::Begin())
        {
            const SShapeColor color = FromHue(shown.phase + 0.5f);
            SBigText text;
            text.x = x;
            text.y = y;
            text.scale = 2.4f * slam * zoom;
            text.alpha = enter * leave;
            text.red = static_cast<uint8_t>(color.red);
            text.green = static_cast<uint8_t>(color.green);
            text.blue = static_cast<uint8_t>(color.blue);
            CBigFont::Draw(BIG_FONT_TITLE, aWords[shown.word], text);
            CBigFont::End();
        }
        return;
    }
    // the transparent ones don't let the game be seen either
    Shapes::Box(0.0f, 0.0f, width, height, {255.0f, 255.0f, 255.0f, enter * leave});
    Shapes::Flush();
    // as big as the screen, no matter which shape it has
    CMenuIcons::SParams params;
    params.x = x;
    params.y = y;
    params.size = height * MARGIN * slam * zoom;
    params.stretch = width / height;
    params.alpha = enter * leave;
    CMenuIcons::DrawPicture(pPicture, params);
    CMenuIcons::Flush();
}

void CChaosLobotomy::Draw()
{
    if (!bActive)
    {
        return;
    }
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);
    const float time = current.elapsed / 1000.0f;
    const bool hasFlashes = HasFlashes();

    // slow colours behind them
    const float power = std::min(std::min(time, DURATION_MS / 1000.0f - time), 1.0f) * 0.26f;
    Shapes::Box(0.0f, 0.0f, width, height, FromHue(time * 0.09f, 1.0f, 0.8f, power), FromHue(time * 0.09f + 0.25f, 1.0f, 0.8f, power),
        FromHue(time * 0.09f + 0.5f, 1.0f, 0.8f, power), FromHue(time * 0.09f + 0.75f, 1.0f, 0.8f, power));
    Shapes::Flush();
    if (shown.life != 0 && current.elapsed >= shown.startedAt && current.elapsed < shown.startedAt + shown.life)
    {
        DrawPop(hasFlashes);
    }
    if (fWhite > 0.01f && hasFlashes)
    {
        Shapes::Box(0.0f, 0.0f, width, height, {255.0f, 255.0f, 255.0f, fWhite});
        Shapes::Flush();
    }
}

static const SChaosEffect aEffects[] = {
    {159, L"Modo lobotom\u00EDa", DURATION_MS, CHAOS_GROUP_SCREEN, false, BeginLobotomy, ProcessLobotomy, EndLobotomy},
};

const SChaosEffect* CChaosLobotomy::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
