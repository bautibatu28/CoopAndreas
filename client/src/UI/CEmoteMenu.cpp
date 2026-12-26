#include "stdafx.h"
#include "CEmoteMenu.h"
#include "CEmoteSync.h"
#include "CInteractionSync.h"
#include "CSkinSync.h"
#include "SkinList.h"

struct SMenuItem
{
    const wchar_t* name;
    int id;
};

struct SMenuPage
{
    const wchar_t* title;
    bool isForTwo;                 // the ids are interactions, not emotes
    std::vector<SMenuItem> items;  // up to 8, 9 and 0 are taken
};

static const std::vector<SMenuPage> aPages = {
    {L"BAILES", false,
        {
            {L"Baile 1", 1},
            {L"Baile 2", 2},
            {L"Baile 3", 3},
            {L"Baile 4", 4},
            {L"Baile 5", 5},
            {L"Baile 6", 6},
            {L"Baile 7", 7},
            {L"Baile sensual", 8},
        }},
    {L"GESTOS", false,
        {
            {L"Rapear 1", 20},
            {L"Rapear 2", 21},
            {L"Rapear 3", 22},
            {L"Palmas", 23},
            {L"Saludar", 24},
            {L"Re\u00EDrse", 25},
        }},
    {L"VICIOS", false,
        {
            {L"Cigarrillo", 40},
            {L"Porro", 41},
            {L"Cerveza", 42},
        }},
    {L"CON OTRO JUGADOR", true,
        {
            {L"Beso corto", 1},
            {L"Beso", 2},
            {L"Beso largo", 3},
            {L"Saludo 1", 10},
            {L"Saludo 2", 11},
            {L"Saludo 3", 12},
            {L"Abrazo", 13},
        }},
};

static constexpr int SKIN_COUNT = static_cast<int>(sizeof(aSkins) / sizeof(aSkins[0]));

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

bool CEmoteMenu::IsAvailable()
{
    return CNetwork::m_bAuthenticated && !CChat::m_bInputActive && !FrontEndMenuManager.m_bMenuActive &&
           CEmoteSync::IsAllowed();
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
            ms_bOpen = true;
            ms_nPage = PAGE_ROOT;
            ms_nLastKeyAt = GetTickCount();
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
            Close();
        }
        return true;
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
    if (isRepeat && (ms_nPage != PAGE_SKINS || number < 1 || number > 4))
    {
        return;
    }

    if (ms_nPage == PAGE_SKINS)
    {
        ChooseSkin(number);
        return;
    }

    if (number == 0)
    {
        CEmoteSync::Stop();
        Close();
        return;
    }

    if (ms_nPage == PAGE_ROOT)
    {
        if (number <= pageCount)
        {
            ms_nPage = number - 1;
        }
        else if (number == pageCount + 1)
        {
            ms_nPage = PAGE_SKINS;
        }
        return;
    }

    if (number == 9)
    {
        ms_nPage = PAGE_ROOT;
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
        Close();
    }
}

void CEmoteMenu::MoveSkin(int step)
{
    int index = ((GetSkinIndex() + step) % SKIN_COUNT + SKIN_COUNT) % SKIN_COUNT;
    CSkinSync::Select(aSkins[index].model);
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
            CSkinSync::Select(0);
            break;
        case 9:
            ms_nPage = PAGE_ROOT;
            break;
        case 0:
            Close();
            break;
    }
}

void CEmoteMenu::Draw()
{
    if (!ms_bOpen)
    {
        return;
    }
    uint32_t lifetime = ms_nPage == PAGE_SKINS ? SKINS_AUTO_CLOSE_MS : AUTO_CLOSE_MS;
    if (!IsAvailable() || GetTickCount() - ms_nLastKeyAt > lifetime)
    {
        Close();
        return;
    }

    std::vector<std::wstring> lines;
    auto addTitle = [&](const std::wstring& title) { lines.push_back(L"{ffc850}" + title); };
    auto addItem = [&](int number, const std::wstring& name, const wchar_t* color = L"{ffffff}")
    { lines.push_back(L"{ffc850}" + std::to_wstring(number) + L" " + color + name); };

    if (ms_nPage == PAGE_ROOT)
    {
        addTitle(L"ACCIONES");
        int number = 1;
        for (const SMenuPage& page : aPages)
        {
            addItem(number++, page.title);
        }
        addItem(number, L"CAMBIAR SKIN");
        addItem(0, L"Parar", L"{ff9a9a}");
    }
    else if (ms_nPage == PAGE_SKINS)
    {
        const SSkin& skin = aSkins[GetSkinIndex()];
        addTitle(L"SKIN " + std::to_wstring(GetSkinIndex() + 1) + L" de " + std::to_wstring(SKIN_COUNT));
        lines.push_back(std::wstring(L"{9aff9a}") + skin.name);
        addItem(1, L"Anterior");
        addItem(2, L"Siguiente");
        addItem(3, L"Atr\u00E1s 10");
        addItem(4, L"Adelante 10");
        addItem(5, L"Volver a CJ");
        addItem(9, L"Volver", L"{a0c8ff}");
        addItem(0, L"Listo", L"{9aff9a}");
    }
    else
    {
        const SMenuPage& page = aPages[ms_nPage];
        addTitle(page.title);
        for (size_t i = 0; i < page.items.size(); i++)
        {
            addItem(static_cast<int>(i) + 1, page.items[i].name);
        }
        addItem(9, L"Volver", L"{a0c8ff}");
        addItem(0, L"Parar", L"{ff9a9a}");
    }
    lines.push_back(L"{a0a0a0}B: cerrar");

    const int lineHeight = CDXFont::m_fFontSize + 6;
    const int padding = CDXFont::m_fFontSize;
    const int width = CDXFont::GetTextWidth(L"1 Mujer de la noche.") + padding * 2;
    const int height = lineHeight * static_cast<int>(lines.size()) + padding * 2;
    const int x = RsGlobal.maximumWidth - width - padding * 2;
    const int y = (RsGlobal.maximumHeight - height) / 2;

    CSprite2d::DrawRect(CRect(static_cast<float>(x), static_cast<float>(y), static_cast<float>(x + width),
                            static_cast<float>(y + height)),
        CRGBA(0, 0, 0, 170));

    for (size_t i = 0; i < lines.size(); i++)
    {
        CDXFont::Draw(x + padding, y + padding + lineHeight * static_cast<int>(i), lines[i],
            D3DCOLOR_ARGB(255, 255, 255, 255));
    }
}
