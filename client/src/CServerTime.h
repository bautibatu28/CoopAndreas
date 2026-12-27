#pragma once

class CServerTime
{
public:
    static void Process();
    static void Reset();

    static void RecalculateServerTime();
    static void SendRequest();
    static void HandleRespond(uint32_t clientTick, uint32_t serverTime);

    // The server hasn't told the time yet. Before that `g_serverTime` is 0, and the server puts its own time in the packets
    static bool IsSynced() { return m_bSynced; }

    static int32_t m_serverTimeOffset;

private:
    // how far the clock of the server is, according to one answer
    struct SSample
    {
        int32_t offset = 0;
        uint32_t rtt = 0;
        uint32_t receivedAt = 0;
    };
    static constexpr int SAMPLE_COUNT = 24;

    static SSample m_samples[SAMPLE_COUNT];
    static int m_sampleCount;  // all of them, the old ones too
    static int m_rejectedCount;
    static uint32_t m_lastRequestAt;
    static bool m_bSynced;
};

extern server_time_t g_serverTime;
