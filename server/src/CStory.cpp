#include "stdafx.h"
#include "CStory.h"
#include "CServerLog.h"
#include <random>
#include <sstream>

using namespace StoryShared;

static constexpr const char* FILE_NAME = "historia.txt";
static constexpr uint32_t WOUNDED_MS = 45000;  // nobody has gone on with him: he goes away and gets well
static constexpr uint32_t DELAY_MS = 300;  // so it begins at the same time for everybody

static Packets::Story::StoryState state;
static bool bLoaded = false;
static uint32_t nLeftAt = 0;  // when he was left to another player

// there may be two servers, one of them in a folder inside of the other one: it is the same game
std::filesystem::path CStory::GetPath(const char* name)
{
    std::error_code error;
    const std::filesystem::path folder = std::filesystem::current_path(error);
    const std::filesystem::path parent = folder.parent_path();
    if (folder.filename() == "server" && (std::filesystem::exists(parent / "server.exe", error) || std::filesystem::exists(parent / "gta_sa.exe", error)))
    {
        return parent / name;
    }
    return folder / name;
}

static void ChooseSpot()
{
    static std::mt19937 generator{std::random_device{}()};
    state.spot = static_cast<int32_t>(generator() % SPOT_COUNT);
}

static void Load()
{
    if (bLoaded)
    {
        return;
    }
    bLoaded = true;
    ChooseSpot();
    std::ifstream file(CStory::GetPath(FILE_NAME));
    std::string line;
    while (std::getline(file, line))
    {
        std::istringstream text(line);
        std::string key;
        int stage = 0;
        if (text >> key >> stage && key == "montana" && stage >= 0 && stage < STAGE_COUNT)
        {
            state.stage = stage;
        }
    }
}

static void Save()
{
    std::ofstream file(CStory::GetPath(FILE_NAME), std::ios::trunc);
    file << "Lo que ya paso en la montana. Para que vuelva a pasar: cerrar el server y borrar este archivo\n";
    file << "montana " << state.stage << '\n';
    if (!file)
    {
        CServerLog::Write("No se pudo guardar %s", FILE_NAME);
    }
}

static void SendToEverybody()
{ GetPacketFactory().SendToAll(state); }

void CStory::SendTo(CNetworkPlayer* pNetworkPlayer)
{
    Load();
    GetPacketFactory().Send(state, pNetworkPlayer);
}

static void Release()
{
    state.hasOwner = false;
    state.heading = 0.0f;
    ChooseSpot();
    SendToEverybody();
}

void CStory::HandlePlayerDisconnected(CNetworkPlayer* pNetworkPlayer)
{
    if (state.hasOwner && state.owner == pNetworkPlayer->m_playerId)
    {
        // the others may be still there, so he comes back to the same place
        state.hasOwner = false;
        state.heading = 0.0f;
        SendToEverybody();
    }
}

static void Begin(int stage, const Packets::Story::StoryEvent& packet)
{
    state.stage = stage;
    state.hasOwner = false;
    state.startedAt = g_serverTime + DELAY_MS;
    state.place = packet.place;
    state.heading = packet.heading;
    Save();
    SendToEverybody();
    CServerLog::Write("Montana: etapa %d", stage);
}

void CStory::Handle(const Packets::Story::StoryEvent& packet, CNetworkPlayer* pNetworkPlayer)
{
    Load();
    const bool isOwner = state.hasOwner && state.owner == pNetworkPlayer->m_playerId;
    switch (packet.event)
    {
    case EVENT_CLAIM:
        if (state.stage == STAGE_BEAST && !state.hasOwner && state.heading > 0.0f && g_serverTime - nLeftAt > WOUNDED_MS)
        {
            Release();
        }
        else if (state.stage == STAGE_BEAST && !state.hasOwner)
        {
            state.hasOwner = true;
            state.owner = pNetworkPlayer->m_playerId;
            SendToEverybody();
        }
        break;
    case EVENT_RELEASE:
        if (isOwner && state.stage == STAGE_BEAST && packet.heading > 0.0f && packet.heading <= 1.0f)
        {
            state.hasOwner = false;
            state.place = packet.place;
            state.heading = packet.heading;
            nLeftAt = g_serverTime;
            SendToEverybody();
        }
        else if (isOwner)
        {
            Release();
        }
        break;
    case EVENT_BEATEN:
        if (state.stage == STAGE_BEAST && isOwner)
        {
            Begin(STAGE_COOK, packet);
        }
        break;
    case EVENT_COOK:
        if (state.stage == STAGE_COOK && (state.startedAt == 0 || static_cast<int32_t>(g_serverTime - state.startedAt) > static_cast<int32_t>(COOK_AFTER_MS)))
        {
            Begin(STAGE_NOBODY, packet);
        }
        break;
    default:
        break;
    }
}

void CStory::HandleAct(Packets::Story::StoryAct& packet, CNetworkPlayer* pNetworkPlayer)
{
    if (state.stage == STAGE_BEAST && state.hasOwner && state.owner == pNetworkPlayer->m_playerId)
    {
        GetPacketFactory().SendToAll(packet, pNetworkPlayer);
    }
}
