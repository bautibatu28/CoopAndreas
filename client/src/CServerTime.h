#pragma once

class CServerTime
{
public:
    static constexpr uint32_t REQUEST_FREQUENCY = 500;
    static void Process();
    
    static void RecalculateOffset(int32_t newOffset);
    static void RecalculateServerTime();
    static void SendRequest();
    static void Reset();

    // The server hasn't told the time yet. Before that `g_serverTime` is 0, and the server puts its own time in the packets
    static bool IsSynced() { return m_bSynced; }

    static uint32_t m_requestTick;
    static uint32_t m_lastUpdated;
    static int32_t m_serverTimeOffset;
    static bool m_bSynced;
};

extern server_time_t g_serverTime;