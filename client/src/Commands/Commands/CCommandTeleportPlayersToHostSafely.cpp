#include "stdafx.h"
#include "CCommandTeleportPlayersToHostSafely.h"
#include <CAreaSync.h>
#include <CGeneral.h>
#include <CPedPlacement.h>

static constexpr int MAX_TELEPORT_SLOTS = 3;
static constexpr float MIN_DIST = 1.0f;
static constexpr float MAX_DIST = 5.0f;
static void CalculateSafePositions(CVector& targetPos, float targetHeading, int playerCount, CVector* out) 
{
	if (playerCount == 0) return;

	for (int attempt = 0, pedIndex = 0; attempt < 2 && pedIndex < playerCount; attempt++)
	{
		for (float dist = MIN_DIST; dist <= MAX_DIST && pedIndex < playerCount; dist += 0.5f)
		{
			for (float angle = targetHeading + 2.35619f; angle < targetHeading + 6.28319f && pedIndex < playerCount; angle += attempt == 0 ? 0.7f : 0.35f)
			{
				float rad = CGeneral::LimitRadianAngle(angle);
				CVector offset(-sinf(rad), cosf(rad), 0.0f);
				CVector teleportPos = targetPos + offset * dist;

				if (CPedPlacement::FindZCoorForPed(&teleportPos))
				{
					if (!CWorld::TestSphereAgainstWorld(teleportPos, 0.35f, false, true, true, true, true, true, false)
						&& CWorld::GetIsLineOfSightClear(targetPos, teleportPos, true, true, false, true, true, false, false))
					{
						out[pedIndex++] = teleportPos;
					}
				}
			}
		}
	}
}

void CCommandTeleportPlayersToHostSafely::Process(CRunningScript* script)
{
	script->CollectParameters(3);

	assert(CLocalPlayer::m_bIsHost);
	
	std::vector<CNetworkPlayer*> networkPlayers;
	for (int i = 0; i < MAX_TELEPORT_SLOTS; i++)
	{
		if (ScriptParams[i] != -1)
		{
			if (auto ped = CPools::GetPed(ScriptParams[i]))
			{
				if (auto networkPlayer = CNetworkPlayerManager::GetPlayer(ped))
				{
					networkPlayers.push_back(networkPlayer);
				}
			}
		}
	}

	Teleport(networkPlayers, false);
}

void CCommandTeleportPlayersToHostSafely::Teleport(const std::vector<CNetworkPlayer*>& networkPlayers, bool setArea)
{
	int playerCount = static_cast<int>(networkPlayers.size());
	if (playerCount == 0) return;

	std::vector<CVector> positions(playerCount, CVector(0.0f, 0.0f, 0.0f));

	CVector hostPosition = FindPlayerCoors(0);
	CalculateSafePositions(hostPosition, FindPlayerPed(0)->m_fCurrentRotation, playerCount, positions.data());
	for (int i = 0; i < playerCount; i++)
	{
		if (positions[i].x == 0.0f && positions[i].y == 0.0f && positions[i].z == 0.0f)
		{
			positions[i] = hostPosition;
		}
		Packets::Scripts::TeleportPlayerScripted packet{};
		packet.playerid = networkPlayers[i]->m_playerId;
		packet.pos = positions[i];
		packet.heading = FindPlayerPed(0)->m_fCurrentRotation;
		packet.bSetArea = setArea;
		packet.areaId = FindPlayerPed(0)->m_nAreaCode;
		CAreaSync::WriteDoor(packet);
		GetPacketFactory().Send(packet);
	}
}
