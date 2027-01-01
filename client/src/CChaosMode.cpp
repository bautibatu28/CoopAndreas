#include "stdafx.h"
#include "CChaosMode.h"
#include "CChaosAbduction.h"
#include "CChaosActions.h"
#include "CChaosActors.h"
#include "CChaosCall.h"
#include "CChaosChallenge.h"
#include "CChaosCrew.h"
#include "CChaosFiles.h"
#include "CChaosGames.h"
#include "CChaosHud.h"
#include "CChaosHunt.h"
#include "CChaosLobotomy.h"
#include "CChaosPhone.h"
#include "CChaosShield.h"
#include "CChaosStrike.h"
#include "CHalfCrowd.h"
#include "CHalfLife.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CErrand.h"
#include "CGuard.h"
#include "CMountain.h"
#include "CRainbowHud.h"
#include "CSpider.h"
#include "CScriptGuard.h"
#include "CServerTime.h"
#include "CSound.h"

using namespace ChaosShared;

static constexpr uint32_t aDefaultIntervals[POWER_COUNT] = {45000, 30000, 20000};
static constexpr uint32_t MIN_INTERVAL_MS = 10000;
static constexpr uint32_t MAX_INTERVAL_MS = 600000;
static constexpr uint32_t VOTE_DURATION_MS = 15000;
static constexpr uint32_t FIRST_VOTE_DELAY_MS = 5000;
static constexpr uint32_t RESEND_MS = 1000;
static constexpr uint32_t INSTANT_LIFETIME_MS = 5000;  // its name is shown for so long
static constexpr uint32_t ANNOUNCE_MS = 2500;  // the players who come later only see that it is happening
static constexpr size_t HISTORY_SIZE = 75;
static constexpr uint32_t EXTRA_STEP_MS = 1600;
static constexpr uint32_t EXPLOSION_STEP_MS = 450;
static constexpr uint32_t EXPLOSION_REST_MS = 35000;  // at least, before the next one

CChaosMode::State CChaosMode::ms_state;
std::vector<SChaosRun> CChaosMode::ms_aRuns;
std::vector<CChaosMode::SPrivate> CChaosMode::ms_aPrivate;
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
{ return effect.durationMs != 0 ? ChaosTools::GetDuration(effect) : INSTANT_LIFETIME_MS; }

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
           CMountain::IsInScene() || CErrand::IsBusy() || CGuard::IsBusy() || !FindPlayerPed(0);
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
    if (!ms_aRuns.empty())
    {
        CChaosHud::Reset();
    }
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
            if (finished.id != CChaosEffects::EFFECT_EXPLOSION)
            {
                CChaosHud::OnEnd(effect);
            }
            else if (finished.elapsed + 500 >= GetLifetime(effect))
            {
                CChaosHud::OnExplosion();
            }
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
        if (run.id == CChaosEffects::EFFECT_EXPLOSION)
        {
            CChaosHud::OnExplosionWarning();
        }
        else if (elapsed < ANNOUNCE_MS)
        {
            CChaosHud::OnStart(*pEffect);
        }
        if (pEffect->group != CHAOS_GROUP_NONE)
        {
            FinishPrivate(pEffect->group);  // they would fight over the same thing
        }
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

// What another player has sent only to this one

void CChaosMode::StartPrivate(int effect, uint32_t durationMs)
{
    if (!CChaosEffects::Find(effect) || ms_aPrivate.size() >= 6)
    {
        return;
    }
    SPrivate added;
    added.run.id = effect;
    added.run.seed = (static_cast<uint32_t>(rand()) << 16) ^ static_cast<uint32_t>(rand()) ^ GetTickCount();
    added.durationMs = durationMs;
    added.askedAt = GetTickCount();
    ms_aPrivate.push_back(added);
}

bool CChaosMode::StopPrivate(int effect)
{
    for (size_t i = 0; i < ms_aPrivate.size(); i++)
    {
        if (ms_aPrivate[i].run.id == effect)
        {
            SPrivate finished = ms_aPrivate[i];
            ms_aPrivate.erase(ms_aPrivate.begin() + i);
            if (finished.isRunning)
            {
                Run(finished.run, CChaosEffects::Find(effect)->pEnd, "al terminar");
            }
            return true;
        }
    }
    return false;
}

void CChaosMode::FinishPrivate(int group)
{
    for (size_t i = 0; i < ms_aPrivate.size();)
    {
        const SChaosEffect& effect = *CChaosEffects::Find(ms_aPrivate[i].run.id);
        if (group != CHAOS_GROUP_NONE && (effect.group != group || !ms_aPrivate[i].isRunning))
        {
            i++;
            continue;
        }
        SPrivate finished = ms_aPrivate[i];
        ms_aPrivate.erase(ms_aPrivate.begin() + i);
        if (finished.isRunning)
        {
            Run(finished.run, effect.pEnd, "al terminar");
        }
    }
}

void CChaosMode::ProcessPrivate()
{
    static constexpr uint32_t PATIENCE_MS = 90000;
    const bool isPaused = IsPaused();
    for (size_t i = 0; i < ms_aPrivate.size();)
    {
        SPrivate& item = ms_aPrivate[i];
        const SChaosEffect& effect = *CChaosEffects::Find(item.run.id);
        if (item.isRunning)
        {
            item.run.elapsed = GetElapsed(item.run.startedAt);
            if (isPaused || item.run.isBroken || item.run.elapsed >= item.durationMs)
            {
                SPrivate finished = item;
                ms_aPrivate.erase(ms_aPrivate.begin() + i);
                Run(finished.run, effect.pEnd, "al terminar");
                continue;
            }
            Run(item.run, effect.pProcess, "en el medio");
            i++;
            continue;
        }

        CPlayerPed* pPed = ChaosTools::GetPlayer();
        const auto isSameGroup = [&](int id) { return CChaosEffects::Find(id)->group == effect.group; };
        const bool isBusy = effect.group != CHAOS_GROUP_NONE &&
                            (std::any_of(ms_aRuns.begin(), ms_aRuns.end(), [&](const SChaosRun& run) { return isSameGroup(run.id); }) ||
                                std::any_of(ms_aPrivate.begin(), ms_aPrivate.end(),
                                    [&](const SPrivate& other) { return other.isRunning && isSameGroup(other.run.id); }));
        if (isPaused || isBusy || !pPed || !ChaosTools::IsOutside(pPed) || CChaosAbduction::IsHappening() || CChaosGames::IsPlaying())
        {
            if (GetTickCount() - item.askedAt > PATIENCE_MS)
            {
                ms_aPrivate.erase(ms_aPrivate.begin() + i);
                continue;
            }
            i++;
            continue;
        }
        item.isRunning = true;
        item.run.startedAt = g_serverTime;
        item.run.elapsed = 0;
        Run(item.run, effect.pBegin, "al empezar");
        i++;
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
        if (ms_state.active[i].effect == id || CChaosHunt::AreEnemies(ms_state.active[i].effect, id) ||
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
        if (pEffects[i].id != CChaosEffects::EFFECT_EXPLOSION && IsAvailable(pEffects[i].id, ignoreHistory))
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
        if (CChaosEffects::Find(ms_state.options[i])->group == CHAOS_GROUP_CALL)
        {
            // all of them have the same name
            aIds.erase(std::remove_if(aIds.begin(), aIds.end(),
                           [](int id) { return CChaosEffects::Find(id)->group == CHAOS_GROUP_CALL; }),
                aIds.end());
        }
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
    // the calls, the games and the pictures which chase the players are what everybody waits for
    std::vector<int> aSpecial;
    std::copy_if(aIds.begin(), aIds.end(), std::back_inserter(aSpecial),
        [](int id) { return CChaosEffects::Find(id)->group == CHAOS_GROUP_CALL || (id >= 148 && id <= 175); });
    const std::vector<int>& aChosen = !aSpecial.empty() && rand() % 5 == 0 ? aSpecial : aIds;
    const int id = aChosen[rand() % aChosen.size()];
    Start(id);
    StartExtra(id);
    ms_nUntilExplosion--;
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
        const int id = aWinners[rand() % aWinners.size()];
        Start(id);
        StartExtra(id);
        ms_nUntilExplosion--;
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

    ms_bChanged = true;
    if (id == CChaosEffects::EFFECT_EXPLOSION)
    {
        return;
    }
    ms_aHistory.push_back(id);
    if (ms_aHistory.size() > HISTORY_SIZE)
    {
        ms_aHistory.erase(ms_aHistory.begin());
    }
}

void CChaosMode::Start(int id)
{
    if (id == CChaosEffects::EFFECT_EXPLOSION)
    {
        StartExplosion();
        return;
    }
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

// When it is heavy, they don't come alone
void CChaosMode::StartExtra(int id)
{
    ms_nExtraLeft = 0;
    if (ms_state.power == POWER_HEAVY)
    {
        ms_nExtraLeft = rand() % 100 < 60 ? 1 : 0;
    }
    else if (ms_state.power == POWER_HELL)
    {
        ms_nExtraLeft = 1 + rand() % 2;
    }
    // after the poster has gone away
    ms_nExtraAt = g_serverTime + (id == CChaosHunt::EFFECT ? 9000 : EXTRA_STEP_MS);
}

int CChaosMode::GetExplosionSize()
{
    static constexpr int aSizes[POWER_COUNT] = {8, 11, 14};
    return aSizes[ms_state.power];
}

static int GetPauseBeforeExplosion(int power)
{
    static constexpr int aFrom[POWER_COUNT] = {8, 6, 4};
    static constexpr int aRange[POWER_COUNT] = {6, 4, 3};
    return aFrom[power] + rand() % aRange[power];
}

// A warning, and then many of them out of nowhere
void CChaosMode::StartExplosion()
{
    ms_state.voting = false;
    ms_nUntilExplosion = GetPauseBeforeExplosion(ms_state.power);
    ms_nExtraLeft = 0;
    AddActive(CChaosEffects::EFFECT_EXPLOSION);
    ms_nExplosionLeft = GetExplosionSize();
    ms_nExplosionAt = g_serverTime + GetLifetime(*CChaosEffects::Find(CChaosEffects::EFFECT_EXPLOSION));
    ms_state.nextVoteAt = ms_nExplosionAt + GetExplosionSize() * EXPLOSION_STEP_MS + std::max(GetPause(), EXPLOSION_REST_MS);
}

bool CChaosMode::AddCompanion()
{
    // they cover the whole screen, take the players away, or are a game which needs all the attention
    static constexpr int aLonely[] = {
        6, 48, 49, 70, 82, 83, 84, 88, 89, 130, 132, 150, 158, 159, 170, 171, 172, 173, 174, 175,
        CChaosHunt::EFFECT, CChaosEffects::EFFECT_THREE_AT_ONCE};
    static constexpr uint32_t LONG_MS = 12000;
    const int maxShort = ms_state.power == POWER_CALM ? 2 : 3;
    const int maxDeadly = 2 + ms_state.power;

    int shortCount = 0;
    int deadlyCount = 0;
    for (int i = 0; i < ms_state.activeCount; i++)
    {
        if (const SChaosEffect* pActive = CChaosEffects::Find(ms_state.active[i].effect))
        {
            shortCount += pActive->durationMs < LONG_MS && pActive->id != CChaosEffects::EFFECT_EXPLOSION;
            deadlyCount += pActive->isDeadly;
        }
    }
    auto isGood = [&](int id)
    {
        const SChaosEffect& effect = *CChaosEffects::Find(id);
        return effect.group != CHAOS_GROUP_CALL && std::find(std::begin(aLonely), std::end(aLonely), id) == std::end(aLonely) &&
               (effect.durationMs >= LONG_MS || shortCount < maxShort) && (!effect.isDeadly || deadlyCount < maxDeadly);
    };
    for (bool ignoreHistory : {false, true})
    {
        std::vector<int> aIds = GetAvailable(ignoreHistory);
        aIds.erase(std::remove_if(aIds.begin(), aIds.end(), [&](int id) { return !isGood(id); }), aIds.end());
        if (!aIds.empty())
        {
            AddActive(aIds[rand() % aIds.size()]);
            return true;
        }
    }
    return false;
}

void CChaosMode::ProcessExplosion()
{
    if (ms_nExtraLeft > 0 && IsTimeFor(ms_nExtraAt))
    {
        ms_nExtraLeft--;
        ms_nExtraAt = g_serverTime + EXTRA_STEP_MS;
        AddCompanion();
    }
    if (ms_nExplosionLeft <= 0 || !IsTimeFor(ms_nExplosionAt))
    {
        return;
    }
    const bool isFirst = ms_nExplosionLeft == GetExplosionSize();
    ms_nExplosionLeft--;
    ms_nExplosionAt = g_serverTime + EXPLOSION_STEP_MS;
    if (isFirst)
    {
        // it looks better with a sky like that
        std::vector<int> aSkies = GetAvailable(true);
        aSkies.erase(std::remove_if(aSkies.begin(), aSkies.end(),
                         [](int id) { return CChaosEffects::Find(id)->group != CHAOS_GROUP_SKY; }),
            aSkies.end());
        if (!aSkies.empty())
        {
            AddActive(aSkies[rand() % aSkies.size()]);
            return;
        }
    }
    AddCompanion();
}

void CChaosMode::FinishEarly(int id, uint32_t startedAt)
{
    if (!CLocalPlayer::m_bIsHost)
    {
        return;
    }
    for (int i = 0; i < ms_state.activeCount; i++)
    {
        if (ms_state.active[i].effect == id && ms_state.active[i].startedAt == startedAt)
        {
            std::copy(ms_state.active + i + 1, ms_state.active + ms_state.activeCount, ms_state.active + i);
            ms_state.activeCount--;
            ms_bChanged = true;
            return;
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

bool CChaosMode::IsSpiderHere()
{
    return std::any_of(ms_state.active, ms_state.active + ms_state.activeCount,
        [](const State::SActiveEffect& active) { return active.effect == CSpider::EFFECT; });
}

void CChaosMode::RemoveSpider()
{
    for (int i = 0; i < ms_state.activeCount; i++)
    {
        if (ms_state.active[i].effect == CSpider::EFFECT)
        {
            FinishEarly(CSpider::EFFECT, ms_state.active[i].startedAt);
            return;
        }
    }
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
                ms_nExplosionLeft = 0;
                ms_nExtraLeft = 0;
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

            ProcessExplosion();

            if (ms_state.voting)
            {
                if (IsTimeFor(ms_state.voteEndsAt))
                {
                    FinishVote();
                }
            }
            else if (IsTimeFor(ms_state.nextVoteAt) && ms_nUntilExplosion <= 0)
            {
                StartExplosion();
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
        ms_state.intervalMs = aDefaultIntervals[ms_state.power];
    }
    ms_bWasPaused = false;
    ms_nExplosionLeft = 0;
    ms_nExtraLeft = 0;
    ms_nUntilExplosion = GetPauseBeforeExplosion(ms_state.power) / 2 + 2;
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
    std::wstring word = arguments.substr(0, arguments.find(L' '));
    std::wstring rest = word.size() < arguments.size() ? arguments.substr(word.size() + 1) : L"";
    int number = _wtoi(word.c_str());

    // everybody has his own ones
    if (word == L"flashes" || word == L"flash")
    {
        CChaosLobotomy::SetFlashes(rest.empty() ? !CChaosLobotomy::HasFlashes() : rest.compare(0, 2, L"no") != 0);
        Say(CChaosLobotomy::HasFlashes() ? "Flashes prendidos" : "Flashes apagados: las imagenes aparecen despacio y sin destellos");
        return;
    }
    if (word == L"volumen")
    {
        if (!rest.empty())
        {
            CSound::SetVolume(_wtoi(rest.c_str()));
            CSound::Play(SOUND_GOOD);
        }
        CChat::AddMessage("{ff7ac8}[Caos] {ffffff}Volumen de los sonidos: %d de 100", CSound::GetVolume());
        return;
    }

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
    else if (word == L"tranqui" || word == L"pesado" || word == L"infierno")
    {
        ms_state.power = word == L"tranqui" ? POWER_CALM : (word == L"pesado" ? POWER_HEAVY : POWER_HELL);
        ms_state.intervalMs = aDefaultIntervals[ms_state.power];
        ms_nUntilExplosion = std::min(ms_nUntilExplosion, GetPauseBeforeExplosion(ms_state.power));
        if (!ms_state.enabled)
        {
            Enable(true);
            SayEnabled(true);
        }
        ms_state.nextVoteAt = g_serverTime + std::min(GetTimeLeft(ms_state.nextVoteAt), GetPause());
        ms_bChanged = true;
        Say(ms_state.power == POWER_CALM ? "Caos tranqui: de a uno y sin apuro"
                                         : (ms_state.power == POWER_HEAVY ? "Caos pesado: mas fuerte, mas largo y de a varios"
                                                                          : "INFIERNO: suerte"));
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
    else if (word == L"ara\u00F1a" || word == L"arania" || word == L"arana")
    {
        const bool isAllowed = rest.empty() ? !CSpider::IsAllowed() : rest.compare(0, 2, L"no") != 0;
        CSpider::SetAllowed(isAllowed);
        if (!isAllowed)
        {
            RemoveSpider();
        }
        Say(isAllowed ? "La ara\xC3\xB1" "a puede volver a salir"
                      : "La ara\xC3\xB1" "a no sale m\xC3\xA1s. Para que vuelva: /caos ara\xC3\xB1" "a si");
    }
    else if (word == L"ya" || word == L"efecto" || word == L"explosion" || word == L"explosi\u00F3n")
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
        int id = word == L"ya" || word == L"efecto" ? _wtoi(rest.c_str()) : CChaosEffects::EFFECT_EXPLOSION;
        if (id == CSpider::EFFECT && IsSpiderHere())
        {
            RemoveSpider();
            Say("La ara\xC3\xB1" "a se fue. Para que no vuelva m\xC3\xA1s: /caos ara\xC3\xB1" "a no");
            return;
        }
        if (id == CSpider::EFFECT && !CSpider::IsAllowed())
        {
            Say("La ara\xC3\xB1" "a est\xC3\xA1 sacada. Para que vuelva: /caos ara\xC3\xB1" "a si");
            return;
        }
        const bool isRandom = word == L"ya" && id == 0;
        if ((word == L"efecto" || (word == L"ya" && !isRandom)) && !IsAvailable(id, true))
        {
            Say("Ese efecto no existe o ahora no se puede");
            return;
        }
        if (isRandom)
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
        Say("/caos explosion: muchos de golpe. /caos votar: se elige entre todos. /caos azar: sin votacion");
        Say("/caos ara\xC3\xB1" "a no: no sale m\xC3\xA1s. /caos ara\xC3\xB1" "a si: vuelve");
        Say("/caos tranqui, /caos pesado o /caos infierno: que tan fuerte es");
        Say("Solo para vos: /caos volumen 50 (los sonidos) y /caos flashes no (sin destellos)");
    }
}

bool CChaosMode::HandleChatMessage(const std::wstring& text)
{
    CChaosChallenge::OnChatMessage(text);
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
    if (message == WM_KEYDOWN && !isRepeat && CNetwork::m_bAuthenticated && !CChat::m_bInputActive &&
        !FrontEndMenuManager.m_bMenuActive && (CChaosGames::HandleKey(static_cast<int>(wParam)) || CChaosCall::HandleKey(static_cast<char>(wParam))))
    {
        return true;
    }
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
    ms_nUntilExplosion = 5 + rand() % 5;
    ms_state.power = POWER_HEAVY;
    CChaosFiles::Load();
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
    ms_nExplosionLeft = 0;
    ms_nExtraLeft = 0;
    ms_bWasEnabled = false;
    FinishPrivate(CHAOS_GROUP_NONE);
    CChaosCrew::Reset();
    CChaosActors::Reset();
    CChaosPhone::Reset();
    CChaosStrike::Reset();
    CChaosHud::Reset();
    CChaosEffects::EndFrame();  // the player may still be in the air
}

void CChaosMode::Process()
{
    CChaosEffects::BeginFrame();
    ChaosTools::SetPower(ms_state.enabled ? ms_state.power : POWER_CALM);
    CChaosShield::SetActive(ms_state.enabled || !ms_aPrivate.empty());
    CChaosCall::RememberVehicle();
    if (CLocalPlayer::m_bIsHost)
    {
        ProcessHost();
    }
    ProcessEffects();
    ProcessPrivate();
    CChaosActors::Process();
    CChaosCrew::Process();
    CChaosEffects::EndFrame();
    CRainbowHud::SetAlways(ms_state.enabled && !IsPaused());
    CRainbowHud::Process();
    CChaosActions::Process();
    CChaosStrike::Process();
    CHalfLife::ProcessRockets();
    CHalfCrowd::Process();
    CChaosShield::Process();
    CChaosPhone::Process();

    if (ms_state.enabled != ms_bWasEnabled)
    {
        ms_bWasEnabled = ms_state.enabled;
        CChaosHud::OnMode(ms_state.enabled);
    }
}

void CChaosMode::Draw()
{
    CChaosEffects::DrawScreen();
    if (CNetwork::m_bAuthenticated)
    {
        CChaosHud::Prepare();
    }
    if ((!ms_state.enabled && !CChaosHud::IsBusy()) || IsPaused() || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }

    CChaosHud::SView view;
    view.isEnabled = ms_state.enabled;
    view.untilNext = GetTimeLeft(ms_state.nextVoteAt);
    view.interval = std::max(GetPause(), 1u);
    for (const SChaosRun& run : ms_aRuns)
    {
        const uint32_t elapsed = GetElapsed(run.startedAt);
        const uint32_t lifetime = GetLifetime(*CChaosEffects::Find(run.id));
        if (elapsed >= lifetime)
        {
            continue;
        }
        if (run.id == CChaosEffects::EFFECT_EXPLOSION)
        {
            view.untilExplosion = lifetime - elapsed;
            continue;
        }
        if (CChaosEffects::Find(run.id)->group == CHAOS_GROUP_CALL)
        {
            continue;  // the phone is on the screen, and what comes later is a surprise
        }
        if (run.id == CSpider::EFFECT && elapsed > CSpider::SHOWN_MS)
        {
            continue;  // nobody is told where it is, or whether it is still there
        }
        CChaosHud::SCard card;
        card.effect = run.id;
        card.startedAt = run.startedAt;
        card.elapsed = elapsed;
        card.lifetime = lifetime;
        view.cards.push_back(card);
    }

    view.vote.isOpen = ms_state.enabled && ms_state.voting;
    if (view.vote.isOpen)
    {
        view.vote.left = GetTimeLeft(ms_state.voteEndsAt);
        view.vote.duration = VOTE_DURATION_MS;
        view.vote.mine = ms_nMyVote == ms_state.voteEndsAt ? ms_nMyOption : -1;
        std::copy(std::begin(ms_state.options), std::end(ms_state.options), view.vote.options);
        std::copy(std::begin(ms_state.votes), std::end(ms_state.votes), view.vote.votes);
    }
    CChaosHud::Draw(view);
}
