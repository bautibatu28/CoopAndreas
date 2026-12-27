#pragma once

#include <string>
#include <vector>
#include "CChaosEffects.h"

// What the players see and hear of the chaos mode: the names of the effects which have just begun, the cards of the ones which
// are happening, the vote, and the bar with the time until the next one.
//
// It only shows. What happens is decided in CChaosMode
class CChaosHud
{
public:
    static constexpr int OPTION_COUNT = 3;

    struct SCard
    {
        int effect = 0;
        uint32_t startedAt = 0;
        uint32_t elapsed = 0;   // ms
        uint32_t lifetime = 0;  // ms
    };

    struct SVote
    {
        bool isOpen = false;
        uint32_t left = 0;  // ms
        uint32_t duration = 1;
        int options[OPTION_COUNT]{};
        int votes[OPTION_COUNT]{};
        int mine = -1;
    };

    struct SView
    {
        bool isEnabled = false;  // otherwise only what is left of it is shown
        std::vector<SCard> cards;
        SVote vote;
        uint32_t untilNext = 0;  // ms
        uint32_t interval = 1;
        uint32_t untilExplosion = 0;  // ms, 0 - it isn't coming
    };

    static void Init();
    static void Prepare();  // in each frame, also when nothing happens
    static void Reset();

    static void OnMode(bool isEnabled);
    static void OnStart(const SChaosEffect& effect);
    static void OnEnd(const SChaosEffect& effect);
    static void OnExplosionWarning();
    static void OnExplosion();

    static void Announce(const std::wstring& text);
    static bool IsBusy();  // there is still something to show
    static void Draw(const SView& view);
    // a sentence of one of the effects
    static void DrawMessage(const std::wstring& text, float place);  // `place`: 0 - the top of the screen, 1 - the bottom
};
