#include "stdafx.h"
#include "CSound.h"
#include "CConfigLoader.h"
#include "CModLog.h"
#include "CSoundMixer.h"
#include <atomic>
#include <mmsystem.h>
#include <mutex>
#include <thread>

static constexpr int BUFFER_COUNT = 4;
static constexpr int BUFFER_FRAMES = 1024;  // 23 ms
static constexpr DWORD RETRY_MS = 5000;
static constexpr int DEFAULT_VOLUME = 70;
static constexpr int GAME_MAX_VOLUME = 64;

static std::mutex mixerMutex;
static CSoundMixer mixer;
static std::vector<std::shared_ptr<CSoundSource>> aSources;
static std::atomic<bool> isStarted = false;
static std::atomic<bool> isFinishing = false;
static std::atomic<bool> isFinished = false;
static std::atomic<bool> hasFailed = false;
static std::atomic<float> fMasterVolume = 0.7f;
static HANDLE hEvent = nullptr;
static int nVolume = -1;  // it hasn't been read yet

struct SOutput
{
    HWAVEOUT hWave = nullptr;
    WAVEHDR aHeaders[BUFFER_COUNT]{};
    int16_t aSamples[BUFFER_COUNT][BUFFER_FRAMES * 2]{};

    bool Open()
    {
        WAVEFORMATEX format{};
        format.wFormatTag = WAVE_FORMAT_PCM;
        format.nChannels = 2;
        format.nSamplesPerSec = CSoundSynth::RATE;
        format.wBitsPerSample = 16;
        format.nBlockAlign = 4;
        format.nAvgBytesPerSec = CSoundSynth::RATE * 4;
        if (waveOutOpen(&hWave, WAVE_MAPPER, &format, reinterpret_cast<DWORD_PTR>(hEvent), 0, CALLBACK_EVENT) != MMSYSERR_NOERROR)
        {
            hWave = nullptr;
            return false;
        }
        for (int i = 0; i < BUFFER_COUNT; i++)
        {
            aHeaders[i] = WAVEHDR();
            aHeaders[i].lpData = reinterpret_cast<LPSTR>(aSamples[i]);
            aHeaders[i].dwBufferLength = sizeof(aSamples[i]);
            if (waveOutPrepareHeader(hWave, &aHeaders[i], sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                Close();
                return false;
            }
            aHeaders[i].dwFlags |= WHDR_DONE;  // free
        }
        return true;
    }

    void Close()
    {
        if (!hWave)
        {
            return;
        }
        waveOutReset(hWave);
        for (WAVEHDR& header : aHeaders)
        {
            if (header.dwFlags & WHDR_PREPARED)
            {
                waveOutUnprepareHeader(hWave, &header, sizeof(WAVEHDR));
            }
        }
        waveOutClose(hWave);
        hWave = nullptr;
    }
};

static std::vector<std::shared_ptr<CSoundSource>> GetSources()
{
    std::lock_guard<std::mutex> lock(mixerMutex);
    return aSources;
}

// without the lock, they may have to read from the disk
static void MixSources(int16_t* pStereo)
{
    static constexpr uint32_t LATENCY_MS = (BUFFER_COUNT - 1) * BUFFER_FRAMES * 1000 / CSoundSynth::RATE;
    for (const std::shared_ptr<CSoundSource>& pSource : GetSources())
    {
        if (!pSource->Mix(pStereo, BUFFER_FRAMES, LATENCY_MS))
        {
            std::lock_guard<std::mutex> lock(mixerMutex);
            aSources.erase(std::remove(aSources.begin(), aSources.end(), pSource), aSources.end());
        }
    }
}

void CSound::Run()
{
    static SOutput output;

    for (int i = 0; i < SOUND_COUNT && !isFinishing; i++)
    {
        std::vector<int16_t> samples = CSoundSynth::Make(static_cast<eSound>(i));
        std::lock_guard<std::mutex> lock(mixerMutex);
        mixer.Load(static_cast<eSound>(i), std::move(samples));
    }

    DWORD failedAt = 0;
    while (!isFinishing)
    {
        WaitForSingleObject(hEvent, 1000);  // a buffer is free, or there is something new
        if (isFinishing)
        {
            break;
        }
        {
            std::lock_guard<std::mutex> lock(mixerMutex);
            if (mixer.IsSilent() && aSources.empty())
            {
                continue;
            }
        }
        if (!output.hWave)
        {
            if ((failedAt != 0 && GetTickCount() - failedAt < RETRY_MS) || !output.Open())
            {
                if (failedAt == 0 || GetTickCount() - failedAt >= RETRY_MS)
                {
                    failedAt = GetTickCount();
                }
                hasFailed = true;
                std::lock_guard<std::mutex> lock(mixerMutex);
                mixer.Clear();  // so it doesn't sound later
                aSources.clear();
                continue;
            }
            failedAt = 0;
        }
        for (int i = 0; i < BUFFER_COUNT; i++)
        {
            WAVEHDR& header = output.aHeaders[i];
            if (!(header.dwFlags & WHDR_DONE))
            {
                continue;
            }
            {
                std::lock_guard<std::mutex> lock(mixerMutex);
                if (mixer.IsSilent() && aSources.empty())
                {
                    break;
                }
                mixer.Mix(output.aSamples[i], BUFFER_FRAMES, fMasterVolume);
            }
            MixSources(output.aSamples[i]);
            header.dwFlags &= ~WHDR_DONE;
            if (waveOutWrite(output.hWave, &header, sizeof(WAVEHDR)) != MMSYSERR_NOERROR)
            {
                output.Close();  // the headphones have been unplugged, or something like that
                break;
            }
        }
    }
    output.Close();
    isFinished = true;
}

static bool IsGameInFront()
{ return !RsGlobal.ps || GetForegroundWindow() == RsGlobal.ps->window; }

static void UpdateMasterVolume()
{
    const float game = static_cast<float>(static_cast<uint8_t>(FrontEndMenuManager.m_nPrefsSfxVolume)) / GAME_MAX_VOLUME;
    fMasterVolume = std::clamp(game, 0.0f, 1.0f) * CSound::GetVolume() / 100.0f;
}

bool CSound::Start()
{
    if (isFinishing)
    {
        return false;
    }
    if (!isStarted)
    {
        hEvent = CreateEventA(nullptr, FALSE, FALSE, nullptr);
        if (!hEvent)
        {
            return false;
        }
        isStarted = true;
        std::thread(Run).detach();
    }
    if (hasFailed.exchange(false))
    {
        CModLog::Note("sonidos: no se pudo abrir la salida de audio");
    }
    return true;
}

void CSound::Play(eSound sound, float volume, float pitch)
{
    if (!IsGameInFront())
    {
        return;
    }
    UpdateMasterVolume();
    if (fMasterVolume <= 0.0f || !Start())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mixerMutex);
        mixer.Play(sound, volume, pitch);
    }
    SetEvent(hEvent);
}

int CSound::PlayClip(const ClipPtr& pClip, float volume, bool isLooping, float startAt)
{
    UpdateMasterVolume();
    if (!pClip || !Start())
    {
        return 0;
    }
    int handle = 0;
    {
        std::lock_guard<std::mutex> lock(mixerMutex);
        handle = mixer.PlayClip(pClip, IsGameInFront() ? volume : 0.0f, isLooping, startAt);
    }
    SetEvent(hEvent);
    return handle;
}

void CSound::PlaySource(const std::shared_ptr<CSoundSource>& pSource)
{
    if (!Start())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mixerMutex);
        aSources.push_back(pSource);
    }
    SetEvent(hEvent);
}

void CSound::SetClipVolume(int handle, float left, float right)
{
    UpdateMasterVolume();
    const float level = IsGameInFront() ? 1.0f : 0.0f;
    std::lock_guard<std::mutex> lock(mixerMutex);
    mixer.SetClipVolume(handle, left * level, right * level);
}

void CSound::StopClip(int handle)
{
    std::lock_guard<std::mutex> lock(mixerMutex);
    mixer.StopClip(handle);
}

float CSound::GetClipTime(int handle)
{
    // what is already in the buffers of the sound card hasn't been heard yet
    static constexpr float LATENCY = static_cast<float>(BUFFER_COUNT * BUFFER_FRAMES) / CSoundSynth::RATE;
    std::lock_guard<std::mutex> lock(mixerMutex);
    const float time = mixer.GetClipTime(handle);
    return time < 0.0f ? time : std::max(time - LATENCY, 0.0f);
}

void CSound::Stop(eSound sound)
{
    std::lock_guard<std::mutex> lock(mixerMutex);
    mixer.Stop(sound);
}

void CSound::StopAll()
{
    std::lock_guard<std::mutex> lock(mixerMutex);
    mixer.StopAll();
}

void CSound::Shutdown()
{
    if (!isStarted || isFinishing)
    {
        return;
    }
    isFinishing = true;
    SetEvent(hEvent);
    for (int i = 0; i < 50 && !isFinished; i++)
    {
        Sleep(10);
    }
}

int CSound::GetVolume()
{
    if (nVolume < 0)
    {
        nVolume = std::clamp(CConfigLoader::LoadNumber("chaos-volume", DEFAULT_VOLUME), 0, 100);
    }
    return nVolume;
}

void CSound::SetVolume(int percent)
{
    nVolume = std::clamp(percent, 0, 100);
    CConfigLoader::SaveNumber("chaos-volume", nVolume);
    UpdateMasterVolume();
}
