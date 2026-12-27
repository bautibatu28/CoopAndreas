#include "stdafx.h"
#include "CRadioPlayer.h"
#include <algorithm>
#include <cmath>

static constexpr double MAX_SMOOTH_DRIFT_MS = 120.0;
static constexpr double MIN_DRIFT_MS = 12.0;
static constexpr double MAX_SPEED_CHANGE = 0.007;
static constexpr int FADE_FRAMES = 400;

double CRadioPlayer::Fill(int16_t* pStereo, int count, double positionMs, bool isFirst)
{
    double total = static_cast<double>(m_program.frames);
    double wanted = positionMs * m_program.rate / 1000.0;
    double drift = isFirst ? 0.0 : remainder(wanted - m_reader.GetPosition(), total);
    double driftMs = drift * 1000.0 / m_program.rate;

    double speed = 1.0;
    bool isJump = isFirst || fabs(driftMs) > MAX_SMOOTH_DRIFT_MS;
    if (isJump)
    {
        m_reader.Seek(wanted);
    }
    else if (fabs(driftMs) > MIN_DRIFT_MS)
    {
        speed = 1.0 + std::clamp(drift / count, -MAX_SPEED_CHANGE, MAX_SPEED_CHANGE);
    }
    m_reader.Read(pStereo, count, speed);

    if (isJump)
    {
        for (int i = 0; i < std::min(count, FADE_FRAMES); i++)
        {
            pStereo[i * 2] = static_cast<int16_t>(pStereo[i * 2] * i / FADE_FRAMES);
            pStereo[i * 2 + 1] = static_cast<int16_t>(pStereo[i * 2 + 1] * i / FADE_FRAMES);
        }
    }
    return driftMs;
}
