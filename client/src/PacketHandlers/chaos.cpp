#include "stdafx.h"
#include "CChaosAbduction.h"
#include "CChaosActions.h"
#include "CChaosActors.h"
#include "CChaosGames.h"
#include "CChaosPranks.h"
#include "CChaosChallenge.h"
#include "CChaosHunt.h"
#include "CChaosMode.h"
#include "CChaosPong.h"
#include "CChaosSync.h"
#include "CHalfCrowd.h"
#include "CHalfLife.h"
#include "CNextbot.h"
#include "CSpider.h"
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

PACKET_HANDLER(ePacketType::CHAOS_CHALLENGE, Packets::Chaos::ChaosChallenge* pChaosChallenge)
{
    CChaosChallenge::HandlePacket(*pChaosChallenge);
}

PACKET_HANDLER(ePacketType::CHAOS_PONG, Packets::Chaos::ChaosPong* pChaosPong)
{
    CChaosPong::HandlePacket(*pChaosPong);
}

PACKET_HANDLER(ePacketType::CHAOS_HUNT, Packets::Chaos::ChaosHunt* pChaosHunt)
{
    CChaosHunt::HandlePacket(*pChaosHunt);
}

PACKET_HANDLER(ePacketType::CHAOS_PRANK, Packets::Chaos::ChaosPrank* pChaosPrank)
{
    CChaosPranks::HandlePacket(*pChaosPrank);
}

PACKET_HANDLER(ePacketType::CHAOS_GAME, Packets::Chaos::ChaosGame* pChaosGame)
{
    if (pChaosGame->game == ChaosShared::GAME_ESCAPE)
    {
        CChaosAbduction::HandlePacket(*pChaosGame);
        return;
    }
    CChaosGames::HandlePacket(*pChaosGame);
}

PACKET_HANDLER(ePacketType::CHAOS_ACTOR, Packets::Chaos::ChaosActor* pChaosActor)
{
    CChaosActors::HandlePacket(*pChaosActor);
}

PACKET_HANDLER(ePacketType::CHAOS_SPIDER, Packets::Chaos::ChaosSpider* pChaosSpider)
{
    CSpider::HandlePacket(*pChaosSpider);
}

PACKET_HANDLER(ePacketType::HALF_ROCKET, Packets::Chaos::HalfRocket* pHalfRocket)
{
    CHalfLife::HandlePacket(*pHalfRocket);
}

PACKET_HANDLER(ePacketType::HALF_BODY, Packets::Chaos::HalfBody* pHalfBody)
{
    CHalfCrowd::HandlePacket(*pHalfBody);
}
