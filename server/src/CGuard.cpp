#include "stdafx.h"
#include "CGuard.h"
#include "CServerLog.h"
#include "CStory.h"
#include <map>
#include <sstream>

using namespace GuardShared;

static constexpr const char* FILE_NAME = "presidente.txt";
static constexpr uint32_t DELAY_MS = 300;  // so it begins at the same time for everybody

static Packets::Guard::GuardState state;
static bool bLoaded = false;
static std::map<uint32_t, playerid_t> aPresent;  // the ones who have seen him speak
static std::map<uint32_t, int> aScores;          // of this try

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
        int isOver = 0;
        if (text >> key >> isOver && key == "presidente" && isOver == 1)
        {
            state.stage = STAGE_OVER;
        }
    }
}

static void Save()
{
    std::ofstream file(CStory::GetPath(FILE_NAME), std::ios::trunc);
    file << "La custodia del presidente. Para jugarla de nuevo: cerrar el server y borrar este archivo\n";
    file << "presidente " << (state.stage == STAGE_OVER ? 1 : 0) << '\n';
    if (!file)
    {
        CServerLog::Write("No se pudo guardar %s", FILE_NAME);
    }
}

static void SendToEverybody()
{ GetPacketFactory().SendToAll(state); }

static void Begin(int stage)
{
    state.stage = stage;
    state.startedAt = std::max<uint32_t>(g_serverTime + DELAY_MS, 1);
    if (stage != STAGE_ESCORT)
    {
        state.hasLeft = false;
    }
    if (stage != STAGE_ESCORT && stage != STAGE_HOME)
    {
        state.hasCar = state.hasOwner = false;
    }
    CServerLog::Write("Presidente: etapa %d", stage);
    if (stage == STAGE_OVER)
    {
        Save();
    }
    SendToEverybody();
}

static bool HasPassed(uint32_t ms)
{ return state.startedAt == 0 || static_cast<int32_t>(g_serverTime - state.startedAt) > static_cast<int32_t>(ms); }

static void BeginCheck(int tries)
{
    aScores.clear();
    state.tries = tries;
    state.hasJumper = false;
    Begin(STAGE_CHECK);
}

static void FinishCheck()
{
    uint32_t best = 0;
    int score = 0;
    for (const auto& other : aScores)
    {
        if (other.second > score && aPresent.count(other.first) != 0)
        {
            score = other.second;
            best = other.first;
        }
    }
    if (score > 0)
    {
        state.hasJumper = true;
        state.jumper = aPresent[best];
        CServerLog::Write("Presidente: salta el jugador %u con %d puntos", best, score);
        Begin(STAGE_JUMP);
    }
    else if (state.tries + 1 < MAX_TRIES)
    {
        BeginCheck(state.tries + 1);
    }
    else
    {
        Begin(STAGE_LOST);
    }
}

void CGuard::SendTo(CNetworkPlayer* pNetworkPlayer)
{
    Load();
    GetPacketFactory().Send(state, pNetworkPlayer);
}

void CGuard::HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer)
{
    const uint32_t player = pNetworkPlayer->m_playerId.value();
    aPresent.erase(player);
    aScores.erase(player);
    const bool isBusy = state.stage != STAGE_WAITING && state.stage != STAGE_OVER && state.stage != STAGE_LOST;
    if (isBusy && aPresent.empty())
    {
        Begin(STAGE_LOST);
        return;
    }
    if (state.stage == STAGE_CHECK && aScores.size() >= aPresent.size())
    {
        FinishCheck();
        return;
    }
    if (state.hasOwner && state.owner == pNetworkPlayer->m_playerId && !aPresent.empty())
    {
        state.owner = aPresent.begin()->second;
        SendToEverybody();
    }
}

static void HandleNext(int stage, const playerid_t& playerid)
{
    if (stage != state.stage)
    {
        return;  // somebody else has already told it
    }
    switch (stage)
    {
    case STAGE_SPEECH:
        BeginCheck(0);
        break;
    case STAGE_CHECK:
        if (HasPassed(CHECK_MS + CHECK_LATE_MS))
        {
            FinishCheck();
        }
        break;
    case STAGE_JUMP:
        state.hasOwner = true;
        state.owner = playerid;
        state.hasCar = false;
        Begin(STAGE_ESCORT);
        break;
    case STAGE_HOME:
        Begin(STAGE_OVER);
        break;
    default:
        break;
    }
}

void CGuard::Handle(const Packets::Guard::GuardEvent& packet, CNetworkPlayer* pNetworkPlayer)
{
    Load();
    const playerid_t playerid = pNetworkPlayer->m_playerId;
    const uint32_t player = playerid.value();
    const bool isPresent = aPresent.count(player) != 0;
    switch (packet.event)
    {
    case EVENT_ARRIVE:
        if (state.stage == STAGE_WAITING || (state.stage == STAGE_LOST && HasPassed(AGAIN_MS)))
        {
            aPresent.clear();
            aPresent[player] = playerid;
            state.tries = 0;
            state.hasJumper = false;
            Begin(STAGE_SPEECH);
        }
        break;
    case EVENT_HERE:
        if (state.stage == STAGE_SPEECH)
        {
            aPresent[player] = playerid;
        }
        break;
    case EVENT_NEXT:
        if (isPresent)
        {
            HandleNext(packet.value, playerid);
        }
        break;
    case EVENT_SCORE:
        if (state.stage == STAGE_CHECK && isPresent && aScores.count(player) == 0)
        {
            aScores[player] = packet.value;
            if (aScores.size() >= aPresent.size())
            {
                FinishCheck();
            }
        }
        break;
    case EVENT_CAR:
        if (state.stage == STAGE_ESCORT && state.hasOwner && state.owner == playerid)
        {
            state.hasCar = true;
            state.car = packet.car;
            SendToEverybody();
        }
        break;
    case EVENT_LEFT:
        if (state.stage == STAGE_ESCORT && state.hasCar && !state.hasLeft)
        {
            state.hasLeft = true;
            aPresent[player] = playerid;  // somebody who came later may be driving
            SendToEverybody();
        }
        break;
    case EVENT_ARRIVED:
        if (state.stage == STAGE_ESCORT && state.hasLeft)
        {
            aPresent[player] = playerid;
            Begin(STAGE_HOME);
        }
        break;
    case EVENT_LOST:
        if (state.stage == STAGE_ESCORT)
        {
            Begin(STAGE_LOST);
        }
        break;
    default:
        break;
    }
}
