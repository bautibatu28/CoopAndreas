#include "stdafx.h"
#include "CSpiderMind.h"
#include <algorithm>
#include <cmath>

using namespace SpiderWalk;

static constexpr float NOTICED = 24.0f;       // m, it doesn't hide anymore
static constexpr float SMELL = 13.0f;         // it knows where he is without seeing him
static constexpr float UNSEEN_TIME = 4.0f;    // s, and then it has to look for him
static constexpr float REST_NEAR = 15.0f;     // of the target
static constexpr float LOST_DISTANCE = 95.0f;
static constexpr float LOST_TIME = 4.5f;
static constexpr float SEARCH_TIME = 15.0f;

static float GetFlat(const SVec& a, const SVec& b)
{ return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

void CSpiderMind::Reset(const SVec& place, const SVec& front, uint32_t seed)
{
    *this = CSpiderMind();
    m_body.Reset(place, front);
    m_seed = seed * 2654435761u | 1;
    m_known = place;
    SetState(STATE_EMERGE);
}

void CSpiderMind::Take(const SVec& place, const SVec& front, const SVec& up, eState state, uint32_t seed)
{
    Reset(place, front, seed);
    m_breath = 4.0f;
    m_leapPause = 1.0f;
    // what it was doing to the other one has ended
    const bool isBusy = state == STATE_LEAP || state == STATE_CROUCH || state == STATE_BITE || state == STATE_MISS;
    SetState(isBusy || state == STATE_SEARCH || state == STATE_GONE ? STATE_CHASE : state);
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
    m_isMoving = state == STATE_CHASE || state == STATE_RETREAT;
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
        case STATE_SEARCH: return isMoving ? POSE_WALK : POSE_STALK;
        case STATE_THREAT: return POSE_THREAT;
        case STATE_CROUCH: return POSE_CROUCH;
        case STATE_LEAP: return POSE_LEAP;
        case STATE_BITE: return POSE_BITE;
        default: return POSE_WALK;
    }
}

float CSpiderMind::GetDepth(eState state, float stateTime)
{
    static constexpr float DEEP = 4.6f;
    if (state == STATE_GONE)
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
    if (m_state != STATE_LEAVE && m_state != STATE_GONE)
    {
        SetState(STATE_LEAVE);
    }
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

bool CSpiderMind::CanSee(const STarget& target, Ray ray) const
{
    const SVec eyes = m_body.GetPlace() + m_body.GetUp() * 2.2f;
    SHit hit;
    return !ray(eyes, target.place + SVec{0.0f, 0.0f, 1.2f}, hit);
}

float CSpiderMind::GetChaseSpeed(const STarget& target, float distance, float power) const
{
    // Somebody who runs with all his strength is almost as quick, but he gets tired. A good car leaves it behind
    float speed = 8.2f + std::clamp((distance - 14.0f) * 0.12f, 0.0f, 3.2f);
    if (target.isInVehicle)
    {
        speed = std::clamp(Length(target.speed) * 0.94f + 3.5f, 10.5f, 24.0f);
    }
    speed *= 1.0f + (power - 1.0f) * 0.1f;
    return m_body.IsOnWall() ? std::min(speed * 0.85f, 11.0f) : speed;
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
        m_partLeft = m_isMoving ? GetRandom(0.9f, 2.2f) : GetRandom(0.8f, 2.2f);
        m_partSpeed = GetRandom(0.0f, 1.0f) < 0.6f ? GetRandom(2.6f, 4.2f) : GetRandom(8.0f, 11.5f);
        m_partSide = isTooFar ? 0.0f : GetRandom(-0.75f, 0.75f) * (m_isBack ? 1.8f : 1.0f);
    }
    const SVec way = target.place - m_body.GetPlace();
    if (m_isMoving)
    {
        const SVec side{-way.y, way.x, 0.0f};
        const float speed = isTooFar ? std::clamp(Length(target.speed) + 4.0f, 9.0f, 26.0f) : m_partSpeed;
        m_body.Crawl(target.place + side * m_partSide, speed, 4.5f, step, ray);
    }
    else
    {
        m_body.Turn(target.place, 1.1f, step);
    }
    // after it has bitten it goes around him for a while
    if (distance < (m_isBack ? 8.0f : NOTICED) || m_stalked > m_patience / power)
    {
        m_stalked = 0.0f;
        SetState(STATE_THREAT);
    }
}

void CSpiderMind::Jump(const STarget& target)
{
    const float distance = std::min(GetFlat(target.place, m_body.GetPlace()), LEAP_LONGEST);
    const float time = 0.48f + distance * 0.025f;
    // it jumps where he would be, but not completely: whoever turns at the last moment isn't there
    SVec lead = target.speed * (time * (target.isInVehicle ? 0.9f : 0.55f));
    const float longest = target.isInVehicle ? 9.0f : 2.6f;
    if (Length(lead) > longest)
    {
        lead *= longest / Length(lead);
    }
    const SVec way = target.place + lead - m_body.GetPlace();
    const float length = std::max(Length(way), 0.1f);
    // its body is behind its fangs
    const float wanted = std::min(length - 1.1f, LEAP_LONGEST);
    SVec there = m_body.GetPlace() + way * (std::max(wanted, 1.0f) / length);
    there.z = std::max(there.z, target.place.z - 0.5f);
    m_body.Leap(there, time);
    SetState(STATE_LEAP);
}

void CSpiderMind::Chase(const STarget& target, float distance, float power, float step, Ray ray)
{
    const SVec way = target.place - m_body.GetPlace();
    const bool isSeen = m_unseen <= 0.0f;
    // it doesn't go through him
    const float speed = GetChaseSpeed(target, distance, power) * std::clamp((GetFlat(target.place, m_body.GetPlace()) - 1.8f) * 0.8f, 0.0f, 1.0f);
    m_body.Turn(target.place, distance < 8.0f ? 1.5f : 0.0f, step);
    m_isMoving = m_body.Crawl(target.place + target.speed * 0.15f, speed, distance < 8.0f ? 5.5f : 4.0f, step, ray);
    if (m_body.IsInAir())
    {
        return;
    }

    m_breath -= step;
    const bool isInFront = Dot(m_body.GetFront(), Normal(Flatten(way, m_body.GetUp()), m_body.GetFront())) > 0.8f;
    const float flat = GetFlat(target.place, m_body.GetPlace());
    const bool isFromWall = m_body.IsOnWall() && way.z < -2.0f && flat < 11.0f && Dot(m_body.GetUp(), way) > 0.0f;
    // from a roof it has to go to the edge first
    SHit edge;
    const bool isFree = way.z > -2.5f || m_body.IsOnWall() || !ray(m_body.GetPlace() + m_body.GetUp() * 0.5f, target.place + SVec{0.0f, 0.0f, 1.0f}, edge);
    // whoever runs away has gone further by the time it jumps
    const float away = Dot(target.speed, Normal(SVec{way.x, way.y, 0.0f}, m_body.GetFront()));
    const float longest = 10.5f - std::clamp(away * 0.5f, 0.0f, 4.0f);
    if (m_leapPause <= 0.0f && isSeen && isFree && std::fabs(way.z) < 14.0f && (isFromWall || (isInFront && flat < longest && flat > 1.5f && way.z < 3.5f)))
    {
        SetState(STATE_CROUCH);
    }
    else if (m_body.GetStuckTime() >= 2.0f)
    {
        // over whatever it is
        const SVec there = m_body.GetPlace() + Normal(SVec{way.x, way.y, 0.0f}, m_body.GetFront()) * std::min(flat, 12.0f);
        m_body.Leap({there.x, there.y, m_body.GetPlace().z + GetRandom(2.0f, 6.0f)}, 1.0f);
        m_leapPause = 1.5f;
    }
    else if (m_breath <= (away > 3.0f && flat < REST_NEAR ? -5.0f : 0.0f) && !m_body.IsOnWall() && distance > 4.0f)  // not when it almost has him
    {
        SetState(STATE_REST);
    }
}

// Where he was seen the last time, and around there
void CSpiderMind::Search(const STarget& target, float distance, float step, Ray ray)
{
    m_partLeft -= step;
    if (m_stateTime < 0.1f)
    {
        m_goal = m_known;
        m_isMoving = true;
        m_partLeft = 6.0f;
    }
    if (m_partLeft <= 0.0f || (m_isMoving && GetFlat(m_goal, m_body.GetPlace()) < 2.5f))
    {
        m_isMoving = !m_isMoving;
        m_partLeft = m_isMoving ? GetRandom(1.0f, 2.4f) : GetRandom(0.8f, 1.9f);
        m_goal = m_known + SVec{GetRandom(-13.0f, 13.0f), GetRandom(-13.0f, 13.0f), 0.0f};
    }
    if (m_isMoving)
    {
        m_body.Crawl(m_goal, m_stateTime < 4.0f ? 7.0f : 4.5f, 4.0f, step, ray);
    }
    const float sight = target.isHidden ? 17.0f : 45.0f;
    if (m_stateTime > 0.8f && ((m_unseen <= 0.0f && distance < sight) || distance < (target.isHidden ? 5.0f : 8.0f)))
    {
        SetState(STATE_THREAT);
    }
    else if (m_stateTime > SEARCH_TIME)
    {
        m_hasLostHim = true;
        Leave();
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

    const float distance = Length(target.place - m_body.GetPlace());
    const bool isSeen = CanSee(target, sight);
    m_unseen = isSeen || distance < SMELL ? 0.0f : m_unseen + step;
    if (m_unseen < UNSEEN_TIME * 0.6f)
    {
        m_known = target.place;
    }
    m_farAway = distance > LOST_DISTANCE ? m_farAway + step : 0.0f;
    if (m_body.IsLost())
    {
        SetState(STATE_GONE);
        return;
    }
    if (m_farAway > LOST_TIME && m_state != STATE_EMERGE && m_state != STATE_LEAVE)
    {
        m_hasLostHim = true;
        Leave();
    }

    switch (m_state)
    {
        case STATE_EMERGE:
            m_isMoving = false;
            if (m_stateTime >= EMERGE_TIME)
            {
                SetState(distance < NOTICED * 0.7f ? STATE_THREAT : STATE_STALK);
            }
            break;
        case STATE_STALK:
            Stalk(target, distance, power, step, ray);
            break;
        case STATE_THREAT:
            m_isMoving = false;
            if (m_body.IsInAir())
            {
                m_body.Crawl(target.place, 0.0f, 0.0f, step, ray);
            }
            m_body.Turn(target.place, 3.2f, step);
            if (m_stateTime > 1.85f)
            {
                m_breath = GetRandom(6.0f, 9.0f) * power;
                m_leapPause = 0.8f;
                m_unseen = 0.0f;
                SetState(STATE_CHASE);
            }
            break;
        case STATE_CHASE:
            if (m_unseen > UNSEEN_TIME && !m_body.IsInAir())
            {
                SetState(STATE_SEARCH);
                break;
            }
            Chase(target, distance, power, step, ray);
            break;
        case STATE_REST:
            m_isMoving = false;
            m_body.Turn(target.place, 1.5f, step);
            // it only takes its time when he is near: whoever runs in a straight line can't leave it behind
            if (m_stateTime > (distance < REST_NEAR ? 1.7f : 0.55f) / power)
            {
                m_breath = GetRandom(5.0f, 8.0f) * power;
                SetState(STATE_CHASE);
            }
            break;
        case STATE_CROUCH:
            m_isMoving = false;
            m_body.Turn(target.place, 3.5f, step);
            if (m_stateTime > 0.62f)
            {
                Jump(target);
            }
            break;
        case STATE_LEAP:
        case STATE_MISS:
            m_isMoving = m_body.IsInAir();
            if (m_body.IsInAir())
            {
                m_body.Crawl(target.place, 0.0f, 0.0f, step, ray);
            }
            else if (m_state == STATE_MISS && m_stateTime < 0.28f)
            {
                m_body.Crawl(m_body.GetPlace() + m_body.GetFront() * 5.0f, 6.0f * (1.0f - m_stateTime / 0.28f), 0.0f, step, ray);  // it slides
            }
            if (m_state == STATE_LEAP && !m_body.IsInAir())
            {
                SetState(STATE_MISS);
            }
            else if (m_state == STATE_MISS && m_stateTime > 0.95f)
            {
                m_leapPause = GetRandom(2.2f, 3.6f) / power;
                SetState(STATE_CHASE);
            }
            break;
        case STATE_BITE:
            m_isMoving = false;
            if (m_body.IsInAir())
            {
                m_body.Crawl(target.place, 0.0f, 0.0f, step, ray);
            }
            m_body.Turn(target.place, 2.0f, step);
            if (m_stateTime > 1.15f)
            {
                m_leapPause = 3.5f / power;
                SetState(STATE_RETREAT);
            }
            break;
        case STATE_RETREAT:
        {
            const SVec away = m_body.GetPlace() - target.place;
            const SVec side{-away.y, away.x, 0.0f};
            m_isMoving = m_body.Crawl(m_body.GetPlace() + Normal(SVec{away.x, away.y, 0.0f}, m_body.GetFront()) * 20.0f + Normal(side, {}) * 8.0f, 9.0f, 7.0f, step, ray);
            if ((m_stateTime > 2.2f || (distance > 22.0f && m_stateTime > 1.0f)) && !m_body.IsInAir())
            {
                m_isBack = true;
                m_stalked = 0.0f;
                m_patience = GetRandom(2.0f, 5.5f);
                SetState(STATE_STALK);
            }
            break;
        }
        case STATE_SEARCH:
            Search(target, distance, step, ray);
            break;
        case STATE_LEAVE:
            m_isMoving = false;
            if (m_body.IsInAir())
            {
                m_body.Crawl(target.place, 0.0f, 0.0f, step, ray);
                m_stateTime = 0.0f;
            }
            if (m_stateTime >= LEAVE_TIME)
            {
                SetState(STATE_GONE);
            }
            break;
        default:
            break;
    }
}
