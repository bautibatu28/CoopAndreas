#include "stdafx.h"
#include "CVenueMusic.h"
#include "CModLog.h"
#include "COwnRadio.h"
#include "CRadioProgram.h"
#include "CSound.h"
#include "CVenues.h"
#include <atomic>
#include <cwctype>
#include <mutex>
#include <thread>

static constexpr uint32_t CHECK_MS = 2000;
static constexpr uint32_t ADS_PAUSE_MS = 60000;  // when there is nothing but advertisements
static constexpr float VOLUME = 0.55f;
static constexpr float FADE_S = 0.7f;
static constexpr int GAME_MAX_VOLUME = 64;

struct SPlaylist
{
    SRadioProgram program;
    uint32_t pauseMs = 0;
    uint64_t signature = 0;  // of the folder
    std::wstring folder;
    std::vector<std::wstring> aFailed;
};

// it runs in the thread of the sounds
class CVenuePlayer : public CSoundSource
{
public:
    explicit CVenuePlayer(std::shared_ptr<const SPlaylist> pPlaylist) : m_pPlaylist(std::move(pPlaylist)), m_reader(m_pPlaylist->program) {}

    bool Mix(int16_t* pStereo, int count, uint32_t untilHeardMs) override;
    void SetVolume(float volume) { m_fWanted = volume; }
    void Finish() { m_bFinishing = true; }

private:
    void Read(int count, uint32_t untilHeardMs);

    std::shared_ptr<const SPlaylist> m_pPlaylist;
    CRadioReader m_reader;
    std::vector<int16_t> m_aBuffer;
    std::atomic<float> m_fWanted = 0.0f;
    std::atomic<bool> m_bFinishing = false;
    float m_fVolume = 0.0f;
    bool m_bFirst = true;
};

void CVenuePlayer::Read(int count, uint32_t untilHeardMs)
{
    static constexpr double MAX_SMOOTH_DRIFT_MS = 120.0;
    static constexpr double MIN_DRIFT_MS = 12.0;
    static constexpr double MAX_SPEED_CHANGE = 0.007;

    const SRadioProgram& program = m_pPlaylist->program;
    const uint32_t duration = program.GetDurationMs();
    const uint32_t position = static_cast<uint32_t>(COwnRadio::GetClockMs(GetTickCount() + untilHeardMs) % (static_cast<uint64_t>(duration) + m_pPlaylist->pauseMs));
    m_aBuffer.assign(count * 2, 0);
    if (position >= duration)
    {
        m_bFirst = true;
        return;
    }
    const double wanted = static_cast<double>(position) * program.rate / 1000.0;
    const double drift = m_bFirst ? 0.0 : remainder(wanted - m_reader.GetPosition(), static_cast<double>(program.frames));
    const double driftMs = drift * 1000.0 / program.rate;
    const double step = static_cast<double>(program.rate) / CSoundSynth::RATE;
    double speed = 1.0;
    if (m_bFirst || fabs(driftMs) > MAX_SMOOTH_DRIFT_MS)
    {
        m_reader.Seek(wanted);
        m_fVolume = 0.0f;  // softly
    }
    else if (fabs(driftMs) > MIN_DRIFT_MS)
    {
        speed += std::clamp(drift / (count * step), -MAX_SPEED_CHANGE, MAX_SPEED_CHANGE);
    }
    m_bFirst = false;
    m_reader.Read(m_aBuffer.data(), count, step * speed);
}

bool CVenuePlayer::Mix(int16_t* pStereo, int count, uint32_t untilHeardMs)
{
    const float target = m_bFinishing ? 0.0f : m_fWanted.load();
    if (m_bFinishing && m_fVolume <= 0.001f)
    {
        return false;
    }
    Read(count, untilHeardMs);
    static constexpr float STEP = 1.0f / (FADE_S * CSoundSynth::RATE);
    for (int i = 0; i < count; i++)
    {
        m_fVolume += std::clamp(target - m_fVolume, -STEP, STEP);
        for (int channel = 0; channel < 2; channel++)
        {
            int16_t& sample = pStereo[i * 2 + channel];
            sample = static_cast<int16_t>(std::clamp(sample + m_aBuffer[i * 2 + channel] * m_fVolume, -32768.0f, 32767.0f));
        }
    }
    return true;
}

// The files

static std::wstring GetFolder(const std::string& name)
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    const std::wstring folder = path;
    const size_t slash = folder.find_last_of(L"\\/");
    return folder.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + L"CoopAndreas\\" + std::wstring(name.begin(), name.end()) + L"\\";
}

static bool HasEnding(const std::wstring& name, const wchar_t* ending)
{ return name.size() > wcslen(ending) && _wcsicmp(name.c_str() + name.size() - wcslen(ending), ending) == 0; }

static std::vector<std::wstring> FindFiles(const std::wstring& folder, uint64_t& signature)
{
    std::vector<std::wstring> aNames;
    signature = 14695981039346656037ull;
    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"*").c_str(), &data);
    if (find == INVALID_HANDLE_VALUE)
    {
        return aNames;
    }
    uint64_t total = 0;
    do
    {
        const std::wstring name = data.cFileName;
        if ((data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) != 0 ||
            (!HasEnding(name, L".mp3") && !HasEnding(name, L".ogg") && !HasEnding(name, L".wav")))
        {
            continue;
        }
        aNames.push_back(name);
        uint64_t hash = data.nFileSizeLow ^ static_cast<uint64_t>(data.ftLastWriteTime.dwLowDateTime) << 32;
        for (wchar_t letter : name)
        {
            hash = (hash ^ letter) * 1099511628211ull;
        }
        total += hash;  // the order of the files doesn't matter
    } while (FindNextFileW(find, &data));
    FindClose(find);
    signature ^= total;
    std::sort(aNames.begin(), aNames.end(), [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });
    return aNames;
}

// one advertisement after each song
static std::vector<std::wstring> GetOrder(const std::wstring& folder, const std::vector<std::wstring>& aNames, bool& hasSongs)
{
    static constexpr wchar_t AD[] = L"propaganda";
    std::vector<std::wstring> aSongs;
    std::vector<std::wstring> aAds;
    for (const std::wstring& name : aNames)
    {
        (_wcsnicmp(name.c_str(), AD, std::size(AD) - 1) == 0 ? aAds : aSongs).push_back(folder + name);
    }
    hasSongs = !aSongs.empty();
    if (!hasSongs)
    {
        return aAds;
    }
    std::vector<std::wstring> aOrder;
    for (size_t i = 0; i < std::max(aSongs.size(), aAds.size()); i++)
    {
        aOrder.push_back(aSongs[i % aSongs.size()]);
        if (!aAds.empty())
        {
            aOrder.push_back(aAds[i % aAds.size()]);
        }
    }
    return aOrder;
}

static std::mutex loadedMutex;
static std::shared_ptr<const SPlaylist> pLoaded;  // the thread leaves it here
static std::atomic<bool> bLoading = false;
static std::shared_ptr<const SPlaylist> pPlaylist;
static std::shared_ptr<CVenuePlayer> pPlayer;

static void Load(std::wstring folder)
{
    auto pNew = std::make_shared<SPlaylist>();
    const std::vector<std::wstring> aNames = FindFiles(folder, pNew->signature);
    bool hasSongs = false;
    pNew->folder = folder;
    if (!pNew->program.Load(GetOrder(folder, aNames, hasSongs), pNew->aFailed))
    {
        pNew->program = SRadioProgram();
    }
    pNew->pauseMs = hasSongs ? 0 : ADS_PAUSE_MS;
    std::lock_guard<std::mutex> lock(loadedMutex);
    pLoaded = pNew;
    bLoading = false;
}

static void StopPlaying()
{
    if (pPlayer)
    {
        pPlayer->Finish();
        pPlayer = nullptr;
    }
}

static void TakeLoaded()
{
    std::shared_ptr<const SPlaylist> pNew;
    {
        std::lock_guard<std::mutex> lock(loadedMutex);
        pNew.swap(pLoaded);
    }
    if (!pNew)
    {
        return;
    }
    StopPlaying();
    pPlaylist = pNew;
    CModLog::Write("Musica de los locales: %u temas, %u segundos, %u no se pueden leer", static_cast<unsigned int>(pNew->program.tracks.size()),
        pNew->program.GetDurationMs() / 1000, static_cast<unsigned int>(pNew->aFailed.size()));
    for (const std::wstring& path : pNew->aFailed)
    {
        CChat::AddMessage("{63e6a0}[Armer\xC3\xAD" "a] {ffffff}No puedo leer " + CUnicode::ConvertUtf16ToUtf8(path.substr(path.find_last_of(L'\\') + 1)));
    }
}

static float GetWantedVolume()
{
    if (FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running || (RsGlobal.ps && GetForegroundWindow() != RsGlobal.ps->window))
    {
        return 0.0f;
    }
    const float game = static_cast<float>(static_cast<uint8_t>(FrontEndMenuManager.m_nPrefsMusicVolume)) / GAME_MAX_VOLUME;
    return std::clamp(game, 0.0f, 1.0f) * VOLUME;
}

void CVenueMusic::Process()
{
    static uint32_t nCheckedAt = 0;
    static bool bWasIn = false;
    TakeLoaded();

    bool isIn = false;
    const std::string name = CVenues::GetMusic(isIn);
    if (name.empty())
    {
        return;
    }
    const uint32_t now = GetTickCount();
    const bool hasCome = isIn && !bWasIn;
    bWasIn = isIn;
    if (!bLoading && (hasCome || (!pPlaylist && nCheckedAt == 0)))
    {
        // somebody may have put another song there
        const std::wstring folder = GetFolder(name);
        uint64_t signature = 0;
        FindFiles(folder, signature);
        if (!pPlaylist || pPlaylist->signature != signature || pPlaylist->folder != folder)
        {
            bLoading = true;
            std::thread(Load, folder).detach();
        }
    }
    const bool hasMusic = pPlaylist && !pPlaylist->program.tracks.empty();
    if (now - nCheckedAt > CHECK_MS)
    {
        nCheckedAt = std::max<uint32_t>(now, 1);
        CVenues::SilenceGame(hasMusic);
    }
    if (!isIn || !hasMusic)
    {
        StopPlaying();
        return;
    }
    if (!pPlayer)
    {
        pPlayer = std::make_shared<CVenuePlayer>(pPlaylist);
        CSound::PlaySource(pPlayer);
    }
    pPlayer->SetVolume(GetWantedVolume());
}
