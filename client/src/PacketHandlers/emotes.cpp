#include "stdafx.h"
#include "CBodyGuns.h"
#include "CEmoteSync.h"
#include "CInteractionSync.h"
#include "CSkinSync.h"
#include "network/packets/emotes.h"

PACKET_HANDLER(ePacketType::PLAYER_EMOTE, Packets::Emotes::PlayerEmote* pPlayerEmote)
{
    CEmoteSync::HandlePacket(*pPlayerEmote);
}

PACKET_HANDLER(ePacketType::PLAYER_SKIN, Packets::Emotes::PlayerSkin* pPlayerSkin)
{
    CSkinSync::HandlePacket(*pPlayerSkin);
}

PACKET_HANDLER(ePacketType::PLAYER_WEAPONS, Packets::Emotes::PlayerWeapons* pPlayerWeapons)
{
    CBodyGuns::HandlePacket(*pPlayerWeapons);
}

PACKET_HANDLER(ePacketType::PLAYER_INTERACTION, Packets::Emotes::PlayerInteraction* pPlayerInteraction)
{
    CInteractionSync::HandlePacket(*pPlayerInteraction);
}
