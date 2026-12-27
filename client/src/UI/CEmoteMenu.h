#pragma once

#include <string>
#include <vector>

// The menu of dances, gestures, things to smoke and drink, greetings and skins. It is opened with B, and a number
// chooses an item. The player can still walk while it is open
class CEmoteMenu
{
public:
    // true - the key was for the menu, the game shouldn't get it
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);
    static void Draw();
    static void Close();

private:
    static bool IsAvailable();
    static void Open();
    static void GoTo(int page);
    static void Choose(int number, bool isRepeat);
    static void ChooseSkin(int number);
    static void ChooseCustomSkin(int number);
    static void SelectSkin(int model);
    static void MoveSkin(int step);

    static constexpr int MENU_KEY = 'B';
    static constexpr uint32_t AUTO_CLOSE_MS = 10000;
    static constexpr uint32_t SKINS_AUTO_CLOSE_MS = 60000;

    static constexpr int PAGE_ROOT = -1;
    static constexpr int PAGE_SKINS = -2;         // which ones
    static constexpr int PAGE_PEDS = -3;          // the pedestrians of the game
    static constexpr int PAGE_CUSTOM_SKINS = -4;  // the ones from CoopAndreas\skins

    static inline bool ms_bOpen = false;
    static inline int ms_nPage = PAGE_ROOT;
    static inline uint32_t ms_nLastKeyAt = 0;
};
