#include "CEntryExitMarkerSync.h"
#include "CRadarSync.h"
#include "COnscreenTimerSync.h"
#include "network/packet_types.h"
#include "network/packets/system.h"
#include "stdafx.h"
#include <CWeatherSync.h>
#include <CServerTime.h>
#include <CMoonSync.h>
#include <CRadioSync.h>
#include <COwnRadio.h>
#include <CEmoteSync.h>
#include <CIntoxication.h>
#include <CInteractionSync.h>
#include <CSkinSync.h>
#include <CChaosMode.h>
#include "CErrand.h"
#include "CGuard.h"
#include "CMountain.h"
#include <CWallet.h>
#include <CChaosSync.h>
#include <CModLog.h>
#include <CAutoCoop.h>
#include <CTeamPlay.h>
#include <game_sa/CTagManager.h>

PACKET_HANDLER(ePacketType::PLAYER_CONNECTED, Packets::System::PlayerConnected* pPlayerConnected)
{
    CNetworkPlayer* pNetworkPlayer =
        new CNetworkPlayer(pPlayerConnected->payload.GetPlayerId(), CVector(2246.506f, -1259.552f, 23.9531f));
    CNetworkPlayerManager::Add(pNetworkPlayer);
    CChaosSync::OnPlayerConnected();
    COwnRadio::OnPlayerConnected();

    strcpy_s(pNetworkPlayer->m_Name, pPlayerConnected->payload.name);
    CModLog::Write("%s %s", pNetworkPlayer->m_Name,
        pPlayerConnected->payload.isAlreadyConnected ? "ya estaba en la partida" : "entro a la partida");

    pNetworkPlayer->m_bHasBeenConnectedBeforeMe = pPlayerConnected->payload.isAlreadyConnected;

    if (!pNetworkPlayer->m_bHasBeenConnectedBeforeMe)
    {
        CChat::AddMessage("{c7a6ff}[Player] {d6dce8}" + pNetworkPlayer->GetName() + " connected");
    }
    // TODO REFACTOR
    if (CLocalPlayer::m_bIsHost)
    {
        CRadarSync::SendAllTraces();
        COnscreenTimerSync::SendState();
        CEntryExitMarkerSync::ms_bUpdateAfterProcessingThisFrame = true;
        CTagSync::SyncCurrentState();
        CMoonSync::SyncCurrentState();
    }
}

PACKET_HANDLER(ePacketType::PLAYER_DISCONNECTED, Packets::System::PlayerDisconnected* pPlayerDisconnected)
{
    if (pPlayerDisconnected->payload.playerid == -1)
    {
        if (pPlayerDisconnected->payload.reason ==
            Packets::System::PlayerDisconnected::DISCONNECTION_REASON_VERSION_MISMATCH)
        {
            char buffer[23];
            semver_t expected;
            semver_unpack(pPlayerDisconnected->payload.version, &expected);
            semver_to_string(&expected, buffer, sizeof buffer);
            buffer[22] = '\0';
            CChat::AddMessage(
                "{63c7e8}[Network] {f07878}Tu mod es %s y el server es %s. Actualizalo.", COOPANDREAS_VERSION, buffer);
            CModLog::Write("No se pudo entrar: tu mod es %s y el server es %s, tienen que ser iguales",
                COOPANDREAS_VERSION, buffer);
        }
        else if (pPlayerDisconnected->payload.reason ==
                 Packets::System::PlayerDisconnected::DISCONNECTION_REASON_NAME_TAKEN)
        {
            CChat::AddMessage("{63c7e8}[Network] {e8b86d}Ya hay alguien que se llama '%s'. Eleg\xC3\xAD otro nombre", CLocalPlayer::m_Name);
            CModLog::Write("No se pudo entrar: ya hay alguien que se llama %s", CLocalPlayer::m_Name);
        }
        CNetwork::Disconnect();
        return;
    }

    CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(pPlayerDisconnected->payload.GetPlayerId());
    if (player != nullptr)
    {
        const std::string name = player->GetName();
        switch (pPlayerDisconnected->payload.reason)
        {
            case Packets::System::PlayerDisconnected::DISCONNECTION_REASON_CRASHED:
                CChat::AddMessage("{c7a6ff}[Player] {f07878}A " + name + " se le cerr\xC3\xB3 el juego por un error");
                CModLog::Write("A %s se le cerro el juego por un error", name.c_str());
                break;
            case Packets::System::PlayerDisconnected::DISCONNECTION_REASON_CONNECTION_LOST:
                CChat::AddMessage("{c7a6ff}[Player] {e8b86d}Se perdi\xC3\xB3 la conexi\xC3\xB3n con " + name);
                CModLog::Write("Se perdio la conexion con %s (internet, se le trabo o lo cerro a la fuerza)", name.c_str());
                break;
            default:
                CChat::AddMessage("{c7a6ff}[Player] {d6dce8}" + name + " disconnected");
                CModLog::Write("%s se fue de la partida", name.c_str());
                break;
        }
        CNetworkPlayerManager::Remove(player);
        delete player;
    }
}

PACKET_HANDLER(ePacketType::PLAYER_HANDSHAKE, Packets::System::PlayerHandshake* pPlayerHandshake)
{
    if (!pPlayerHandshake->yourid.valid())
        return;

    CNetworkPlayerManager::m_localPlayerId = pPlayerHandshake->yourid;

    CNetworkVehicleManager::ResetIdAllocator();
    CNetworkPedManager::ResetIdAllocator();
    CNetworkObjectManager::ResetIdAllocator();
    CRadioSync::Reset();
    CEmoteSync::Reset();
    CIntoxication::Reset();
    CInteractionSync::Reset();
    CSkinSync::Reset();
    CChaosSync::Reset();
    CWallet::Reset();
    CMountain::Reset();
    CErrand::Reset();
    CGuard::Reset();
    CChaosMode::Reset();
    CTeamPlay::Reset();

    CServerTime::Reset();
    CNetwork::m_bAuthenticated = true;
    CPatch::RevertTemporaryPatches();
    logger::info("Authenticated, playerid %s", to_string(pPlayerHandshake->yourid).c_str());

    CModLog::Write("Conectado al server %s:%d como %s", CNetwork::m_IpAddress, CNetwork::m_nPort, CLocalPlayer::m_Name);
    static bool isWarningShown = false;
    if (CModLog::WasClosedBadly() && !isWarningShown)
    {
        isWarningShown = true;
        CChat::AddMessage("{e8b86d}La vez anterior el juego no se cerr\xC3\xB3 bien. Mir\xC3\xA1 CoopAndreas_log.txt");
    }
}

PACKET_HANDLER(ePacketType::RTT_BROADCAST, Packets::System::RTTBroadcast* pRTTBroadcast)
{
    for (int nRTTIndex = 0; nRTTIndex < pRTTBroadcast->playerCount; nRTTIndex++)
    {
        Packets::System::RTTBroadcast::SPlayerRTT& playerRTT = pRTTBroadcast->rtts[nRTTIndex];
        if (playerRTT.playerid == CNetworkPlayerManager::m_localPlayerId)
        {
            continue;
        }

        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerRTT.playerid);
        if (pNetworkPlayer != nullptr)
        {
            pNetworkPlayer->m_nRTT = playerRTT.rtt;
        }
    }
}

PACKET_HANDLER(ePacketType::PLAYER_ASSIGN_HOST, Packets::System::PlayerAssignHost* pPlayerAssignHost)
{
    // he may have left before, so don't look for him among the players
    static playerid_t lastHostId{};
    bool isHostChanged = lastHostId.valid() && lastHostId != pPlayerAssignHost->playerid;
    lastHostId = pPlayerAssignHost->playerid;
    if (isHostChanged)
    {
        CTeamPlay::OnHostChanged();
        CAutoCoop::OnHostChanged();
    }

    if (pPlayerAssignHost->playerid == CNetworkPlayerManager::m_localPlayerId)
    {
        CLocalPlayer::m_bIsHost = true;

        CPatch::RevertTemporaryPatchesForHost();  // TODO is this needed?

        CNetworkPedManager::AssignHost();
        CWeatherSync::SyncCurrentState();
        CTagSync::SyncCurrentState();
        CRadarSync::SendAllTraces();
        COnscreenTimerSync::ClearNetworkEntries();
        COnscreenTimerSync::SendState();
        CChat::AddMessage("{c7a6ff}[Player] {d6dce8}You are the host now");
        CModLog::Write("Ahora sos el anfitrion");
        return;
    }

    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        if (pNetworkPlayer->m_playerId == pPlayerAssignHost->playerid)
        {
            CChat::AddMessage("{c7a6ff}[Player] {d6dce8}" + pNetworkPlayer->GetName() + " is the host now");
            pNetworkPlayer->m_bIsHost = true;
        }
        else
        {
            pNetworkPlayer->m_bIsHost = false;
        }
    }

    CLocalPlayer::m_bIsHost = false;
}

PACKET_HANDLER(ePacketType::PLAYER_CHAT_MESSAGE, Packets::System::ChatMessage* pChatMessage)
{
    CNetworkPlayer* player = CNetworkPlayerManager::GetPlayer(pChatMessage->senderPlayerid);

    if (player)
    {
        CChat::AddPlayerChatMessage(player->GetName().c_str(), pChatMessage->message);
    }
}
