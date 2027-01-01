#include "stdafx.h"
#include "CChaosHud.h"
#include "CRainbowHud.h"
#include "CSound.h"
#include "CChaosFiles.h"
#include "CChaosTools.h"
#include "UI/CBigFont.h"
#include "UI/CMenuIcons.h"
#include "UI/CShapes.h"
#include <deque>

using Shapes::FromHue;

static constexpr float DESIGN_HEIGHT = 1080.0f;  // all the sizes are for this one

enum eMood
{
    MOOD_FUNNY,
    MOOD_GOOD,
    MOOD_BAD,
};

enum ePalette
{
    PALETTE_RAINBOW,
    PALETTE_FIRE,
    PALETTE_FRESH,
};

struct SAnnouncement
{
    std::wstring text;
    ePalette palette = PALETTE_RAINBOW;
    float shownAt = -1.0f;
    float hold = 2.3f;
    bool isWarning = false;  // it stays until the explosion
    int effect = 0;          // whose icon is over it
};

struct SShownCard
{
    CChaosHud::SCard card;
    float enteredAt = 0.0f;
    float leftAt = -1.0f;
    float y = -1.0f;
};

struct SParticle
{
    float x, y;
    float speedX, speedY;
    float size;
    float angle, turn;
    float hue;
    float life;  // s
};

static std::deque<SAnnouncement> aAnnouncements;
static std::vector<SShownCard> aCards;
static float fCardHeight = 0.0f;
static std::vector<SParticle> aParticles;
static float fLastFrame = -1.0f;
static float fGlowAt = -100.0f;
static float fGlowHue = 0.0f;
static float fGlowPower = 0.0f;
static float fFlashAt = -100.0f;
static float fExplodedAt = -100.0f;
static float fLastSoundAt = -100.0f;
static int nPops = 0;
static int nLastSecond = -1;
static bool bVoteShown = false;
static float fVoteAt = -100.0f;    // it has been opened or closed
static float aVoteParts[CChaosHud::OPTION_COUNT]{};
static int nLastVotes = 0;
static CChaosHud::SVote lastVote;

// s. GetTickCount goes in steps of 16 ms, it would be seen
static float GetTime()
{
    static LARGE_INTEGER frequency{};
    static LARGE_INTEGER start{};
    if (frequency.QuadPart == 0)
    {
        QueryPerformanceFrequency(&frequency);
        QueryPerformanceCounter(&start);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<float>(static_cast<double>(now.QuadPart - start.QuadPart) / frequency.QuadPart);
}

static float GetUnit()
{ return RsGlobal.maximumHeight / DESIGN_HEIGHT; }

static float GetPart(float time, float duration)
{ return std::clamp(time / duration, 0.0f, 1.0f); }

// it goes a bit too far and comes back
static float EaseOutBack(float t)
{
    static constexpr float OVERSHOOT = 1.9f;
    t -= 1.0f;
    return 1.0f + t * t * ((OVERSHOOT + 1.0f) * t + OVERSHOOT);
}

static float EaseIn(float t)
{ return t * t * t; }

static float GetHue(const SChaosEffect& effect)
{
    switch (effect.group)
    {
        case CHAOS_GROUP_GRAVITY:
            return 0.76f;
        case CHAOS_GROUP_TIME:
            return 0.52f;
        case CHAOS_GROUP_CONTROLS:
            return 0.08f;
        case CHAOS_GROUP_SKIN:
            return 0.90f;
        case CHAOS_GROUP_SIZE:
            return 0.33f;
        case CHAOS_GROUP_CAMERA:
            return 0.60f;
        case CHAOS_GROUP_SCREEN:
            return 0.84f;
        case CHAOS_GROUP_VEHICLES:
            return 0.13f;
        case CHAOS_GROUP_PEDS:
            return 0.02f;
        case CHAOS_GROUP_PLACE:
            return 0.45f;
        case CHAOS_GROUP_VEHICLE_LOOK:
            return 0.18f;
        case CHAOS_GROUP_SKY:
            return 0.68f;
        case CHAOS_GROUP_CALL:
            return 0.37f;
        default:
            return effect.id * 0.381966f - floorf(effect.id * 0.381966f);  // all of them different
    }
}

static eMood GetMood(const SChaosEffect& effect)
{
    if (effect.group == CHAOS_GROUP_CALL)
    {
        return MOOD_FUNNY;  // nobody has to know who is calling
    }
    static constexpr int aGood[] = {2, 10, 12, 13, 33, 34, 35, 37, 38, 42, 43, 46, 56, 103, 105, 123, 128, 142, 158};
    static constexpr int aBad[] = {5, 18, 19, 22, 23, 47, 70, 104, 109, 111, 112, 113, 118, 122, 131, 137};
    if (effect.isDeadly || std::find(std::begin(aBad), std::end(aBad), effect.id) != std::end(aBad))
    {
        return MOOD_BAD;
    }
    return std::find(std::begin(aGood), std::end(aGood), effect.id) != std::end(aGood) ? MOOD_GOOD : MOOD_FUNNY;
}

static int GetIcon(const SChaosEffect& effect)
{
    static constexpr int aVehicles[] = {11, 12, 13, 14, 16, 17, 18, 19, 28, 56, 100, 105, 108};
    switch (effect.group)
    {
        case CHAOS_GROUP_GRAVITY:
            return ICON_CHAOS_GRAVITY;
        case CHAOS_GROUP_TIME:
            return ICON_CHAOS_TIME;
        case CHAOS_GROUP_CONTROLS:
            return effect.id == 29 ? ICON_DANCE_4A : ICON_CHAOS_CONTROLS;
        case CHAOS_GROUP_SKIN:
            return ICON_SKINS;
        case CHAOS_GROUP_SIZE:
            return ICON_CHAOS_SIZE;
        case CHAOS_GROUP_CAMERA:
            return ICON_CHAOS_CAMERA;
        case CHAOS_GROUP_SCREEN:
            return ICON_CHAOS_SCREEN;
        case CHAOS_GROUP_VEHICLES:
        case CHAOS_GROUP_VEHICLE_LOOK:
            return ICON_CHAOS_VEHICLES;
        case CHAOS_GROUP_PEDS:
            return ICON_PEDS;
        case CHAOS_GROUP_PLACE:
            return ICON_CHAOS_PLACE;
        case CHAOS_GROUP_SKY:
            return ICON_CHAOS_SKY;
        case CHAOS_GROUP_CALL:
            return ICON_CHAOS_CALL;
        default:
            break;
    }
    if (std::find(std::begin(aVehicles), std::end(aVehicles), effect.id) != std::end(aVehicles))
    {
        return ICON_CHAOS_VEHICLES;
    }
    if (effect.id == 31)
    {
        return ICON_BEER;
    }
    return effect.isDeadly ? ICON_CHAOS_DEADLY : GetMood(effect) == MOOD_GOOD ? ICON_CHAOS_GOOD : ICON_CHAOS_RANDOM;
}

static void DrawEffectIcon(const SChaosEffect& effect, float x, float y, float size, float angle, float alpha)
{
    CMenuIcons::SParams params;
    params.x = x;
    params.y = y;
    params.size = size;
    params.angle = angle;
    params.alpha = alpha;
    // the pictures which chase the players are their own icon
    RwRaster* pPicture = effect.id == 148 || effect.id == 149
                             ? CChaosFiles::GetPicture(effect.id == 148 ? FILE_NEXTBOT_RACCA : FILE_NEXTBOT_PUNAL, 40.0f)
                             : nullptr;
    if (pPicture)
    {
        params.size *= 0.9f;
        CMenuIcons::DrawPicture(pPicture, params);
        return;
    }
    CMenuIcons::Draw(GetIcon(effect), params);
}

static void AddAnnouncement(const std::wstring& text, ePalette palette, float hold, bool isWarning = false)
{
    SAnnouncement announcement;
    announcement.text = text;
    announcement.palette = palette;
    announcement.hold = hold;
    announcement.isWarning = isWarning;
    if (aAnnouncements.size() >= 12)
    {
        aAnnouncements.pop_front();
    }
    aAnnouncements.push_back(announcement);
}

static void Glow(float hue, float power)
{
    fGlowAt = GetTime();
    fGlowHue = hue;
    fGlowPower = power;
}

static void AddParticles(int count, float power)
{
    const float unit = GetUnit();
    for (int i = 0; i < count && aParticles.size() < 110; i++)
    {
        auto random = [](float from, float to) { return from + (to - from) * (rand() % 1000) / 999.0f; };
        SParticle particle;
        particle.x = RsGlobal.maximumWidth * 0.5f + random(-260.0f, 260.0f) * unit;
        particle.y = RsGlobal.maximumHeight * 0.25f + random(-20.0f, 20.0f) * unit;
        particle.speedX = random(-520.0f, 520.0f) * power * unit;
        particle.speedY = random(-640.0f, -120.0f) * power * unit;
        particle.size = random(7.0f, 15.0f) * unit;
        particle.angle = random(0.0f, 6.28f);
        particle.turn = random(-9.0f, 9.0f);
        particle.hue = random(0.0f, 1.0f);
        particle.life = random(0.8f, 1.5f);
        aParticles.push_back(particle);
    }
}

static void Shake(float strength)
{
    CVector position = TheCamera.GetPosition();
    TheCamera.CamShake(strength, position.x, position.y, position.z);
}

// What happens

void CChaosHud::OnMode(bool isEnabled)
{
    aAnnouncements.clear();
    if (isEnabled)
    {
        AddAnnouncement(L"\u00A1MODO CAOS!", PALETTE_RAINBOW, 2.8f);
        CSound::Play(SOUND_START);
        AddParticles(60, 1.2f);
        Glow(0.0f, 0.5f);
    }
    else
    {
        AddAnnouncement(L"Se termin\u00F3 el caos", PALETTE_FRESH, 2.0f);
        CSound::Play(SOUND_STOP);
    }
}

void CChaosHud::OnStart(const SChaosEffect& effect)
{
    const float now = GetTime();
    const eMood mood = GetMood(effect);
    // the poster says it
    if (effect.group != CHAOS_GROUP_HUNT)
    {
        AddAnnouncement(effect.name, mood == MOOD_BAD ? PALETTE_FIRE : mood == MOOD_GOOD ? PALETTE_FRESH : PALETTE_RAINBOW, 2.3f);
        aAnnouncements.back().effect = effect.id;
    }
    Glow(GetHue(effect), 0.42f);
    AddParticles(26, 1.0f);
    const float power = ChaosTools::GetPower();
    Shake((mood == MOOD_BAD ? 0.45f : 0.25f) * power * power);
    if (power > 1.0f)
    {
        CSound::Play(SOUND_IMPACT, (mood == MOOD_BAD ? 0.45f : 0.3f) * power);  // each one of them can be felt
    }

    if (now - fExplodedAt < 9.0f || now - fLastSoundAt < 0.3f)
    {
        // many of them, one after another. Each one is higher than the previous one
        nPops = now - fLastSoundAt < 1.2f ? nPops + 1 : 0;
        CSound::Play(SOUND_POP, 1.0f, 1.0f + 0.12f * std::min(nPops, 10));
    }
    else
    {
        nPops = 0;
        CSound::Play(mood == MOOD_BAD ? SOUND_BAD : mood == MOOD_GOOD ? SOUND_GOOD : SOUND_FUNNY);
    }
    fLastSoundAt = now;
}

void CChaosHud::OnEnd(const SChaosEffect& effect)
{
    if (effect.durationMs != 0 && effect.group != CHAOS_GROUP_CALL && GetTime() - fLastSoundAt > 0.4f)
    {
        CSound::Play(SOUND_END, 0.8f);
    }
}

void CChaosHud::OnExplosionWarning()
{
    aAnnouncements.clear();
    AddAnnouncement(L"\u00A1EXPLOSI\u00D3N DE CAOS!", PALETTE_FIRE, 30.0f, true);
    CSound::Play(SOUND_ALARM);
    fLastSoundAt = GetTime();
}

void CChaosHud::OnExplosion()
{
    aAnnouncements.clear();
    fFlashAt = fExplodedAt = GetTime();
    nPops = 0;
    CSound::Stop(SOUND_ALARM);
    CSound::Play(SOUND_BOOM);
    CRainbowHud::Show(30000);
    AddParticles(90, 1.7f);
    Shake(1.6f * ChaosTools::GetPower());
}

// The parts of the screen

static float GetLetterHue(ePalette palette, int index, float time)
{
    if (palette == PALETTE_FIRE)
    {
        return 0.055f + 0.055f * sinf(time * 5.0f + index * 0.55f);
    }
    if (palette == PALETTE_FRESH)
    {
        return 0.40f + 0.09f * sinf(time * 3.0f + index * 0.5f);
    }
    return time * 0.32f - index * 0.045f;
}

// `leaving`: 0 - 1
static void DrawLetters(eBigFont font, const std::wstring& text, float centreX, float centreY, ePalette palette, float time,
    float leaving, float maxWidth)
{
    float width = 0.0f;
    for (wchar_t letter : text)
    {
        width += CBigFont::GetAdvance(font, letter);
    }
    const float fit = std::min(1.0f, maxWidth / std::max(width, 1.0f));
    const float height = CBigFont::GetHeight(font);
    // first what is behind all the letters
    for (int layer : {SBigText::LAYER_BACK, SBigText::LAYER_FRONT})
    {
        float x = centreX - width * fit * 0.5f;
        for (size_t i = 0; i < text.size(); i++)
        {
            const int index = static_cast<int>(i);
            const float advance = CBigFont::GetAdvance(font, text[i]) * fit;
            const float part = GetPart(time - 0.016f * index, 0.30f);
            if (text[i] != L' ' && part > 0.0f)
            {
                const SShapeColor color = FromHue(GetLetterHue(palette, index, time), palette == PALETTE_FIRE ? 0.95f : 0.72f);
                const float pop = 1.0f + 1.3f * (1.0f - EaseOutBack(part));
                SBigText params;
                params.x = x + advance * 0.5f;
                params.y = centreY + sinf(time * 5.0f + index * 0.5f) * height * 0.045f - leaving * height * 0.7f;
                params.angle = sinf(time * 4.0f + index * 0.8f) * 0.045f;
                if (palette == PALETTE_FIRE)
                {
                    params.x += sinf(time * 47.0f + index * 2.3f) * height * 0.012f;
                    params.y += sinf(time * 53.0f + index * 4.1f) * height * 0.012f;
                }
                params.scale = fit * pop * (1.0f - leaving * 0.35f);
                params.alpha = std::min(part * 2.5f, 1.0f) * (1.0f - leaving);
                params.red = static_cast<uint8_t>(color.red);
                params.green = static_cast<uint8_t>(color.green);
                params.blue = static_cast<uint8_t>(color.blue);
                params.layers = layer;
                CBigFont::Draw(font, std::wstring(1, text[i]), params);
            }
            x += advance;
        }
    }
}

static void DrawAnnouncements(const CChaosHud::SView& view, float now)
{
    static constexpr float LEAVING = 0.28f;
    static constexpr float QUICK_HOLD = 0.62f;  // there are more waiting

    while (!aAnnouncements.empty())
    {
        SAnnouncement& announcement = aAnnouncements.front();
        if (announcement.shownAt < 0.0f)
        {
            announcement.shownAt = now;
        }
        const float time = now - announcement.shownAt;
        const float hold = aAnnouncements.size() > 1 ? std::min(announcement.hold, QUICK_HOLD) : announcement.hold;
        if (time < hold + LEAVING && !(announcement.isWarning && view.untilExplosion == 0))
        {
            break;
        }
        aAnnouncements.pop_front();
    }
    if (aAnnouncements.empty())
    {
        return;
    }

    const SAnnouncement& announcement = aAnnouncements.front();
    const float time = now - announcement.shownAt;
    const float hold = aAnnouncements.size() > 1 ? std::min(announcement.hold, QUICK_HOLD) : announcement.hold;
    const float centreX = RsGlobal.maximumWidth * 0.5f;
    const float y = RsGlobal.maximumHeight * (view.vote.isOpen ? 0.36f : 0.25f);
    DrawLetters(BIG_FONT_TITLE, announcement.text, centreX, y, announcement.palette, time, GetPart(time - hold, LEAVING),
        RsGlobal.maximumWidth * 0.9f);

    if (announcement.isWarning)
    {
        const float left = view.untilExplosion / 1000.0f;
        const float part = 1.0f - (left - floorf(left));  // of this second
        SBigText params;
        params.x = centreX;
        params.y = y + CBigFont::GetHeight(BIG_FONT_TITLE) * 1.25f;
        params.scale = 1.0f + 0.9f * (1.0f - EaseOutBack(GetPart(part, 0.4f)));
        params.alpha = 1.0f - GetPart(part - 0.8f, 0.2f);
        params.green = 225;
        params.blue = 70;
        CBigFont::Draw(BIG_FONT_TITLE, std::to_wstring(static_cast<int>(left) + 1), params);
    }
}

static void DrawAnnouncementIcon(const CChaosHud::SView& view, float now)
{
    if (aAnnouncements.empty() || aAnnouncements.front().effect == 0 || aAnnouncements.front().shownAt < 0.0f)
    {
        return;
    }
    const SAnnouncement& announcement = aAnnouncements.front();
    const SChaosEffect* pEffect = CChaosEffects::Find(announcement.effect);
    const float time = now - announcement.shownAt;
    const float hold = aAnnouncements.size() > 1 ? std::min(announcement.hold, 0.62f) : announcement.hold;
    const float leaving = GetPart(time - hold, 0.28f);
    const float unit = GetUnit();
    if (pEffect)
    {
        const float y = RsGlobal.maximumHeight * (view.vote.isOpen ? 0.36f : 0.25f) - CBigFont::GetHeight(BIG_FONT_TITLE) * 0.5f - 50.0f * unit;
        const float enter = GetPart(time, 0.4f);
        DrawEffectIcon(*pEffect, RsGlobal.maximumWidth * 0.5f, y - 60.0f * unit * leaving + 5.0f * unit * sinf(time * 5.0f),
            112.0f * unit * EaseOutBack(enter), (1.0f - enter) * -2.2f + 0.10f * sinf(time * 3.2f), 1.0f - leaving);
    }
}

static void DrawEdges(const CChaosHud::SView& view, float now)
{
    const float width = static_cast<float>(RsGlobal.maximumWidth);
    const float height = static_cast<float>(RsGlobal.maximumHeight);

    SShapeColor aCorners[4];
    float power = 0.0f;
    if (view.untilExplosion > 0)
    {
        // once per second, more often would be bad for some people
        power = 0.35f + 0.3f * sinf(view.untilExplosion / 1000.0f * 6.2831853f);
        for (int i = 0; i < 4; i++)
        {
            aCorners[i] = FromHue(0.02f + 0.03f * i, 1.0f, 1.0f, power);
        }
    }
    else if (now - fExplodedAt < 7.0f)
    {
        power = 0.45f * (1.0f - GetPart(now - fExplodedAt - 4.0f, 3.0f));
        for (int i = 0; i < 4; i++)
        {
            aCorners[i] = FromHue(now * 0.2f + 0.25f * i, 0.9f, 1.0f, power);
        }
    }
    else
    {
        power = fGlowPower * (1.0f - GetPart(now - fGlowAt, 1.1f));
        for (int i = 0; i < 4; i++)
        {
            aCorners[i] = FromHue(fGlowHue + 0.05f * i, 0.85f, 1.0f, power);
        }
    }
    if (power <= 0.01f)
    {
        return;
    }

    const float depth = height * 0.15f;
    const SShapeColor aNone[4] = {aCorners[0].WithAlpha(0.0f), aCorners[1].WithAlpha(0.0f), aCorners[2].WithAlpha(0.0f),
        aCorners[3].WithAlpha(0.0f)};
    const Shapes::SPoint aOuter[4] = {{0.0f, 0.0f}, {width, 0.0f}, {width, height}, {0.0f, height}};
    const Shapes::SPoint aInner[4] = {{depth, depth}, {width - depth, depth}, {width - depth, height - depth},
        {depth, height - depth}};
    for (int i = 0; i < 4; i++)
    {
        const int next = (i + 1) % 4;
        const Shapes::SPoint aPoints[4] = {aOuter[i], aOuter[next], aInner[next], aInner[i]};
        const SShapeColor aColors[4] = {aCorners[i], aCorners[next], aNone[next], aNone[i]};
        Shapes::Quad(aPoints, aColors);
    }
}

static void DrawTopBar(const CChaosHud::SView& view, float now)
{
    static constexpr int PIECES = 12;
    const float unit = GetUnit();
    const float width = static_cast<float>(RsGlobal.maximumWidth);

    float part = view.vote.isOpen ? static_cast<float>(view.vote.left) / view.vote.duration
                                  : 1.0f - std::min(static_cast<float>(view.untilNext) / view.interval, 1.0f);
    const bool isClose = !view.vote.isOpen && view.untilNext < 3000;
    float pulse = 0.0f;
    if (isClose)
    {
        float second = view.untilNext / 1000.0f;
        pulse = second - floorf(second);
    }
    const float height = (8.0f + 5.0f * pulse) * unit;

    Shapes::Box(0.0f, 0.0f, width, height + 2.0f * unit, {0.0f, 0.0f, 0.0f, 0.6f});
    const float piece = width / PIECES;
    for (int i = 0; i < PIECES; i++)
    {
        const float left = piece * i;
        const float visible = std::min(width * part - left, piece);
        if (visible <= 0.0f)
        {
            break;
        }
        const SShapeColor white;
        const SShapeColor from = FromHue(static_cast<float>(i) / PIECES - now * 0.12f, 0.85f).Mix(white, pulse * 0.6f);
        const SShapeColor to =
            FromHue((i + visible / piece) / PIECES - now * 0.12f, 0.85f).Mix(white, pulse * 0.6f);
        Shapes::Box(left, 0.0f, visible, height, from, to, to.Darker(0.75f), from.Darker(0.75f));
    }
    // the shining end
    const float end = width * part;
    const SShapeColor shine = {255.0f, 255.0f, 255.0f, 0.9f};
    const float tail = std::min(46.0f * unit, end);
    Shapes::Box(end - tail, 0.0f, tail, height, shine.WithAlpha(0.0f), shine, shine, shine.WithAlpha(0.0f));
}

static void UpdateCards(const CChaosHud::SView& view, float now, float step)
{
    static constexpr float LEAVING = 0.32f;
    const float unit = GetUnit();

    for (SShownCard& state : aCards)
    {
        auto it = std::find_if(view.cards.begin(), view.cards.end(), [&](const CChaosHud::SCard& card)
            { return card.effect == state.card.effect && card.startedAt == state.card.startedAt; });
        if (it != view.cards.end())
        {
            state.card = *it;
        }
        else if (state.leftAt < 0.0f)
        {
            state.leftAt = now;
        }
    }
    aCards.erase(std::remove_if(aCards.begin(), aCards.end(),
                     [&](const SShownCard& state) { return state.leftAt >= 0.0f && now - state.leftAt > LEAVING; }),
        aCards.end());
    for (const CChaosHud::SCard& card : view.cards)
    {
        bool isKnown = std::any_of(aCards.begin(), aCards.end(), [&](const SShownCard& state)
            { return card.effect == state.card.effect && card.startedAt == state.card.startedAt; });
        if (!isKnown)
        {
            SShownCard state;
            state.card = card;
            state.enteredAt = now;
            aCards.push_back(state);
        }
    }

    const int count = static_cast<int>(view.cards.size());
    const float distance = std::min(60.0f, 690.0f / std::max(count, 1)) * unit;
    fCardHeight += (distance - 7.0f * unit - fCardHeight) * (fCardHeight == 0.0f ? 1.0f : 1.0f - expf(-step * 11.0f));
    float y = RsGlobal.maximumHeight * 0.31f;
    for (SShownCard& state : aCards)
    {
        if (state.leftAt >= 0.0f)
        {
            continue;
        }
        state.y = state.y < 0.0f ? y : state.y + (y - state.y) * (1.0f - expf(-step * 11.0f));
        y += distance;
    }
}

struct SCardLayout
{
    float left, top, width, height;
    float nameWidth;
    float alpha;
    int seconds;  // 0 - it isn't shown
};

static constexpr uint32_t ENDLESS_MS = 60 * 60 * 1000;

static SCardLayout GetPlace(const SShownCard& state, float now)
{
    const float unit = GetUnit();
    const SChaosEffect& effect = *CChaosEffects::Find(state.card.effect);
    SCardLayout place;
    place.height = fCardHeight;
    place.nameWidth = CBigFont::GetWidth(BIG_FONT_NORMAL, effect.name);
    // the hunt has a clock of its own, and some of them don't end
    place.seconds = effect.durationMs != 0 && effect.group != CHAOS_GROUP_HUNT && state.card.lifetime < ENDLESS_MS ? static_cast<int>((state.card.lifetime - std::min(state.card.elapsed, state.card.lifetime) + 999) / 1000) : 0;
    place.width = place.nameWidth + (place.seconds > 0 ? 154.0f : 100.0f) * unit;

    const float entering = EaseOutBack(GetPart(now - state.enteredAt, 0.45f));
    const float leaving = state.leftAt >= 0.0f ? EaseIn(GetPart(now - state.leftAt, 0.32f)) : 0.0f;
    place.alpha = 1.0f - leaving;
    place.left = RsGlobal.maximumWidth - place.width * (entering - leaving);
    place.top = state.y;
    return place;
}

static void DrawCardShapes(const SShownCard& state, float now)
{
    const float unit = GetUnit();
    const SChaosEffect& effect = *CChaosEffects::Find(state.card.effect);
    const SCardLayout place = GetPlace(state, now);
    const float hue = effect.isDeadly ? 0.99f : GetHue(effect);
    const float drift = 0.03f * sinf(now * 1.3f + effect.id);
    const float lean = 13.0f * unit;
    const float stripe = 9.0f * unit;

    const SShapeColor bright = FromHue(hue + drift, 0.85f, 1.0f, place.alpha);
    const SShapeColor second = FromHue(hue + 0.14f + drift, 0.85f, 1.0f, place.alpha);
    // more than the width: there is nothing behind it when it goes too far to the left
    const float width = place.width + 60.0f * unit;
    Shapes::Leaning(place.left + 4.0f * unit, place.top + 5.0f * unit, width, place.height, lean, {0.0f, 0.0f, 0.0f, 0.35f * place.alpha},
        {0.0f, 0.0f, 0.0f, 0.35f * place.alpha});
    Shapes::Leaning(place.left, place.top, width, place.height, lean, bright.Darker(0.42f).WithAlpha(0.93f * place.alpha),
        second.Darker(0.13f).WithAlpha(0.86f * place.alpha));
    Shapes::Leaning(place.left, place.top, stripe, place.height, lean, bright, bright.Mix({}, 0.35f));

    if (place.seconds > 0)
    {
        const float barHeight = 5.0f * unit;
        const float part = 1.0f - static_cast<float>(state.card.elapsed) / state.card.lifetime;
        const float left = place.left + stripe;
        const float top = place.top + place.height - barHeight;
        const float whole = RsGlobal.maximumWidth - left;
        Shapes::Box(left, top, whole, barHeight, {0.0f, 0.0f, 0.0f, 0.5f * place.alpha});
        Shapes::Box(left, top, whole * part, barHeight, bright, second, second, bright);
        const float tip = std::min(14.0f * unit, whole * part);
        Shapes::Box(left + whole * part - tip, top, tip, barHeight, {255.0f, 255.0f, 255.0f, 0.0f},
            {255.0f, 255.0f, 255.0f, 0.9f * place.alpha}, {255.0f, 255.0f, 255.0f, 0.9f * place.alpha}, {255.0f, 255.0f, 255.0f, 0.0f});
    }

    // it has just come, a light goes over it
    const float shine = GetPart(now - state.enteredAt - 0.25f, 0.55f);
    if (shine > 0.0f && shine < 1.0f)
    {
        const float x = place.left + place.width * shine;
        const SShapeColor white = {255.0f, 255.0f, 255.0f, 0.5f * (1.0f - shine)};
        Shapes::Leaning(x - 30.0f * unit, place.top, 30.0f * unit, place.height, lean, white.WithAlpha(0.0f), white);
        Shapes::Leaning(x, place.top, 30.0f * unit, place.height, lean, white, white.WithAlpha(0.0f));
    }
    const float flash = 1.0f - GetPart(now - state.enteredAt, 0.4f);
    if (flash > 0.0f)
    {
        const SShapeColor white = {255.0f, 255.0f, 255.0f, 0.65f * flash};
        Shapes::Leaning(place.left, place.top, width, place.height, lean, white, white);
    }
}

static void DrawCardIcon(const SShownCard& state, float now)
{
    const float unit = GetUnit();
    const SChaosEffect& effect = *CChaosEffects::Find(state.card.effect);
    const SCardLayout place = GetPlace(state, now);
    const float enter = GetPart(now - state.enteredAt, 0.6f);
    DrawEffectIcon(effect, place.left + 43.0f * unit, place.top + place.height * 0.5f - 2.0f * unit, std::min(place.height * 0.92f, 50.0f * unit),
        (1.0f - EaseOutBack(enter)) * 3.0f + 0.08f * sinf(now * 3.0f + effect.id), place.alpha);
}

static void DrawCardTexts(const SShownCard& state, float now)
{
    const float unit = GetUnit();
    const SChaosEffect& effect = *CChaosEffects::Find(state.card.effect);
    const SCardLayout place = GetPlace(state, now);

    SBigText params;
    params.x = place.left + 74.0f * unit + place.nameWidth * 0.5f;
    params.y = place.top + place.height * 0.5f - 2.0f * unit;
    params.alpha = place.alpha;
    CBigFont::Draw(BIG_FONT_NORMAL, effect.name, params);

    if (place.seconds > 0)
    {
        const bool isEnding = place.seconds <= 5;
        const float part = (state.card.elapsed % 1000) / 1000.0f;
        const SShapeColor color = isEnding ? SShapeColor{255.0f, 90.0f, 70.0f} : FromHue(GetHue(effect), 0.35f);
        params.x = RsGlobal.maximumWidth - 38.0f * unit + (place.left + place.width - RsGlobal.maximumWidth);
        params.scale = isEnding ? 1.0f + 0.35f * (1.0f - GetPart(part, 0.45f)) : 1.0f;
        params.red = static_cast<uint8_t>(color.red);
        params.green = static_cast<uint8_t>(color.green);
        params.blue = static_cast<uint8_t>(color.blue);
        CBigFont::Draw(BIG_FONT_NORMAL, std::to_wstring(place.seconds), params);
    }
}

static void UpdateParticles(float step)
{
    const float gravity = 1150.0f * GetUnit();
    for (SParticle& particle : aParticles)
    {
        particle.life -= step;
        particle.speedY += gravity * step;
        particle.speedX *= expf(-step * 0.9f);
        particle.x += particle.speedX * step;
        particle.y += particle.speedY * step;
        particle.angle += particle.turn * step;
    }
    aParticles.erase(
        std::remove_if(aParticles.begin(), aParticles.end(), [](const SParticle& particle) { return particle.life <= 0.0f; }),
        aParticles.end());
}

static void DrawParticles()
{
    for (const SParticle& particle : aParticles)
    {
        // it turns around itself too, so sometimes it is thin
        const float height = particle.size * (0.35f + 0.65f * fabsf(sinf(particle.angle * 1.7f)));
        Shapes::Turned(particle.x, particle.y, particle.size, height, particle.angle,
            FromHue(particle.hue, 0.8f, 1.0f, std::min(particle.life * 3.0f, 1.0f)));
    }
}

// The vote

static float GetVoteWidth(const CChaosHud::SVote& vote)
{
    const float unit = GetUnit();
    float width = 520.0f * unit;
    for (int option : vote.options)
    {
        if (const SChaosEffect* pEffect = CChaosEffects::Find(option))
        {
            width = std::max(width, CBigFont::GetWidth(BIG_FONT_NORMAL, pEffect->name) + 212.0f * unit);
        }
    }
    return width;
}

// they come from the sides, one from the left and the next one from the right
static float GetVoteOffset(int row, float now)
{
    const float time = now - fVoteAt;
    const float part = bVoteShown ? 1.0f - EaseOutBack(GetPart(time - 0.07f * row, 0.45f)) : EaseIn(GetPart(time, 0.3f));
    return RsGlobal.maximumWidth * 0.75f * part * (row % 2 == 0 ? -1.0f : 1.0f);
}

static void DrawVote(const CChaosHud::SVote& vote, float now, float step, bool isTexts)
{
    const float unit = GetUnit();
    const float width = GetVoteWidth(vote);
    const float height = CBigFont::GetHeight(BIG_FONT_NORMAL) + 15.0f * unit;
    const float lean = 14.0f * unit;
    const float titleHeight = CBigFont::GetHeight(BIG_FONT_MEDIUM) + 8.0f * unit;

    int count = 0;
    for (int votes : vote.votes)
    {
        count += votes;
    }

    if (isTexts)
    {
        const std::wstring title = L"\u00A1VOT\u00C1!  ";
        const std::wstring seconds = std::to_wstring((vote.left + 999) / 1000);
        const float time = now - fVoteAt;
        DrawLetters(BIG_FONT_MEDIUM, title + seconds, RsGlobal.maximumWidth * 0.5f, 26.0f * unit + titleHeight * 0.5f,
            PALETTE_RAINBOW, bVoteShown ? time : 100.0f + time, bVoteShown ? 0.0f : GetPart(time, 0.3f),
            static_cast<float>(RsGlobal.maximumWidth));
    }

    for (int i = 0; i < CChaosHud::OPTION_COUNT; i++)
    {
        const SChaosEffect* pEffect = CChaosEffects::Find(vote.options[i]);
        const float left = (RsGlobal.maximumWidth - width) * 0.5f + GetVoteOffset(i, now);
        const float top = 26.0f * unit + titleHeight + (height + 8.0f * unit) * i;
        const bool isMine = vote.mine == i;
        const SShapeColor bright = FromHue(0.56f + 0.3f * i, 0.8f);

        if (!isTexts)
        {
            const float target = count > 0 ? static_cast<float>(vote.votes[i]) / count : 0.0f;
            aVoteParts[i] += (target - aVoteParts[i]) * (1.0f - expf(-step * 9.0f));

            if (isMine)
            {
                const float border = 3.0f * unit;
                Shapes::Leaning(left - border, top - border, width + border * 2.0f, height + border * 2.0f, lean, {}, {});
            }
            Shapes::Leaning(left, top, width, height, lean, bright.Darker(0.30f).WithAlpha(0.95f), bright.Darker(0.12f).WithAlpha(0.92f));
            Shapes::Leaning(left, top, width * aVoteParts[i], height, lean, bright.Darker(0.75f).WithAlpha(0.9f),
                bright.WithAlpha(0.75f));
            Shapes::Leaning(left, top, 52.0f * unit, height, lean, bright, bright.Mix({}, 0.25f));
            continue;
        }

        const float y = top + height * 0.5f - 1.0f * unit;
        SBigText params;
        params.x = left + 26.0f * unit + lean * 0.5f;
        params.y = y;
        params.scale = 1.1f;
        CBigFont::Draw(BIG_FONT_NORMAL, std::to_wstring(i + 1), params);

        const std::wstring name = pEffect ? pEffect->name : L"?";
        params.scale = 1.0f;
        params.x = left + 116.0f * unit + CBigFont::GetWidth(BIG_FONT_NORMAL, name) * 0.5f;
        CBigFont::Draw(BIG_FONT_NORMAL, name, params);
        if (vote.votes[i] > 0)
        {
            params.x = left + width - 30.0f * unit;
            params.green = 230;
            params.blue = 110;
            CBigFont::Draw(BIG_FONT_NORMAL, std::to_wstring(vote.votes[i]), params);
        }
    }
}

static void UpdateVote(const CChaosHud::SVote& vote, float now)
{
    if (vote.isOpen != bVoteShown)
    {
        bVoteShown = vote.isOpen;
        fVoteAt = now;
        if (vote.isOpen)
        {
            std::fill(std::begin(aVoteParts), std::end(aVoteParts), 0.0f);
            nLastVotes = 0;
            CSound::Play(SOUND_VOTE_OPEN);
        }
    }
    if (!vote.isOpen)
    {
        return;
    }
    lastVote = vote;
    int count = vote.mine >= 0 ? 100 * (vote.mine + 1) : 0;  // when somebody changes his mind it has to be heard too
    for (int votes : vote.votes)
    {
        count += votes;
    }
    if (count != nLastVotes)
    {
        CSound::Play(SOUND_VOTE_CAST);
        nLastVotes = count;
    }
}

static void PlayTicks(const CChaosHud::SView& view)
{
    const uint32_t left = view.vote.isOpen ? view.vote.left : view.untilNext;
    const int second = static_cast<int>((left + 999) / 1000);
    if (second != nLastSecond && second >= 1 && second <= 3 && view.untilExplosion == 0)
    {
        CSound::Play(SOUND_TICK, 0.9f, 1.0f + 0.1f * (3 - second));
    }
    nLastSecond = second;
}

// Everything together

void CChaosHud::Init()
{ CBigFont::Init(); }

void CChaosHud::Prepare()
{ CBigFont::Prepare(); }

void CChaosHud::Reset()
{
    aAnnouncements.clear();
    aCards.clear();
    aParticles.clear();
    fGlowAt = fFlashAt = fExplodedAt = -100.0f;
    bVoteShown = false;
    fVoteAt = -100.0f;
    CSound::Stop(SOUND_ALARM);
    CRainbowHud::Reset();
}

void CChaosHud::Announce(const std::wstring& text)
{
    aAnnouncements.clear();
    AddAnnouncement(text, PALETTE_FIRE, 2.0f);
    AddParticles(40, 1.3f);
}

bool CChaosHud::IsBusy()
{ return !aAnnouncements.empty() || !aCards.empty() || !aParticles.empty(); }

static void DrawVoteIcons(const CChaosHud::SVote& vote, float now)
{
    const float unit = GetUnit();
    const float height = CBigFont::GetHeight(BIG_FONT_NORMAL) + 15.0f * unit;
    const float titleHeight = CBigFont::GetHeight(BIG_FONT_MEDIUM) + 8.0f * unit;
    const float width = GetVoteWidth(vote);
    for (int i = 0; i < CChaosHud::OPTION_COUNT; i++)
    {
        if (const SChaosEffect* pEffect = CChaosEffects::Find(vote.options[i]))
        {
            const float left = (RsGlobal.maximumWidth - width) * 0.5f + GetVoteOffset(i, now);
            const float top = 26.0f * unit + titleHeight + (height + 8.0f * unit) * i;
            DrawEffectIcon(*pEffect, left + 88.0f * unit, top + height * 0.5f, height * 0.88f, 0.10f * sinf(now * 3.4f + i), 1.0f);
        }
    }
}

void CChaosHud::Draw(const SView& view)
{
    if (!CBigFont::IsReady())
    {
        return;
    }
    const float now = GetTime();
    const float step = fLastFrame < 0.0f ? 0.0f : std::min(now - fLastFrame, 0.1f);
    fLastFrame = now;

    UpdateCards(view, now, step);
    UpdateParticles(step);
    UpdateVote(view.vote, now);
    if (view.isEnabled)
    {
        PlayTicks(view);
    }

    const bool isVoteSeen = bVoteShown || now - fVoteAt < 0.3f;
    DrawEdges(view, now);
    for (const SShownCard& state : aCards)
    {
        DrawCardShapes(state, now);
    }
    if (view.isEnabled)
    {
        DrawTopBar(view, now);
    }
    if (isVoteSeen)
    {
        DrawVote(lastVote, now, step, false);
    }
    DrawParticles();
    const float flash = 1.0f - GetPart(now - fFlashAt, 0.6f);
    if (flash > 0.0f)
    {
        Shapes::Box(0.0f, 0.0f, static_cast<float>(RsGlobal.maximumWidth), static_cast<float>(RsGlobal.maximumHeight),
            {255.0f, 235.0f, 190.0f, 0.6f * flash * flash});
    }
    Shapes::Flush();

    for (const SShownCard& state : aCards)
    {
        DrawCardIcon(state, now);
    }
    if (isVoteSeen)
    {
        DrawVoteIcons(lastVote, now);
    }
    DrawAnnouncementIcon(view, now);
    CMenuIcons::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    for (const SShownCard& state : aCards)
    {
        DrawCardTexts(state, now);
    }
    if (isVoteSeen)
    {
        DrawVote(lastVote, now, step, true);
    }
    DrawAnnouncements(view, now);
    CBigFont::End();
}

void CChaosHud::DrawMessage(const std::wstring& text, float place)
{
    if (!CBigFont::IsReady() || text.empty())
    {
        return;
    }
    const float unit = GetUnit();
    const float now = GetTime();
    const float textWidth = CBigFont::GetSegmentsWidth(BIG_FONT_MEDIUM, text);
    const float width = textWidth + 80.0f * unit;
    const float height = CBigFont::GetHeight(BIG_FONT_MEDIUM) + 20.0f * unit;
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = RsGlobal.maximumHeight * place;
    const float line = 4.0f * unit;
    const float lean = 16.0f * unit;

    Shapes::Leaning(left, top, width, height, lean, {0.0f, 0.0f, 0.0f, 0.78f}, {0.0f, 0.0f, 0.0f, 0.78f});
    Shapes::Box(left + lean, top - line, width, line, FromHue(now * 0.2f), FromHue(now * 0.2f + 0.3f), FromHue(now * 0.2f + 0.3f),
        FromHue(now * 0.2f));
    Shapes::Box(left, top + height, width, line, FromHue(now * 0.2f + 0.5f), FromHue(now * 0.2f + 0.8f),
        FromHue(now * 0.2f + 0.8f), FromHue(now * 0.2f + 0.5f));
    Shapes::Flush();
    if (CBigFont::Begin())
    {
        CBigFont::DrawSegments(BIG_FONT_MEDIUM, text, left + (width - textWidth) * 0.5f + lean * 0.5f, top + height * 0.5f);
        CBigFont::End();
    }
}
