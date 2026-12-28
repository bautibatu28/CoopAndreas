#include "stdafx.h"
#include "CEmoteMenu.h"
#include "CChaosGames.h"
#include "CChaosPong.h"
#include "CEmoteSync.h"
#include "CInteractionSync.h"
#include "CBigFont.h"
#include "CCustomSkins.h"
#include "CMenuIcons.h"
#include "CMenuPages.h"
#include "CShapes.h"
#include "CSkinSync.h"
#include "CSound.h"
#include "SkinList.h"

using Shapes::FromHue;


struct SMenuItem
{
    const wchar_t* name;
    int id;
    int icon;
};

struct SMenuPage
{
    const wchar_t* title;
    int icon;
    float hue;
    bool isForTwo;                 // the ids are interactions, not emotes
    std::vector<SMenuItem> items;  // up to 8, 9 and 0 are taken
};

static const std::vector<SMenuPage> aPages = {
    {L"BAILES", ICON_DANCE, 0.76f, false,
        {
            {L"Baile 1", 1, ICON_DANCE_1A},
            {L"Baile 2", 2, ICON_DANCE_2A},
            {L"Baile 3", 3, ICON_DANCE_3A},
            {L"Baile 4", 4, ICON_DANCE_4A},
            {L"Baile 5", 5, ICON_DANCE_5A},
            {L"Baile 6", 6, ICON_DANCE_6A},
            {L"Baile 7", 7, ICON_DANCE_7A},
            {L"Baile sensual", 8, ICON_DANCE_8A},
        }},
    {L"GESTOS", ICON_GESTURES, 0.57f, false,
        {
            {L"Rapear 1", 20, ICON_RAP_1},
            {L"Rapear 2", 21, ICON_RAP_2},
            {L"Rapear 3", 22, ICON_RAP_3},
            {L"Palmas", 23, ICON_CLAP},
            {L"Saludar", 24, ICON_WAVE},
            {L"Re\u00EDrse", 25, ICON_LAUGH},
        }},
    {L"VICIOS", ICON_VICES, 0.12f, false,
        {
            {L"Cigarrillo", 40, ICON_CIGARETTE},
            {L"Porro", 41, ICON_JOINT},
            {L"Cerveza", 42, ICON_BEER},
        }},
    {L"CON OTRO JUGADOR", ICON_TOGETHER, 0.95f, true,
        {
            {L"Beso corto", 1, ICON_KISS_1},
            {L"Beso", 2, ICON_KISS_2},
            {L"Beso largo", 3, ICON_KISS_3},
            {L"Saludo 1", 10, ICON_SHAKE},
            {L"Saludo 2", 11, ICON_FIST},
            {L"Saludo 3", 12, ICON_HIGH_FIVE},
            {L"Abrazo", 13, ICON_HUG},
        }},
};

static constexpr int SKIN_COUNT = static_cast<int>(sizeof(aSkins) / sizeof(aSkins[0]));
static constexpr int CUSTOM_IN_PAGE = 7;
static constexpr float SKINS_HUE = 0.47f;
static constexpr float CUSTOM_HUE = 0.13f;

static int nCustomPage = 0;

// What is seen. It stays for a moment after the menu is closed

struct SRow
{
    int key = 0;
    std::wstring name;
    int icon = ICON_NONE;
    RwRaster* pPicture = nullptr;  // instead of the icon
    float hue = 0.6f;
    bool isChosen = false;  // it is the current one
    std::wstring detail;    // on the right
    bool isOff = false;     // it can't be chosen now
};

struct SView
{
    int page = 0;
    std::wstring title;
    int icon = ICON_NONE;
    float hue = 0.6f;
    std::vector<SRow> aRows;
    bool isPeds = false;
    bool isWide = false;
    std::wstring footer;
};

struct SSpark
{
    float x, y;
    float speedX, speedY;
    float size, angle, turn, hue, life;
};

static SView lastView;
static float fOpenedAt = -100.0f;
static float fClosedAt = -100.0f;
static float fPageAt = -100.0f;
static float fPressedAt = -100.0f;
static int nPressedKey = -1;
static bool bGoingBack = false;
static float fSkinPlace = 0.0f;  // the list of the pedestrians moves to where it has to be
static float fSkinMovedAt = -100.0f;
static float fLastFrame = 0.0f;
static std::vector<SSpark> aSparks;
static std::vector<std::pair<int, Shapes::SPoint>> aLastPlaces;  // of the keys, in the previous frame

// s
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

static float GetPart(float time, float duration)
{ return std::clamp(time / duration, 0.0f, 1.0f); }

// it goes a bit too far and comes back
static float EaseOutBack(float t)
{
    static constexpr float OVERSHOOT = 1.6f;
    t -= 1.0f;
    return 1.0f + t * t * ((OVERSHOOT + 1.0f) * t + OVERSHOOT);
}

static float EaseOut(float t)
{ return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }

static int GetSkinIndex()
{
    for (int i = 0; i < SKIN_COUNT; i++)
    {
        if (aSkins[i].model == CSkinSync::GetSelected())
        {
            return i;
        }
    }
    return 0;
}

// Without the hands free there are no dances, but he can still go to the shop: in a vehicle, for example
static bool CanUseHands()
{ return CEmoteSync::IsAllowed(); }

bool CEmoteMenu::IsAvailable()
{
    CPlayerPed* pPed = CNetwork::m_bAuthenticated ? FindPlayerPed(0) : nullptr;
    return pPed && pPed->IsAlive() && !CChat::m_bInputActive && !FrontEndMenuManager.m_bMenuActive && !CCutsceneMgr::ms_running &&
           !CChaosGames::IsPlaying() && !CChaosPong::IsPlaying();
}

void CEmoteMenu::Open()
{
    ms_bOpen = true;
    ms_nPage = PAGE_ROOT;
    ms_nLastKeyAt = GetTickCount();
    fOpenedAt = fPageAt = GetTime();
    fPressedAt = -100.0f;
    nPressedKey = -1;
    bGoingBack = false;
    CSound::Play(SOUND_MENU_OPEN, 0.7f);
}

void CEmoteMenu::Close()
{
    if (ms_bOpen)
    {
        ms_bOpen = false;
        fClosedAt = GetTime();
    }
}

void CEmoteMenu::GoTo(int page)
{
    bGoingBack = page == PAGE_ROOT || (page == PAGE_SKINS && ms_nPage != PAGE_ROOT) || (CMenuPages::Has(page) && CMenuPages::Has(ms_nPage) && page < ms_nPage);
    ms_nPage = page;
    fPageAt = GetTime();
    fSkinPlace = static_cast<float>(GetSkinIndex());
    CSound::Play(SOUND_MENU_MOVE, 0.8f, bGoingBack ? 0.75f : 1.0f);
}

bool CEmoteMenu::WndProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (message != WM_KEYDOWN)
    {
        return false;
    }

    bool isRepeat = (lParam & (1 << 30)) != 0;

    if (!ms_bOpen)
    {
        // check the key first, before the game is loaded there is no player to look at
        if (wParam == MENU_KEY && !isRepeat && IsAvailable())
        {
            Open();
        }
        return false;
    }

    if (!IsAvailable())
    {
        Close();
        return false;
    }

    if (wParam == MENU_KEY || wParam == VK_ESCAPE)
    {
        if (!isRepeat)
        {
            CSound::Play(SOUND_MENU_CLOSE, 0.7f);
            Close();
        }
        return true;
    }

    if (wParam >= VK_NUMPAD0 && wParam <= VK_NUMPAD9)
    {
        wParam = wParam - VK_NUMPAD0 + '0';
    }
    if (wParam < '0' || wParam > '9')
    {
        return false;
    }

    ms_nLastKeyAt = GetTickCount();
    Choose(static_cast<int>(wParam) - '0', isRepeat);
    return true;
}

void CEmoteMenu::Choose(int number, bool isRepeat)
{
    const int pageCount = static_cast<int>(aPages.size());

    // hold the key to go through the skins
    if (isRepeat && (ms_nPage != PAGE_PEDS || number < 1 || number > 4))
    {
        return;
    }
    nPressedKey = number;
    fPressedAt = GetTime();

    if (CMenuPages::Has(ms_nPage))
    {
        const int next = CMenuPages::Choose(ms_nPage, number);
        if (next == CMenuPages::CLOSE)
        {
            CSound::Play(SOUND_MENU_CLOSE, 0.7f);
            Close();
        }
        else if (next != CMenuPages::STAY)
        {
            GoTo(next == CMenuPages::ROOT ? PAGE_ROOT : next);
        }
        return;
    }
    if (ms_nPage == PAGE_ROOT && (number == pageCount + 2 || number == pageCount + 3))
    {
        GoTo(number == pageCount + 2 ? CMenuPages::PAGE_TELEPORT : CMenuPages::PAGE_SHOP);
        return;
    }
    if (ms_nPage == PAGE_ROOT && number != 0 && !CanUseHands())
    {
        CChat::AddMessage("{ffc850}Eso se hace a pie y con las manos libres. La tienda y el teletransporte s\xC3\xAD andan");
        CSound::Play(SOUND_WRONG, 0.6f);
        return;
    }
    if (ms_nPage == PAGE_PEDS)
    {
        ChooseSkin(number);
        return;
    }
    if (ms_nPage == PAGE_CUSTOM_SKINS)
    {
        ChooseCustomSkin(number);
        return;
    }
    if (ms_nPage == PAGE_SKINS)
    {
        switch (number)
        {
            case 1:
                GoTo(PAGE_PEDS);
                break;
            case 2:
                nCustomPage = 0;
                GoTo(PAGE_CUSTOM_SKINS);
                break;
            case 3:
                SelectSkin(0);
                break;
            case 9:
                GoTo(PAGE_ROOT);
                break;
            case 0:
                CSound::Play(SOUND_MENU_CLOSE, 0.7f);
                Close();
                break;
        }
        return;
    }

    if (number == 0)
    {
        CEmoteSync::Stop();
        CSound::Play(SOUND_MENU_CLOSE, 0.7f);
        Close();
        return;
    }

    if (ms_nPage == PAGE_ROOT)
    {
        if (number <= pageCount)
        {
            GoTo(number - 1);
        }
        else if (number == pageCount + 1)
        {
            GoTo(PAGE_SKINS);
        }
        return;
    }

    if (number == 9)
    {
        GoTo(PAGE_ROOT);
        return;
    }

    const SMenuPage& page = aPages[ms_nPage];
    if (number <= static_cast<int>(page.items.size()))
    {
        int id = page.items[number - 1].id;
        if (page.isForTwo)
        {
            CInteractionSync::Ask(id);
        }
        else
        {
            CEmoteSync::Start(id);
        }
        CSound::Play(SOUND_MENU_CHOOSE, 0.8f);
        Close();
    }
}

void CEmoteMenu::SelectSkin(int model)
{
    if (model != CSkinSync::GetSelected())
    {
        CSkinSync::Select(model);
        CSound::Play(SOUND_MENU_CHOOSE, 0.8f);
    }
}

void CEmoteMenu::MoveSkin(int step)
{
    int index = ((GetSkinIndex() + step) % SKIN_COUNT + SKIN_COUNT) % SKIN_COUNT;
    CSkinSync::Select(aSkins[index].model);
    fSkinMovedAt = GetTime();
    CSound::Play(SOUND_MENU_MOVE, 0.6f, step > 0 ? 1.15f : 0.95f);
}

void CEmoteMenu::ChooseSkin(int number)
{
    switch (number)
    {
        case 1:
            MoveSkin(-1);
            break;
        case 2:
            MoveSkin(1);
            break;
        case 3:
            MoveSkin(-10);
            break;
        case 4:
            MoveSkin(10);
            break;
        case 5:
            SelectSkin(0);
            break;
        case 9:
            GoTo(PAGE_SKINS);
            break;
        case 0:
            CSound::Play(SOUND_MENU_CLOSE, 0.7f);
            Close();
            break;
    }
}

void CEmoteMenu::ChooseCustomSkin(int number)
{
    const int count = CCustomSkins::GetCount();
    const int index = nCustomPage * CUSTOM_IN_PAGE + number - 1;
    if (number >= 1 && number <= CUSTOM_IN_PAGE)
    {
        if (index < count && !CCustomSkins::HasFailed(index))
        {
            SelectSkin(CCustomSkins::GetModel(index));
        }
    }
    else if (number == 8 && count > CUSTOM_IN_PAGE)
    {
        nCustomPage = (nCustomPage + 1) * CUSTOM_IN_PAGE < count ? nCustomPage + 1 : 0;
        GoTo(PAGE_CUSTOM_SKINS);
    }
    else if (number == 9)
    {
        GoTo(PAGE_SKINS);
    }
    else if (number == 0)
    {
        CSound::Play(SOUND_MENU_CLOSE, 0.7f);
        Close();
    }
}

// The rows of a page

static SRow MakeRow(int key, const std::wstring& name, int icon, float hue, bool isChosen = false)
{
    SRow row;
    row.key = key;
    row.name = name;
    row.icon = icon;
    row.hue = hue;
    row.isChosen = isChosen;
    return row;
}

static SView GetView(int page, int root, int skins, int peds, int custom)
{
    static constexpr float BACK_HUE = 0.6f;
    static constexpr float STOP_HUE = 0.99f;
    static constexpr float DONE_HUE = 0.38f;

    SView view;
    view.page = page;
    if (CMenuPages::Has(page))
    {
        const CMenuPages::SContent content = CMenuPages::Get(page);
        view.title = content.title;
        view.icon = content.icon;
        view.hue = content.hue;
        view.footer = content.footer;
        view.isWide = true;
        for (const CMenuPages::SRow& line : content.aRows)
        {
            SRow row = MakeRow(line.key, line.name, line.icon, line.hue);
            row.detail = line.detail;
            row.isOff = line.isOff;
            view.aRows.push_back(row);
        }
        return view;
    }
    if (page == root)
    {
        view.title = L"ACCIONES";
        view.icon = ICON_CHAOS_RANDOM;
        view.hue = 0.62f;
        int key = 1;
        for (const SMenuPage& item : aPages)
        {
            view.aRows.push_back(MakeRow(key++, item.title, item.icon, item.hue));
        }
        view.aRows.push_back(MakeRow(key++, L"SKINS", ICON_SKINS, SKINS_HUE));
        view.aRows.push_back(MakeRow(key++, L"TELETRANSPORTE", ICON_CHAOS_PLACE, 0.55f));
        view.aRows.push_back(MakeRow(key, L"TIENDA", ICON_CHAOS_GOOD, 0.36f));
        view.aRows.push_back(MakeRow(0, L"Parar", ICON_STOP, STOP_HUE));
    }
    else if (page == skins)
    {
        const int count = CCustomSkins::GetCount();
        const int selected = CSkinSync::GetSelected();
        const bool isCustom = CCustomSkins::FindByModel(selected) >= 0;
        view.title = L"SKINS";
        view.icon = ICON_SKINS;
        view.hue = SKINS_HUE;
        view.aRows.push_back(MakeRow(1, L"Peatones", ICON_PEDS, 0.55f, selected != 0 && !isCustom));
        view.aRows.push_back(MakeRow(2, count > 0 ? L"CDM SKINS (" + std::to_wstring(count) + L")" : L"CDM SKINS", ICON_CDM, CUSTOM_HUE, isCustom));
        view.aRows.push_back(MakeRow(3, L"Volver a CJ", ICON_CJ, 0.07f, selected == 0));
        view.aRows.push_back(MakeRow(9, L"Volver", ICON_BACK, BACK_HUE));
        view.aRows.push_back(MakeRow(0, L"Listo", ICON_DONE, DONE_HUE));
    }
    else if (page == peds)
    {
        view.title = L"PEATONES";
        view.icon = ICON_PEDS;
        view.hue = 0.55f;
        view.isPeds = true;
        view.aRows.push_back(MakeRow(1, L"Anterior", ICON_PREVIOUS, 0.58f));
        view.aRows.push_back(MakeRow(2, L"Siguiente", ICON_NEXT, 0.58f));
        view.aRows.push_back(MakeRow(3, L"Atr\u00E1s 10", ICON_PREVIOUS_10, 0.74f));
        view.aRows.push_back(MakeRow(4, L"Adelante 10", ICON_NEXT_10, 0.74f));
        view.aRows.push_back(MakeRow(5, L"Volver a CJ", ICON_CJ, 0.07f));
        view.aRows.push_back(MakeRow(9, L"Volver", ICON_BACK, BACK_HUE));
        view.aRows.push_back(MakeRow(0, L"Listo", ICON_DONE, DONE_HUE));
    }
    else if (page == custom)
    {
        const int count = CCustomSkins::GetCount();
        view.title = L"CDM SKINS";
        view.icon = ICON_CDM;
        view.hue = CUSTOM_HUE;
        for (int i = 0; i < CUSTOM_IN_PAGE && nCustomPage * CUSTOM_IN_PAGE + i < count; i++)
        {
            const int index = nCustomPage * CUSTOM_IN_PAGE + i;
            const bool hasFailed = CCustomSkins::HasFailed(index);
            SRow row = MakeRow(i + 1, CCustomSkins::GetName(index) + (hasFailed ? L" (no anda)" : L""), ICON_SKINS, 0.10f + i * 0.13f,
                CCustomSkins::GetModel(index) == CSkinSync::GetSelected());
            row.pPicture = CCustomSkins::GetFace(index);
            view.aRows.push_back(row);
        }
        if (count == 0)
        {
            view.aRows.push_back(MakeRow(-1, L"No hay ninguna", ICON_UNKNOWN, 0.6f));
        }
        if (count > CUSTOM_IN_PAGE)
        {
            const int pages = (count + CUSTOM_IN_PAGE - 1) / CUSTOM_IN_PAGE;
            view.aRows.push_back(
                MakeRow(8, L"M\u00E1s (" + std::to_wstring(nCustomPage + 1) + L" de " + std::to_wstring(pages) + L")", ICON_MORE, 0.13f));
        }
        view.aRows.push_back(MakeRow(9, L"Volver", ICON_BACK, BACK_HUE));
        view.aRows.push_back(MakeRow(0, L"Listo", ICON_DONE, DONE_HUE));
    }
    else
    {
        const SMenuPage& item = aPages[page];
        view.title = item.title;
        view.icon = item.icon;
        view.hue = item.hue;
        for (size_t i = 0; i < item.items.size(); i++)
        {
            view.aRows.push_back(MakeRow(static_cast<int>(i) + 1, item.items[i].name, item.items[i].icon, item.hue + i * 0.035f));
        }
        view.aRows.push_back(MakeRow(9, L"Volver", ICON_BACK, BACK_HUE));
        view.aRows.push_back(MakeRow(0, L"Parar", ICON_STOP, STOP_HUE));
    }
    return view;
}

// How it is drawn. First all the shapes, then all the icons, and then all the letters

static void DrawIcon(const SRow& row, float x, float y, float size, float alpha, float time, float press)
{
    static constexpr float BEAT = 0.42f;  // s
    CMenuIcons::SParams params;
    params.x = x;
    params.y = y;
    params.size = size * (1.0f + 0.35f * press);
    params.alpha = alpha;
    if (row.pPicture)
    {
        params.size *= row.isChosen ? 1.12f + 0.04f * sinf(time * 5.0f) : 1.0f;
        CMenuIcons::DrawPicture(row.pPicture, params);
        return;
    }

    int icon = row.icon;
    const float phase = time * 4.0f + row.key * 0.9f;
    if (icon >= ICON_DANCE_1A && icon <= ICON_DANCE_8B)
    {
        // they dance
        const float beat = time / BEAT + row.key * 0.13f;
        icon += static_cast<int>(floorf(beat)) & 1;
        params.y -= size * 0.10f * fabsf(sinf(beat * 3.1416f));
        params.size *= 1.12f;
    }
    else if (icon == ICON_KISS_1 || icon == ICON_KISS_2 || icon == ICON_KISS_3)
    {
        const float beat = fmodf(time * 1.15f + row.key * 0.2f, 1.0f);
        params.size *= 1.0f + 0.16f * expf(-beat * 7.0f) + 0.10f * expf(-fabsf(beat - 0.22f) * 16.0f);
    }
    else if (icon == ICON_PREVIOUS || icon == ICON_PREVIOUS_10)
    {
        params.x -= size * (0.07f * (0.5f + 0.5f * sinf(phase)) + 0.25f * press);
    }
    else if (icon == ICON_NEXT || icon == ICON_NEXT_10)
    {
        params.x += size * (0.07f * (0.5f + 0.5f * sinf(phase)) + 0.25f * press);
    }
    else if (icon == ICON_WAVE || icon == ICON_GESTURES)
    {
        params.angle = 0.26f * sinf(time * 7.0f) * (0.5f + 0.5f * sinf(time * 1.3f));
    }
    else if (icon == ICON_CLAP || icon == ICON_LAUGH || icon == ICON_HIGH_FIVE || icon == ICON_FIST || icon == ICON_SHAKE)
    {
        params.y += size * 0.05f * sinf(time * 9.0f + row.key);
    }
    else if (icon != ICON_STOP && icon != ICON_BACK && icon != ICON_DONE)
    {
        params.angle = 0.09f * sinf(phase);
    }
    CMenuIcons::Draw(icon, params);
}

static void AddSparks(float x, float y, float hue, float unit)
{
    auto random = [](float from, float to) { return from + (to - from) * (rand() % 1000) / 999.0f; };
    for (int i = 0; i < 22 && aSparks.size() < 60; i++)
    {
        SSpark spark;
        spark.x = x;
        spark.y = y;
        spark.speedX = random(-420.0f, 260.0f) * unit;
        spark.speedY = random(-420.0f, 120.0f) * unit;
        spark.size = random(6.0f, 13.0f) * unit;
        spark.angle = random(0.0f, 6.28f);
        spark.turn = random(-9.0f, 9.0f);
        spark.hue = hue + random(-0.12f, 0.12f);
        spark.life = random(0.35f, 0.75f);
        aSparks.push_back(spark);
    }
}

static void DrawSparks(float step, float unit)
{
    for (SSpark& spark : aSparks)
    {
        spark.speedY += 900.0f * unit * step;
        spark.x += spark.speedX * step;
        spark.y += spark.speedY * step;
        spark.angle += spark.turn * step;
        spark.life -= step;
        Shapes::Turned(spark.x, spark.y, spark.size, spark.size * 0.6f, spark.angle,
            FromHue(spark.hue, 0.75f, 1.0f, std::clamp(spark.life * 4.0f, 0.0f, 1.0f)));
    }
    aSparks.erase(std::remove_if(aSparks.begin(), aSparks.end(), [](const SSpark& spark) { return spark.life <= 0.0f; }), aSparks.end());
}

static void DrawView(const SView& view, float time, float lifetimePart, bool isClosing)
{
    static constexpr float LEAVING = 0.24f;
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float width = (view.isWide ? 540.0f : 430.0f) * unit;
    const float rowHeight = 58.0f * unit;
    const float headerHeight = 84.0f * unit;
    const float carousel = view.isPeds ? 150.0f * unit : 0.0f;
    const float footer = 40.0f * unit;
    const float lean = 14.0f * unit;
    const float height = headerHeight + carousel + rowHeight * view.aRows.size() + footer;
    const float top = (RsGlobal.maximumHeight - height) * 0.5f;

    const float leaving = isClosing ? GetPart(time - fClosedAt, LEAVING) : 0.0f;
    const float alpha = 1.0f - leaving;
    const float enter = EaseOutBack(GetPart(time - fOpenedAt, 0.38f));
    const float left = RsGlobal.maximumWidth - width - 44.0f * unit + (1.0f - enter + leaving * leaving) * (width + 60.0f * unit);
    const float pageTime = time - fPageAt;

    // the panel and its header
    const SShapeColor accent = FromHue(view.hue + 0.02f * sinf(time * 1.4f), 0.8f, 1.0f, alpha);
    const SShapeColor second = FromHue(view.hue + 0.16f, 0.8f, 1.0f, alpha);
    Shapes::Box(left + 6.0f * unit, top + 8.0f * unit, width, height, {0.0f, 0.0f, 0.0f, 0.35f * alpha});
    Shapes::Box(left, top, width, height, {17.0f, 17.0f, 32.0f, 0.93f * alpha}, {24.0f, 18.0f, 44.0f, 0.93f * alpha},
        {13.0f, 13.0f, 26.0f, 0.93f * alpha}, {10.0f, 12.0f, 22.0f, 0.93f * alpha});
    Shapes::Box(left, top, width, headerHeight, accent.Darker(0.75f), second.Darker(0.55f), second.Darker(0.32f), accent.Darker(0.45f));
    static constexpr int PIECES = 10;
    for (int i = 0; i < PIECES; i++)
    {
        const float piece = width / PIECES;
        const SShapeColor from = FromHue(static_cast<float>(i) / PIECES - time * 0.15f, 0.8f, 1.0f, alpha);
        const SShapeColor to = FromHue(static_cast<float>(i + 1) / PIECES - time * 0.15f, 0.8f, 1.0f, alpha);
        Shapes::Box(left + piece * i, top + headerHeight - 5.0f * unit, piece, 5.0f * unit, from, to, to, from);
    }
    // a light goes over the header from time to time
    const float shine = fmodf(time - fOpenedAt, 3.6f) / 0.9f;
    if (shine < 1.0f)
    {
        const float x = left + (width - 60.0f * unit) * shine;
        const SShapeColor white = {255.0f, 255.0f, 255.0f, 0.28f * sinf(shine * 3.1416f) * alpha};
        Shapes::Leaning(x, top, 24.0f * unit, headerHeight - 5.0f * unit, lean, white.WithAlpha(0.0f), white);
        Shapes::Leaning(x + 24.0f * unit, top, 24.0f * unit, headerHeight - 5.0f * unit, lean, white, white.WithAlpha(0.0f));
    }

    struct SPlace
    {
        float x, y, alpha, press;
    };
    std::vector<SPlace> aPlaces;
    aLastPlaces.clear();
    for (size_t i = 0; i < view.aRows.size(); i++)
    {
        const SRow& row = view.aRows[i];
        const float in = GetPart(pageTime - 0.03f * i, 0.26f);
        SPlace place;
        place.x = left + 14.0f * unit + (1.0f - EaseOutBack(in)) * (bGoingBack ? -90.0f : 90.0f) * unit;
        place.y = top + headerHeight + carousel + 8.0f * unit + rowHeight * i;
        place.alpha = EaseOut(in) * alpha;
        place.press = row.key == nPressedKey ? 1.0f - GetPart(time - fPressedAt, 0.3f) : 0.0f;
        aPlaces.push_back(place);
        aLastPlaces.push_back({row.key, {place.x + 72.0f * unit, place.y + rowHeight * 0.5f}});

        const float inner = rowHeight - 8.0f * unit;
        const float rowWidth = width - 28.0f * unit - lean;
        const SShapeColor bright = FromHue(row.hue, 0.8f, 1.0f, place.alpha);
        const float strength = row.isChosen ? 0.62f : (row.isOff ? 0.13f : 0.30f);
        Shapes::Leaning(place.x, place.y, rowWidth, inner, lean * 0.7f, bright.Darker(strength).WithAlpha(0.95f * place.alpha),
            bright.Darker(strength * 0.35f).WithAlpha(0.80f * place.alpha));
        if (row.key >= 0)
        {
            Shapes::Leaning(place.x, place.y, 40.0f * unit, inner, lean * 0.7f, bright, bright.Darker(0.8f));
        }
        if (row.isChosen)
        {
            const float glow = 0.5f + 0.3f * sinf(time * 4.0f);
            Shapes::Leaning(place.x, place.y + inner - 4.0f * unit, rowWidth, 4.0f * unit, 1.0f * unit, bright.WithAlpha(place.alpha),
                bright.WithAlpha(glow * place.alpha));
        }
        if (place.press > 0.0f)
        {
            const SShapeColor white = {255.0f, 255.0f, 255.0f, 0.75f * place.press * alpha};
            Shapes::Leaning(place.x, place.y, rowWidth, inner, lean * 0.7f, white, white);
        }
    }

    // where the pedestrian is in the list
    if (view.isPeds)
    {
        const float barTop = top + headerHeight + carousel - 16.0f * unit;
        const float barLeft = left + 24.0f * unit;
        const float barWidth = width - 48.0f * unit;
        Shapes::Box(barLeft, barTop, barWidth, 7.0f * unit, {0.0f, 0.0f, 0.0f, 0.5f * alpha});
        const float part = SKIN_COUNT > 1 ? fSkinPlace / (SKIN_COUNT - 1) : 0.0f;
        Shapes::Box(barLeft, barTop, barWidth * std::max(part, 0.01f), 7.0f * unit, accent, second, second, accent);
        const float pop = 1.0f - GetPart(time - fSkinMovedAt, 0.25f);
        Shapes::Box(left + 14.0f * unit, top + headerHeight + 44.0f * unit, width - 28.0f * unit, 48.0f * unit,
            accent.Darker(0.55f).WithAlpha((0.55f + 0.35f * pop) * alpha), second.Darker(0.3f).WithAlpha(0.2f * alpha),
            second.Darker(0.3f).WithAlpha(0.2f * alpha), accent.Darker(0.55f).WithAlpha((0.55f + 0.35f * pop) * alpha));
    }
    // it closes by itself
    Shapes::Box(left, top + height - 4.0f * unit, width * lifetimePart, 4.0f * unit, accent.WithAlpha(0.8f * alpha), second.WithAlpha(0.8f * alpha),
        second.WithAlpha(0.8f * alpha), accent.WithAlpha(0.8f * alpha));
    Shapes::Flush();

    // the icons
    const float headerY = top + (headerHeight - 5.0f * unit) * 0.5f;
    CMenuIcons::SParams header;
    header.x = left + 50.0f * unit;
    header.y = headerY;
    header.size = 68.0f * unit * EaseOutBack(GetPart(pageTime, 0.35f));
    header.angle = 0.10f * sinf(time * 2.6f);
    header.alpha = alpha;
    CMenuIcons::Draw(view.icon, header);
    for (size_t i = 0; i < view.aRows.size(); i++)
    {
        const SPlace& place = aPlaces[i];
        DrawIcon(view.aRows[i], place.x + 72.0f * unit, place.y + (rowHeight - 8.0f * unit) * 0.5f, 48.0f * unit, place.alpha, time, place.press);
        if (view.aRows[i].isChosen)
        {
            CMenuIcons::SParams mark;
            mark.x = place.x + width - 68.0f * unit;
            mark.y = place.y + (rowHeight - 8.0f * unit) * 0.5f;
            mark.size = 32.0f * unit;
            mark.alpha = place.alpha;
            CMenuIcons::Draw(ICON_DONE, mark);
        }
    }
    CMenuIcons::Flush();

    // the letters
    if (!CBigFont::Begin())
    {
        return;
    }
    const std::wstring white = L"{ffffff}";
    const float titleLeft = left + 94.0f * unit;
    const float titleWidth = CBigFont::GetSegmentsWidth(BIG_FONT_MEDIUM, view.title);
    const bool isLong = titleWidth > left + width - 16.0f * unit - titleLeft;
    CBigFont::DrawSegments(isLong ? BIG_FONT_NORMAL : BIG_FONT_MEDIUM, white + view.title, titleLeft, headerY, alpha);

    for (size_t i = 0; i < view.aRows.size(); i++)
    {
        const SRow& row = view.aRows[i];
        const SPlace& place = aPlaces[i];
        const float middle = place.y + (rowHeight - 8.0f * unit) * 0.5f;
        if (row.key >= 0)
        {
            SBigText key;
            key.x = place.x + 20.0f * unit + lean * 0.35f;
            key.y = middle;
            key.scale = 1.0f + 0.4f * place.press;
            key.alpha = place.alpha;
            CBigFont::Draw(BIG_FONT_NORMAL, std::to_wstring(row.key), key);
        }
        const float detail = row.detail.empty() ? 0.0f : CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, row.detail);
        if (!row.detail.empty())
        {
            CBigFont::DrawSegments(BIG_FONT_NORMAL, (row.isOff ? L"{ff7a6a}" : L"{9aff9a}") + row.detail,
                place.x + width - 28.0f * unit - lean - detail - 12.0f * unit, middle, place.alpha);
        }
        const float room = width - 130.0f * unit - (row.isChosen ? 54.0f : 20.0f) * unit - (detail > 0.0f ? detail + 14.0f * unit : 0.0f);
        const eBigFont font = CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, row.name) > room ? BIG_FONT_SMALL : BIG_FONT_NORMAL;
        CBigFont::DrawSegments(font, white + row.name, place.x + 106.0f * unit, middle, place.alpha);
    }

    if (view.isPeds)
    {
        const float centre = top + headerHeight + 68.0f * unit;
        const int nearest = static_cast<int>(floorf(fSkinPlace + 0.5f));
        for (int i = nearest - 1; i <= nearest + 1; i++)
        {
            if (i < 0 || i >= SKIN_COUNT)
            {
                continue;
            }
            const float away = i - fSkinPlace;
            const float fade = std::clamp(1.35f - fabsf(away), 0.0f, 1.0f);
            SBigText name;
            name.x = left + width * 0.5f;
            name.y = centre + away * 44.0f * unit;
            name.scale = 1.0f - 0.35f * std::min(fabsf(away), 1.0f);
            name.alpha = fade * alpha;
            CBigFont::Draw(BIG_FONT_NORMAL, std::to_wstring(i + 1) + L". " + aSkins[i].name, name);
        }
    }
    SBigText help;
    help.x = left + width * 0.5f;
    help.y = top + height - footer * 0.5f;
    help.red = help.green = 165;
    help.blue = 185;
    help.alpha = alpha;
    CBigFont::Draw(BIG_FONT_SMALL, view.footer.empty() ? L"B: cerrar" : view.footer + L".  B: cerrar", help);
    CBigFont::End();
}

void CEmoteMenu::Draw()
{
    static constexpr float LEAVING = 0.24f;
    const float time = GetTime();
    const float step = std::min(time - fLastFrame, 0.1f);
    fLastFrame = time;
    const float unit = RsGlobal.maximumHeight / 1080.0f;

    float lifetimePart = 0.0f;
    if (ms_bOpen)
    {
        const uint32_t lifetime = ms_nPage <= PAGE_SKINS ? SKINS_AUTO_CLOSE_MS : AUTO_CLOSE_MS;
        const uint32_t age = GetTickCount() - ms_nLastKeyAt;
        if (!IsAvailable() || age > lifetime)
        {
            Close();
        }
        else
        {
            lifetimePart = 1.0f - static_cast<float>(age) / lifetime;
        }
    }
    if (!ms_bOpen && time - fClosedAt > LEAVING)
    {
        aSparks.clear();
        return;
    }

    // from the row of the key, once for each time it is pressed
    static float fSparkedAt = -1.0f;
    if (fPressedAt > 0.0f && fSparkedAt != fPressedAt)
    {
        fSparkedAt = fPressedAt;
        for (const auto& place : aLastPlaces)
        {
            if (place.first == nPressedKey)
            {
                AddSparks(place.second.x, place.second.y, lastView.hue, unit);
            }
        }
    }

    if (ms_bOpen)
    {
        const float wanted = static_cast<float>(GetSkinIndex());
        fSkinPlace += (wanted - fSkinPlace) * (1.0f - expf(-step * 16.0f));
        fSkinPlace = fabsf(wanted - fSkinPlace) < 0.004f ? wanted : fSkinPlace;
        lastView = GetView(ms_nPage, PAGE_ROOT, PAGE_SKINS, PAGE_PEDS, PAGE_CUSTOM_SKINS);
    }
    DrawView(lastView, time, lifetimePart, !ms_bOpen);

    DrawSparks(step, unit);
    Shapes::Flush();
}
