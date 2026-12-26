#include "stdafx.h"
#include "network/packet_handler.h"
#include "network/packets/emotes.h"

PACKET_HANDLER(ePacketType::PLAYER_EMOTE, Packets::Emotes::PlayerEmote* pPlayerEmote, CNetworkPlayer* pNetworkPlayer)
{
    pPlayerEmote->senderPlayerid = pNetworkPlayer->m_playerId;
    GetPacketFactory().SendToAll(*pPlayerEmote, pNetworkPlayer);
}
