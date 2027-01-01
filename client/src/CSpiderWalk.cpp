#include "stdafx.h"
#include "CSpiderWalk.h"
#include <algorithm>
#include <cmath>

using namespace SpiderWalk;

static constexpr float HALF_TURN = 3.14159265f;
static const SVec SKY{0.0f, 0.0f, 1.0f};

float SpiderWalk::Dot(const SVec& a, const SVec& b)
{ return a.x * b.x + a.y * b.y + a.z * b.z; }

SVec SpiderWalk::Cross(const SVec& a, const SVec& b)
{ return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

float SpiderWalk::Length(const SVec& a)
{ return std::sqrt(Dot(a, a)); }

SVec SpiderWalk::Normal(const SVec& a, const SVec& otherwise)
{
    const float length = Length(a);
    return length > 0.0001f ? a * (1.0f / length) : otherwise;
}

SVec SpiderWalk::Mix(const SVec& a, const SVec& b, float part)
{ return a + (b - a) * part; }

SVec SpiderWalk::Flatten(const SVec& a, const SVec& up)
{ return a - up * Dot(a, up); }

// how much of the way is done in this frame, whatever the frame rate is
static float GetPart(float perSecond, float step)
{ return 1.0f - std::exp(-perSecond * step); }

static SVec TurnAround(const SVec& what, const SVec& axis, float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    return what * c + Cross(axis, what) * s + axis * (Dot(axis, what) * (1.0f - c));
}

// from a to b, > 0 - to the left
static float GetAngle(const SVec& a, const SVec& b, const SVec& up)
{ return std::atan2(Dot(Cross(a, b), up), Dot(a, b)); }

SFrame SFrame::Make(const SVec& place, const SVec& front, const SVec& up)
{
    SFrame frame;
    frame.place = place;
    frame.up = Normal(up, SKY);
    const SVec other = std::fabs(frame.up.z) < 0.9f ? SKY : SVec{0.0f, 1.0f, 0.0f};
    frame.front = Normal(Flatten(front, frame.up), Normal(Flatten(other, frame.up), {1.0f, 0.0f, 0.0f}));
    frame.right = Cross(frame.front, frame.up);
    return frame;
}

// Where it goes

static constexpr float CLEARANCE = 1.2f;  // what is lower is only a step for it
static constexpr float PIECE = 0.3f;      // m, of the way
static constexpr float HIGHEST_CLIMB = 32.0f;
static constexpr float GRAVITY = 20.0f;
static constexpr float WALL = 0.5f;  // of the normal: less is too steep to go on in the same way

void CCrawler::Reset(const SVec& place, const SVec& front)
{
    *this = CCrawler();
    m_place = m_checked = place;
    m_front = Normal(Flatten(front, SKY), {0.0f, 1.0f, 0.0f});
}

void CCrawler::Settle(const SHit& hit)
{
    const SVec before = m_up;
    m_place = hit.point;
    m_up = hit.normal;
    // what was above is in front of it when it goes up a wall, and the other way round
    SVec front = Flatten(m_front, m_up);
    if (Length(front) < 0.35f)
    {
        front = Flatten(Dot(m_front, m_up) < 0.0f ? before : -before, m_up);
    }
    m_front = Normal(front, SFrame::Make({}, SKY, m_up).front);
}

bool CCrawler::IsWall(const SVec& way, float reach, Ray ray, SHit& hit) const
{
    // something thin doesn't count, its legs go around it
    const SVec side = Cross(way, m_up);
    int count = 0;
    static constexpr float aSides[] = {0.0f, 0.9f, -0.9f};
    for (float offset : aSides)
    {
        const SVec from = m_place + m_up * CLEARANCE + side * offset;
        SHit other;
        if (ray(from, from + way * reach, other) && Dot(other.normal, m_up) < WALL)
        {
            if (count++ == 0 || offset == 0.0f)
            {
                hit = other;
            }
        }
    }
    return count >= 2;
}

bool CCrawler::CanClimb(const SHit& wall, Ray ray) const
{
    if (IsOnWall())
    {
        return wall.normal.z > -0.3f;
    }
    if (wall.normal.z < -0.3f)
    {
        return false;
    }
    const SVec inside = Normal(-Flatten(wall.normal, SKY), m_front);
    const SVec from = wall.point + inside * 0.9f;
    SHit top;
    return ray(from + SKY * HIGHEST_CLIMB, from, top) && top.normal.z > 0.3f;
}

// a fence, or a wall which is so thin that there is nothing to walk on
static bool CanHop(const SVec& place, const SHit& wall, const SVec& front, Ray ray, SVec& target)
{
    const SVec inside = Normal(-Flatten(wall.normal, SKY), front);
    for (float height = 2.4f; height < 7.0f; height += 1.5f)
    {
        const SVec from{wall.point.x - inside.x, wall.point.y - inside.y, place.z + height};
        SHit hit;
        if (ray(from, from + inside * 5.0f, hit))
        {
            continue;
        }
        const SVec there = from + inside * 4.5f;
        if (ray(there, there - SKY * (height + 9.0f), hit) && hit.normal.z > WALL)
        {
            target = hit.point;
            return true;
        }
    }
    return false;
}

SVec CCrawler::GetWish(const SVec& goal)
{
    const SVec way = goal - m_place;
    if (!IsOnWall())
    {
        return Normal(Flatten(way, m_up), m_front);
    }
    const SVec outside = Normal(Flatten(m_up, SKY), m_front);
    if (Dot(way, outside) > 0.5f)
    {
        // he is on this side
        const SVec lower{way.x, way.y, -Length(way)};
        return Normal(Flatten(way.z > 2.0f ? way : lower, m_up), m_front);
    }
    return Normal(Flatten(SKY + Normal(way, SKY) * 0.35f, m_up), m_front);  // over the roof
}

SVec CCrawler::Avoid(const SVec& way, Ray ray)
{
    static constexpr float REACH = 3.2f;
    SHit wall;
    SVec over;
    if (IsOnWall() || !IsWall(way, REACH, ray, wall) || CanClimb(wall, ray) || CanHop(m_place, wall, way, ray, over))
    {
        return way;
    }
    static constexpr float aTurns[] = {0.5f, -0.5f, 0.95f, -0.95f, 1.4f, -1.4f, 1.85f, -1.85f, 2.4f, -2.4f};
    for (float turn : aTurns)
    {
        const SVec turned = TurnAround(way, m_up, turn * m_side);
        if (!IsWall(turned, REACH + 0.8f, ray, wall))
        {
            m_side = turn * m_side > 0.0f ? 1.0f : -1.0f;  // it doesn't go back and forth
            m_detour = turned;
            m_detourLeft = 0.45f;
            return turned;
        }
    }
    return way;
}

void CCrawler::Turn(const SVec& goal, float turn, float step)
{
    const SVec wish = Normal(Flatten(goal - m_place, m_up), m_front);
    const float angle = GetAngle(m_front, wish, m_up);
    m_front = Normal(TurnAround(m_front, m_up, std::clamp(angle, -turn * step, turn * step)), m_front);
}

bool CCrawler::Follow(float distance, Ray ray)
{
    SHit hit;
    if (IsWall(m_front, distance + 1.0f, ray, hit))
    {
        SVec over;
        if (CanClimb(hit, ray))
        {
            Settle(hit);
            return true;
        }
        if (!IsOnWall() && CanHop(m_place, hit, m_front, ray, over))
        {
            Leap(over, 0.6f);
            return true;
        }
        return false;
    }

    const SVec next = m_place + m_front * distance;
    if (ray(next + m_up * CLEARANCE, next - m_up * 1.1f, hit) && Dot(hit.normal, m_up) > 0.3f && hit.normal.z > -0.3f)
    {
        m_place = hit.point;
        m_up = Normal(Mix(m_up, hit.normal, std::min(distance * 1.4f, 1.0f)), hit.normal);
        m_front = Normal(Flatten(m_front, m_up), SFrame::Make({}, m_front, m_up).front);
        return true;
    }
    if (!IsOnWall() && ray(next, next - m_up * 3.2f, hit) && hit.normal.z > WALL)
    {
        m_place = hit.point;  // a big step down
        return true;
    }
    // the edge of a roof or of a wall, there is another side
    const SVec from = next - m_up * 0.8f;
    if (ray(from, from - m_front * (distance + 1.6f), hit) && hit.normal.z > -0.3f)
    {
        const SVec down = -m_up;
        m_place = hit.point;
        m_up = hit.normal;
        m_front = Normal(Flatten(down, m_up), m_front);
        return true;
    }
    // the ground isn't perfect everywhere
    if (!IsOnWall() && ray(next + SKY * 3.0f, next - SKY * 4.0f, hit) && hit.normal.z > WALL)
    {
        Settle(hit);
        return true;
    }
    Leap(next + m_front * 1.5f - SKY * 3.0f, 0.5f);
    return true;
}

bool CCrawler::Crawl(const SVec& goal, float speed, float turn, float step, Ray ray)
{
    m_hasLanded = false;
    if (m_isInAir)
    {
        Fly(step, ray);
        return true;
    }

    // is it getting anywhere?
    m_checkLeft -= step;
    if (m_checkLeft <= 0.0f)
    {
        const float away = Length(goal - m_place);
        const bool isBetter = away < m_checkedDistance - speed * 0.2f || Length(m_place - m_checked) > speed * 0.55f;
        m_stuck = isBetter || speed < 0.5f ? 0.0f : m_stuck + 1.0f;
        m_checked = m_place;
        m_checkedDistance = away;
        m_checkLeft = 1.0f;
    }

    SVec wish = GetWish(goal);
    m_detourLeft -= step;
    if (m_detourLeft > 0.0f && !IsOnWall())
    {
        wish = Normal(Flatten(m_detour, m_up), wish);
    }
    else
    {
        wish = Avoid(wish, ray);
    }
    const float angle = GetAngle(m_front, wish, m_up);
    m_front = Normal(TurnAround(m_front, m_up, std::clamp(angle, -turn * step, turn * step)), m_front);

    // it turns almost in its place if he is behind it
    float left = speed * step * std::clamp(Dot(m_front, wish) * 1.3f, 0.12f, 1.0f);
    bool hasMoved = false;
    while (left > 0.0001f && !m_isInAir)
    {
        const float piece = std::min(left, PIECE);
        left -= piece;
        if (!Follow(piece, ray))
        {
            break;
        }
        hasMoved = true;
    }
    return hasMoved;
}

void CCrawler::Leap(const SVec& target, float time)
{
    time = std::max(time, 0.15f);
    m_speed = (target - m_place) * (1.0f / time);
    m_speed.z += GRAVITY * time * 0.5f;
    m_place += m_up * 0.15f;
    m_isInAir = true;
    m_airTime = 0.0f;
    m_airWanted = time;
    m_detourLeft = 0.0f;
}

void CCrawler::Fly(float step, Ray ray)
{
    float left = std::min(step, 0.2f);
    while (left > 0.0001f)
    {
        const float piece = std::min(left, 0.02f);
        left -= piece;
        m_airTime += piece;
        m_speed.z = std::max(m_speed.z - GRAVITY * piece, -45.0f);
        const SVec next = m_place + m_speed * piece;
        SHit hit;
        // from a bit higher, it can be exactly on the ground
        if (ray(m_place + SKY * (m_speed.z < 0.0f ? 0.3f : 0.0f), next, hit))
        {
            if (hit.normal.z < -0.3f)
            {
                m_speed.z = std::min(m_speed.z, 0.0f);  // a ceiling
                continue;
            }
            if (m_airTime > 0.1f || hit.normal.z > WALL)
            {
                m_isInAir = false;
                m_hasLanded = true;
                Settle(hit);
                return;
            }
        }
        m_place = next;
    }
    m_up = Normal(Mix(m_up, SKY, GetPart(5.0f, step)), SKY);
    const SVec flat{m_speed.x, m_speed.y, 0.0f};
    m_front = Normal(Flatten(Length(flat) > 1.0f ? Mix(m_front, Normal(flat, m_front), GetPart(6.0f, step)) : m_front, m_up), m_front);
    m_isLost = m_airTime > m_airWanted + 6.0f;
}

// How it walks

SPlan SPlan::GetDefault()
{
    SPlan plan;
    plan.height = 1.45f;
    static constexpr float aAngles[] = {0.52f, 1.15f, 1.83f, 2.55f};  // from the front
    static constexpr float aRest[] = {4.3f, 3.7f, 3.5f, 4.4f};
    static constexpr float aSize[] = {1.0f, 0.92f, 0.86f, 1.04f};
    for (int i = 0; i < LEGS; i++)
    {
        const float side = i % 2 == 0 ? -1.0f : 1.0f;
        const float angle = aAngles[i / 2];
        SLegPlan& leg = plan.legs[i];
        leg.hip = {side * std::sin(angle) * 0.62f, std::cos(angle) * 0.72f, -0.08f};
        leg.rest = {side * std::sin(angle) * aRest[i / 2], std::cos(angle) * aRest[i / 2], 0.0f};
        leg.aLengths[0] = 2.05f * aSize[i / 2];
        leg.aLengths[1] = 1.85f * aSize[i / 2];
        leg.aLengths[2] = 1.95f * aSize[i / 2];
    }
    plan.waist = {0.0f, -0.72f, 0.1f};
    plan.palps[0] = {-0.32f, 0.78f, -0.1f};
    plan.palps[1] = {0.32f, 0.78f, -0.1f};
    plan.reach = 1.05f;
    return plan;
}

static constexpr float THREAT_SLAM = 1.62f;  // s

struct SPoseLook
{
    float height;  // of the usual one
    float pitch;   // > 0 - the head is up
    float front;   // m
    float fangs;
    float spread;  // of the feet
};

static constexpr SPoseLook aPoses[POSE_COUNT] = {
    {1.0f, 0.0f, 0.0f, 0.2f, 1.0f},       // POSE_WALK
    {0.58f, -0.04f, 0.1f, 0.05f, 1.12f},  // POSE_STALK
    {1.25f, 0.68f, -0.35f, 1.0f, 1.0f},   // POSE_THREAT
    {0.42f, 0.2f, -1.05f, 0.8f, 1.04f},   // POSE_CROUCH
    {0.95f, 0.05f, 0.25f, 1.0f, 1.0f},    // POSE_LEAP
    {0.72f, -0.3f, 0.55f, 0.6f, 0.95f},   // POSE_BITE
    {1.0f, 0.0f, 0.0f, 0.2f, 1.0f},       // POSE_FROZEN
    {1.42f, 0.16f, 0.0f, 0.75f, 0.74f},   // POSE_JERK
    {2.05f, 1.18f, -1.25f, 0.45f, 0.62f}, // POSE_STAND
    {1.12f, 0.05f, 0.0f, 0.9f, 0.86f},    // POSE_TWIST
    {0.6f, 0.0f, 0.0f, 0.35f, 0.8f},      // POSE_DEAD
};

SVec SpiderWalk::BendTwo(const SVec& from, const SVec& to, float first, float second, const SVec& up)
{
    const SVec way = to - from;
    const float away = std::clamp(Length(way), std::fabs(first - second) + 0.01f, first + second - 0.001f);
    const SVec along = Normal(way, {0.0f, 1.0f, 0.0f});
    const SVec above = Normal(Flatten(up, along), SFrame::Make({}, up, along).front);
    const float c = std::clamp((first * first + away * away - second * second) / (2.0f * first * away), -1.0f, 1.0f);
    return from + along * (first * c) + above * (first * std::sqrt(1.0f - c * c));
}

float CWalker::GetNoise(int salt) const
{
    const float phase = salt * 1.7f;
    return std::sin(m_time * 1.3f + phase) * 0.5f + std::sin(m_time * 2.9f + phase * 2.3f) * 0.3f + std::sin(m_time * 5.3f + phase * 0.7f) * 0.2f;
}

void CWalker::Reset(const SPlan& plan, const SVec& place, const SVec& front, const SVec& up, Ray ray)
{
    *this = CWalker();
    m_plan = plan;
    m_base = SFrame::Make(place, front, up);
    m_lastPlace = place;
    m_height = plan.height * 0.8f;
    m_body = m_base;
    m_body.place += m_base.up * m_height;
    m_abdomen = m_body;
    for (int i = 0; i < LEGS; i++)
    {
        SLeg& leg = m_aLegs[i];
        const SVec wanted = GetRest(i) + m_base.Turn({GetNoise(i) * 0.3f, GetNoise(i + 9) * 0.3f, 0.0f});
        SHit hit;
        leg.hasGround = FindGround(i, wanted, ray, hit);
        leg.foot = leg.from = leg.to = hit.point;
        leg.normal = hit.normal;
        Bend(i);
    }
    MovePalps(POSE_WALK);
}

SVec CWalker::GetRest(int leg) const
{ return m_base.ToWorld({m_plan.legs[leg].rest.x, m_plan.legs[leg].rest.y, 0.0f}); }

bool CWalker::FindGround(int leg, const SVec& wanted, Ray ray, SHit& hit) const
{
    const SLegPlan& plan = m_plan.legs[leg];
    const float size = m_plan.height;
    const SVec up = m_base.up;
    const SVec hip = m_body.ToWorld(plan.hip);
    const float longest = (plan.aLengths[0] + plan.aLengths[1] + plan.aLengths[2]) * 0.96f;
    const auto isNear = [&]() { return Length(hit.point - hip) < longest; };

    // a wall next to it
    const SVec above = wanted + up * (size * 0.45f);
    if (ray(hip, above + (above - hip) * 0.12f, hit) && isNear())
    {
        return true;
    }
    if (ray(wanted + up * (size * 1.1f), wanted - up * (size * 1.3f), hit) && isNear())
    {
        return true;
    }
    // the other side of an edge
    const SVec lower = wanted - up * (size * 0.6f);
    if (ray(lower, m_base.place - up * (size * 0.6f), hit) && isNear())
    {
        return true;
    }
    if (ray(wanted, wanted - up * (size * 2.8f), hit) && isNear())
    {
        return true;
    }
    hit.point = Mix(wanted, m_base.place, 0.15f) - up * (size * 0.3f);  // it hangs
    hit.normal = up;
    return false;
}

void CWalker::MoveBase(const SVec& place, const SVec& front, const SVec& up, float step)
{
    // The place can change at once: a corner, or what somebody else has said. The body gets there in a while
    const SVec moved = place - m_lastPlace;
    const float usual = (GetSpeed() + 4.0f) * step * 1.8f + 0.03f;
    if (Length(moved) > usual)
    {
        m_offset -= moved - Normal(moved, {}) * (GetSpeed() * step);
    }
    m_lastPlace = place;
    m_offset *= 1.0f - GetPart(7.0f, step);

    const SVec before = m_base.place;
    const SVec frontBefore = m_base.front;
    const SVec newUp = Normal(Mix(m_base.up, Normal(up, SKY), GetPart(8.0f, step)), up);
    SVec newFront = Mix(m_base.front, front, GetPart(11.0f, step));
    if (Length(newFront) < 0.2f)
    {
        newFront = m_base.right;  // right behind it
    }
    m_base = SFrame::Make(place + m_offset, newFront, newUp);
    if (step > 0.0f)
    {
        m_speed = Mix(m_speed, (m_base.place - before) * (1.0f / step), GetPart(14.0f, step));
        const float turning = GetAngle(Normal(Flatten(frontBefore, m_base.up), m_base.front), m_base.front, m_base.up) / step;
        m_turning += (std::clamp(turning, -6.0f, 6.0f) - m_turning) * GetPart(10.0f, step);
    }
}

void CWalker::MoveBody(ePose pose, float poseTime, float depth, float step)
{
    const SPoseLook& look = aPoses[pose];
    const float size = m_plan.height / 1.45f;
    const float speed = GetSpeed();

    if (pose == POSE_LEAP)
    {
        // the head goes up first and then down, onto him
        m_fallSpeed += (m_speed.z - m_fallSpeed) * GetPart(18.0f, step);
        const float flat = std::max(std::sqrt(m_speed.x * m_speed.x + m_speed.y * m_speed.y), 4.0f);
        const float wantedPitch = std::clamp(std::atan2(m_fallSpeed, flat) * 1.15f, -0.65f, 0.6f);
        m_flying += (wantedPitch - m_flying) * GetPart(11.0f, step);
    }
    else
    {
        if (m_lastPose == POSE_LEAP)
        {
            m_heightSpeed += std::clamp(m_fallSpeed, -9.0f, 0.0f) * 0.85f;  // it is heavy
            m_tailSpeed -= 4.5f;
            m_fallSpeed = 0.0f;
        }
        m_flying -= m_flying * GetPart(7.0f, step);
    }
    m_lastPose = pose;

    // the feet which stand on something carry it
    float aHeights[4]{};  // front, back, left, right
    float aCounts[4]{};
    float mean = 0.0f;
    float count = 0.0f;
    for (int i = 0; i < LEGS; i++)
    {
        const SLeg& leg = m_aLegs[i];
        if (leg.isStepping || leg.isFree || !leg.hasGround)
        {
            continue;
        }
        const float height = std::clamp(Dot(leg.foot - m_base.place, m_base.up), -1.5f * size, 1.5f * size);
        mean += height;
        count += 1.0f;
        const int end = i < 4 ? 0 : 1;
        aHeights[end] += height;
        aCounts[end] += 1.0f;
        aHeights[2 + i % 2] += height;
        aCounts[2 + i % 2] += 1.0f;
    }
    const auto getSlope = [&](int a, int b, float distance)
    {
        return aCounts[a] > 0.0f && aCounts[b] > 0.0f ? std::atan2(aHeights[a] / aCounts[a] - aHeights[b] / aCounts[b], distance) * 0.75f : 0.0f;
    };
    m_pitch += (getSlope(0, 1, 5.0f * size) - m_pitch) * GetPart(6.0f, step);
    m_roll += (getSlope(2, 3, 5.5f * size) - m_roll) * GetPart(6.0f, step);  // > 0 - the left side is up

    // a spring, so it moves with the steps
    const float carried = count / LEGS;
    float wanted = m_plan.height * look.height * (1.0f - std::min(speed * 0.012f, 0.14f)) + GetNoise(3) * 0.035f * size;
    wanted += count > 0.0f ? mean / count * 0.7f : 0.0f;
    wanted -= (1.0f - carried) * 0.16f * size * std::min(speed * 0.25f, 1.0f);
    float left = step;
    while (left > 0.0001f)
    {
        const float piece = std::min(left, 0.01f);
        left -= piece;
        m_heightSpeed += ((wanted - m_height) * 170.0f - m_heightSpeed * 17.0f) * piece;
        m_height += m_heightSpeed * piece;
        const float tail = -m_posePitch * 0.75f - m_pitch * 0.3f + 0.1f + std::clamp(m_heightSpeed * 0.05f, -0.2f, 0.2f);
        m_tailSpeed += ((tail - m_tail) * 90.0f - m_tailSpeed * 10.0f) * piece;
        m_tail += m_tailSpeed * piece;
    }

    const float quick = pose == POSE_WALK || pose == POSE_STALK ? 6.0f : pose == POSE_THREAT ? 5.5f : pose == POSE_CROUCH ? 8.0f : 13.0f;
    float pitch = look.pitch - (pose == POSE_LEAP ? 0.0f : std::min(speed * 0.008f, 0.08f));
    float front = look.front;
    float tremble = 0.0f;
    if (pose == POSE_CROUCH)
    {
        tremble = std::min(poseTime * 1.6f, 1.0f) * std::sin(m_time * 58.0f) * 0.022f;  // it is about to jump
        front -= std::min(poseTime, 0.6f) * 0.35f;
    }
    if (pose == POSE_THREAT)
    {
        pitch += std::sin(poseTime * 4.2f) * 0.07f;
        if (poseTime > THREAT_SLAM)
        {
            pitch = -0.22f;  // it hits the ground with the front legs, and then it runs
            front = 0.55f;
        }
    }
    if (pose == POSE_BITE)
    {
        const float push = std::sin(poseTime * 15.0f);  // several times
        pitch -= push * 0.12f;
        front += push * 0.22f;
    }
    m_posePitch += (pitch - m_posePitch) * GetPart(quick, step);
    m_poseFront += (front * size - m_poseFront) * GetPart(quick, step);
    const float fangs = pose == POSE_BITE ? 0.5f + 0.5f * std::sin(poseTime * 15.0f) : look.fangs + std::max(GetNoise(21), 0.0f) * 0.15f;
    m_fangs += (std::clamp(fangs, 0.0f, 1.0f) - m_fangs) * GetPart(14.0f, step);

    float flip = 0.0f;
    float turning = 11.0f;
    if (pose == POSE_TWIST)
    {
        // not evenly: it stops, and then a bit more
        flip = HALF_TURN * std::min(static_cast<int>(poseTime / TWIST_CLICK), TWIST_CLICKS) / TWIST_CLICKS;
        turning = 26.0f;
    }
    else if (pose == POSE_DEAD)
    {
        flip = HALF_TURN;
        turning = 6.5f;
        if (m_curl < 0.01f)
        {
            m_heightSpeed += 5.5f;  // it jumps when it is hit, and falls on its back
        }
    }
    m_flip += (flip - m_flip) * GetPart(turning, step);
    m_curl += ((pose == POSE_DEAD ? 1.0f : 0.0f) - m_curl) * GetPart(pose == POSE_DEAD ? 4.5f : 14.0f, step);

    // when it lies in wait it doesn't move at all
    const float calm = pose == POSE_DEAD || pose == POSE_TWIST ? 0.0f : (pose == POSE_STALK || pose == POSE_STAND) && speed < 0.4f ? 0.15f : 1.0f;
    const float yaw = GetNoise(5) * 0.02f * calm + tremble * 0.4f;
    const SVec turnedFront = TurnAround(m_base.front, m_base.up, yaw);
    SFrame body = SFrame::Make({}, turnedFront, m_base.up);
    const float up = m_pitch + m_posePitch + m_flying + tremble * 0.6f;
    body.front = TurnAround(body.front, body.right, up);
    body.up = TurnAround(body.up, body.right, up);
    const float roll = m_roll + m_flip + GetNoise(7) * 0.015f * calm + tremble;
    body.right = TurnAround(body.right, body.front, roll);
    body.up = TurnAround(body.up, body.front, roll);
    body.place = m_base.place + m_base.up * (m_height - depth) + m_base.front * m_poseFront + m_base.right * (GetNoise(11) * 0.03f * size * calm + tremble * size);
    m_body = body;

    // the abdomen is heavy, it comes later
    m_tailSide += (std::clamp(-m_turning * 0.13f, -0.4f, 0.4f) - m_tailSide) * GetPart(6.0f, step);
    m_abdomen = m_body;
    m_abdomen.place = m_body.ToWorld(m_plan.waist);
    m_abdomen.front = TurnAround(m_abdomen.front, m_body.up, m_tailSide);
    m_abdomen.right = TurnAround(m_abdomen.right, m_body.up, m_tailSide);
    m_abdomen.front = TurnAround(m_abdomen.front, m_abdomen.right, m_tail);
    m_abdomen.up = TurnAround(m_abdomen.up, m_abdomen.right, m_tail);
    m_breath = 1.0f + std::sin(m_time * (pose == POSE_WALK ? 5.0f : 2.4f)) * 0.018f;
}

// what it does with the legs which aren't on the ground
bool CWalker::GetFreePlace(int leg, ePose pose, float poseTime, SVec& place) const
{
    const float size = m_plan.height / 1.45f;
    const float side = leg % 2 == 0 ? -1.0f : 1.0f;
    const float wave = std::sin(m_time * 6.5f + leg * 1.9f);
    const int pair = leg / 2;
    SVec local;
    switch (pose)
    {
        case POSE_THREAT:
            if (pair > 1 || poseTime < pair * 0.22f || poseTime > THREAT_SLAM)
            {
                return false;
            }
            // slowly from one side to the other, as if it chose where to hit
            local = pair == 0 ? SVec{side * (1.5f + wave * 0.1f), 2.7f + wave * 0.15f, 3.3f + wave * 0.28f}
                              : SVec{side * (3.3f + wave * 0.1f), 2.0f, 1.5f + wave * 0.25f};
            break;
        case POSE_CROUCH:
            // only the front ones are up already
            if (pair > 0 || poseTime < 0.16f)
            {
                return false;
            }
            local = {side * 1.35f, 3.0f, 1.0f + std::sin(m_time * 58.0f + side) * 0.05f};
            break;
        case POSE_LEAP:
        {
            // wide open while it goes up, and all of them towards him when it comes down
            static constexpr SVec aUp[] = {{1.7f, 3.5f, 1.9f}, {3.2f, 2.0f, 1.1f}, {2.7f, -2.2f, -0.6f}, {1.3f, -5.0f, -0.5f}};
            static constexpr SVec aDown[] = {{1.0f, 3.9f, -0.5f}, {2.6f, 2.8f, -1.1f}, {3.1f, -0.6f, -1.3f}, {2.3f, -3.6f, -0.9f}};
            const float down = std::clamp(0.45f - m_fallSpeed * 0.13f, 0.0f, 1.0f);
            local = Mix(aUp[pair], aDown[pair], down);
            local.x *= side;
            break;
        }
        case POSE_BITE:
            if (pair > 0)
            {
                return false;
            }
            local = {side * (0.95f + wave * 0.2f), 2.7f, -0.5f + std::sin(poseTime * 15.0f + side) * 0.35f};
            break;
        case POSE_STAND:
            if (pair > 1)
            {
                return false;
            }
            // they hang like arms. And with one of them it says hello
            local = pair == 0 ? SVec{side * 1.15f, 1.15f, -1.75f} : SVec{side * 1.7f, 0.55f, -1.2f};
            local.z += std::sin(m_time * 1.1f + leg) * 0.06f;
            if (leg == 1 && poseTime > GREETS_FROM && poseTime < GREETS_TO)
            {
                local = {1.9f + std::sin((poseTime - GREETS_FROM) * 7.2f) * 0.95f, 0.9f, 3.3f};
            }
            break;
        case POSE_DEAD:
        {
            // the last movements, and then nothing
            const float alive = std::clamp(1.0f - poseTime / 3.0f, 0.0f, 1.0f);
            const float twitch = std::sin(m_time * 43.0f + leg * 2.0f) * std::max(GetNoise(60 + leg) - 0.15f, 0.0f) * alive * 0.6f;
            local = {side * std::cos(m_flip) * (0.35f + 0.1f * pair + twitch), 0.75f - 0.5f * pair, 0.95f + twitch};
            break;
        }
        default:
            return false;
    }
    place = m_base.place + m_base.up * m_height + m_base.Turn(local * size);
    return true;
}

bool CWalker::CanStep(int leg, float hurry) const
{
    int count = 0;
    for (const SLeg& other : m_aLegs)
    {
        count += other.isStepping || (other.isFree && !m_isUpright) ? 1 : 0;
    }
    const bool isFast = GetSpeed() > 5.0f;
    if (count >= (GetSpeed() > 11.0f ? 6 : isFast ? 5 : 4) && hurry < 2.2f)
    {
        return false;
    }
    // never two which are next to each other, otherwise it would fall
    for (const int next : {leg - 2, leg + 2, leg ^ 1})
    {
        if (next >= 0 && next < LEGS && (m_aLegs[next].isStepping || (m_aLegs[next].isFree && !isFast && !m_isUpright)) && hurry < 1.75f)
        {
            return false;
        }
    }
    return true;
}

// when it runs really fast its steps are longer
static float GetLonger(float speed)
{ return std::clamp((speed - 9.0f) * 0.05f, 0.0f, 0.6f); }

void CWalker::BeginStep(int index)
{
    SLeg& leg = m_aLegs[index];
    leg.from = leg.foot;
    leg.time = 0.0f;
    // the faster it goes, the less time a foot stands
    leg.length = std::clamp(1.35f * m_plan.reach * (1.0f + GetLonger(GetSpeed()) * 0.6f) / std::max(GetSpeed(), 0.1f), 0.085f, m_lastPose == POSE_STALK ? 0.46f : 0.3f);
    leg.isStepping = true;
    leg.isFree = false;
    leg.rested = 0.0f;
}

void CWalker::MoveLegs(ePose pose, float poseTime, float depth, float step, Ray ray)
{
    const float speed = GetSpeed();
    // when it comes out of a hole the legs are around it
    const float spread = aPoses[pose].spread * (1.0f - std::min(depth * 0.14f, 0.6f));
    const SVec way = Normal(Flatten(m_speed, m_base.up), m_base.front);
    const auto getLanding = [&](int i, float left)
    {
        // where the foot will be in the middle of its way when it stands
        const SVec rest = m_base.place + (GetRest(i) - m_base.place) * spread;
        const SVec lever = rest - m_base.place;
        return rest + way * (speed * left + std::min(speed * 0.13f, m_plan.reach * (0.95f + GetLonger(speed)))) + Cross(m_base.up, lever) * (m_turning * (left + 0.08f));
    };

    std::array<std::pair<float, int>, LEGS> aHurries{};
    for (int i = 0; i < LEGS; i++)
    {
        SLeg& leg = m_aLegs[i];
        leg.rested += step;
        aHurries[i] = {0.0f, i};

        SVec free;
        if (GetFreePlace(i, pose, poseTime, free))
        {
            if (pose == POSE_LEAP && i >= 4 && leg.hasGround && !leg.isStepping && (!leg.isFree || leg.isPushing))
            {
                // the ones of the back push it until they cannot stretch any more
                const SLegPlan& plan = m_plan.legs[i];
                leg.isPushing = Length(leg.foot - m_body.ToWorld(plan.hip)) < (plan.aLengths[0] + plan.aLengths[1] + plan.aLengths[2]) * 0.97f && poseTime < 0.3f;
                if (leg.isPushing)
                {
                    leg.isFree = true;
                    continue;
                }
            }
            leg.isPushing = false;
            leg.isFree = true;
            leg.isStepping = false;
            leg.foot = Mix(leg.foot, free, GetPart(pose == POSE_THREAT ? 6.5f : pose == POSE_STAND ? 5.0f : pose == POSE_CROUCH ? 9.0f : pose == POSE_DEAD ? 7.0f : 16.0f, step));
            continue;
        }
        if (leg.isFree)
        {
            BeginStep(i);
            leg.length = 0.09f + (i / 2) * 0.015f;  // it falls on them
        }
        if (leg.isStepping)
        {
            leg.time += step;
            const float done = std::min(leg.time / leg.length, 1.0f);
            if (done < 0.7f || leg.time <= step)
            {
                SHit hit;
                leg.hasGround = FindGround(i, getLanding(i, leg.length - leg.time), ray, hit);
                leg.to = hit.point;
                leg.normal = hit.normal;
            }
            const float smooth = done * done * (3.0f - 2.0f * done);
            const float lift = std::sin(HALF_TURN * std::pow(done, 0.8f)) * std::clamp(0.35f + Length(leg.to - leg.from) * 0.28f, 0.4f, 1.0f) * m_plan.reach;
            leg.foot = Mix(leg.from, leg.to, smooth) + m_base.up * lift;
            if (done >= 1.0f)
            {
                leg.foot = leg.to;
                leg.isStepping = false;
                leg.rested = 0.0f;
                if (leg.hasGround)
                {
                    m_heightSpeed -= 0.16f * m_plan.height * std::min(speed * 0.2f, 1.0f);
                    const bool isHard = leg.length < 0.15f && speed < 6.0f;
                    m_steps.push_back({leg.foot, leg.normal, isHard ? 1.0f : std::clamp(0.35f + speed * 0.06f, 0.0f, 1.0f), i});
                }
            }
            continue;
        }

        const SVec rest = m_base.place + (GetRest(i) - m_base.place) * spread;
        const float away = Length(Flatten(leg.foot - rest, m_base.up)) + std::fabs(Dot(leg.foot - m_base.place, m_base.up)) * 0.12f;
        float reach = m_plan.reach * (1.0f + GetNoise(i * 3) * 0.12f) * (1.0f + std::min(speed * 0.03f, 0.35f) + GetLonger(speed));
        if (speed < 0.35f && std::fabs(m_turning) < 0.2f)
        {
            // it puts them in their places after it has stopped
            reach *= leg.rested > 0.5f + i * 0.09f ? 0.42f : 1.0f;
            // and it feels the ground with one of the front ones
            if (pose == POSE_STALK && i < 2 && leg.rested > 1.6f + 0.9f * GetNoise(i + 30))
            {
                reach = 0.01f;
            }
        }
        if (!leg.hasGround)
        {
            reach *= leg.rested > 0.12f ? 0.1f : 1.0f;
        }
        // or when it cannot stretch any more
        const SLegPlan& plan = m_plan.legs[i];
        const float stretched = Length(leg.foot - m_body.ToWorld(plan.hip)) / (plan.aLengths[0] + plan.aLengths[1] + plan.aLengths[2]);
        aHurries[i].first = std::max(away / reach, stretched > 0.86f && leg.hasGround ? 1.0f + (stretched - 0.86f) * 14.0f : 0.0f);
    }

    std::sort(aHurries.begin(), aHurries.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& hurry : aHurries)
    {
        if (hurry.first < 1.0f)
        {
            break;
        }
        if (CanStep(hurry.second, std::min(hurry.first, 3.0f)))
        {
            BeginStep(hurry.second);
        }
    }
}

void CWalker::Bend(int index)
{
    const SLegPlan& plan = m_plan.legs[index];
    const float a = plan.aLengths[0];
    const float b = plan.aLengths[1];
    const float c = plan.aLengths[2];
    const SVec hip = m_body.ToWorld(plan.hip);
    const SVec usual = Normal(m_body.Turn({plan.hip.x, plan.hip.y, 0.0f}), m_body.right);
    // the knees are above the body. But not the ones of a leg which stands on the ground while the body turns around, nor the ones
    // of the folded ones
    SVec up = m_body.up;
    if (!m_aLegs[index].isFree && (m_isUpright || m_flip > 0.05f))
    {
        up = m_base.up;
    }
    up = Normal(Mix(up, usual * 0.85f - m_body.up, m_curl), up);
    SVec foot = m_aLegs[index].foot;
    const SVec way = foot - hip;
    if (Length(way) > (a + b + c) * 0.985f)
    {
        foot = hip + Normal(way, usual) * ((a + b + c) * 0.985f);
    }
    const SVec outside = Normal(Flatten(foot - hip, up), usual);

    // the last segment is almost straight, and leans towards the body when the foot is too far away
    const SVec straight = Normal(up - outside * 0.28f, up);
    const SVec back = Normal(hip - foot, up);
    SVec ankle;
    for (int i = 0; i <= 10; i++)
    {
        ankle = foot + Normal(Mix(straight, back, i * 0.1f), back) * c;
        const float left = Length(ankle - hip);
        if (left < (a + b) * 0.97f && left > std::fabs(a - b) + 0.2f)
        {
            break;
        }
    }
    const SVec knee = BendTwo(hip, ankle, a, b, up + outside * 0.15f);

    const SVec aJoints[SEGMENTS + 1] = {hip, knee, ankle, foot};
    const SVec side = Normal(Cross(outside, up), m_body.front);
    for (int i = 0; i < SEGMENTS; i++)
    {
        const SVec along = Normal(aJoints[i + 1] - aJoints[i], up);
        SFrame& frame = m_aSegments[index][i];
        // its upper side is always the outer one of the bend
        frame.place = aJoints[i];
        frame.front = along;
        frame.up = Normal(Cross(side, along), up);
        frame.right = Cross(frame.front, frame.up);
    }
}

void CWalker::MovePalps(ePose pose)
{
    const float size = m_plan.height / 1.45f;
    for (int i = 0; i < 2; i++)
    {
        const float side = i == 0 ? -1.0f : 1.0f;
        const float quick = std::sin(m_time * 9.0f + i * 2.1f) * std::max(GetNoise(40 + i), 0.0f);
        const SVec from = m_body.ToWorld(m_plan.palps[i]);
        const bool isOpen = pose == POSE_THREAT || pose == POSE_LEAP;
        const SVec local{side * (isOpen ? 0.55f : 0.12f), 0.82f + GetNoise(42 + i) * 0.08f, isOpen ? 0.35f : -0.55f + quick * 0.22f};
        const SVec to = from + m_body.Turn(local * size);
        const SVec joint = BendTwo(from, to, m_plan.palpLengths[0], m_plan.palpLengths[1], m_body.up);
        m_aPalps[i][0] = SFrame::Make(from, joint - from, m_body.up);
        m_aPalps[i][1] = SFrame::Make(joint, to - joint, m_body.up);
        for (int part = 0; part < 2; part++)
        {
            // the front has to be exactly along it
            SFrame& frame = m_aPalps[i][part];
            frame.front = Normal(part == 0 ? joint - from : to - joint, m_body.front);
            frame.right = Normal(Cross(frame.front, m_body.up), m_body.right);
            frame.up = Cross(frame.right, frame.front);
        }
    }
}

void CWalker::Flinch(float strength)
{
    m_heightSpeed -= 1.9f * strength;
    m_tailSpeed += 2.5f * strength;
    m_posePitch += 0.05f * strength;
}

void CWalker::Process(const SVec& place, const SVec& front, const SVec& up, ePose pose, float poseTime, float depth, float step, Ray ray)
{
    static constexpr float HELD_TIME = 0.17f;
    static constexpr int PARTS = 4;
    m_steps.clear();
    step = std::clamp(step, 0.0f, 0.12f);
    if (pose == POSE_FROZEN)
    {
        // it doesn't even breathe
        if (Length(place - m_lastPlace) < 0.4f)
        {
            m_speed = {};
            m_turning = 0.0f;
            return;
        }
        pose = POSE_WALK;  // it has to get there first
    }
    if (pose != POSE_JERK)
    {
        m_held = 0.0f;
        Advance(place, front, up, pose, poseTime, depth, step, ray);
        return;
    }
    m_held += step;
    if (m_held >= HELD_TIME)
    {
        const SVec from = m_lastPlace;
        for (int i = 1; i <= PARTS; i++)
        {
            Advance(Mix(from, place, static_cast<float>(i) / PARTS), front, up, pose, poseTime, depth, std::min(m_held, 0.4f) / PARTS, ray);
        }
        m_held = 0.0f;
    }
}

void CWalker::Advance(const SVec& place, const SVec& front, const SVec& up, ePose pose, float poseTime, float depth, float step, Ray ray)
{
    m_time += step;
    m_isUpright = pose == POSE_STAND;
    MoveBase(place, front, up, step);
    MoveBody(pose, poseTime, depth, step);
    MoveLegs(pose, poseTime, depth, step, ray);
    for (int i = 0; i < LEGS; i++)
    {
        Bend(i);
    }
    MovePalps(pose);
}
