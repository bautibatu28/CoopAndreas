#include "stdafx.h"
#include "CSoundSynth.h"
#include <algorithm>
#include <cmath>

static constexpr float FULL_TURN = 6.2831853f;

enum eWave
{
    WAVE_SINE,
    WAVE_TRIANGLE,
    WAVE_SQUARE,
    WAVE_SAW,
    WAVE_NOISE,
};

struct SNoteShape
{
    eWave wave = WAVE_SINE;
    float from = 440.0f;  // Hz
    float to = 440.0f;
    float attack = 0.004f;  // s
    float decay = 8.0f;     // the bigger, the shorter
    float volume = 0.5f;
    float lowPass = 0.0f;   // Hz, 0 - without it
    float vibrato = 0.0f;   // a part of the frequency
    float vibratoSpeed = 6.0f;
};

class CTrack
{
public:
    explicit CTrack(float seconds) : m_samples(static_cast<size_t>(seconds * CSoundSynth::RATE), 0.0f) {}

    void Add(float at, float seconds, const SNoteShape& note)
    {
        size_t begin = static_cast<size_t>(at * CSoundSynth::RATE);
        size_t count = static_cast<size_t>(seconds * CSoundSynth::RATE);
        float phase = 0.0f;
        float filtered = 0.0f;
        for (size_t i = 0; i < count && begin + i < m_samples.size(); i++)
        {
            float time = static_cast<float>(i) / CSoundSynth::RATE;
            float part = static_cast<float>(i) / count;
            float frequency = note.from * powf(note.to / note.from, part);
            frequency *= 1.0f + note.vibrato * sinf(FULL_TURN * note.vibratoSpeed * time);
            phase += frequency / CSoundSynth::RATE;
            phase -= floorf(phase);

            float value = GetWave(note.wave, phase);
            if (note.lowPass > 0.0f)
            {
                float k = 1.0f - expf(-FULL_TURN * note.lowPass / CSoundSynth::RATE);
                filtered += (value - filtered) * k;
                value = filtered;
            }
            float level = std::min(time / note.attack, 1.0f) * expf(-note.decay * time) * std::min((1.0f - part) * 25.0f, 1.0f);
            m_samples[begin + i] += value * level * note.volume;
        }
    }

    // a small room, otherwise it sounds dry and cheap
    void AddEcho(float amount)
    {
        static constexpr float aDelays[] = {0.031f, 0.047f, 0.071f, 0.113f};
        std::vector<float> dry = m_samples;
        for (float delay : aDelays)
        {
            size_t offset = static_cast<size_t>(delay * CSoundSynth::RATE);
            std::vector<float> comb = dry;
            for (size_t i = offset; i < comb.size(); i++)
            {
                comb[i] += comb[i - offset] * 0.45f;
            }
            for (size_t i = offset; i < m_samples.size(); i++)
            {
                m_samples[i] += comb[i - offset] * amount;
            }
        }
    }

    std::vector<int16_t> Finish(float peak) const
    {
        float highest = 0.0001f;
        for (float sample : m_samples)
        {
            highest = std::max(highest, fabsf(sample));
        }
        std::vector<int16_t> result(m_samples.size());
        const size_t fade = std::min<size_t>(400, m_samples.size());
        for (size_t i = 0; i < m_samples.size(); i++)
        {
            float value = m_samples[i] / highest;
            value = tanhf(value * 1.5f) / tanhf(1.5f) * peak;  // a bit louder without clipping
            size_t left = m_samples.size() - i;
            if (left < fade)
            {
                value *= static_cast<float>(left) / fade;
            }
            result[i] = static_cast<int16_t>(std::clamp(value, -1.0f, 1.0f) * 32000.0f);
        }
        return result;
    }

private:
    float GetWave(eWave wave, float phase)
    {
        switch (wave)
        {
            case WAVE_TRIANGLE:
                return 4.0f * fabsf(phase - 0.5f) - 1.0f;
            case WAVE_SQUARE:
                return phase < 0.5f ? 0.7f : -0.7f;
            case WAVE_SAW:
                return 2.0f * phase - 1.0f;
            case WAVE_NOISE:
                m_noise = m_noise * 1664525u + 1013904223u;
                return static_cast<float>(m_noise >> 16) / 32768.0f - 1.0f;
            default:
                return sinf(FULL_TURN * phase);
        }
    }

    std::vector<float> m_samples;
    uint32_t m_noise = 12345;
};

static SNoteShape Tone(eWave wave, float from, float to, float decay, float volume, float lowPass = 0.0f)
{
    SNoteShape note;
    note.wave = wave;
    note.from = from;
    note.to = to;
    note.decay = decay;
    note.volume = volume;
    note.lowPass = lowPass;
    return note;
}

static std::vector<int16_t> MakeStart()
{
    CTrack track(1.9f);
    static constexpr float aNotes[] = {220.0f, 277.2f, 329.6f, 440.0f, 554.4f, 659.3f, 880.0f};
    for (int i = 0; i < 7; i++)
    {
        track.Add(0.06f * i, 0.4f, Tone(WAVE_SQUARE, aNotes[i], aNotes[i], 9.0f, 0.32f, 3500.0f));
        track.Add(0.06f * i, 0.4f, Tone(WAVE_SINE, aNotes[i] * 2.0f, aNotes[i] * 2.0f, 11.0f, 0.2f));
    }
    for (float frequency : {110.0f, 220.0f, 277.2f, 329.6f, 440.0f})
    {
        track.Add(0.46f, 1.3f, Tone(WAVE_SAW, frequency, frequency, 2.6f, 0.26f, 2600.0f));
    }
    track.Add(0.46f, 0.9f, Tone(WAVE_SINE, 130.0f, 42.0f, 4.0f, 0.9f));
    track.Add(0.46f, 0.5f, Tone(WAVE_NOISE, 440.0f, 440.0f, 9.0f, 0.35f, 5000.0f));
    track.AddEcho(0.13f);
    return track.Finish(0.85f);
}

static std::vector<int16_t> MakeStop()
{
    CTrack track(1.0f);
    static constexpr float aNotes[] = {659.3f, 554.4f, 440.0f, 329.6f};
    for (int i = 0; i < 4; i++)
    {
        track.Add(0.1f * i, 0.45f, Tone(WAVE_TRIANGLE, aNotes[i], aNotes[i] * 0.97f, 7.0f, 0.5f));
    }
    track.AddEcho(0.12f);
    return track.Finish(0.6f);
}

static std::vector<int16_t> MakeGood()
{
    CTrack track(1.1f);
    static constexpr float aNotes[] = {587.3f, 740.0f, 880.0f, 1174.7f, 1480.0f};
    for (int i = 0; i < 5; i++)
    {
        track.Add(0.055f * i, 0.5f, Tone(WAVE_TRIANGLE, aNotes[i], aNotes[i], 7.0f, 0.5f));
        track.Add(0.055f * i, 0.35f, Tone(WAVE_SINE, aNotes[i] * 2.0f, aNotes[i] * 2.0f, 12.0f, 0.2f));
    }
    track.Add(0.0f, 0.3f, Tone(WAVE_NOISE, 440.0f, 440.0f, 12.0f, 0.12f, 9000.0f));
    track.AddEcho(0.14f);
    return track.Finish(0.7f);
}

static std::vector<int16_t> MakeFunny()
{
    CTrack track(0.95f);
    SNoteShape spring = Tone(WAVE_TRIANGLE, 190.0f, 760.0f, 4.5f, 0.6f);
    spring.vibrato = 0.09f;
    spring.vibratoSpeed = 19.0f;
    track.Add(0.0f, 0.42f, spring);
    track.Add(0.0f, 0.42f, Tone(WAVE_SQUARE, 95.0f, 380.0f, 6.0f, 0.2f, 1800.0f));
    track.Add(0.3f, 0.22f, Tone(WAVE_SINE, 640.0f, 1750.0f, 14.0f, 0.75f));
    track.Add(0.38f, 0.3f, Tone(WAVE_SINE, 880.0f, 2100.0f, 13.0f, 0.5f));
    track.AddEcho(0.12f);
    return track.Finish(0.7f);
}

static std::vector<int16_t> MakeBad()
{
    CTrack track(1.5f);
    for (float frequency : {103.8f, 155.6f, 220.0f, 233.1f})  // it doesn't go together, on purpose
    {
        SNoteShape note = Tone(WAVE_SAW, frequency, frequency * 0.94f, 2.4f, 0.34f, 1500.0f);
        note.vibrato = 0.012f;
        track.Add(0.0f, 1.3f, note);
    }
    track.Add(0.0f, 0.9f, Tone(WAVE_SINE, 105.0f, 36.0f, 4.0f, 1.0f));
    track.Add(0.0f, 0.35f, Tone(WAVE_NOISE, 440.0f, 440.0f, 13.0f, 0.45f, 2500.0f));
    track.AddEcho(0.13f);
    return track.Finish(0.8f);
}

static std::vector<int16_t> MakeEnd()
{
    CTrack track(0.4f);
    track.Add(0.0f, 0.26f, Tone(WAVE_TRIANGLE, 760.0f, 290.0f, 9.0f, 0.6f));
    track.AddEcho(0.08f);
    return track.Finish(0.42f);
}

static std::vector<int16_t> MakeTick()
{
    CTrack track(0.09f);
    track.Add(0.0f, 0.07f, Tone(WAVE_SINE, 1500.0f, 1250.0f, 55.0f, 0.8f));
    track.Add(0.0f, 0.02f, Tone(WAVE_NOISE, 440.0f, 440.0f, 160.0f, 0.3f, 6000.0f));
    return track.Finish(0.5f);
}

static std::vector<int16_t> MakePop()
{
    CTrack track(0.32f);
    track.Add(0.0f, 0.11f, Tone(WAVE_SINE, 330.0f, 1150.0f, 13.0f, 0.9f));
    track.Add(0.0f, 0.03f, Tone(WAVE_NOISE, 440.0f, 440.0f, 90.0f, 0.3f, 7000.0f));
    track.AddEcho(0.1f);
    return track.Finish(0.72f);
}

static std::vector<int16_t> MakeVoteOpen()
{
    CTrack track(0.75f);
    static constexpr float aNotes[] = {659.3f, 987.8f, 1318.5f};
    for (int i = 0; i < 3; i++)
    {
        track.Add(0.1f * i, 0.4f, Tone(WAVE_TRIANGLE, aNotes[i], aNotes[i], 9.0f, 0.5f));
        track.Add(0.1f * i, 0.3f, Tone(WAVE_SQUARE, aNotes[i] * 0.5f, aNotes[i] * 0.5f, 12.0f, 0.14f, 2500.0f));
    }
    track.AddEcho(0.12f);
    return track.Finish(0.62f);
}

static std::vector<int16_t> MakeVoteCast()
{
    CTrack track(0.25f);
    track.Add(0.0f, 0.05f, Tone(WAVE_TRIANGLE, 740.0f, 740.0f, 30.0f, 0.7f));
    track.Add(0.055f, 0.13f, Tone(WAVE_TRIANGLE, 1108.7f, 1108.7f, 20.0f, 0.7f));
    return track.Finish(0.55f);
}

// a siren that goes up and down once per second, and below it something that grows until the end
static std::vector<int16_t> MakeAlarm()
{
    const float seconds = CSoundSynth::ALARM_SECONDS;
    CTrack track(seconds);
    for (int i = 0; i < static_cast<int>(seconds); i++)
    {
        float volume = 0.3f + 0.07f * i;
        track.Add(static_cast<float>(i), 0.5f, Tone(WAVE_SAW, 440.0f + 25.0f * i, 890.0f + 50.0f * i, 0.4f, volume, 2400.0f));
        track.Add(i + 0.5f, 0.5f, Tone(WAVE_SAW, 890.0f + 50.0f * i, 440.0f + 25.0f * i, 0.4f, volume, 2400.0f));
        track.Add(static_cast<float>(i), 0.3f, Tone(WAVE_SINE, 95.0f, 45.0f, 8.0f, 0.7f));
    }
    SNoteShape riser = Tone(WAVE_NOISE, 440.0f, 440.0f, -0.75f, 0.012f, 3200.0f);
    riser.attack = 2.5f;
    track.Add(0.0f, seconds, riser);
    SNoteShape sweep = Tone(WAVE_SAW, 55.0f, 440.0f, -0.35f, 0.06f, 1600.0f);
    sweep.attack = 2.0f;
    track.Add(0.0f, seconds, sweep);
    return track.Finish(0.72f);
}

static std::vector<int16_t> MakeBoom()
{
    CTrack track(2.6f);
    track.Add(0.0f, 1.6f, Tone(WAVE_SINE, 150.0f, 28.0f, 1.9f, 1.2f));
    track.Add(0.0f, 2.2f, Tone(WAVE_NOISE, 440.0f, 440.0f, 2.3f, 1.3f, 700.0f));
    track.Add(0.0f, 0.5f, Tone(WAVE_NOISE, 440.0f, 440.0f, 10.0f, 0.8f, 7000.0f));
    track.Add(0.12f, 1.4f, Tone(WAVE_NOISE, 440.0f, 440.0f, 3.4f, 0.5f, 1800.0f));
    track.AddEcho(0.16f);
    return track.Finish(0.95f);
}

static std::vector<int16_t> MakeCoin()
{
    CTrack track(0.6f);
    track.Add(0.0f, 0.09f, Tone(WAVE_SQUARE, 1174.7f, 1174.7f, 8.0f, 0.4f, 6000.0f));
    track.Add(0.075f, 0.4f, Tone(WAVE_SQUARE, 1760.0f, 1760.0f, 9.0f, 0.4f, 6000.0f));
    return track.Finish(0.5f);
}

static std::vector<int16_t> MakeRight()
{
    CTrack track(0.6f);
    track.Add(0.0f, 0.2f, Tone(WAVE_TRIANGLE, 784.0f, 784.0f, 10.0f, 0.6f));
    track.Add(0.1f, 0.4f, Tone(WAVE_TRIANGLE, 1174.7f, 1174.7f, 8.0f, 0.6f));
    track.AddEcho(0.1f);
    return track.Finish(0.6f);
}

static std::vector<int16_t> MakeWrong()
{
    CTrack track(0.75f);
    for (float at : {0.0f, 0.2f})
    {
        track.Add(at, at == 0.0f ? 0.15f : 0.45f, Tone(WAVE_SQUARE, 138.6f, 130.0f, 2.0f, 0.5f, 1500.0f));
        track.Add(at, at == 0.0f ? 0.15f : 0.45f, Tone(WAVE_SAW, 146.8f, 138.0f, 2.0f, 0.4f, 1500.0f));
    }
    return track.Finish(0.65f);
}

static std::vector<int16_t> MakeClick()
{
    CTrack track(0.3f);
    for (float at : {0.0f, 0.075f})
    {
        track.Add(at, 0.04f, Tone(WAVE_NOISE, 440.0f, 440.0f, 110.0f, 0.9f, 5200.0f));
        track.Add(at, 0.05f, Tone(WAVE_SINE, 1900.0f, 900.0f, 80.0f, 0.5f));
    }
    track.AddEcho(0.1f);
    return track.Finish(0.7f);
}

static std::vector<int16_t> MakeRing()
{
    CTrack track(1.5f);
    for (int ring = 0; ring < 2; ring++)
    {
        for (int i = 0; i < 8; i++)
        {
            const float frequency = i % 2 == 0 ? 1046.5f : 1318.5f;
            const float at = ring * 0.72f + i * 0.062f;
            track.Add(at, 0.09f, Tone(WAVE_SQUARE, frequency, frequency, 10.0f, 0.4f, 4500.0f));
            track.Add(at, 0.09f, Tone(WAVE_SINE, frequency * 2.0f, frequency * 2.0f, 14.0f, 0.3f));
        }
    }
    track.AddEcho(0.07f);
    return track.Finish(0.6f);
}

static std::vector<int16_t> MakeHangUp()
{
    CTrack track(1.3f);
    for (int i = 0; i < 3; i++)
    {
        SNoteShape note = Tone(WAVE_SINE, 425.0f, 425.0f, 0.5f, 0.5f);
        track.Add(i * 0.42f, 0.22f, note);
    }
    return track.Finish(0.4f);
}

static std::vector<int16_t> MakeMenuOpen()
{
    CTrack track(0.45f);
    track.Add(0.0f, 0.16f, Tone(WAVE_NOISE, 440.0f, 440.0f, 9.0f, 0.22f, 3800.0f));
    track.Add(0.0f, 0.10f, Tone(WAVE_TRIANGLE, 392.0f, 523.0f, 16.0f, 0.5f));
    track.Add(0.06f, 0.16f, Tone(WAVE_TRIANGLE, 659.0f, 784.0f, 14.0f, 0.5f));
    track.AddEcho(0.12f);
    return track.Finish(0.5f);
}

static std::vector<int16_t> MakeMenuClose()
{
    CTrack track(0.4f);
    track.Add(0.0f, 0.10f, Tone(WAVE_TRIANGLE, 659.0f, 523.0f, 16.0f, 0.5f));
    track.Add(0.06f, 0.14f, Tone(WAVE_TRIANGLE, 440.0f, 294.0f, 16.0f, 0.5f));
    track.AddEcho(0.1f);
    return track.Finish(0.42f);
}

static std::vector<int16_t> MakeMenuMove()
{
    CTrack track(0.2f);
    track.Add(0.0f, 0.05f, Tone(WAVE_SINE, 900.0f, 1300.0f, 45.0f, 0.7f));
    track.Add(0.0f, 0.02f, Tone(WAVE_NOISE, 440.0f, 440.0f, 160.0f, 0.3f, 6000.0f));
    track.AddEcho(0.08f);
    return track.Finish(0.45f);
}

static std::vector<int16_t> MakeMenuChoose()
{
    CTrack track(0.6f);
    track.Add(0.0f, 0.09f, Tone(WAVE_SINE, 420.0f, 1000.0f, 14.0f, 0.7f));
    track.Add(0.05f, 0.18f, Tone(WAVE_TRIANGLE, 1047.0f, 1047.0f, 12.0f, 0.4f));
    track.Add(0.11f, 0.30f, Tone(WAVE_TRIANGLE, 1568.0f, 1568.0f, 10.0f, 0.4f));
    track.AddEcho(0.14f);
    return track.Finish(0.6f);
}

// as long as the rockets fall
static std::vector<int16_t> MakeWhistle()
{
    CTrack track(1.25f);
    SNoteShape note = Tone(WAVE_SINE, 2300.0f, 620.0f, 0.0f, 0.5f);
    note.attack = 0.5f;
    note.vibrato = 0.012f;
    note.vibratoSpeed = 23.0f;
    track.Add(0.0f, 1.25f, note);
    SNoteShape air = Tone(WAVE_NOISE, 440.0f, 440.0f, 0.0f, 0.5f, 1800.0f);
    air.attack = 1.1f;
    track.Add(0.0f, 1.25f, air);
    return track.Finish(0.55f);
}

static std::vector<int16_t> MakePaddle()
{
    CTrack track(0.22f);
    track.Add(0.0f, 0.09f, Tone(WAVE_SQUARE, 520.0f, 500.0f, 26.0f, 0.5f, 3500.0f));
    track.Add(0.0f, 0.03f, Tone(WAVE_NOISE, 440.0f, 440.0f, 140.0f, 0.4f, 5000.0f));
    track.AddEcho(0.08f);
    return track.Finish(0.6f);
}

static std::vector<int16_t> MakeImpact()
{
    CTrack track(1.3f);
    track.Add(0.0f, 1.0f, Tone(WAVE_SINE, 125.0f, 31.0f, 3.6f, 1.0f));
    track.Add(0.0f, 0.5f, Tone(WAVE_SINE, 190.0f, 52.0f, 8.0f, 0.6f));
    track.Add(0.0f, 0.35f, Tone(WAVE_NOISE, 440.0f, 440.0f, 11.0f, 0.55f, 900.0f));
    track.Add(0.0f, 0.05f, Tone(WAVE_NOISE, 440.0f, 440.0f, 70.0f, 0.6f, 6000.0f));
    track.AddEcho(0.09f);
    return track.Finish(0.9f);
}

std::vector<int16_t> CSoundSynth::Make(eSound sound)
{
    switch (sound)
    {
        case SOUND_START:
            return MakeStart();
        case SOUND_STOP:
            return MakeStop();
        case SOUND_GOOD:
            return MakeGood();
        case SOUND_FUNNY:
            return MakeFunny();
        case SOUND_BAD:
            return MakeBad();
        case SOUND_END:
            return MakeEnd();
        case SOUND_TICK:
            return MakeTick();
        case SOUND_POP:
            return MakePop();
        case SOUND_VOTE_OPEN:
            return MakeVoteOpen();
        case SOUND_VOTE_CAST:
            return MakeVoteCast();
        case SOUND_ALARM:
            return MakeAlarm();
        case SOUND_BOOM:
            return MakeBoom();
        case SOUND_COIN:
            return MakeCoin();
        case SOUND_RIGHT:
            return MakeRight();
        case SOUND_WRONG:
            return MakeWrong();
        case SOUND_CLICK:
            return MakeClick();
        case SOUND_RING:
            return MakeRing();
        case SOUND_HANG_UP:
            return MakeHangUp();
        case SOUND_MENU_OPEN:
            return MakeMenuOpen();
        case SOUND_MENU_CLOSE:
            return MakeMenuClose();
        case SOUND_MENU_MOVE:
            return MakeMenuMove();
        case SOUND_MENU_CHOOSE:
            return MakeMenuChoose();
        case SOUND_WHISTLE:
            return MakeWhistle();
        case SOUND_PADDLE:
            return MakePaddle();
        case SOUND_IMPACT:
            return MakeImpact();
        default:
            return {};
    }
}
