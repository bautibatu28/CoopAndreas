#include "stdafx.h"
#include "CSoundMixer.h"
#include <algorithm>
#include <cmath>

void CSoundMixer::Load(eSound sound, std::vector<int16_t>&& samples)
{ m_aSamples[sound] = std::move(samples); }

void CSoundMixer::Play(eSound sound, float volume, float pitch)
{
    if (sound < 0 || sound >= SOUND_COUNT || m_aSamples[sound].size() < 2)
    {
        return;
    }
    // a free one, or the oldest one
    SVoice* pVoice = &m_aVoices[0];
    for (SVoice& voice : m_aVoices)
    {
        if (voice.sound < 0)
        {
            pVoice = &voice;
            break;
        }
        if (voice.order < pVoice->order)
        {
            pVoice = &voice;
        }
    }
    *pVoice = SVoice();
    pVoice->sound = sound;
    pVoice->volume = std::clamp(volume, 0.0f, 1.0f);
    pVoice->pitch = std::clamp(pitch, 0.25f, 4.0f);
    pVoice->order = ++m_order;
}

void CSoundMixer::Stop(eSound sound)
{
    for (SVoice& voice : m_aVoices)
    {
        if (voice.sound == sound)
        {
            voice.isStopping = true;
        }
    }
}

void CSoundMixer::StopAll()
{
    for (SVoice& voice : m_aVoices)
    {
        voice.isStopping = true;
    }
}

void CSoundMixer::Clear()
{ m_aVoices.fill(SVoice()); }

bool CSoundMixer::IsSilent() const
{
    return std::all_of(m_aVoices.begin(), m_aVoices.end(), [](const SVoice& voice) { return voice.sound < 0; });
}

void CSoundMixer::Mix(int16_t* pStereo, int frames, float volume)
{
    static constexpr float FADE_STEP = 1.0f / (0.03f * CSoundSynth::RATE);
    static constexpr float LOUDEST = 0.95f;

    m_aBuffer.assign(frames, 0.0f);
    for (SVoice& voice : m_aVoices)
    {
        if (voice.sound < 0)
        {
            continue;
        }
        const std::vector<int16_t>& samples = m_aSamples[voice.sound];
        for (int i = 0; i < frames; i++)
        {
            const size_t index = static_cast<size_t>(voice.place);
            if (index + 1 >= samples.size() || voice.fade <= 0.0f)
            {
                voice.sound = -1;
                break;
            }
            const float part = static_cast<float>(voice.place - index);
            const float value = samples[index] + (samples[index + 1] - samples[index]) * part;
            m_aBuffer[i] += value / 32768.0f * voice.volume * voice.fade;
            voice.place += voice.pitch;
            if (voice.isStopping)
            {
                voice.fade -= FADE_STEP;
            }
        }
    }

    for (int i = 0; i < frames; i++)
    {
        const float value = m_aBuffer[i];
        // many at once would be cut, so everything gets quieter for a moment
        const float needed = fabsf(value) > LOUDEST ? LOUDEST / fabsf(value) : 1.0f;
        m_limit = needed < m_limit ? needed : std::min(m_limit + 1.0f / (0.25f * CSoundSynth::RATE), 1.0f);
        const int16_t sample = static_cast<int16_t>(std::clamp(value * std::min(m_limit, needed) * volume, -1.0f, 1.0f) * 32767.0f);
        pStereo[i * 2] = sample;
        pStereo[i * 2 + 1] = sample;
    }
}
