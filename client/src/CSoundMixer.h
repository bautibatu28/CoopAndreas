#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>
#include "CSoundSynth.h"

// a sound from a file, mono
struct SClip
{
    std::vector<int16_t> samples;
    uint32_t rate = CSoundSynth::RATE;
    float gain = 1.0f;  // so all of them are equally loud

    float GetLength() const { return static_cast<float>(samples.size()) / rate; }
};
using ClipPtr = std::shared_ptr<const SClip>;

// Several sounds at the same time. It doesn't know anything about the sound card
class CSoundMixer
{
public:
    static constexpr int MAX_VOICES = 20;

    void Load(eSound sound, std::vector<int16_t>&& samples);
    void Play(eSound sound, float volume, float pitch);
    void Stop(eSound sound);

    // returns its handle, 0 - it isn't possible
    int PlayClip(const ClipPtr& pClip, float volume, bool isLooping, float startAt);
    void SetClipVolume(int handle, float left, float right);
    void StopClip(int handle);
    float GetClipTime(int handle) const;  // s, < 0 - it isn't playing anymore

    void StopAll();  // softly
    void Clear();
    bool IsSilent() const;

    void Mix(int16_t* pStereo, int frames, float volume);

private:
    struct SVoice
    {
        int sound = -1;
        ClipPtr pClip;
        int handle = 0;
        bool isLooping = false;

        double place = 0.0;
        float pitch = 1.0f;
        float left = 1.0f;
        float right = 1.0f;
        float currentLeft = 1.0f;
        float currentRight = 1.0f;
        float fade = 1.0f;
        bool isStopping = false;
        uint32_t order = 0;

        bool IsFree() const { return sound < 0 && !pClip; }
    };

    SVoice* FindFree();
    void MixVoice(SVoice& voice, int frames);

    std::array<std::vector<int16_t>, SOUND_COUNT> m_aSamples;
    std::array<SVoice, MAX_VOICES> m_aVoices;
    std::vector<float> m_aBuffer;
    float m_limit = 1.0f;
    uint32_t m_order = 0;
    int m_nLastHandle = 0;
};
