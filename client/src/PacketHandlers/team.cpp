#include "stdafx.h"
#include "CAreaSync.h"
#include "CTeamDance.h"
#include "CTeamPlay.h"
#include "CTeamRace.h"
#include "CTeamRide.h"
#include "network/packets/team.h"

PACKET_HANDLER(ePacketType::TEAM_SCENE, Packets::Team::Scene* pScene)
{
    CTeamPlay::HandlePacket(*pScene);
}

PACKET_HANDLER(ePacketType::TEAM_RIDE, Packets::Team::Ride* pRide)
{
    CTeamRide::HandlePacket(*pRide);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE, Packets::Team::Dance* pDance)
{
    CTeamDance::HandlePacket(*pDance);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE_SCORE, Packets::Team::DanceScore* pDanceScore)
{
    CTeamDance::HandlePacket(*pDanceScore);
}

PACKET_HANDLER(ePacketType::TEAM_DANCE_MOVE, Packets::Team::DanceMove* pDanceMove)
{
    CTeamDance::HandlePacket(*pDanceMove);
}

PACKET_HANDLER(ePacketType::TEAM_RACE, Packets::Team::Race* pRace)
{
    CTeamRace::HandlePacket(*pRace);
}

PACKET_HANDLER(ePacketType::TEAM_AREA, Packets::Team::Area* pArea)
{
    CAreaSync::HandlePacket(*pArea);
}

PACKET_HANDLER(ePacketType::TEAM_ACTION, Packets::Team::Action* pAction)
{
    CTeamPlay::HandlePacket(*pAction);
}
