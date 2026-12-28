#include "stdafx.h"
#include "CChaosHunt.h"

CVector2D GetPlayerMarkerPosition()
{
	CVector2D vec = FindPlayerCoors(-1) - CRadar::vec2DRadarOrigin;
	CVector2D playerDirection = 
	{ 
		vec.x / CRadar::m_radarRange, 
		vec.y / CRadar::m_radarRange 
	};

	CVector2D rotatedPos = {
		CRadar::cachedSin * playerDirection.y + CRadar::cachedCos * playerDirection.x,
		CRadar::cachedCos * playerDirection.y - CRadar::cachedSin * playerDirection.x
	};
	CRadar::LimitRadarPoint(rotatedPos);

	CVector2D ret{};
	
	CRadar::TransformRadarPointToScreenSpace(ret, rotatedPos);

	return ret;
};

float CalculateMarkerAngle(CNetworkPlayer* player)
{
	float baseAngle = player->m_pPed->m_nPhysicalFlags.bOnSolidSurface ? player->m_pPed->GetHeading() : player->m_onFootSnapshotInterpolated.currentRotation.m_angle;

	if (player->m_pPed->m_pVehicle && player->m_pPed->m_nPedFlags.bInVehicle)
	{
		baseAngle = player->m_pPed->m_pVehicle->GetHeading();
	}

	if (!FrontEndMenuManager.m_bDrawRadarOrMap)
	{
		return baseAngle - CRadar::m_fRadarOrientation - (float)M_PI;
	}
	else
	{
		return baseAngle - CRadar::m_fRadarOrientation + (float)M_PI;
	}
}

void CNetworkPlayerMapPin::Process()
{
	for (auto player : CNetworkPlayerManager::m_pPlayers)
	{
		CWorld::PlayerInFocus = player->GetInternalId();

		if (CWorld::PlayerInFocus == -1)
			continue;

		// the others look for him
		if (CChaosHunt::IsHiddenOnMap(player->m_playerId))
			continue;
		const bool isWanted = CChaosHunt::IsWantedOnMap(player->m_playerId);
		const bool isBlinking = isWanted && GetTickCount() % 700 < 350;
		const float size = isWanted ? (isBlinking ? 8.5f : 7.0f) : 5.0f;
		CRGBA color = player->m_pPed->IsHidden() ? CRGBA{ 50, 50, 50, 255 } : CRGBA{ 255, 255, 255, 255 };
		if (isWanted)
			color = isBlinking ? CRGBA{ 255, 150, 40, 255 } : CRGBA{ 255, 25, 25, 255 };

		CVector2D pos = GetPlayerMarkerPosition();
		float angle = CalculateMarkerAngle(player);

		CRadar::DrawRotatingRadarSprite(
			&CRadar::RadarBlipSprites[RADAR_SPRITE_CENTRE],
			pos.x,
			pos.y,
			angle,
			size * RsGlobal.maximumWidth / 640,
			size * RsGlobal.maximumHeight / 360,
			color
		);
	}

	CWorld::PlayerInFocus = 0;
}