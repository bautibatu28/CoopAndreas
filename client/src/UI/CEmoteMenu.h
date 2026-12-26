#pragma once

// The list of dances and gestures. It is opened with B, and a number chooses an item. The player can still walk while
// it is open
class CEmoteMenu
{
public:
    // true - the key was for the menu, the game shouldn't get it
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);
    static void Draw();
    static void Close() { ms_bOpen = false; }

private:
    static bool IsAvailable();

    static constexpr int MENU_KEY = 'B';
    static constexpr uint32_t AUTO_CLOSE_MS = 10000;

    static inline bool ms_bOpen = false;
    static inline int ms_nPage = 0;
    static inline uint32_t ms_nLastKeyAt = 0;
};
