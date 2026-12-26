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
