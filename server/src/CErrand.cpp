#include "stdafx.h"
#include "CErrand.h"
#include "CServerLog.h"
#include "CStory.h"
#include <map>
#include <sstream>

using namespace ErrandShared;

static constexpr const char* FILE_NAME = "milanesas.txt";
static constexpr uint32_t DELAY_MS = 300;  // so it begins at the same time for everybody

using State = Packets::Errand::ErrandState;

static State state;
static bool bLoaded = false;
static int aCreated[PLACE_COUNT]{};                              // how many of them there have been
static std::map<uint32_t, std::array<int, PLACE_COUNT>> aOwned;  // player -> how many of them he moves in each place
static std::map<uint32_t, std::array<int, PLACE_COUNT>> aMissed;  // how many times in a row he has said that he has got less
static std::map<uint32_t, uint32_t> aDugAt;                      // player -> server time
static int nFighters = 1;

static void Load()
{
    if (bLoaded)
    {
        return;
    }
    bLoaded = true;
    std::ifstream file(CStory::GetPath(FILE_NAME));
    std::string line;
    while (std::getline(file, line))
    {
        std::istringstream text(line);
        std::string key;
        int stage = 0;
        int done = 0;
        if (text >> key >> stage >> done && key == "milanesas" && stage >= 0 && stage < STAGE_COUNT && done >= 0 && done <= ALL_DONE)
        {
            state.stage = stage == STAGE_FIGHT ? STAGE_CURSED : stage;
            state.done = done;
        }
    }
    if (state.stage == STAGE_DELIVER && state.done == ALL_DONE)
    {
        state.stage = STAGE_CURSED;
    }
}

static void Save()
{
    std::ofstream file(CStory::GetPath(FILE_NAME), std::ios::trunc);
    file << "Las entregas de milanesas. Para empezar de nuevo: cerrar el server y borrar este archivo\n";
    file << "milanesas " << state.stage << ' ' << state.done << '\n';
    if (!file)
    {
        CServerLog::Write("No se pudo guardar %s", FILE_NAME);
    }
}

static void SendToEverybody()
{ GetPacketFactory().SendToAll(state); }

static uint32_t GetNow()
{ return std::max<uint32_t>(g_serverTime + DELAY_MS, 1); }

static void Begin(int stage)
{
    state.stage = stage;
    state.startedAt = GetNow();
    for (int i = 0; i < PLACE_COUNT; i++)
    {
        state.aPlaces[i] = State::SPlace();
        aCreated[i] = 0;
    }
    aOwned.clear();
    aMissed.clear();
    Save();
    CServerLog::Write("Milanesas: etapa %d, entregadas %d de %d", stage, CountBits(state.done), SITE_COUNT);
}

static int GetPlayerCount(int value)
{ return std::clamp(value, 1, std::max<int>(static_cast<int>(CNetworkPlayerManager::m_pPlayers.size()), 1)); }

// Whoever comes out is somebody else in each place
static void Call(int place, int players)
{
    static constexpr int aFirst[SITE_COUNT] = {0, 3, 4, 2, 4};
    static constexpr int aMore[SITE_COUNT] = {0, 1, 1, 0, 2};  // for each of the other players
    State::SPlace& where = state.aPlaces[place];
    where.hasBegun = true;
    where.waiting = std::min(aFirst[place] + aMore[place] * (players - 1), MAX_CROWD);
}

static void BeginWave(int wave)
{
    static constexpr int aFirst[WAVE_COUNT] = {5, 7, 9};
    static constexpr int aMore[WAVE_COUNT] = {2, 3, 4};
    State::SPlace& where = state.aPlaces[SITE_FIGHT];
    state.wave = wave;
    state.waveAt = GetNow();
    where.hasBegun = true;
    where.waiting = std::min(aFirst[wave] + aMore[wave] * (nFighters - 1), MAX_CROWD);
    CServerLog::Write("Milanesas: tanda %d de %d, %d muertos para %d jugadores", wave + 1, WAVE_COUNT, where.waiting, nFighters);
}

// Somebody has gone away, or there is nobody left
static void CheckPlace(int place)
{
    State::SPlace& where = state.aPlaces[place];
    if (place != SITE_FIGHT || state.stage != STAGE_FIGHT || where.waiting > 0 || where.alive > 0)
    {
        return;
    }
    if (state.wave + 1 < WAVE_COUNT)
    {
        BeginWave(state.wave + 1);
        return;
    }
    Begin(STAGE_OVER);
}

static void Deliver(int site)
{
    state.done |= 1 << site;
    state.wasHot = state.hotSince == 0 || static_cast<int32_t>(g_serverTime - state.hotSince) < static_cast<int32_t>(HOT_MS);
    state.hotSince = GetNow();
    // the ones who are still there aren't counted any more, whoever moves them sends them away
    state.aPlaces[site] = State::SPlace();
    for (auto& owned : aOwned)
    {
        owned.second[site] = 0;
    }
    CServerLog::Write("Milanesas: entrega %d (%s), van %d", site, state.wasHot ? "caliente" : "fria", CountBits(state.done));
    if (state.done == ALL_DONE)
    {
        Begin(STAGE_CURSED);
        return;
    }
    Save();
}

static void Dig(int site, uint32_t player, int players)
{
    State::SPlace& where = state.aPlaces[site];
    uint32_t& dugAt = aDugAt[player];
    // half of it, the packets don't come at the same intervals
    if (g_serverTime - dugAt < DIG_STEP_MS / 2 || where.isStolen || (IsTaken(site) && (!where.hasBegun || where.waiting + where.alive > 0)))
    {
        return;
    }
    dugAt = g_serverTime;
    where.progress++;
    // somebody has heard them
    if (!where.hasBegun && where.progress >= DIG_STEPS / 3 && (site == SITE_BARRANCAS || site == SITE_SAN_FIERRO))
    {
        Call(site, GetPlayerCount(players));
    }
    if (where.progress >= DIG_STEPS)
    {
        Deliver(site);
    }
}

void CErrand::SendTo(CNetworkPlayer* pNetworkPlayer)
{
    Load();
    // they are warm again when somebody comes to play
    if (state.stage == STAGE_DELIVER && CNetworkPlayerManager::m_pPlayers.size() <= 1)
    {
        state.hotSince = 0;
    }
    GetPacketFactory().Send(state, pNetworkPlayer);
}

void CErrand::HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer)
{
    const uint32_t player = pNetworkPlayer->m_playerId.value();
    aDugAt.erase(player);
    aMissed.erase(player);
    const auto it = aOwned.find(player);
    if (it == aOwned.end())
    {
        return;
    }
    for (int i = 0; i < PLACE_COUNT; i++)
    {
        State::SPlace& where = state.aPlaces[i];
        const int count = std::min(it->second[i], where.alive);
        where.alive -= count;
        where.waiting = std::min(where.waiting + count, MAX_CROWD);
        where.isStolen = where.isStolen && count == 0;
    }
    aOwned.erase(it);
    SendToEverybody();
}

// If there is somebody in the count who nobody has got, the others would wait for him for ever. One time isn't enough: what he
// has just been given could be on its way
static bool Recount(int place, uint32_t player, int count)
{
    static constexpr int TIMES = 3;
    State::SPlace& where = state.aPlaces[place];
    const auto it = aOwned.find(player);
    const int owned = it != aOwned.end() ? it->second[place] : 0;
    int& missed = aMissed[player][place];
    missed = count < owned ? missed + 1 : 0;
    if (missed >= TIMES)
    {
        it->second[place] = count;
        missed = 0;
    }
    int alive = 0;
    for (const auto& other : aOwned)
    {
        alive += other.second[place];
    }
    if (alive >= where.alive)
    {
        return false;
    }
    CServerLog::Write("Milanesas: faltaban %d en el lugar %d, salen de nuevo", where.alive - alive, place);
    where.waiting = std::min(where.waiting + where.alive - alive, MAX_CROWD);
    where.alive = alive;
    where.isStolen = where.isStolen && alive > 0;
    return true;
}

void CErrand::Handle(const Packets::Errand::ErrandEvent& packet, CNetworkPlayer* pNetworkPlayer)
{
    Load();
    const uint32_t player = pNetworkPlayer->m_playerId.value();
    const int place = packet.place;
    State::SPlace& where = state.aPlaces[place];
    const bool isSiteOpen = state.stage == STAGE_DELIVER && place < SITE_COUNT && !(state.done & 1 << place);
    const bool isOpen = isSiteOpen || (state.stage == STAGE_FIGHT && place == SITE_FIGHT);

    switch (packet.event)
    {
    case EVENT_ACCEPT:
        if (state.stage != STAGE_OFFER)
        {
            return;
        }
        state.done = 0;
        Begin(STAGE_DELIVER);
        state.hotSince = state.startedAt;
        break;
    case EVENT_ARRIVE:
        if (!isSiteOpen || where.hasBegun || (place != SITE_VINEWOOD && place != SITE_PALOMINO))
        {
            return;
        }
        Call(place, GetPlayerCount(packet.value));
        break;
    case EVENT_DIG:
        if (!isSiteOpen)
        {
            return;
        }
        Dig(place, player, packet.value);
        break;
    case EVENT_CLAIM:
    {
        const int count = std::min(packet.value, where.waiting);
        if (!isOpen || count <= 0)
        {
            return;
        }
        Packets::Errand::ErrandGrant grant{};
        grant.place = place;
        grant.count = count;
        grant.first = aCreated[place] % 256;
        aCreated[place] += count;
        where.waiting -= count;
        where.alive = std::min(where.alive + count, MAX_CROWD);
        aOwned[player][place] += count;
        GetPacketFactory().Send(grant, pNetworkPlayer);
        break;
    }
    case EVENT_KILLED:
    case EVENT_RELEASE:
    {
        const auto it = aOwned.find(player);
        const int count = it != aOwned.end() ? std::min({packet.value, it->second[place], where.alive}) : 0;
        if (!isOpen || count <= 0)
        {
            return;
        }
        it->second[place] -= count;
        where.alive -= count;
        if (packet.event == EVENT_RELEASE)
        {
            where.waiting = std::min(where.waiting + count, MAX_CROWD);
        }
        where.isStolen = where.isStolen && where.alive > 0;
        CheckPlace(place);
        break;
    }
    case EVENT_HAVE:
        if (!isOpen || !Recount(place, player, packet.value))
        {
            return;
        }
        break;
    case EVENT_STOLEN:
        if (!isSiteOpen || place != SITE_SAN_FIERRO || where.isStolen || where.alive <= 0)
        {
            return;
        }
        where.isStolen = true;
        break;
    case EVENT_RECOVERED:
        if (!isSiteOpen || !where.isStolen)
        {
            return;
        }
        where.isStolen = false;
        break;
    case EVENT_RETURN:
        if (state.stage != STAGE_CURSED ||
            (state.startedAt != 0 && static_cast<int32_t>(g_serverTime - state.startedAt) < static_cast<int32_t>(WAKE_UP_MS)))
        {
            return;
        }
        nFighters = GetPlayerCount(packet.value);
        Begin(STAGE_FIGHT);
        BeginWave(0);
        break;
    default:
        return;
    }
    SendToEverybody();
}
