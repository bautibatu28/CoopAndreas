#include "stdafx.h"
#include "CChaosSync.h"
#include "network/packets/chaos.h"

PACKET_HANDLER(ePacketType::WORLD_LOOK, Packets::Chaos::WorldLook* pWorldLook)
{
    CChaosSync::HandlePacket(*pWorldLook);
}

PACKET_HANDLER(ePacketType::CHAOS_STATE, Packets::Chaos::ChaosState* pChaosState)
{
    CChaosSync::HandlePacket(*pChaosState);
}
