#include "stdafx.h"
#include "CSpiderMind.h"
#include <algorithm>
#include <cmath>

using namespace SpiderWalk;

static constexpr float NOTICED = 20.0f;      // m, it doesn't hide anymore
static constexpr float FAR_AWAY = 85.0f;     // it doesn't run there, it appears there
static constexpr float USELESS_TIME = 7.0f;  // s
static constexpr float BEHIND_HIM = 5.5f;    // m, how close it comes when he doesn't look
static constexpr float FROM_THE_DEAD = 6.5f;  // m, nobody should go and see whether it is really dead
static constexpr float GRAVE_PAUSE = 11.0f;  // s, for him to come back to life and to believe that it is over
static constexpr float FAST_VEHICLE = 7.0f;  // m/s

static float GetFlat(const SVec& a, const SVec& b)
{ return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

void CSpiderMind::Reset(const SVec& place, const SVec& front, uint32_t seed)
{
    *this = CSpiderMind();
    m_body.Reset(place, front);
    m_seed = seed * 2654435761u | 1;
    SetState(STATE_EMERGE);
}

void CSpiderMind::Take(const SVec& place, const SVec& front, const SVec& up, eState state, uint32_t seed)
{
    Reset(place, front, seed);
    if (IsHidden(state) || state == STATE_LEAVE)
    {
        Hide(0.5f);
        return;
    }
    Hunt();
    m_leapPause = 1.0f;
    if (up.z < 0.5f)
    {
        m_body.Leap(place + Normal(Flatten(up, {0.0f, 0.0f, 1.0f}), front) * 3.0f, 0.4f);  // down from the wall
    }
}

void CSpiderMind::SetState(eState state)
{
    m_state = state;
    m_stateTime = 0.0f;
    m_partLeft = 0.0f;
    m_isMoving = state == STATE_CHASE || state == STATE_RETREAT || state == STATE_SNEAK;
}

float CSpiderMind::GetRandom(float from, float to)
{
    m_seed ^= m_seed << 13;
    m_seed ^= m_seed >> 17;
    m_seed ^= m_seed << 5;
    return from + (to - from) * static_cast<float>(m_seed % 10000) / 9999.0f;
}

ePose CSpiderMind::GetPose(eState state, bool isMoving)
{
    switch (state)
    {
        case STATE_STALK: return POSE_STALK;
        case STATE_SNEAK: return POSE_STALK;
        case STATE_THREAT: return POSE_THREAT;
        case STATE_CROUCH: return POSE_CROUCH;
        case STATE_LEAP: return POSE_LEAP;
        case STATE_BITE: return POSE_BITE;
        case STATE_STATUE: return POSE_FROZEN;
        case STATE_STAND: return POSE_STAND;
        case STATE_TWIST: return POSE_TWIST;
        case STATE_JERK: return POSE_JERK;
        case STATE_COPY: return isMoving ? POSE_WALK : POSE_FROZEN;
        case STATE_DEAD: return POSE_DEAD;
        default: return POSE_WALK;
    }
}

bool CSpiderMind::IsSilent(eState state)
{
    return IsHidden(state) || state == STATE_STATUE || state == STATE_SNEAK || state == STATE_STAND || state == STATE_TWIST ||
           state == STATE_COPY || state == STATE_DEAD;
}

float CSpiderMind::GetDepth(eState state, float stateTime)
{
    static constexpr float DEEP = 4.6f;
    if (IsHidden(state))
    {
        return DEEP;
    }
    if (state != STATE_EMERGE && state != STATE_LEAVE)
    {
        return 0.0f;
    }
    // first only the legs can be seen, and then everything comes out at once
    const float done = std::clamp(stateTime / (state == STATE_EMERGE ? EMERGE_TIME : LEAVE_TIME), 0.0f, 1.0f);
    const float out = state == STATE_EMERGE ? done : 1.0f - done;
    const float slow = std::min(out / 0.62f, 1.0f) * 0.42f;
    const float quick = std::clamp((out - 0.62f) / 0.38f, 0.0f, 1.0f);
    return DEEP * (1.0f - slow - 0.58f * quick * quick * (3.0f - 2.0f * quick));
}

void CSpiderMind::Leave()
{
    if (IsHidden(m_state))
    {
        SetState(STATE_GONE);
    }
    else if (!m_isLeaving)
    {
        SetState(STATE_LEAVE);
    }
    m_isLeaving = true;
}

void CSpiderMind::Sink()
{
    m_hiddenLeft = GetRandom(0.4f, 2.0f);
    SetState(STATE_LEAVE);
}

void CSpiderMind::Hide(float seconds)
{
    m_hiddenLeft = seconds;
    SetState(STATE_HIDDEN);
}

void CSpiderMind::Appear(const SVec& place, const SVec& front, eArrival arrival)
{
    m_body.Reset(place, front);
    m_farAway = 0.0f;
    m_unseen = 0.0f;
    m_freeze = 0.0f;
    m_trickLeft = 16.0f;
    SetState(arrival == ARRIVE_STILL ? STATE_STATUE : arrival == ARRIVE_STANDING ? STATE_STAND : STATE_EMERGE);
}

bool CSpiderMind::CanBite() const
{ return m_state == STATE_LEAP || (m_state == STATE_MISS && m_stateTime < 0.2f) || (m_state == STATE_CHASE && m_leapPause <= 0.0f); }

void CSpiderMind::OnBitten()
{
    if (CanBite())
    {
        SetState(STATE_BITE);
    }
}

void CSpiderMind::OnShot(float strength)
{
    if (m_state == STATE_DEAD)
    {
        m_trickLeft -= strength * 0.5f;  // it doesn't like it at all
        return;
    }
    const bool canFall = m_state != STATE_EMERGE && m_state != STATE_LEAVE && m_state != STATE_LEAP && m_state != STATE_BITE && !IsHidden(m_state) &&
                         !m_body.IsInAir() && !m_body.IsOnWall();
    if (m_deadPause > 0.0f || m_isLeaving)
    {
        return;
    }
    m_shots += strength;
    if (m_shots >= m_shotsWanted && canFall)
    {
        m_shots = 0.0f;
        m_shotsWanted = GetRandom(8.0f, 16.0f);
        m_trickLeft = GetRandom(8.0f, 15.0f);
        m_near = 0.0f;
        m_isVanishing = GetRandom(0.0f, 1.0f) < 0.5f;
        SetState(STATE_DEAD);
    }
}

bool CSpiderMind::CanSee(const STarget& target, Ray ray) const
{
    const SVec eyes = m_body.GetPlace() + m_body.GetUp() * 2.2f;
    SHit hit;
    return !ray(eyes, target.place + SVec{0.0f, 0.0f, 1.2f}, hit);
}

float CSpiderMind::GetChaseSpeed(const STarget& target, float distance, float power) const
{
    // nobody can run away from it in a straight line, and not every car can
    float speed = 14.0f + std::clamp((distance - 10.0f) * 0.28f, 0.0f, 8.0f);
    if (target.isInVehicle)
    {
        speed = std::clamp(Length(target.speed) * 1.04f + 6.0f, 15.0f, 47.0f);
    }
    speed *= 1.0f + (power - 1.0f) * 0.08f;
    speed *= m_dash > 0.0f && !target.isInVehicle ? 1.3f : 1.0f;
    return m_body.IsOnWall() ? std::min(speed * 0.85f, 17.0f) : speed;
}

void CSpiderMind::Fall(const STarget& target, float step, Ray ray)
{
    if (m_body.IsInAir())
    {
        m_body.Crawl(target.place, 0.0f, 0.0f, step, ray);
    }
}

void CSpiderMind::Hunt()
{
    m_breath = GetRandom(7.0f, 12.0f);
    m_closest = 1000.0f;
    m_useless = 0.0f;
    m_untilFreeze = GetRandom(1.8f, 6.0f);
    SetState(STATE_CHASE);
}

// Something which isn't right. Never the same one twice
void CSpiderMind::DoTrick(const STarget& target, float distance, Ray sight)
{
    static constexpr eState aTricks[] = {STATE_STATUE, STATE_STATUE, STATE_STAND, STATE_TWIST, STATE_JERK, STATE_COPY, STATE_STALK};
    if (target.isInVehicle && Length(target.speed) > FAST_VEHICLE)
    {
        Hunt();
        return;
    }
    const bool canSee = CanSee(target, sight);
    for (int i = 0; i < 12; i++)
    {
        const eState trick = aTricks[static_cast<int>(GetRandom(0.0f, static_cast<float>(std::size(aTricks)) - 0.01f))];
        const bool isFlat = !m_body.IsOnWall() && !m_body.IsInAir();
        const bool isGood = trick == STATE_STATUE  ? true
                            : trick == STATE_STAND ? canSee && isFlat && distance > 9.0f && distance < 55.0f
                            : trick == STATE_TWIST ? canSee && isFlat && distance > 5.0f && distance < 34.0f
                            : trick == STATE_JERK  ? canSee && isFlat && distance > 9.0f && distance < 40.0f
                            : trick == STATE_COPY  ? canSee && distance > 8.0f && distance < 45.0f
                                                   : distance > 10.0f;
        if (trick != m_lastTrick && isGood)
        {
            m_lastTrick = trick;
            m_hunts = 0;
            m_freeze = 0.0f;
            m_still = 0.0f;
            m_stalked = 0.0f;
            m_patience = GetRandom(3.0f, 6.5f);
            m_trickLeft = trick == STATE_STATUE ? GetRandom(7.0f, 12.0f) : trick == STATE_COPY ? GetRandom(7.0f, 11.0f) : 5.2f;
            SetState(trick);
            return;
        }
    }
    Hunt();
}

// a bit, and then it stands still. And then a bit more
void CSpiderMind::Stalk(const STarget& target, float distance, float power, float step, Ray ray)
{
    m_stalked += step;
    m_partLeft -= step;
    const bool isTooFar = distance > 42.0f;
    if (m_partLeft <= 0.0f || (isTooFar && !m_isMoving))
    {
        m_isMoving = !m_isMoving || isTooFar;
        // slowly, and then all at once
        m_partLeft = m_isMoving ? GetRandom(0.5f, 1.4f) : GetRandom(0.4f, 1.5f);
        m_partSpeed = GetRandom(0.0f, 1.0f) < 0.45f ? GetRandom(3.0f, 5.0f) : GetRandom(13.0f, 19.0f);
        m_partSide = isTooFar ? 0.0f : GetRandom(-1.3f, 1.3f);
    }
    const SVec way = target.place - m_body.GetPlace();
    if (m_isMoving)
    {
        const SVec side{-way.y, way.x, 0.0f};
        const float speed = isTooFar ? std::clamp(Length(target.speed) + 9.0f, 16.0f, 40.0f) : m_partSpeed;
        m_body.Crawl(target.place + side * m_partSide, speed, 8.0f, step, ray);
    }
    else
    {
        m_body.Turn(target.place, 1.4f, step);
    }
    if ((distance < NOTICED && m_stalked > 2.0f) || distance < 8.0f || m_stalked > m_patience / power)
    {
        m_stalked = 0.0f;
        SetState(STATE_THREAT);
    }
}

void CSpiderMind::Jump(const STarget& target)
{
    const float distance = std::min(GetFlat(target.place, m_body.GetPlace()), LEAP_LONGEST);
    const float time = 0.46f + distance * 0.027f;
    // it jumps where he would be: whoever turns at the last moment isn't there
    SVec lead = target.speed * (time * (target.isInVehicle ? 0.95f : 0.78f));
    const float longest = target.isInVehicle ? 26.0f : 7.5f;
    if (Length(lead) > longest)
    {
        lead *= longest / Length(lead);
    }
    const SVec way = target.place + lead - m_body.GetPlace();
    const float length = std::max(Length(way), 0.1f);
    // its body is behind its fangs
    const float wanted = std::min(length - 1.1f, LEAP_LONGEST + (target.isInVehicle ? 12.0f : 0.0f));
    SVec there = m_body.GetPlace() + way * (std::max(wanted, 1.0f) / length);
    there.z = std::max(there.z, target.place.z - 0.5f);
    m_body.Leap(there, time);
    SetState(STATE_LEAP);
}

void CSpiderMind::Chase(const STarget& target, float distance, float power, float step, Ray ray, Ray sight)
{
    const SVec way = target.place - m_body.GetPlace();
    const float flat = GetFlat(target.place, m_body.GetPlace());
    // it doesn't go through him
    const float speed = GetChaseSpeed(target, distance, power) * std::clamp((flat - 1.8f) * 0.6f, 0.0f, 1.0f);
    m_body.Turn(target.place, distance < 8.0f ? 2.5f : 0.0f, step);
    m_isMoving = m_body.Crawl(target.place + target.speed * 0.2f, speed, distance < 10.0f ? 8.5f : 6.0f, step, ray);
    if (m_body.IsInAir())
    {
        return;
    }

    m_breath -= step;
    m_untilFreeze -= step;
    m_useless += step;
    if (distance < m_closest - 1.5f || distance < 7.0f)
    {
        m_closest = distance;
        m_useless = 0.0f;
    }
    const bool isSeen = CanSee(target, sight);
    const bool isInFront = Dot(m_body.GetFront(), Normal(Flatten(way, m_body.GetUp()), m_body.GetFront())) > 0.85f;
    const bool isFromWall = m_body.IsOnWall() && way.z < -2.0f && flat < 26.0f && Dot(m_body.GetUp(), way) > 0.0f;
    // from a roof it has to go to the edge first
    SHit edge;
    const bool isFree = way.z > -2.5f || m_body.IsOnWall() || !ray(m_body.GetPlace() + m_body.GetUp() * 0.5f, target.place + SVec{0.0f, 0.0f, 1.0f}, edge);
    // whoever runs away has gone further by the time it jumps
    const float away = Dot(target.speed, Normal(SVec{way.x, way.y, 0.0f}, m_body.GetFront()));
    const float longest = LEAP_LONGEST - 4.0f - std::clamp(away * 0.7f, 0.0f, 9.0f);
    const bool canLeap = m_leapPause <= 0.0f && isSeen && isFree && std::fabs(way.z) < 20.0f;
    if (canLeap && (isFromWall || (isInFront && flat < longest && flat > 1.5f && way.z < 6.0f)))
    {
        if (target.isInVehicle && Length(target.speed) > FAST_VEHICLE)
        {
            Jump(target);  // there is no time to think about it
        }
        else
        {
            SetState(STATE_CROUCH);
        }
    }
    else if (m_body.GetStuckTime() >= 2.0f)
    {
        // over whatever it is
        const SVec there = m_body.GetPlace() + Normal(SVec{way.x, way.y, 0.0f}, m_body.GetFront()) * std::min(flat, 18.0f);
        m_body.Leap({there.x, there.y, m_body.GetPlace().z + GetRandom(2.0f, 8.0f)}, 1.1f);
        m_leapPause = 1.0f;
    }
    else if (m_useless > USELESS_TIME)
    {
        Sink();  // he is somewhere where it cannot get to
    }
    else if (m_untilFreeze <= 0.0f && !target.isInVehicle && distance > 7.0f)
    {
        // from one moment to the next, without any reason
        m_untilFreeze = 100.0f;
        m_freeze = GetRandom(0.6f, 1.7f);
        SetState(STATE_STATUE);
    }
    else if (m_breath <= 0.0f && !m_body.IsOnWall() && distance > 6.0f)
    {
        SetState(STATE_REST);
    }
}

// It only moves when he doesn't look
void CSpiderMind::Watch(const STarget& target, float distance, float step, Ray ray)
{
    if (m_freeze > 0.0f)
    {
        m_freeze -= step;
        if (m_freeze <= 0.0f)
        {
            m_dash = 2.2f;
            m_leapPause = std::max(m_leapPause, 0.5f);
            SetState(STATE_CHASE);
        }
        return;
    }
    m_trickLeft -= step;
    const bool isBehindHim = distance < BEHIND_HIM + 1.0f;
    m_near = isBehindHim ? m_near + step : 0.0f;
    if (m_trickLeft <= 0.0f || (target.isInVehicle && Length(target.speed) > FAST_VEHICLE))
    {
        m_dash = 2.5f;
        Hunt();
    }
    else if (m_state == STATE_SNEAK)
    {
        // it stays behind him for as long as he doesn't turn around
        const float his = std::sqrt(target.speed.x * target.speed.x + target.speed.y * target.speed.y);
        if (target.isLooking || (isBehindHim && his < 1.0f))
        {
            SetState(STATE_STATUE);
            return;
        }
        m_isMoving = m_body.Crawl(target.place, std::min(his + std::max(distance - BEHIND_HIM, 0.0f) * 2.2f, 24.0f), 9.0f, step, ray);
    }
    else if (target.isLooking ? m_stateTime > 1.0f && distance < 10.0f : m_near > 4.5f)
    {
        m_dash = 2.5f;
        Hunt();
        SetState(STATE_CROUCH);
    }
    else if (!target.isLooking && !isBehindHim && m_stateTime > 0.2f)
    {
        SetState(STATE_SNEAK);
    }
}

void CSpiderMind::Copy(const STarget& target, float distance, float step, Ray ray)
{
    m_trickLeft -= step;
    const float speed = std::sqrt(target.speed.x * target.speed.x + target.speed.y * target.speed.y);
    m_isMoving = speed > 0.9f;
    if (m_isMoving)
    {
        m_still = 0.0f;
        m_body.Crawl(target.place, std::min(speed * 1.12f, 13.0f), 7.0f, step, ray);
    }
    else
    {
        m_still += step;
    }
    if (m_trickLeft <= 0.0f || distance < 6.0f || distance > 60.0f || m_still > 4.0f || target.isInVehicle)
    {
        m_dash = 2.5f;
        Hunt();
        m_leapPause = 0.0f;
    }
}

void CSpiderMind::PlayDead(const STarget& target, float distance, float step)
{
    m_trickLeft -= step;
    m_near = distance < FROM_THE_DEAD ? m_near + step : 0.0f;
    if (m_stateTime < 2.2f)
    {
        return;
    }
    const bool isOver = m_trickLeft <= 0.0f || distance > 45.0f;
    if (m_near > 0.55f || (isOver && !m_isVanishing))
    {
        // and there it is again
        m_deadPause = GetRandom(14.0f, 24.0f);
        m_dash = 3.0f;
        Hunt();
        m_leapPause = 0.0f;
        if (m_near > 0.0f)
        {
            Jump(target);
        }
    }
    else if (m_isVanishing && ((m_unseen > 0.7f && m_stateTime > 3.5f) || (isOver && !target.isLooking)))
    {
        m_deadPause = GetRandom(14.0f, 24.0f);
        Hide(GetRandom(1.5f, 4.0f));  // he looks again, and there is nothing
    }
    else if (isOver && m_trickLeft < -6.0f)
    {
        m_isVanishing = false;
    }
}

void CSpiderMind::Process(const STarget& target, float power, float step, Ray ray, Ray sight)
{
    if (m_state == STATE_GONE)
    {
        return;
    }
    m_stateTime += step;
    m_leapPause -= step;
    m_dash -= step;
    m_deadPause -= step;
    m_shots = std::max(m_shots - step * 0.5f, 0.0f);
    m_unseen = target.isLooking ? 0.0f : m_unseen + step;

    // it stays next to him for a while, and comes back when he does
    if (m_wasDead && !target.isDead)
    {
        m_wasDead = false;
        Hide(GRAVE_PAUSE);
    }
    m_wasDead = target.isDead;
    if (m_state == STATE_HIDDEN)
    {
        m_isMoving = false;
        m_hiddenLeft -= target.isDead ? 0.0f : step;
        return;
    }
    if (m_body.IsLost())
    {
        Hide(0.3f);
        return;
    }
    if (target.isDead)
    {
        m_isMoving = false;
        Fall(target, step, ray);
        if (m_state != STATE_STAND && m_state != STATE_LEAVE && (m_state != STATE_BITE || m_stateTime > 1.15f) && !m_body.IsInAir())
        {
            SetState(m_body.IsOnWall() ? STATE_STATUE : STATE_STAND);
            m_freeze = 0.0f;
        }
        m_body.Turn(target.place, 1.0f, step);
        return;
    }

    if (m_isResting && m_state != STATE_EMERGE && m_state != STATE_LEAVE && m_state != STATE_CROUCH && m_state != STATE_LEAP && m_state != STATE_BITE &&
        m_state != STATE_MISS && !m_body.IsInAir())
    {
        // he looks again, and there is nothing. Or it goes into the ground in front of him
        if (!target.isLooking)
        {
            Hide(GetRandom(0.0f, 3.0f));
            return;
        }
        if (!m_body.IsOnWall() && m_state != STATE_DEAD)
        {
            Sink();
            return;
        }
    }

    const float distance = Length(target.place - m_body.GetPlace());
    m_farAway = distance > FAR_AWAY ? m_farAway + step : 0.0f;
    if (m_farAway > (target.isInVehicle ? 0.9f : 1.6f) && m_state != STATE_EMERGE && m_state != STATE_LEAVE)
    {
        if (!target.isLooking || distance > 150.0f)
        {
            Hide(target.isInVehicle ? GetRandom(2.5f, 7.0f) : GetRandom(0.3f, 1.6f));
        }
        else
        {
            Sink();
        }
        return;
    }

    switch (m_state)
    {
        case STATE_EMERGE:
            m_isMoving = false;
            if (m_stateTime >= EMERGE_TIME)
            {
                DoTrick(target, distance, sight);
            }
            break;
        case STATE_STALK:
            Stalk(target, distance, power, step, ray);
            break;
        case STATE_THREAT:
            m_isMoving = false;
            Fall(target, step, ray);
            m_body.Turn(target.place, 4.0f, step);
            if (m_stateTime > 1.85f)
            {
                Hunt();
                m_dash = 1.5f;
                m_leapPause = 0.5f;
            }
            break;
        case STATE_CHASE:
            Chase(target, distance, power, step, ray, sight);
            break;
        case STATE_REST:
            m_isMoving = false;
            m_body.Turn(target.place, 2.5f, step);
            if (m_stateTime > 0.5f / power)
            {
                if (GetRandom(0.0f, 1.0f) < 0.4f)
                {
                    DoTrick(target, distance, sight);
                }
                else
                {
                    Hunt();
                }
            }
            break;
        case STATE_CROUCH:
            m_isMoving = false;
            m_body.Turn(target.place, 6.0f, step);
            if (m_stateTime > 0.46f)
            {
                Jump(target);
            }
            break;
        case STATE_LEAP:
        case STATE_MISS:
            m_isMoving = m_body.IsInAir();
            if (m_body.IsInAir())
            {
                Fall(target, step, ray);
            }
            else if (m_state == STATE_MISS && m_stateTime < 0.28f)
            {
                m_body.Crawl(m_body.GetPlace() + m_body.GetFront() * 5.0f, 9.0f * (1.0f - m_stateTime / 0.28f), 0.0f, step, ray);  // it slides
            }
            if (m_state == STATE_LEAP && !m_body.IsInAir())
            {
                SetState(STATE_MISS);
            }
            else if (m_state == STATE_MISS && m_stateTime > 0.6f)
            {
                // sometimes one after another
                m_leapPause = GetRandom(0.0f, 1.0f) < 0.35f ? 0.0f : GetRandom(1.0f, 2.6f) / power;
                SetState(STATE_CHASE);
            }
            break;
        case STATE_BITE:
            m_isMoving = false;
            Fall(target, step, ray);
            m_body.Turn(target.place, 2.0f, step);
            if (m_stateTime > 1.0f)
            {
                m_leapPause = 3.0f / power;
                SetState(STATE_RETREAT);
            }
            break;
        case STATE_RETREAT:
        {
            const SVec away = m_body.GetPlace() - target.place;
            const SVec side{-away.y, away.x, 0.0f};
            m_isMoving = m_body.Crawl(m_body.GetPlace() + Normal(SVec{away.x, away.y, 0.0f}, m_body.GetFront()) * 20.0f + Normal(side, {}) * 8.0f, 15.0f, 9.0f, step, ray);
            if ((m_stateTime > 1.4f || (distance > 17.0f && m_stateTime > 0.7f)) && !m_body.IsInAir())
            {
                // most of the times it only comes back. If it did strange things all the time, nobody would be afraid of them
                if (GetRandom(0.0f, 1.0f) < 0.2f + 0.2f * m_hunts)
                {
                    DoTrick(target, distance, sight);
                }
                else
                {
                    m_hunts++;
                    Hunt();
                    m_leapPause = GetRandom(0.2f, 0.9f);
                }
            }
            break;
        }
        case STATE_STATUE:
        case STATE_SNEAK:
            Fall(target, step, ray);
            Watch(target, distance, step, ray);
            break;
        case STATE_STAND:
            m_isMoving = false;
            m_body.Turn(target.place, 1.3f, step);
            if (m_stateTime > 5.2f || distance < 8.0f || (target.isInVehicle && distance < 40.0f && Dot(target.speed, target.place - m_body.GetPlace()) > 30.0f))
            {
                m_dash = 2.5f;
                Hunt();
                m_leapPause = 0.4f;
            }
            break;
        case STATE_TWIST:
            m_isMoving = false;
            m_body.Turn(target.place, 0.6f, step);
            if (m_stateTime > CWalker::TWIST_CLICK * CWalker::TWIST_CLICKS + 0.9f)
            {
                m_dash = 2.5f;
                Hunt();
                m_leapPause = 0.3f;
            }
            break;
        case STATE_JERK:
            m_isMoving = m_body.Crawl(target.place, 4.2f, 3.0f, step, ray);
            if (m_stateTime > m_trickLeft || distance < 7.0f)
            {
                m_dash = 2.5f;
                Hunt();
                m_leapPause = 0.0f;
            }
            break;
        case STATE_COPY:
            Copy(target, distance, step, ray);
            break;
        case STATE_DEAD:
            m_isMoving = false;
            PlayDead(target, distance, step);
            break;
        case STATE_LEAVE:
            m_isMoving = false;
            if (m_body.IsInAir())
            {
                Fall(target, step, ray);
                m_stateTime = 0.0f;
            }
            if (m_stateTime >= LEAVE_TIME)
            {
                SetState(m_isLeaving ? STATE_GONE : STATE_HIDDEN);
            }
            break;
        default:
            break;
    }
}
