#include "stdafx.h"
#include "CSoundWatch.h"
#include "CModLog.h"
#include <CAEAudioHardware.h>
#include <CAESound.h>
#include <map>
#include <tuple>

static constexpr int SOUND_COUNT = 300;
static constexpr int TOO_MANY = 260;
static constexpr int REPEATED = 10;       // the same one of the same thing
static constexpr int SAME_KIND = 24;      // the same one, no matter who makes it
static constexpr int MAX_DROPS = 10;
static constexpr uint32_t LOOK_MS = 1000;
static constexpr uint32_t WAIT_MS = 3000;
static constexpr uint32_t PAUSE_MS = 20000;  // between two notes
static constexpr short STATE_STOP = 1;       // the game ends it and tells whoever has asked for it

static_assert(sizeof(CAESound) == 0x74 && offsetof(CAESound, m_nIsUsed) == 0x58 && offsetof(CAESound, m_nPlayingState) == 0x68, "the sounds of the game");

static CAESound* GetSounds()
{ return reinterpret_cast<CAESound*>(0xB62CB0 + 4); }  // AESoundManager

static int CountSounds()
{
    int count = 0;
    for (int i = 0; i < SOUND_COUNT; i++)
    {
        count += GetSounds()[i].m_nIsUsed != 0;
    }
    return count;
}

static int CountWaitingBanks()
{
    const CAEMP3BankLoader* pLoader = AEAudioHardware.m_pMP3BankLoader;
    int count = 0;
    for (int i = 0; pLoader && i < static_cast<int>(std::size(pLoader->m_aBankSlotBankAssignment)); i++)
    {
        count += pLoader->m_aBankSlotBankAssignment[i].m_dwState != 0;
    }
    return count;
}

static float GetEffectsVolume()
{ return AEAudioHardware.m_fEffectMasterScalingFactor * AEAudioHardware.m_fEffectsFaderScalingFactor * AEAudioHardware.m_fNonStreamFaderScalingFactor; }

using Group = std::tuple<uintptr_t, unsigned int, int, int>;  // what makes it, the event, the slot of the bank and the sound

static std::map<Group, std::vector<int>> GetGroups()
{
    std::map<Group, std::vector<int>> groups;
    for (int i = 0; i < SOUND_COUNT; i++)
    {
        const CAESound& sound = GetSounds()[i];
        if (sound.m_nIsUsed != 0)
        {
            groups[{reinterpret_cast<uintptr_t>(sound.m_pBaseAudio), sound.m_nEvent, sound.m_nBankSlotId, sound.m_nSoundIdInSlot}].push_back(i);
        }
    }
    return groups;
}

static void WriteState(const char* why)
{
    CModLog::Write("Sonidos (%s): %d de %d en uso, bancos esperando %d, canales libres %d de %d, volumen %.2f x %.2f x %.2f, radio %.2f x %.2f, camara %.2f",
        why, CountSounds(), SOUND_COUNT, CountWaitingBanks(), AEAudioHardware.m_wNumAvailableChannels, AEAudioHardware.m_nNumChannels,
        AEAudioHardware.m_fEffectMasterScalingFactor, AEAudioHardware.m_fEffectsFaderScalingFactor,
        AEAudioHardware.m_fNonStreamFaderScalingFactor, AEAudioHardware.m_fMusicMasterScalingFactor,
        AEAudioHardware.m_fMusicFaderScalingFactor, TheCamera.m_fEffectsFaderScalingFactor);

    // who has got most of them
    std::map<std::tuple<uintptr_t, unsigned int, int, int>, int> kinds;
    for (int i = 0; i < SOUND_COUNT; i++)
    {
        const CAESound& sound = GetSounds()[i];
        if (sound.m_nIsUsed != 0)
        {
            const uintptr_t kind = sound.m_pBaseAudio ? *reinterpret_cast<uintptr_t*>(sound.m_pBaseAudio) : 0;  // its class
            kinds[{kind, sound.m_nEvent, sound.m_nBankSlotId, sound.m_nSoundIdInSlot}]++;
        }
    }
    std::vector<std::pair<int, std::tuple<uintptr_t, unsigned int, int, int>>> order;
    for (const auto& [kind, count] : kinds)
    {
        order.push_back({count, kind});
    }
    std::sort(order.rbegin(), order.rend());
    for (size_t i = 0; i < order.size() && i < 6; i++)
    {
        const auto& [kind, event, slot, sound] = order[i].second;
        CModLog::Write("  %d de clase %X, evento %u, banco %d, sonido %d", order[i].first, static_cast<unsigned int>(kind), event, slot, sound);
    }
}

// When it rains the game plays a drop on each vehicle every three frames, for one player with a few cars around at 30 frames per
// second. Here there are many more of both, so the drops took the 300 places and nothing else was heard
static CAESound* __fastcall RequestDrop(void* pManager, SKIP_EDX, CAESound* pSound)
{
    int drops = 0;
    for (int i = 0; i < SOUND_COUNT; i++)
    {
        drops += GetSounds()[i].m_nIsUsed != 0 && GetSounds()[i].m_nEvent == AE_RAIN_COLLISION;
    }
    return drops < MAX_DROPS ? plugin::CallMethodAndReturn<CAESound*, 0x4EFB10, void*, CAESound*>(pManager, pSound) : nullptr;
}

void CSoundWatch::InjectHooks()
{ patch::RedirectCall(0x4F939D, RequestDrop); }  // CAEVehicleAudioEntity::ProcessRainOnVehicle

static int StopKinds()
{
    std::map<std::tuple<unsigned int, int, int>, int> kinds;
    int stopped = 0;
    for (int i = 0; i < SOUND_COUNT; i++)
    {
        CAESound& sound = GetSounds()[i];
        if (sound.m_nIsUsed != 0 && ++kinds[{sound.m_nEvent, sound.m_nBankSlotId, sound.m_nSoundIdInSlot}] > SAME_KIND)
        {
            sound.m_nPlayingState = STATE_STOP;
            stopped++;
        }
    }
    return stopped;
}

static int StopRepeated(size_t most)
{
    int stopped = 0;
    for (const auto& [group, sounds] : GetGroups())
    {
        for (size_t i = 0; sounds.size() > most && i < sounds.size(); i++)
        {
            GetSounds()[sounds[i]].m_nPlayingState = STATE_STOP;
            stopped++;
        }
    }
    return stopped;
}

void CSoundWatch::Process()
{
    static uint32_t nLookedAt = 0;
    static uint32_t nBadSince = 0;
    static uint32_t nWrittenAt = 0;
    const uint32_t now = GetTickCount();
    if (now - nLookedAt < LOOK_MS)
    {
        return;
    }
    nLookedAt = now;
    const bool isCalm = !FrontEndMenuManager.m_bMenuActive && !CCutsceneMgr::ms_running && CDraw::FadeValue == 0;
    const bool isFull = CountSounds() >= TOO_MANY;
    const bool isStuck = CountWaitingBanks() >= 25;
    const bool isMute = GetEffectsVolume() < 0.02f && AEAudioHardware.m_fEffectMasterScalingFactor > 0.02f;
    if (!isCalm || (!isFull && !isStuck && !isMute))
    {
        nBadSince = 0;
        return;
    }
    if (nBadSince == 0)
    {
        nBadSince = std::max<uint32_t>(now, 1);
    }
    if (now - nBadSince < WAIT_MS)
    {
        return;
    }
    if (now - nWrittenAt > PAUSE_MS)
    {
        nWrittenAt = now;
        WriteState(isFull ? "no entran mas" : isStuck ? "no se cargan" : "sin volumen");
    }
    if (isFull)
    {
        const int stopped = StopRepeated(REPEATED);
        CModLog::Write("Sonidos: saque %d repetidos y %d iguales", stopped, StopKinds());
    }
    nBadSince = 0;
}

bool CSoundWatch::HandleChatMessage(const std::wstring& text)
{
    if (text != L"/sonido")
    {
        return false;
    }
    WriteState("lo pidio el jugador");
    const int stopped = StopRepeated(3) + StopKinds();
    for (int i = 0; i < SOUND_COUNT && CountSounds() >= TOO_MANY; i++)
    {
        GetSounds()[i].m_nPlayingState = STATE_STOP;
    }
    CChat::AddMessage("{63c7e8}[Sonido] {ffffff}Anotado en CoopAndreas_log.txt. Repetidos que saqu\xC3\xA9: %d", stopped);
    return true;
}
