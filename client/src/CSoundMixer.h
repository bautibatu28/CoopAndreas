#pragma once

#include <array>
#include <cstdint>
#include <vector>
#include "CSoundSynth.h"

// Several sounds at the same time. It doesn't know anything about the sound card
class CSoundMixer
{
public:
    static constexpr int MAX_VOICES = 16;

    void Load(eSound sound, std::vector<int16_t>&& samples);
    void Play(eSound sound, float volume, float pitch);
    void Stop(eSound sound);
    void StopAll();  // softly
    void Clear();
    bool IsSilent() const;

    void Mix(int16_t* pStereo, int frames, float volume);

private:
    struct SVoice
    {
        int sound = -1;
        double place = 0.0;
        float pitch = 1.0f;
        float volume = 1.0f;
        float fade = 1.0f;
        bool isStopping = false;
        uint32_t order = 0;
    };

    std::array<std::vector<int16_t>, SOUND_COUNT> m_aSamples;
    std::array<SVoice, MAX_VOICES> m_aVoices;
    std::vector<float> m_aBuffer;
    float m_limit = 1.0f;
    uint32_t m_order = 0;
};
