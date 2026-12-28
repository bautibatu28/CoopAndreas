#pragma once

#include <cstdint>
#include <vector>

// The sounds of the chaos mode are made by the code, so there are no files that somebody could miss
enum eSound
{
    SOUND_START,      // the mode is turned on
    SOUND_STOP,
    SOUND_GOOD,       // an effect begins, by its mood
    SOUND_FUNNY,
    SOUND_BAD,
    SOUND_END,
    SOUND_TICK,       // the next one is about to come
    SOUND_POP,
    SOUND_VOTE_OPEN,
    SOUND_VOTE_CAST,
    SOUND_ALARM,      // exactly as long as the warning before the explosion
    SOUND_BOOM,
    SOUND_COIN,
    SOUND_RIGHT,
    SOUND_WRONG,
    SOUND_CLICK,
    SOUND_RING,       // the phone
    SOUND_HANG_UP,
    SOUND_MENU_OPEN,
    SOUND_MENU_CLOSE,
    SOUND_MENU_MOVE,    // another page, or another skin
    SOUND_MENU_CHOOSE,
    SOUND_WHISTLE,  // something is falling
    SOUND_PADDLE,   // the ping pong
    SOUND_IMPACT,   // when it is really heavy
    SOUND_COUNT
};

class CSoundSynth
{
public:
    static constexpr int RATE = 44100;
    static constexpr float ALARM_SECONDS = 3.0f;

    // mono
    static std::vector<int16_t> Make(eSound sound);
};
