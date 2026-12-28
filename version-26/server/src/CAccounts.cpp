#include "stdafx.h"
#include "CAccounts.h"
#include "CServerLog.h"
#include <map>
#include <sstream>

using Packets::Players::PlayerAccount;

static constexpr uint32_t SAVE_INTERVAL_MS = 3000;
static constexpr const char* FILE_NAME = "cuentas.txt";

static std::map<std::string, PlayerAccount> aAccounts;
static bool bLoaded = false;
static bool bChanged = false;
static uint32_t nSavedAt = 0;

// there may be two servers, one of them in a folder inside of the other one: it is the same game
static std::filesystem::path GetPath()
{
    std::error_code error;
    const std::filesystem::path folder = std::filesystem::current_path(error);
    const std::filesystem::path parent = folder.parent_path();
    if (folder.filename() == "server" && (std::filesystem::exists(parent / "server.exe", error) || std::filesystem::exists(parent / "gta_sa.exe", error)))
    {
        return parent / FILE_NAME;
    }
    return folder / FILE_NAME;
}

// each line: the money, whether there are skills, the skills, and the name until the end of the line
static void Load()
{
    bLoaded = true;
    std::ifstream file(GetPath());
    std::string line;
    while (std::getline(file, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        std::istringstream stream(line);
        PlayerAccount account{};
        int hasStats = 0;
        if (!(stream >> account.money >> hasStats))
        {
            continue;  // the explanation at the top
        }
        account.hasStats = hasStats != 0;
        for (float& stat : account.stats)
        {
            stream >> stat;
            stat = stat >= 0.0f && stat <= AccountShared::MAX_STAT ? stat : 0.0f;
        }
        std::string name;
        if (!stream || !std::getline(stream >> std::ws, name) || name.empty())
        {
            continue;
        }
        account.money = std::clamp(account.money, -AccountShared::MAX_MONEY, AccountShared::MAX_MONEY);
        aAccounts[name] = account;
    }
    CServerLog::Write("Cuentas guardadas: %d", static_cast<int>(aAccounts.size()));
}

void CAccounts::Save()
{
    nSavedAt = g_serverTime;
    bChanged = false;
    const std::filesystem::path path = GetPath();
    std::filesystem::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream file(temporary, std::ios::trunc);
        file << "La plata y las habilidades de cada jugador. Para empezar todos de cero: cerrar el server y borrar este archivo\n";
        for (const auto& account : aAccounts)
        {
            file << account.second.money << ' ' << (account.second.hasStats ? 1 : 0);
            for (float stat : account.second.stats)
            {
                file << ' ' << stat;
            }
            file << ' ' << account.first << '\n';
        }
        if (!file)
        {
            CServerLog::Write("No se pudieron guardar las cuentas");
            return;
        }
    }
    // the old file stays until the new one is complete
    std::error_code error;
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        std::filesystem::copy_file(temporary, path, std::filesystem::copy_options::overwrite_existing, error);
    }
}

void CAccounts::SendTo(CNetworkPlayer* pNetworkPlayer)
{
    if (!bLoaded)
    {
        Load();
    }
    const auto result = aAccounts.emplace(pNetworkPlayer->m_Name, PlayerAccount{});
    if (result.second)
    {
        bChanged = true;
        CServerLog::Write("%s tiene cuenta nueva con $%d", pNetworkPlayer->m_Name, result.first->second.money);
    }
    PlayerAccount packet = result.first->second;
    GetPacketFactory().Send(packet, pNetworkPlayer);
}

void CAccounts::Handle(const PlayerAccount& packet, CNetworkPlayer* pNetworkPlayer)
{
    PlayerAccount& account = aAccounts[pNetworkPlayer->m_Name];
    account = packet;
    if (!packet.hasStats)
    {
        std::fill(std::begin(account.stats), std::end(account.stats), 0.0f);  // there is nothing in them
    }
    bChanged = true;
}

void CAccounts::Process()
{
    if (bChanged && g_serverTime - nSavedAt >= SAVE_INTERVAL_MS)
    {
        Save();
    }
}
