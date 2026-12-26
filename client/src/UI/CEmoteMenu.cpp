#include "stdafx.h"
#include "CEmoteMenu.h"
#include "CEmoteSync.h"

struct SMenuItem
{
    const wchar_t* name;
    int emote;
};

struct SMenuPage
{
    const wchar_t* title;
    std::vector<SMenuItem> items;  // up to 8, 9 and 0 are taken
};

static const std::vector<SMenuPage> aPages = {
    {L"BAILES",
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
    {L"GESTOS",
        {
            {L"Rapear 1", 20},
            {L"Rapear 2", 21},
            {L"Rapear 3", 22},
            {L"Palmas", 23},
            {L"Saludar", 24},
            {L"Re\u00EDrse", 25},
        }},
};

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
            ms_nPage = 0;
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
    if (isRepeat)
    {
        return true;
    }

    ms_nLastKeyAt = GetTickCount();
    int number = static_cast<int>(wParam) - '0';

    if (number == 9)
    {
        ms_nPage = (ms_nPage + 1) % static_cast<int>(aPages.size());
    }
    else if (number == 0)
    {
        CEmoteSync::Stop();
        Close();
    }
    else if (number <= static_cast<int>(aPages[ms_nPage].items.size()))
    {
        CEmoteSync::Start(aPages[ms_nPage].items[number - 1].emote);
        Close();
    }
    return true;
}

void CEmoteMenu::Draw()
{
    if (!ms_bOpen)
    {
        return;
    }
    if (!IsAvailable() || GetTickCount() - ms_nLastKeyAt > AUTO_CLOSE_MS)
    {
        Close();
        return;
    }

    const SMenuPage& page = aPages[ms_nPage];
    const SMenuPage& nextPage = aPages[(ms_nPage + 1) % aPages.size()];

    std::vector<std::wstring> lines;
    lines.push_back(std::wstring(L"{ffc850}") + page.title);
    for (size_t i = 0; i < page.items.size(); i++)
    {
        lines.push_back(L"{ffc850}" + std::to_wstring(i + 1) + L" {ffffff}" + page.items[i].name);
    }
    lines.push_back(std::wstring(L"{ffc850}9 {a0c8ff}Ver ") + nextPage.title);
    lines.push_back(L"{ffc850}0 {ff9a9a}Parar");
    lines.push_back(L"{a0a0a0}B: cerrar");

    const int lineHeight = CDXFont::m_fFontSize + 6;
    const int padding = CDXFont::m_fFontSize;
    const int width = CDXFont::GetTextWidth(L"8 Baile sensual  ") + padding * 2;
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
