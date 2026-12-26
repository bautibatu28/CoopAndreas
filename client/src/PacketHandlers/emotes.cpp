#include "stdafx.h"
#include "CEmoteSync.h"
#include "network/packets/emotes.h"

PACKET_HANDLER(ePacketType::PLAYER_EMOTE, Packets::Emotes::PlayerEmote* pPlayerEmote)
{
    CEmoteSync::HandlePacket(*pPlayerEmote);
}
