#pragma once

#include "CSoundSynth.h"

// The short sounds of the mod. They go to the sound card without the game, in a thread of their own, and follow its volume of the
// effects
class CSound
{
public:
    static void Play(eSound sound, float volume = 1.0f, float pitch = 1.0f);
    static void Stop(eSound sound);
    static void StopAll();
    static void Shutdown();

    // of this player only, %. It is remembered
    static int GetVolume();
    static void SetVolume(int percent);

private:
    static void Run();
};
