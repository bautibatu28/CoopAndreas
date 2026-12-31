#include "stdafx.h"
#include "network/packet_handler.h"
#include "network/packets/emotes.h"

PACKET_HANDLER(ePacketType::PLAYER_EMOTE, Packets::Emotes::PlayerEmote* pPlayerEmote, CNetworkPlayer* pNetworkPlayer)
{
    pPlayerEmote->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pPlayerEmote, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::PLAYER_SKIN, Packets::Emotes::PlayerSkin* pPlayerSkin, CNetworkPlayer* pNetworkPlayer)
{
    pPlayerSkin->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pPlayerSkin, pNetworkPlayer);
}

PACKET_HANDLER(ePacketType::PLAYER_WEAPONS, Packets::Emotes::PlayerWeapons* pPlayerWeapons, CNetworkPlayer* pNetworkPlayer)
{
    pPlayerWeapons->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pPlayerWeapons, pNetworkPlayer);
}

// everyone gets it, only the target pays attention
PACKET_HANDLER(ePacketType::PLAYER_INTERACTION, Packets::Emotes::PlayerInteraction* pPlayerInteraction,
    CNetworkPlayer* pNetworkPlayer)
{
    pPlayerInteraction->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pPlayerInteraction, pNetworkPlayer);
}
