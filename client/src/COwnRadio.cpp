#include "stdafx.h"
#include "COwnRadio.h"
#include "CModLog.h"
#include "CRadioPlayer.h"
#include "CServerTime.h"
#include "game_sa/RadioEngine.h"
#include <algorithm>
#include <cwctype>
#include <map>

SRadioProgram COwnRadio::ms_program;
std::vector<std::wstring> COwnRadio::ms_aFailed;
std::wstring COwnRadio::ms_nameFromFile;
std::string COwnRadio::ms_chatName;

static constexpr int MAX_START_LATENCY_MS = 1500;
static constexpr const char* PREFIX = "{63e6a0}[Radio] {ffffff}";

static std::wstring GetFolder()
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    std::wstring folder = path;
    size_t slash = folder.find_last_of(L'\\');
    return folder.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + L"CoopAndreas\\radio\\";
}

static std::wstring GetFileName(const std::wstring& path)
{ return path.substr(path.find_last_of(L'\\') + 1); }

static std::wstring GetLowerExtension(const std::wstring& path)
{
    size_t dot = path.find_last_of(L'.');
    std::wstring extension = dot == std::wstring::npos ? L"" : path.substr(dot);
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    return extension;
}

// the letters with accents have other numbers in the font of the game, and some signs are another thing there
static std::string GetGameText(const std::wstring& text)
{
    static constexpr const wchar_t* LETTERS =  // from 0x80
        L"\u00C0\u00C1\u00C2\u00C4\u00C6\u00C7\u00C8\u00C9\u00CA\u00CB\u00CC\u00CD\u00CE\u00CF\u00D2\u00D3"
        L"\u00D4\u00D6\u00D9\u00DA\u00DB\u00DC\u00DF\u00E0\u00E1\u00E2\u00E4\u00E6\u00E7\u00E8\u00E9\u00EA"
        L"\u00EB\u00EC\u00ED\u00EE\u00EF\u00F2\u00F3\u00F4\u00F6\u00F9\u00FA\u00FB\u00FC\u00D1\u00F1\u00BF";
    static constexpr const wchar_t* SIGNS_FROM = L"_[]\u00A1\u00E3\u00F5\u00C3\u00D5";
    static constexpr const char* SIGNS_TO = " ()^aoAO";

    std::string result;
    for (wchar_t letter : text)
    {
        if (letter == 0)
        {
            continue;
        }
        if (const wchar_t* pLetter = wcschr(LETTERS, letter))
        {
            result += static_cast<char>(0x80 + (pLetter - LETTERS));
        }
        else if (const wchar_t* pSign = wcschr(SIGNS_FROM, letter))
        {
            result += SIGNS_TO[pSign - SIGNS_FROM];
        }
        else if (letter >= 0x20 && letter < 0x7F && !wcschr(L"~^{}|`\\@", letter))  // ~ is a colour
        {
            result += static_cast<char>(letter);
        }
    }
    return result;
}

static std::string GetChatText(std::wstring text)
{
    std::replace(text.begin(), text.end(), L'_', L' ');
    text.erase(std::remove_if(text.begin(), text.end(), [](wchar_t letter) { return letter < 0x20 || letter == L'{' || letter == L'}'; }),
        text.end());
    return CUnicode::ConvertUtf16ToUtf8(text);
}

// The first line of nombre.txt. If there are several audio files, none of them can give the name to the station
static std::wstring ReadName(const std::wstring& path)
{
    FILE* pFile = _wfopen(path.c_str(), L"rb");
    if (!pFile)
    {
        return L"";
    }
    char buffer[200];
    std::string line(buffer, fread(buffer, 1, sizeof(buffer), pFile));
    fclose(pFile);

    if (line.compare(0, 3, "\xEF\xBB\xBF") == 0)
    {
        line.erase(0, 3);
    }
    line = line.substr(0, line.find_first_of("\r\n"));

    std::wstring name;
    if (utf8::is_valid(line.begin(), line.end()))
    {
        name = CUnicode::ConvertUtf8ToUtf16(line);
    }
    else
    {
        for (char letter : line)  // the old format of the notepad
        {
            name += static_cast<wchar_t>(static_cast<unsigned char>(letter));
        }
    }
    name.erase(0, name.find_first_not_of(L" \t"));
    name.erase(name.find_last_not_of(L" \t") + 1);
    return name;
}

static std::string FormatTime(uint32_t ms)
{
    uint32_t seconds = ms / 1000;
    char text[32];
    if (seconds >= 3600)
    {
        snprintf(text, sizeof(text), "%u:%02u:%02u", seconds / 3600, seconds / 60 % 60, seconds % 60);
    }
    else
    {
        snprintf(text, sizeof(text), "%u:%02u", seconds / 60, seconds % 60);
    }
    return text;
}

static void Say(const std::string& text)
{ CChat::AddMessage(PREFIX + text); }

// What the game reads the sound from. The functions are called by the number, so their order is the same as in
// CAEStreamingDecoder. All of them are called from the audio thread
class COwnRadioDecoder
{
public:
    COwnRadioDecoder() : m_player(COwnRadio::GetProgram()) {}

    virtual bool Initialise() { return true; }
    virtual unsigned int FillBuffer(void* pBuffer, unsigned int size);

    // The game doesn't have to know that it is so long, it would only confuse it. These numbers are always valid
    virtual long GetStreamLengthMs() { return 30000; }
    virtual long GetStreamPlayTimeMs() { return 20000; }
    virtual void SetCursor(unsigned long) {}  // the clock says where it is
    virtual int GetSampleRate() { return static_cast<int>(COwnRadio::GetProgram().rate); }
    virtual ~COwnRadioDecoder() {}
    virtual int GetStreamID() { return COwnRadio::TRACK_ID; }

private:
    CRadioPlayer m_player;
    int m_nFillCount = 0;
};

unsigned int COwnRadioDecoder::FillBuffer(void* pBuffer, unsigned int size)
{
    static constexpr double MAX_BELIEVABLE_ERROR_MS = 1500.0;

    int count = static_cast<int>(size / 4);
    bool isFirst = m_nFillCount == 0;
    int untilHeard = isFirst ? COwnRadio::GetStartLatency() : RadioEngine::GetTimeUntilNextBuffer();
    if (untilHeard < 0)
    {
        untilHeard = 0;
    }
    double position = COwnRadio::GetPositionMs(GetTickCount() + untilHeard);
    double drift = m_player.Fill(static_cast<int16_t*>(pBuffer), count, position, isFirst);

    // it is known only now when it has really started
    if (m_nFillCount == 1 && fabs(drift) < MAX_BELIEVABLE_ERROR_MS)
    {
        COwnRadio::CorrectStartLatency(drift);
    }
    m_nFillCount++;
    return size;
}

void COwnRadio::CorrectStartLatency(double errorMs)
{ ms_nStartLatency = std::clamp(ms_nStartLatency + static_cast<int>(errorMs), 0, MAX_START_LATENCY_MS); }

uint64_t COwnRadio::GetClockMs(uint32_t tick)
{ return static_cast<uint64_t>(tick + static_cast<uint32_t>(ms_nServerTimeOffset.load())) + ms_nBase; }

double COwnRadio::GetPositionMs(uint32_t tick)
{ return static_cast<double>(GetClockMs(tick) % ms_program.GetDurationMs()); }

// The game

static void* __fastcall CAEUserRadioTrackManager__LoadUserTrack_Hook(void* This, SKIP_EDX, int track)
{
    if (track == COwnRadio::TRACK_ID && COwnRadio::IsAvailable())
    {
        return new COwnRadioDecoder();
    }
    return plugin::CallMethodAndReturn<void*, 0x4F35F0, void*, int>(This, track);
}

static int __fastcall CAEUserRadioTrackManager__SelectUserTrackIndex_First_Hook(void* This, SKIP_EDX)
{ return COwnRadio::IsAvailable() ? COwnRadio::TRACK_ID : plugin::CallMethodAndReturn<int, 0x4F3250, void*>(This); }

// there is nothing after it, it never ends
static int __fastcall CAEUserRadioTrackManager__SelectUserTrackIndex_Next_Hook(void* This, SKIP_EDX)
{ return COwnRadio::IsAvailable() ? -1 : plugin::CallMethodAndReturn<int, 0x4F3250, void*>(This); }

static char* __fastcall CAERadioTrackManager__GetRadioStationName_Hook(void* This, SKIP_EDX, int8_t station)
{
    if (station == RadioShared::STATION_USER_TRACKS && COwnRadio::IsAvailable())
    {
        return COwnRadio::GetStationName();
    }
    return plugin::CallMethodAndReturn<char*, 0x4E9E10, void*, int>(This, station);
}

// The game looks for the beat of the music in the file of the track, and doesn't check if there is such a track. It does it in
// every frame if the frame limiter is off
static void* __fastcall CAEMP3TrackLoader__GetTrackInfo_Hook(void* This, SKIP_EDX, int track)
{
    static constexpr uint32_t TRACK_INFO_SIZE = 0x1F84;

    void* pInfo = plugin::CallMethodAndReturn<void*, 0x4E0A70, void*, int>(This, track);
    if (!pInfo)
    {
        pInfo = plugin::CallAndReturn<void*, 0x82119A, uint32_t>(TRACK_INFO_SIZE);  // the game frees it
        memset(pInfo, 0xFF, TRACK_INFO_SIZE);  // without beats
    }
    return pInfo;
}

void COwnRadio::Init()
{
    patch::RedirectCall(0x4D8FE6, CAEMP3TrackLoader__GetTrackInfo_Hook);
    for (uintptr_t address : {0x4F1365, 0x4F13FF})
    {
        patch::RedirectCall(address, CAEUserRadioTrackManager__LoadUserTrack_Hook);
    }
    patch::RedirectCall(0x4EBC65, CAEUserRadioTrackManager__SelectUserTrackIndex_First_Hook);
    for (uintptr_t address : {0x4EA696, 0x4EA99B, 0x4EAADD, 0x4EAAFB, 0x4EAF62, 0x4EBBBC, 0x4EBC40, 0x4EBC88})
    {
        patch::RedirectCall(address, CAEUserRadioTrackManager__SelectUserTrackIndex_Next_Hook);
    }
    patch::RedirectCall(0x4E9EF3, CAERadioTrackManager__GetRadioStationName_Hook);
    patch::RedirectJump(0x507005, CAERadioTrackManager__GetRadioStationName_Hook);  // CAudioEngine::GetRadioStationName

    // before the first connection. It is somewhere in the middle already, as if it had always been on the air
    FILETIME time;
    GetSystemTimeAsFileTime(&time);
    uint64_t now = (static_cast<uint64_t>(time.dwHighDateTime) << 32 | time.dwLowDateTime) / 10000;
    ms_nBase = static_cast<uint32_t>(now) - GetTickCount();

    StartLoading(false);
}

void COwnRadio::StartLoading(bool isAsked)
{
    ms_bAsked = isAsked;
    ms_eState = STATE_LOADING;
    HANDLE thread = CreateThread(nullptr, 0, LoadThread, nullptr, 0, nullptr);
    if (thread)
    {
        CloseHandle(thread);
    }
    else
    {
        ms_eState = STATE_EMPTY;
    }
}

unsigned long __stdcall COwnRadio::LoadThread(void*)
{
    Load();
    return 0;
}

void COwnRadio::Load()
{
    std::wstring folder = GetFolder();
    std::vector<std::wstring> aPaths;
    ms_aFailed.clear();
    ms_nameFromFile = ReadName(folder + L"nombre.txt");

    WIN32_FIND_DATAW data;
    HANDLE find = FindFirstFileW((folder + L"*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            std::wstring path = folder + data.cFileName;
            std::wstring extension = GetLowerExtension(path);
            if ((data.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_HIDDEN)) != 0 || extension == L".txt" ||
                extension == L".ini")
            {
                continue;
            }
            if (extension == L".mp3" || extension == L".ogg" || extension == L".wav")
            {
                aPaths.push_back(path);
            }
            else
            {
                ms_aFailed.push_back(path);
            }
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }

    // the same order for everybody
    std::sort(aPaths.begin(), aPaths.end(),
        [](const std::wstring& a, const std::wstring& b) { return _wcsicmp(a.c_str(), b.c_str()) < 0; });

    if (!ms_program.Load(aPaths, ms_aFailed))
    {
        ms_program = SRadioProgram();
    }
    ms_eState = STATE_LOADED;
}

// asks the game to start the station again, from where it has to be now
void COwnRadio::RestartIfPlaying()
{
    RadioEngine::SManager& manager = RadioEngine::GetManager();
    if (manager.mode == RadioEngine::MODE_PLAYING && !manager.startRequested &&
        manager.active.station == RadioShared::STATION_USER_TRACKS)
    {
        manager.requested = manager.active;
        manager.mode = RadioEngine::MODE_STOPPING;
        manager.startRequested = true;
    }
}

void COwnRadio::Process()
{
    // the clock of the server is measured again and again, and each time it is a bit different
    double offset = CServerTime::m_serverTimeOffset;
    if (fabs(offset - ms_fServerTimeOffset) > 150.0)
    {
        ms_fServerTimeOffset = offset;
    }
    ms_fServerTimeOffset += (offset - ms_fServerTimeOffset) * 0.01;
    ms_nServerTimeOffset = static_cast<int32_t>(lround(ms_fServerTimeOffset));

    if (ms_eState == STATE_LOADED)
    {
        for (const std::wstring& path : ms_aFailed)
        {
            std::string name = CUnicode::ConvertUtf16ToUtf8(GetFileName(path));
            Say("No puedo leer " + name + ". Tiene que ser mp3, ogg o wav");
            CModLog::Write("Radio propia: no se puede leer un archivo de CoopAndreas\\radio");
        }

        if (ms_program.tracks.empty())
        {
            ms_eState = STATE_EMPTY;
            if (ms_bAsked)
            {
                Say("Todavia no hay nada. Pone un mp3 en la carpeta CoopAndreas\\radio y escribi /radio de nuevo");
            }
        }
        else
        {
            std::wstring name = ms_nameFromFile;
            if (name.empty() && ms_program.tracks.size() == 1)
            {
                name = GetFileName(ms_program.tracks[0].path);
                name = name.substr(0, name.find_last_of(L'.'));
            }
            name = name.substr(0, sizeof(ms_szName) - 1);
            if (GetGameText(name).find_first_not_of(' ') == std::string::npos)
            {
                name = L"Radio propia";
            }
            snprintf(ms_szName, sizeof(ms_szName), "%s", GetGameText(name).c_str());
            ms_chatName = GetChatText(name);

            ms_eState = STATE_READY;
            ms_bAnnounce = true;
            CModLog::Write("Radio propia: %s, dura %s", ms_chatName.c_str(), FormatTime(ms_program.GetDurationMs()).c_str());
            if (ms_bAsked)
            {
                Say("Lista: " + ms_chatName + ", dura " + FormatTime(ms_program.GetDurationMs()) +
                    ". Esta despues de WCTR");
            }
        }
    }

    if (!IsAvailable())
    {
        return;
    }

    // the game thinks that this station is off if there are no user tracks
    auto& userTrackCount = *reinterpret_cast<uint16_t*>(0xB6B976);
    if (userTrackCount == 0)
    {
        userTrackCount = 1;
    }

    if (CNetwork::m_bAuthenticated != ms_bWasConnected)
    {
        ms_bWasConnected = CNetwork::m_bAuthenticated;
        ms_bAnnounce = true;
    }
    if (ms_bAnnounce && CNetwork::m_bAuthenticated)
    {
        ms_bAnnounce = false;
        Packets::Radio::OwnRadioFile packet{};
        packet.fingerprint = ms_program.fingerprint;
        GetPacketFactory().Send(packet);
    }
}

void COwnRadio::HandlePacket(const Packets::Radio::OwnRadioClock& packet)
{
    if (ms_nBase != packet.base)
    {
        ms_nBase = packet.base;
        RestartIfPlaying();
    }
}

void COwnRadio::HandlePacket(const Packets::Radio::OwnRadioFile& packet)
{
    static std::map<uint32_t, uint32_t> aKnown;  // player -> fingerprint, not to repeat it

    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(packet.senderPlayerid);
    if (!pNetworkPlayer || ms_eState == STATE_LOADING || ms_eState == STATE_LOADED)
    {
        return;
    }
    uint32_t& known = aKnown[packet.senderPlayerid.value.value()];
    uint32_t own = IsAvailable() ? ms_program.fingerprint : 0;
    if (packet.fingerprint == own || known == packet.fingerprint)
    {
        return;
    }
    known = packet.fingerprint;
    Say(own == 0 ? pNetworkPlayer->GetName() + " tiene la radio propia. Para escucharla pone el mismo archivo en CoopAndreas\\radio"
                 : pNetworkPlayer->GetName() + " tiene otro archivo de radio, no van a escuchar lo mismo");
}

void COwnRadio::TellThatFileIsMissing()
{ Say("Estan escuchando la radio propia, pero vos no tenes el archivo en CoopAndreas\\radio"); }

void COwnRadio::JumpTo(uint32_t positionMs)
{
    uint32_t duration = ms_program.GetDurationMs();
    uint32_t current = static_cast<uint32_t>(GetPositionMs(GetTickCount()));
    ms_nBase = ms_nBase + (positionMs % duration + duration - current) % duration;
    RestartIfPlaying();

    if (CNetwork::m_bAuthenticated)
    {
        Packets::Radio::OwnRadioClock packet{};
        packet.base = ms_nBase;
        GetPacketFactory().Send(packet);
    }
}

// 35 - minutes, 35:20, 1:35:20
static bool ParseTime(const std::wstring& text, uint32_t& ms)
{
    unsigned int parts[3]{};
    wchar_t rest = 0;
    int count = swscanf(text.c_str(), L"%u:%u:%u%c", &parts[0], &parts[1], &parts[2], &rest);
    if (count < 1 || count > 3 || text.find_first_not_of(L"0123456789:") != std::wstring::npos)
    {
        return false;
    }
    uint32_t seconds = count == 1 ? parts[0] * 60 : (count == 2 ? parts[0] * 60 + parts[1]
                                                               : parts[0] * 3600 + parts[1] * 60 + parts[2]);
    ms = seconds * 1000;
    return seconds < 1000 * 3600;
}

bool COwnRadio::HandleChatMessage(const std::wstring& text)
{
    static const std::wstring COMMAND = L"/radio";
    if (_wcsnicmp(text.c_str(), COMMAND.c_str(), COMMAND.size()) != 0 ||
        (text.size() > COMMAND.size() && text[COMMAND.size()] != L' '))
    {
        return false;
    }
    std::wstring argument = text.substr(COMMAND.size());
    argument.erase(0, argument.find_first_not_of(L' '));
    argument.erase(argument.find_last_not_of(L' ') + 1);

    if (ms_eState == STATE_LOADING || ms_eState == STATE_LOADED)
    {
        ms_bAsked = true;
        Say("Estoy leyendo el archivo, espera un poco");
        return true;
    }
    if (ms_eState == STATE_EMPTY)
    {
        StartLoading(true);
        return true;
    }

    uint32_t duration = ms_program.GetDurationMs();
    if (!argument.empty())
    {
        uint32_t position = 0;
        if (CNetwork::m_bAuthenticated && !CLocalPlayer::m_bIsHost)
        {
            Say("Eso lo cambia el anfitrion");
        }
        else if (!ParseTime(argument, position))
        {
            Say("Escribilo asi: /radio 35:20");
        }
        else if (position >= duration)
        {
            Say("Dura " + FormatTime(duration) + ", no llega hasta ahi");
        }
        else
        {
            JumpTo(position);
            Say("Va desde " + FormatTime(position) + " para todos");
        }
        return true;
    }

    uint32_t position = static_cast<uint32_t>(GetPositionMs(GetTickCount()));
    Say(ms_chatName + ": va por " + FormatTime(position) + " de " + FormatTime(duration));
    return true;
}
