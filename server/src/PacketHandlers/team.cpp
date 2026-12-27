#include "stdafx.h"
#include "network/packet_handler.h"
#include "network/packets/team.h"

template <typename T>
static void RelayFromHost(T& packet, CNetworkPlayer* pNetworkPlayer)
{
    if (pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(packet, pNetworkPlayer);
    }
}

PACKET_HANDLER(ePacketType::TEAM_SCENE, Packets::Team::Scene* pScene, CNetworkPlayer* pNetworkPlayer)
{
    RelayFromHost(*pScene, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_RIDE, Packets::Team::Ride* pRide, CNetworkPlayer* pNetworkPlayer)
{
    RelayFromHost(*pRide, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE, Packets::Team::Dance* pDance, CNetworkPlayer* pNetworkPlayer)
{
    RelayFromHost(*pDance, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE_SCORE, Packets::Team::DanceScore* pDanceScore, CNetworkPlayer* pNetworkPlayer)
{
    pDanceScore->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pDanceScore, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE_MOVE, Packets::Team::DanceMove* pDanceMove, CNetworkPlayer* pNetworkPlayer)
{
    pDanceMove->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pDanceMove, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_RACE, Packets::Team::Race* pRace, CNetworkPlayer* pNetworkPlayer)
{
    RelayFromHost(*pRace, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_AREA, Packets::Team::Area* pArea, CNetworkPlayer* pNetworkPlayer)
{
    pArea->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pArea, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::TEAM_ACTION, Packets::Team::Action* pAction, CNetworkPlayer* pNetworkPlayer)
{
    pAction->senderPlayerid = pNetworkPlayer->m_playerId;
    if (pAction->action == TeamShared::ACTION_THROW_BOX || pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(*pAction, pNetworkPlayer);
    }
}
