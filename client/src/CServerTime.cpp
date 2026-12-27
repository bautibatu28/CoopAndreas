#include "stdafx.h"
#include "CServerTime.h"
#include <CWeatherSync.h>

// The answer waits here until the next frame, and in the pause menu or while something is loading there are no frames for a long
// time. Half of that time was taken for the way back from the server, so after each pause the clock was wrong by some seconds, and
// with it everything that depends on it: the radio of each player went to another place. The fastest answer of the last ones is
// the one that has waited the least, the other ones are ignored

static constexpr uint32_t REQUEST_INTERVAL_MS = 500;
static constexpr uint32_t FIRST_REQUESTS_INTERVAL_MS = 120;
static constexpr int FIRST_SAMPLES = 8;
static constexpr uint32_t SAMPLE_LIFETIME_MS = 20000;
static constexpr uint32_t MAX_RTT_MS = 1500;
static constexpr int MAX_REJECTED = 6;  // the connection may really be so bad
static constexpr int32_t MAX_SLEW_MS = 4;  // per answer, nobody notices it
static constexpr int32_t JUMP_MS = 250;    // it can't be reached little by little

server_time_t g_serverTime = 0;

CServerTime::SSample CServerTime::m_samples[SAMPLE_COUNT];
int CServerTime::m_sampleCount = 0;
int CServerTime::m_rejectedCount = 0;
uint32_t CServerTime::m_lastRequestAt = 0;
int32_t CServerTime::m_serverTimeOffset = 0;
bool CServerTime::m_bSynced = false;

void CServerTime::Process()
{
    RecalculateServerTime();

    if (CNetwork::m_bAuthenticated)
    {
        uint32_t interval = m_sampleCount < FIRST_SAMPLES ? FIRST_REQUESTS_INTERVAL_MS : REQUEST_INTERVAL_MS;
        if (GetTickCount() - m_lastRequestAt > interval)
        {
            SendRequest();
        }
    }
}

void CServerTime::Reset()
{
    m_sampleCount = 0;
    m_rejectedCount = 0;
    m_lastRequestAt = 0;
    m_serverTimeOffset = 0;
    m_bSynced = false;
    g_serverTime = 0;
}

void CServerTime::RecalculateServerTime()
{
    // It was the time since Windows was started. The others waited hours for the cars and pedestrians which were created in the
    // moment when somebody joined, so they were invisible
    if (!m_bSynced)
    {
        g_serverTime = 0;
        return;
    }

    g_serverTime = GetTickCount() + m_serverTimeOffset;

    CWeatherSync::ServerTimeRecalculated(g_serverTime);
}

void CServerTime::SendRequest()
{
    m_lastRequestAt = GetTickCount();

    Packets::System::ServerTimeRequest serverTimeRequest{};
    serverTimeRequest.clientTick = m_lastRequestAt;
    GetPacketFactory().Send(serverTimeRequest);
}

void CServerTime::HandleRespond(uint32_t clientTick, uint32_t serverTime)
{
    const uint32_t now = GetTickCount();
    const uint32_t rtt = now - clientTick;
    if (rtt > MAX_RTT_MS && m_rejectedCount < MAX_REJECTED)
    {
        m_rejectedCount++;
        return;
    }
    m_rejectedCount = 0;

    SSample& sample = m_samples[m_sampleCount % SAMPLE_COUNT];
    sample.rtt = rtt;
    sample.offset = static_cast<int32_t>(serverTime + rtt / 2 - now);
    sample.receivedAt = now;
    m_sampleCount++;

    const SSample* pBest = &sample;
    for (int i = 0; i < std::min(m_sampleCount, SAMPLE_COUNT); i++)
    {
        if (now - m_samples[i].receivedAt < SAMPLE_LIFETIME_MS && m_samples[i].rtt < pBest->rtt)
        {
            pBest = &m_samples[i];
        }
    }

    const int32_t difference = pBest->offset - m_serverTimeOffset;
    if (!m_bSynced || m_sampleCount <= FIRST_SAMPLES || std::abs(difference) > JUMP_MS)
    {
        m_serverTimeOffset = pBest->offset;
        m_bSynced = true;
        return;
    }
    m_serverTimeOffset += std::clamp(difference, -MAX_SLEW_MS, MAX_SLEW_MS);
}

PACKET_HANDLER(ePacketType::SERVER_TIME_REQUEST, Packets::System::ServerTimeRequest* pServerTimeRequest)
{
    CServerTime::HandleRespond(pServerTimeRequest->clientTick, pServerTimeRequest->serverTimeRespond);
    CServerTime::RecalculateServerTime();
}
