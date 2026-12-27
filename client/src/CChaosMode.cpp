#include "stdafx.h"
#include "CChaosMode.h"
#include "CModLog.h"
#include "CScriptGuard.h"
#include "CServerTime.h"

using namespace ChaosShared;

static constexpr uint32_t DEFAULT_INTERVAL_MS = 45000;
static constexpr uint32_t MIN_INTERVAL_MS = 20000;
static constexpr uint32_t MAX_INTERVAL_MS = 600000;
static constexpr uint32_t VOTE_DURATION_MS = 15000;
static constexpr uint32_t FIRST_VOTE_DELAY_MS = 5000;
static constexpr uint32_t RESEND_MS = 1000;
static constexpr uint32_t INSTANT_LIFETIME_MS = 5000;  // its name is shown for so long
static constexpr uint32_t HIGHLIGHT_MS = 3500;
static constexpr size_t HISTORY_SIZE = 25;

CChaosMode::State CChaosMode::ms_state;
std::vector<SChaosRun> CChaosMode::ms_aRuns;
std::map<uint32_t, int> CChaosMode::ms_votes;
std::vector<int> CChaosMode::ms_aHistory;

// the clocks aren't exactly the same, so it may be a bit in the future
static uint32_t GetElapsed(uint32_t startedAt)
{
    int32_t elapsed = static_cast<int32_t>(g_serverTime - startedAt);
    return elapsed > 0 ? static_cast<uint32_t>(elapsed) : 0;
}

static bool IsTimeFor(uint32_t time)
{ return static_cast<int32_t>(g_serverTime - time) >= 0; }

static uint32_t GetTimeLeft(uint32_t time)
{ return IsTimeFor(time) ? 0 : time - g_serverTime; }

static uint32_t GetLifetime(const SChaosEffect& effect)
{ return effect.durationMs != 0 ? effect.durationMs : INSTANT_LIFETIME_MS; }

static std::string GetPlainName(const SChaosEffect& effect)
{
    std::string name;
    for (const wchar_t* p = effect.name; *p; p++)
    {
        name += *p < 0x80 ? static_cast<char>(*p) : '?';
    }
    return name;
}

bool CChaosMode::IsPaused()
{
    return CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running || CCutsceneMgr::ms_cutsceneProcessing ||
           !FindPlayerPed(0);
}

// The effects of this player

void CChaosMode::Run(SChaosRun& run, SChaosEffect::Function function, const char* what)
{
    static SChaosRun* pRun;
    static SChaosEffect::Function pFunction;
    if (!function)
    {
        return;
    }
    pRun = &run;
    pFunction = function;
    if (!CScriptGuard::Try([] { pFunction(*pRun); }))
    {
        run.isBroken = true;
        CModLog::Write("Caos: el efecto %d fallo (%s), lo salteo", run.id, what);
    }
}

void CChaosMode::FinishAll()
{
    while (!ms_aRuns.empty())
    {
        SChaosRun run = ms_aRuns.back();
        ms_aRuns.pop_back();
        Run(run, CChaosEffects::Find(run.id)->pEnd, "al terminar");
    }
}

void CChaosMode::ProcessEffects()
{
    if (!ms_state.enabled || IsPaused())
    {
        FinishAll();
        return;
    }

    for (size_t i = 0; i < ms_aRuns.size();)
    {
        SChaosRun& run = ms_aRuns[i];
        const SChaosEffect& effect = *CChaosEffects::Find(run.id);
        run.elapsed = GetElapsed(run.startedAt);

        bool isInState = std::any_of(ms_state.active, ms_state.active + ms_state.activeCount,
            [&](const State::SActiveEffect& active) { return active.effect == run.id && active.startedAt == run.startedAt; });
        if (!isInState || run.elapsed >= GetLifetime(effect))
        {
            SChaosRun finished = run;
            ms_aRuns.erase(ms_aRuns.begin() + i);
            Run(finished, effect.pEnd, "al terminar");
            CModLog::Note("caos: termino el efecto %d", finished.id);
            continue;
        }
        i++;
    }

    for (int i = 0; i < ms_state.activeCount; i++)
    {
        const State::SActiveEffect& active = ms_state.active[i];
        const SChaosEffect* pEffect = CChaosEffects::Find(active.effect);
        uint32_t elapsed = GetElapsed(active.startedAt);
        bool isRunning = std::any_of(ms_aRuns.begin(), ms_aRuns.end(),
            [&](const SChaosRun& run) { return run.id == active.effect && run.startedAt == active.startedAt; });
        if (!pEffect || isRunning || elapsed >= GetLifetime(*pEffect))
        {
            continue;
        }

        SChaosRun run;
        run.id = active.effect;
        run.seed = active.seed;
        run.startedAt = active.startedAt;
        run.elapsed = elapsed;
        CModLog::Write("Caos: %s (%d)", GetPlainName(*pEffect).c_str(), run.id);
        Run(run, pEffect->pBegin, "al empezar");
        ms_aRuns.push_back(run);
    }

    for (SChaosRun& run : ms_aRuns)
    {
        if (!run.isBroken)
        {
            Run(run, CChaosEffects::Find(run.id)->pProcess, "en el medio");
        }
    }
}

// The host

bool CChaosMode::IsAvailable(int id, bool ignoreHistory)
{
    const SChaosEffect* pEffect = CChaosEffects::Find(id);
    if (!pEffect || (ms_state.mild && pEffect->isDeadly) ||
        (!ignoreHistory && std::find(ms_aHistory.begin(), ms_aHistory.end(), id) != ms_aHistory.end()))
    {
        return false;
    }
    for (int i = 0; i < ms_state.activeCount; i++)
    {
        const SChaosEffect* pActive = CChaosEffects::Find(ms_state.active[i].effect);
        if (ms_state.active[i].effect == id ||
            (pActive && pActive->group != CHAOS_GROUP_NONE && pActive->group == pEffect->group))
        {
            return false;
        }
    }
    return !pEffect->pCanStart || pEffect->pCanStart();
}

std::vector<int> CChaosMode::GetAvailable(bool ignoreHistory)
{
    std::vector<int> aIds;
    int count = 0;
    const SChaosEffect* pEffects = CChaosEffects::GetAll(count);
    for (int i = 0; i < count; i++)
    {
        if (IsAvailable(pEffects[i].id, ignoreHistory))
        {
            aIds.push_back(pEffects[i].id);
        }
    }
    return aIds;
}

bool CChaosMode::StartVote()
{
    std::vector<int> aIds = GetAvailable(false);
    if (aIds.size() < OPTION_COUNT)
    {
        ms_aHistory.clear();
        aIds = GetAvailable(true);
        if (aIds.size() < OPTION_COUNT)
        {
            return false;
        }
    }
    for (int i = 0; i < OPTION_COUNT; i++)
    {
        size_t index = rand() % aIds.size();
        ms_state.options[i] = aIds[index];
        aIds.erase(aIds.begin() + index);
    }
    ms_votes.clear();
    CountVotes();
    ms_state.voting = true;
    ms_state.voteEndsAt = g_serverTime + VOTE_DURATION_MS;
    ms_bChanged = true;
    return true;
}

// nobody is asked, it is a surprise
bool CChaosMode::StartRandom()
{
    std::vector<int> aIds = GetAvailable(false);
    if (aIds.empty())
    {
        ms_aHistory.clear();
        aIds = GetAvailable(true);
        if (aIds.empty())
        {
            return false;
        }
    }
    Start(aIds[rand() % aIds.size()]);
    ms_state.nextVoteAt = g_serverTime + ms_state.intervalMs;
    ms_bChanged = true;
    return true;
}

void CChaosMode::CountVotes()
{
    std::fill(std::begin(ms_state.votes), std::end(ms_state.votes), 0);
    for (const auto& vote : ms_votes)
    {
        int& count = ms_state.votes[vote.second];
        count = std::min(count + 1, MAX_VOTES);
    }
}

uint32_t CChaosMode::GetPause()
{ return ms_state.intervalMs - (ms_bVoteMode ? VOTE_DURATION_MS : 0); }

void CChaosMode::FinishVote()
{
    ms_state.voting = false;
    ms_state.nextVoteAt = g_serverTime + GetPause();
    ms_bChanged = true;

    // something may have changed since they were chosen
    std::vector<int> aWinners;
    int best = -1;
    for (int i = 0; i < OPTION_COUNT; i++)
    {
        if (!IsAvailable(ms_state.options[i], true) || ms_state.votes[i] < best)
        {
            continue;
        }
        if (ms_state.votes[i] > best)
        {
            best = ms_state.votes[i];
            aWinners.clear();
        }
        aWinners.push_back(ms_state.options[i]);
    }
    if (!aWinners.empty())
    {
        Start(aWinners[rand() % aWinners.size()]);
    }
}

void CChaosMode::AddActive(int id)
{
    if (ms_state.activeCount >= MAX_ACTIVE_EFFECTS)
    {
        return;
    }
    State::SActiveEffect& active = ms_state.active[ms_state.activeCount++];
    active.effect = id;
    active.seed = (static_cast<uint32_t>(rand()) << 16) ^ static_cast<uint32_t>(rand()) ^ GetTickCount();
    active.startedAt = g_serverTime;

    ms_aHistory.push_back(id);
    if (ms_aHistory.size() > HISTORY_SIZE)
    {
        ms_aHistory.erase(ms_aHistory.begin());
    }
    ms_bChanged = true;
}

void CChaosMode::Start(int id)
{
    AddActive(id);
    if (id == CChaosEffects::EFFECT_THREE_AT_ONCE)
    {
        for (int i = 0; i < 3; i++)
        {
            std::vector<int> aIds = GetAvailable(false);
            aIds.erase(std::remove(aIds.begin(), aIds.end(), id), aIds.end());
            if (!aIds.empty())
            {
                AddActive(aIds[rand() % aIds.size()]);
            }
        }
    }
}

void CChaosMode::Send()
{
    ms_nLastSentAt = GetTickCount();
    ms_bChanged = false;
    State packet = ms_state;
    GetPacketFactory().Send(packet);
}

void CChaosMode::ProcessHost()
{
    if (ms_state.enabled)
    {
        if (IsPaused())
        {
            if (!ms_bWasPaused)
            {
                ms_bWasPaused = true;
                ms_state.voting = false;
                ms_state.activeCount = 0;
                ms_bChanged = true;
            }
            ms_state.nextVoteAt = g_serverTime + FIRST_VOTE_DELAY_MS * 2;
        }
        else
        {
            ms_bWasPaused = false;

            for (int i = 0; i < ms_state.activeCount;)
            {
                const SChaosEffect* pEffect = CChaosEffects::Find(ms_state.active[i].effect);
                if (!pEffect || GetElapsed(ms_state.active[i].startedAt) >= GetLifetime(*pEffect))
                {
                    std::copy(ms_state.active + i + 1, ms_state.active + ms_state.activeCount, ms_state.active + i);
                    ms_state.activeCount--;
                    ms_bChanged = true;
                    continue;
                }
                i++;
            }

            if (ms_state.voting)
            {
                if (IsTimeFor(ms_state.voteEndsAt))
                {
                    FinishVote();
                }
            }
            else if (IsTimeFor(ms_state.nextVoteAt) && !(ms_bVoteMode ? StartVote() : StartRandom()))
            {
                ms_state.nextVoteAt = g_serverTime + FIRST_VOTE_DELAY_MS;
            }
        }
    }

    if (ms_bChanged || (ms_state.enabled && GetTickCount() - ms_nLastSentAt >= RESEND_MS))
    {
        Send();
    }
}

void CChaosMode::Enable(bool isEnabled)
{
    ms_state.enabled = isEnabled;
    ms_state.voting = false;
    ms_state.activeCount = 0;
    ms_state.nextVoteAt = g_serverTime + FIRST_VOTE_DELAY_MS;
    if (ms_state.intervalMs == 0)
    {
        ms_state.intervalMs = DEFAULT_INTERVAL_MS;
    }
    ms_bWasPaused = false;
    ms_bChanged = true;
    CModLog::Write("Modo caos: %s", isEnabled ? "prendido" : "apagado");
}

// The messages for the player

static void Say(const char* text)
{ CChat::AddMessage(std::string("{ff7ac8}[Caos] {ffffff}") + text); }

static void SayEnabled(bool isEnabled)
{
    Say(isEnabled ? "Modo caos prendido. En las misiones se pausa solo" : "Modo caos apagado");
}

void CChaosMode::HandleCommand(const std::wstring& arguments)
{
    if (!CNetwork::m_bAuthenticated)
    {
        Say("Primero hay que estar conectado");
        return;
    }
    if (!CLocalPlayer::m_bIsHost)
    {
        Say("Eso lo cambia el anfitrion");
        return;
    }

    std::wstring word = arguments.substr(0, arguments.find(L' '));
    std::wstring rest = word.size() < arguments.size() ? arguments.substr(word.size() + 1) : L"";
    int number = _wtoi(word.c_str());

    if (word.empty())
    {
        Enable(!ms_state.enabled);
        SayEnabled(ms_state.enabled);
    }
    else if (number > 0)
    {
        uint32_t interval = static_cast<uint32_t>(std::min(number, 600)) * 1000;
        ms_state.intervalMs = std::clamp(interval, MIN_INTERVAL_MS, MAX_INTERVAL_MS);
        if (!ms_state.enabled)
        {
            Enable(true);
            SayEnabled(true);
        }
        ms_state.nextVoteAt = g_serverTime + std::min(GetTimeLeft(ms_state.nextVoteAt), GetPause());
        ms_bChanged = true;
        CChat::AddMessage("{ff7ac8}[Caos] {ffffff}Un efecto cada %u segundos", ms_state.intervalMs / 1000);
    }
    else if (word == L"suave" || word == L"todo")
    {
        ms_state.mild = word == L"suave";
        ms_state.voting = false;
        ms_bChanged = true;
        Say(ms_state.mild ? "Sin los efectos que matan" : "Con todos los efectos");
    }
    else if (word == L"votar" || word == L"azar")
    {
        ms_bVoteMode = word == L"votar";
        ms_state.voting = false;
        if (!ms_state.enabled)
        {
            Enable(true);
            SayEnabled(true);
        }
        ms_state.nextVoteAt = g_serverTime + FIRST_VOTE_DELAY_MS;
        ms_bChanged = true;
        Say(ms_bVoteMode ? "Con votacion: se elige con 1, 2 y 3. Para sacarla, /caos azar" : "Sin votacion: salen al azar");
    }
    else if (word == L"ya" || word == L"efecto")
    {
        if (!ms_state.enabled)
        {
            Enable(true);
            SayEnabled(true);
        }
        if (IsPaused())
        {
            Say("Ahora no, hay una mision");
            return;
        }
        int id = _wtoi(rest.c_str());
        if (word == L"efecto" && !IsAvailable(id, true))
        {
            Say("Ese efecto no existe o ahora no se puede");
            return;
        }
        if (word == L"ya")
        {
            std::vector<int> aIds = GetAvailable(false);
            if (aIds.empty())
            {
                return;
            }
            id = aIds[rand() % aIds.size()];
        }
        Start(id);
    }
    else
    {
        Say("/caos prende y apaga. /caos 60: cada cuantos segundos. /caos ya: uno ahora");
        Say("/caos suave: sin los que matan. /caos todo: con todos. /caos efecto 60: uno por numero");
        Say("/caos votar: se elige entre todos. /caos azar: sin votacion");
    }
}

bool CChaosMode::HandleChatMessage(const std::wstring& text)
{
    static const std::wstring COMMAND = L"/caos";
    if (_wcsnicmp(text.c_str(), COMMAND.c_str(), COMMAND.size()) == 0 &&
        (text.size() == COMMAND.size() || text[COMMAND.size()] == L' '))
    {
        std::wstring arguments = text.substr(COMMAND.size());
        arguments.erase(0, arguments.find_first_not_of(L' '));
        while (!arguments.empty() && arguments.back() == L' ')
        {
            arguments.pop_back();
        }
        HandleCommand(arguments);
        return true;
    }

    if (ms_state.enabled && ms_state.voting && text.size() == 1 && text[0] >= L'1' && text[0] < L'1' + OPTION_COUNT)
    {
        Vote(text[0] - L'1');
        return true;
    }
    return false;
}

bool CChaosMode::WndProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    bool isRepeat = (lParam & (1 << 30)) != 0;
    if (message == WM_KEYDOWN && !isRepeat && wParam >= '1' && wParam < '1' + OPTION_COUNT && CNetwork::m_bAuthenticated &&
        ms_state.enabled && ms_state.voting && !CChat::m_bInputActive && !FrontEndMenuManager.m_bMenuActive)
    {
        Vote(static_cast<int>(wParam) - '1');
        return true;
    }
    return false;
}

void CChaosMode::Vote(int option)
{
    if (IsTimeFor(ms_state.voteEndsAt))
    {
        return;
    }
    ms_nMyOption = option;
    ms_nMyVote = ms_state.voteEndsAt;
    if (CLocalPlayer::m_bIsHost)
    {
        ms_votes[CNetworkPlayerManager::m_localPlayerId.value()] = option;
        CountVotes();
        ms_bChanged = true;
        return;
    }
    Packets::Chaos::ChaosVote packet{};
    packet.voteEndsAt = ms_state.voteEndsAt;
    packet.option = option;
    GetPacketFactory().Send(packet);
}

void CChaosMode::HandlePacket(const Packets::Chaos::ChaosVote& packet)
{
    if (!CLocalPlayer::m_bIsHost || !ms_state.enabled || !ms_state.voting || packet.voteEndsAt != ms_state.voteEndsAt ||
        packet.option < 0 || packet.option >= OPTION_COUNT)
    {
        return;
    }
    ms_votes[packet.senderPlayerid.value.value()] = packet.option;
    CountVotes();
    ms_bChanged = true;
}

void CChaosMode::HandlePacket(const Packets::Chaos::ChaosModeState& packet)
{
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    bool wasEnabled = ms_state.enabled;
    if (packet.enabled)
    {
        ms_state = packet;
    }
    else
    {
        ms_state = State();  // nothing else is sent then
    }
    ms_bVoteMode = ms_state.enabled && (ms_bVoteMode || ms_state.voting);  // if the host leaves, it goes on in the same way
    if (ms_state.enabled != wasEnabled)
    {
        SayEnabled(ms_state.enabled);
    }
}

void CChaosMode::Reset()
{
    Stop();
    ms_aHistory.clear();
    ms_bVoteMode = false;
}

void CChaosMode::Stop()
{
    if (ms_state.enabled || !ms_aRuns.empty())
    {
        FinishAll();
        ms_state = State();
        ms_votes.clear();
        ms_bChanged = false;
    }
    CChaosEffects::EndFrame();  // the player may still be in the air
}

void CChaosMode::Process()
{
    CChaosEffects::BeginFrame();
    if (CLocalPlayer::m_bIsHost)
    {
        ProcessHost();
    }
    ProcessEffects();
    CChaosEffects::EndFrame();
}

void CChaosMode::Draw()
{
    CChaosEffects::DrawScreen();
    if (!ms_state.enabled || IsPaused() || FrontEndMenuManager.m_bMenuActive || !CDXFont::m_pD3DXFont)
    {
        return;
    }

    struct SLine
    {
        std::wstring text;
        float progress = 0.0f;  // of the bar below it, 0 - without a bar
    };
    std::vector<SLine> aLines;

    if (ms_state.voting)
    {
        uint32_t seconds = (GetTimeLeft(ms_state.voteEndsAt) + 999) / 1000;
        aLines.push_back({L"{ff7ac8}CAOS {ffffff}Vot\u00E1 con 1, 2 o 3 {ffc850}" + std::to_wstring(seconds)});
        for (int i = 0; i < OPTION_COUNT; i++)
        {
            const SChaosEffect* pEffect = CChaosEffects::Find(ms_state.options[i]);
            bool isMine = ms_nMyVote == ms_state.voteEndsAt && ms_nMyOption == i;
            std::wstring line = L"{ffc850}" + std::to_wstring(i + 1) + (isMine ? L" {9aff9a}" : L" {ffffff}") +
                                (pEffect ? pEffect->name : L"?");
            if (ms_state.votes[i] > 0)
            {
                line += L" {ffc850}(" + std::to_wstring(ms_state.votes[i]) + L")";
            }
            aLines.push_back({line});
        }
    }
    for (const SChaosRun& run : ms_aRuns)
    {
        const SChaosEffect& effect = *CChaosEffects::Find(run.id);
        uint32_t elapsed = GetElapsed(run.startedAt);
        uint32_t lifetime = GetLifetime(effect);
        if (elapsed >= lifetime)
        {
            continue;
        }
        bool isHighlighted = elapsed < HIGHLIGHT_MS && elapsed / 250 % 2 == 0;
        SLine line;
        line.text = (isHighlighted ? L"{ff7ac8}" : L"{ffffff}") + std::wstring(effect.name);
        if (effect.durationMs != 0)
        {
            line.progress = 1.0f - static_cast<float>(elapsed) / static_cast<float>(lifetime);
        }
        aLines.push_back(line);
    }
    if (aLines.empty())
    {
        return;
    }

    auto getWidth = [](const std::wstring& text)
    {
        int width = 0;
        for (const CTextSegment& segment : CDXFont::ParseColorSegments(text, 0))
        {
            width += CDXFont::GetTextWidth(segment.text);
        }
        return width;
    };

    const int lineHeight = CDXFont::m_fFontSize + 7;
    const int padding = CDXFont::m_fFontSize / 2;
    int width = 0;
    for (const SLine& line : aLines)
    {
        width = std::max(width, getWidth(line.text));
    }
    width += padding * 2;
    const int height = lineHeight * static_cast<int>(aLines.size()) + padding * 2;
    const int x = (RsGlobal.maximumWidth - width) / 2;
    const int y = RsGlobal.maximumHeight / 50;

    auto drawRect = [](int left, int top, int rectWidth, int rectHeight, CRGBA color)
    {
        CSprite2d::DrawRect(CRect(static_cast<float>(left), static_cast<float>(top), static_cast<float>(left + rectWidth),
                                static_cast<float>(top + rectHeight)),
            color);
    };

    drawRect(x, y, width, height, CRGBA(0, 0, 0, 165));
    for (size_t i = 0; i < aLines.size(); i++)
    {
        int lineY = y + padding + lineHeight * static_cast<int>(i);
        if (aLines[i].progress > 0.0f)
        {
            drawRect(x + padding, lineY + lineHeight - 4, static_cast<int>((width - padding * 2) * aLines[i].progress), 2,
                CRGBA(255, 122, 200, 255));
        }
        CDXFont::Draw(x + padding, lineY, aLines[i].text, D3DCOLOR_ARGB(255, 255, 255, 255));
    }
}
