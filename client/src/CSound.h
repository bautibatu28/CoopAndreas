#pragma once

#include "CSoundMixer.h"
#include "CSoundSynth.h"

// The short sounds of the mod. They go to the sound card without the game, in a thread of their own, and follow its volume of the
// effects
class CSound
{
public:
    static void Play(eSound sound, float volume = 1.0f, float pitch = 1.0f);
    static void Stop(eSound sound);
    static void StopAll();

    // The ones from the files. The volumes have to be set in each frame if it moves
    static int PlayClip(const ClipPtr& pClip, float volume = 1.0f, bool isLooping = false, float startAt = 0.0f);
    static void SetClipVolume(int handle, float left, float right);
    static void StopClip(int handle);
    // where it is, as it is heard. < 0 - it has ended, or there is no sound card
    static float GetClipTime(int handle);

    static void Shutdown();

    // of this player only, %. It is remembered
    static int GetVolume();
    static void SetVolume(int percent);

private:
    static bool Start();
    static void Run();
};
