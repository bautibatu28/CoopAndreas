#include "stdafx.h"
#include "CIslands.h"
#include "CModLog.h"

// 0 - only Los Santos, 1 - also San Fierro, 2 - everything. The story goes up to 4, but that doesn't open anything else
static constexpr int ALL_OPEN = 2;
static constexpr uint32_t PAUSE_MS = 2000;

// where there are no cars until the story opens the last city
static constexpr float aRoads[][6] = {
    {-2696.4641f, 1239.866f, 40.7599f, -2665.3589f, 2190.96f, 70.8125f},
    {-2740.6941f, 2233.6179f, 40.8431f, -2720.9099f, 2338.2241f, 80.4822f},
    {-2695.584f, 1237.981f, 40.7328f, -2664.417f, 1454.767f, 60.8126f},
    {-995.0013f, -416.2032f, 30.4207f, -940.5399f, -251.8564f, 40.6762f},
    {-205.8387f, 250.7443f, 7.2472f, -131.0039f, 481.8496f, 15.9152f},
    {-100.7515f, -927.8298f, 18.0f, -68.3752f, -891.9871f, 14.0f},
    {609.7595f, 327.3437f, 15.8783f, 429.8884f, 616.0168f, 20.289f},
    {317.1688f, 707.7672f, 7.0f, 437.5726f, 709.0657f, 20.5578f},
    {391.1194f, 640.015f, 7.0f, 402.2627f, 664.798f, 18.5098f},
    {289.2904f, 636.3991f, 7.8675f, 409.4943f, 702.3849f, 20.0345f},
    {300.3153f, 718.7909f, 7.7846f, 316.7906f, 781.0926f, 14.0795f},
    {254.9982f, 837.029f, 10.1731f, 270.7453f, 929.2404f, 30.2553f},
    {210.7811f, 939.2068f, 10.9062f, 249.4799f, 959.1111f, 30.2141f},
    {230.4545f, 946.0961f, 20.6674f, 255.9772f, 969.2755f, 30.4776f},
    {249.4279f, 899.7975f, 10.5871f, 268.6826f, 933.5995f, 30.3975f},
    {312.1081f, 694.1089f, 6.0f, 324.0811f, 733.0005f, 10.0f},
    {324.4526f, 804.9198f, 9.6186f, 332.8747f, 814.356f, 14.3925f},
    {1690.819f, 376.5103f, 28.1103f, 1730.223f, 445.2955f, 30.8414f},
    {1643.536f, 227.3723f, 27.4457f, 1673.062f, 295.5788f, 30.0815f},
    {1673.765f, 388.1013f, 40.2331f, 1815.8621f, 804.9291f, 10.0f},
    {1705.156f, 308.3448f, 20.0f, 1710.948f, 316.4094f, 23.5612f},
    {-12.7067f, -1522.455f, 1.0f, 80.8463f, -1517.111f, 5.0f},
    {-16.3392f, -1532.882f, 0.0394f, 69.3401f, -1523.771f, 5.922f},
    {618.7253f, -1189.606f, 18.0f, 623.5441f, -1161.981f, 22.0f},
    {-33.4208f, -1341.84f, 9.0f, 35.3764f, -1303.948f, 13.0f},
    {-41.2393f, -1385.87f, 8.0f, -3.5883f, -1368.856f, 10.5f},
    {-1690.705f, 539.6102f, 30.3278f, -1100.567f, 1140.569f, 50.735f},
    {-1799.541f, 379.7155f, 16.0f, -1780.199f, 392.2779f, 18.0f},
    {-1092.429f, 1286.505f, 30.0f, -1077.038f, 1319.495f, 35.0f},
    {-1860.1331f, 314.7891f, 38.0f, -1638.563f, 557.4354f, 40.0f},
    {-1737.333f, 455.9431f, 30.3573f, -1710.363f, 500.6261f, 40.4891f},
    {-1689.229f, 513.0995f, 30.2597f, -1679.124f, 524.8383f, 40.25f},
    {-1742.906f, 500.7302f, 30.4679f, -1650.312f, 551.8201f, 40.7455f},
};

void CIslands::Process()
{
    static uint32_t nLookedAt = 0;
    CPlayerPed* pPed = FindPlayerPed(0);
    if (GetTickCount() - nLookedAt < PAUSE_MS || !pPed || !pPed->m_matrix || CCutsceneMgr::ms_running || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }
    nLookedAt = GetTickCount();
    // the story takes it back a couple of times, so it is looked at all the time
    const int open = static_cast<int>(CStats::GetStatValue(STAT_CITY_UNLOCKED));
    if (open >= ALL_OPEN)
    {
        return;
    }
    CStats::SetStatValue(STAT_CITY_UNLOCKED, static_cast<float>(ALL_OPEN));
    Command<Commands::REMOVE_IPL>("BARRIERS1");
    Command<Commands::REMOVE_IPL>("BARRIERS2");
    for (const auto& road : aRoads)
    {
        Command<Commands::SWITCH_ROADS_ON>(road[0], road[1], road[2], road[3], road[4], road[5]);
    }
    if (!CTheScripts::IsPlayerOnAMission())
    {
        Command<Commands::CLEAR_WANTED_LEVEL>(0);  // he could have got them for being there
    }
    CModLog::Write("Mapa: todas las ciudades abiertas (antes %d)", open);
}
