#include "stdafx.h"
#include "CChaosActions.h"
#include "CChaosMode.h"
#include "CChaosSync.h"
#include "CNextbot.h"
#include "network/packets/chaos.h"

PACKET_HANDLER(ePacketType::WORLD_LOOK, Packets::Chaos::WorldLook* pWorldLook)
{
    CChaosSync::HandlePacket(*pWorldLook);
}

PACKET_HANDLER(ePacketType::CHAOS_STATE, Packets::Chaos::ChaosState* pChaosState)
{
    CChaosSync::HandlePacket(*pChaosState);
}

PACKET_HANDLER(ePacketType::CHAOS_MODE_STATE, Packets::Chaos::ChaosModeState* pChaosModeState)
{
    CChaosMode::HandlePacket(*pChaosModeState);
}

PACKET_HANDLER(ePacketType::CHAOS_VOTE, Packets::Chaos::ChaosVote* pChaosVote)
{
    CChaosMode::HandlePacket(*pChaosVote);
}

PACKET_HANDLER(ePacketType::CHAOS_ACTION, Packets::Chaos::ChaosAction* pChaosAction)
{
    CChaosActions::HandlePacket(*pChaosAction);
}

PACKET_HANDLER(ePacketType::CHAOS_NEXTBOT, Packets::Chaos::ChaosNextbot* pChaosNextbot)
{
    CNextbot::HandlePacket(*pChaosNextbot);
}
