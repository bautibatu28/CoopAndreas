#include "stdafx.h"
#include "CSoundMixer.h"
#include <algorithm>
#include <cmath>

void CSoundMixer::Load(eSound sound, std::vector<int16_t>&& samples)
{ m_aSamples[sound] = std::move(samples); }

// a free one, or the oldest one of the short sounds
CSoundMixer::SVoice* CSoundMixer::FindFree()
{
    SVoice* pOldest = nullptr;
    for (SVoice& voice : m_aVoices)
    {
        if (voice.IsFree())
        {
            return &voice;
        }
        if (!voice.pClip && (!pOldest || voice.order < pOldest->order))
        {
            pOldest = &voice;
        }
    }
    return pOldest;
}

void CSoundMixer::Play(eSound sound, float volume, float pitch)
{
    if (sound < 0 || sound >= SOUND_COUNT || m_aSamples[sound].size() < 2)
    {
        return;
    }
    SVoice* pVoice = FindFree();
    if (!pVoice)
    {
        return;
    }
    *pVoice = SVoice();
    pVoice->sound = sound;
    pVoice->pitch = std::clamp(pitch, 0.25f, 4.0f);
    pVoice->left = pVoice->right = pVoice->currentLeft = pVoice->currentRight = std::clamp(volume, 0.0f, 1.0f);
    pVoice->order = ++m_order;
}

int CSoundMixer::PlayClip(const ClipPtr& pClip, float volume, bool isLooping, float startAt)
{
    if (!pClip || pClip->samples.size() < 2 || pClip->rate == 0)
    {
        return 0;
    }
    SVoice* pVoice = FindFree();
    if (!pVoice)
    {
        return 0;
    }
    *pVoice = SVoice();
    pVoice->pClip = pClip;
    pVoice->handle = ++m_nLastHandle;
    pVoice->isLooping = isLooping;
    pVoice->pitch = static_cast<float>(pClip->rate) / CSoundSynth::RATE;
    pVoice->left = pVoice->right = pVoice->currentLeft = pVoice->currentRight = std::clamp(volume, 0.0f, 1.0f);
    pVoice->order = ++m_order;

    const double length = static_cast<double>(pClip->samples.size());
    const double place = std::max(startAt, 0.0f) * static_cast<double>(pClip->rate);
    pVoice->place = isLooping ? fmod(place, length) : place;
    return pVoice->handle;
}

void CSoundMixer::SetClipVolume(int handle, float left, float right)
{
    for (SVoice& voice : m_aVoices)
    {
        if (handle != 0 && voice.pClip && voice.handle == handle)
        {
            voice.left = std::clamp(left, 0.0f, 1.0f);
            voice.right = std::clamp(right, 0.0f, 1.0f);
        }
    }
}

void CSoundMixer::StopClip(int handle)
{
    for (SVoice& voice : m_aVoices)
    {
        if (handle != 0 && voice.pClip && voice.handle == handle)
        {
            voice.isStopping = true;
        }
    }
}

float CSoundMixer::GetClipTime(int handle) const
{
    for (const SVoice& voice : m_aVoices)
    {
        if (handle != 0 && voice.pClip && voice.handle == handle && !voice.isStopping)
        {
            return static_cast<float>(voice.place / voice.pClip->rate);
        }
    }
    return -1.0f;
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
    return std::all_of(m_aVoices.begin(), m_aVoices.end(), [](const SVoice& voice) { return voice.IsFree(); });
}

void CSoundMixer::MixVoice(SVoice& voice, int frames)
{
    static constexpr float FADE_STEP = 1.0f / (0.03f * CSoundSynth::RATE);

    const std::vector<int16_t>& samples = voice.pClip ? voice.pClip->samples : m_aSamples[voice.sound];
    const float gain = voice.pClip ? voice.pClip->gain : 1.0f;
    for (int i = 0; i < frames; i++)
    {
        size_t index = static_cast<size_t>(voice.place);
        if (index + 1 >= samples.size() && voice.isLooping)
        {
            voice.place = 0.0;
            index = 0;
        }
        if (index + 1 >= samples.size() || voice.fade <= 0.0f)
        {
            voice = SVoice();
            return;
        }
        const float part = static_cast<float>(voice.place - index);
        const float value =
            (samples[index] + (samples[index + 1] - samples[index]) * part) / 32768.0f * voice.fade * gain;

        // the volume of the ones which move changes all the time, it mustn't crackle
        voice.currentLeft += std::clamp(voice.left - voice.currentLeft, -FADE_STEP, FADE_STEP);
        voice.currentRight += std::clamp(voice.right - voice.currentRight, -FADE_STEP, FADE_STEP);
        m_aBuffer[i * 2] += value * voice.currentLeft;
        m_aBuffer[i * 2 + 1] += value * voice.currentRight;

        voice.place += voice.pitch;
        if (voice.isStopping)
        {
            voice.fade -= FADE_STEP;
        }
    }
}

void CSoundMixer::Mix(int16_t* pStereo, int frames, float volume)
{
    static constexpr float LOUDEST = 0.95f;

    m_aBuffer.assign(frames * 2, 0.0f);
    for (SVoice& voice : m_aVoices)
    {
        if (!voice.IsFree())
        {
            MixVoice(voice, frames);
        }
    }

    for (int i = 0; i < frames; i++)
    {
        const float highest = std::max(fabsf(m_aBuffer[i * 2]), fabsf(m_aBuffer[i * 2 + 1]));
        // many at once would be cut, so everything gets quieter for a moment
        const float needed = highest > LOUDEST ? LOUDEST / highest : 1.0f;
        m_limit = needed < m_limit ? needed : std::min(m_limit + 1.0f / (0.25f * CSoundSynth::RATE), 1.0f);
        for (int j = 0; j < 2; j++)
        {
            const float value = m_aBuffer[i * 2 + j] * std::min(m_limit, needed) * volume;
            pStereo[i * 2 + j] = static_cast<int16_t>(std::clamp(value, -1.0f, 1.0f) * 32767.0f);
        }
    }
}
