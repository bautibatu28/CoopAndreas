#include "stdafx.h"
#include "network/packet_handler.h"
#include "network/packets/chaos.h"

PACKET_HANDLER(ePacketType::WORLD_LOOK, Packets::Chaos::WorldLook* pWorldLook, CNetworkPlayer* pNetworkPlayer)
{
    if (pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(*pWorldLook, pNetworkPlayer);
    }
}

PACKET_HANDLER(ePacketType::CHAOS_STATE, Packets::Chaos::ChaosState* pChaosState, CNetworkPlayer* pNetworkPlayer)
{
    if (pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(*pChaosState, pNetworkPlayer);
    }
}

PACKET_HANDLER(ePacketType::CHAOS_MODE_STATE, Packets::Chaos::ChaosModeState* pChaosModeState, CNetworkPlayer* pNetworkPlayer)
{
    if (pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(*pChaosModeState, pNetworkPlayer);
    }
}

// everyone gets it, only the host counts
PACKET_HANDLER(ePacketType::CHAOS_VOTE, Packets::Chaos::ChaosVote* pChaosVote, CNetworkPlayer* pNetworkPlayer)
{
    pChaosVote->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosVote, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_ACTION, Packets::Chaos::ChaosAction* pChaosAction, CNetworkPlayer* pNetworkPlayer)
{
    pChaosAction->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosAction, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_NEXTBOT, Packets::Chaos::ChaosNextbot* pChaosNextbot, CNetworkPlayer* pNetworkPlayer)
{
    if (pNetworkPlayer->m_bIsHost)
    {
        GetPacketFactory().SendToAll(*pChaosNextbot, pNetworkPlayer);
    }
}

PACKET_HANDLER(ePacketType::CHAOS_CHALLENGE, Packets::Chaos::ChaosChallenge* pChaosChallenge, CNetworkPlayer* pNetworkPlayer)
{
    pChaosChallenge->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosChallenge, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_PONG, Packets::Chaos::ChaosPong* pChaosPong, CNetworkPlayer* pNetworkPlayer)
{
    pChaosPong->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosPong, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_HUNT, Packets::Chaos::ChaosHunt* pChaosHunt, CNetworkPlayer* pNetworkPlayer)
{
    pChaosHunt->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosHunt, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_PRANK, Packets::Chaos::ChaosPrank* pChaosPrank, CNetworkPlayer* pNetworkPlayer)
{
    pChaosPrank->senderPlayerid = pNetworkPlayer->m_playerId;
    if (CNetworkPlayer* pTarget = CNetworkPlayerManager::GetPlayer(pChaosPrank->targetPlayerid))
    {
        GetPacketFactory().Send(*pChaosPrank, pTarget);
    }
}

PACKET_HANDLER(ePacketType::CHAOS_GAME, Packets::Chaos::ChaosGame* pChaosGame, CNetworkPlayer* pNetworkPlayer)
{
    pChaosGame->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosGame, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::CHAOS_ACTOR, Packets::Chaos::ChaosActor* pChaosActor, CNetworkPlayer* pNetworkPlayer)
{
    GetPacketFactory().SendToAll(*pChaosActor, pNetworkPlayer);
}

// from whoever is chased by it
PACKET_HANDLER(ePacketType::CHAOS_SPIDER, Packets::Chaos::ChaosSpider* pChaosSpider, CNetworkPlayer* pNetworkPlayer)
{
    pChaosSpider->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pChaosSpider, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::HALF_ROCKET, Packets::Chaos::HalfRocket* pHalfRocket, CNetworkPlayer* pNetworkPlayer)
{
    pHalfRocket->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pHalfRocket, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::HALF_BODY, Packets::Chaos::HalfBody* pHalfBody, CNetworkPlayer* pNetworkPlayer)
{
    pHalfBody->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pHalfBody, pNetworkPlayer);
}
