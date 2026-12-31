#include "stdafx.h"
#include "CHalfMove.h"
#include <algorithm>
#include <cmath>

using namespace SpiderWalk;

// of the original, in its units
static constexpr float GRAVITY = 800.0f;
static constexpr float MAX_SPEED = 320.0f;
static constexpr float ACCELERATION = 10.0f;
static constexpr float FRICTION = 4.0f;
static constexpr float STOP_SPEED = 100.0f;
static constexpr float AIR_CAP = 30.0f;  // that's why he gets faster when he turns
static constexpr float JUMP_HEIGHT = 45.0f;
static constexpr float LONG_JUMP_HEIGHT = 56.0f;
static constexpr float LONG_JUMP_SPEED = 560.0f;
static constexpr float RAMP_SPEED = 180.0f;  // upwards, he doesn't stay on the ground
static constexpr float FASTEST = 3500.0f;
static constexpr float DUCK_TIME = 0.4f;
static constexpr float DUCK_SPEED = 0.333f;
static constexpr float PUNCH_FALL = 350.0f;
static constexpr float SAFE_FALL = 580.0f;

// m
static constexpr float UNIT = CHalfMove::UNIT;
static constexpr float RADIUS = 0.34f;
static constexpr float STANDING = 72.0f * UNIT;
static constexpr float DUCKED = 36.0f * UNIT;
static constexpr float DUCK_LIFT = 18.0f * UNIT;  // in the air the head goes down as much as the feet go up
static constexpr float STEP = 18.0f * UNIT;
static constexpr float EYES = 64.0f * UNIT;
static constexpr float DUCKED_EYES = 30.0f * UNIT;
static constexpr float SKIN = 0.012f;  // he never touches the wall completely
static constexpr float WALKABLE = 0.7f;
static constexpr float LONGEST_TICK = 0.01f;

void CHalfMove::Reset(const SVec& feet, const SVec& speed)
{
    *this = CHalfMove();
    m_feet = feet;
    m_speed = speed * (1.0f / UNIT);
    m_view = EYES;
}

float CHalfMove::GetHeight() const
{ return m_isDucked ? DUCKED : STANDING; }

float CHalfMove::GetFlatSpeed() const
{ return std::sqrt(m_speed.x * m_speed.x + m_speed.y * m_speed.y); }

CHalfMove::SVec CHalfMove::GetEyes() const
{ return m_feet + SVec{0.0f, 0.0f, m_view - m_viewLag + m_bob}; }

void CHalfMove::Push(const SVec& speed)
{
    m_speed += speed;
    if (m_speed.z > RAMP_SPEED)
    {
        m_isOnGround = false;
    }
}

float CHalfMove::Blast(const SVec& place, float radius, float force)
{
    const SVec middle = m_feet + SVec{0.0f, 0.0f, GetHeight() * 0.5f};
    const SVec away = middle - place;
    // from the closest point of the body, so the ones at the feet are the strongest
    const SVec closest{place.x, place.y, std::clamp(place.z, m_feet.z, m_feet.z + GetHeight())};
    const float distance = std::max(Length(SVec{middle.x - closest.x, middle.y - closest.y, closest.z - place.z}) - RADIUS, 0.0f);
    const float part = std::clamp(1.0f - distance / radius, 0.0f, 1.0f);
    if (part > 0.0f)
    {
        Push(Normal(away, {0.0f, 0.0f, 1.0f}) * (force * part));
        m_punch += 0.05f * part;
    }
    return part;
}

// How fast

void CHalfMove::Friction(float step)
{
    const float speed = GetFlatSpeed();
    if (speed < 0.1f)
    {
        m_speed.x = m_speed.y = 0.0f;
        return;
    }
    const float left = std::max(speed - std::max(speed, STOP_SPEED) * FRICTION * step, 0.0f) / speed;
    m_speed.x *= left;
    m_speed.y *= left;
}

// `cap` - it only counts how fast he already goes in that direction
void CHalfMove::Accelerate(const SVec& way, float wanted, float cap, float step)
{
    const float missing = std::min(wanted, cap) - Dot(m_speed, way);
    if (missing > 0.0f)
    {
        m_speed += way * std::min(ACCELERATION * wanted * step, missing);
    }
}

void CHalfMove::Clip(const SVec& normal)
{
    const float into = Dot(m_speed, normal);
    if (into < 0.0f)
    {
        m_speed -= normal * into;
    }
}

void CHalfMove::Jump(const SVec& front)
{
    const bool isLong = m_duckTime > 0.0f && m_duckTime < DUCK_TIME && GetFlatSpeed() > 50.0f;
    if (isLong)
    {
        const float speed = std::max(LONG_JUMP_SPEED, GetFlatSpeed());
        m_speed = front * speed;
        m_punch += 0.06f;
    }
    m_speed.z = std::sqrt(2.0f * GRAVITY * (isLong ? LONG_JUMP_HEIGHT : JUMP_HEIGHT));
    m_isOnGround = false;
    m_carried.z = 0.0f;
    m_speed += m_carried * (1.0f / UNIT);  // from something that moves
    m_carried = {};
    m_events.push_back({isLong ? EVENT_LONG_JUMP : EVENT_JUMP, 1.0f});
    m_stepLeft = 0.3f;
}

// The body: a cylinder, and enough lines to know what is around it

bool CHalfMove::Sweep(const SVec& way, float distance, Line line, float& free, SHit& hit) const
{
    static constexpr float aSides[] = {0.0f, -0.92f, 0.92f, -0.5f, 0.5f};
    const SVec side{way.y, -way.x, 0.0f};
    const float top = GetHeight() - 0.08f;
    const float aHeights[] = {m_isOnGround ? STEP + 0.02f : 0.05f, (STEP + top) * 0.5f, top};
    bool isHit = false;
    free = distance;
    for (int height = 0; height < 3; height++)
    {
        for (int i = 0; i < (height == 1 ? 5 : 3); i++)
        {
            const float ahead = RADIUS * std::sqrt(1.0f - aSides[i] * aSides[i]);
            const SVec from = m_feet + SVec{0.0f, 0.0f, aHeights[height]} + side * (aSides[i] * RADIUS);
            SHit other;
            if (!line(from, from + way * (distance + ahead + SKIN), other) || Dot(other.normal, way) >= 0.0f)
            {
                continue;
            }
            if (m_isOnGround && other.normal.z >= WALKABLE)
            {
                continue;  // a ramp, not a wall
            }
            const float left = Dot(other.point - from, way) - ahead - SKIN;
            if (left < free)
            {
                free = left;
                hit = other;
                isHit = true;
            }
        }
    }
    free = std::max(free, 0.0f);
    return isHit;
}

void CHalfMove::Slide(float step, Line line)
{
    SVec aNormals[4];
    int count = 0;
    const SVec wanted = m_speed;
    for (int i = 0; i < 4 && step > 0.00001f; i++)
    {
        const float speed = GetFlatSpeed() * UNIT;  // m/s
        if (speed < 0.001f)
        {
            return;
        }
        const SVec way{m_speed.x * UNIT / speed, m_speed.y * UNIT / speed, 0.0f};
        const float distance = speed * step;
        float free = 0.0f;
        SHit hit;
        const bool isHit = Sweep(way, distance, line, free, hit);
        m_feet += way * free;
        if (!isHit)
        {
            return;
        }
        step *= 1.0f - free / distance;
        SVec normal = hit.normal;
        if (m_isOnGround || std::fabs(normal.z) < 0.05f)
        {
            normal = Normal(SVec{normal.x, normal.y, 0.0f}, -way);
        }
        aNormals[count++] = normal;
        Clip(normal);
        // in a corner he can only go along both of them
        for (int k = 0; k < count - 1; k++)
        {
            if (Dot(m_speed, aNormals[k]) < -0.1f)
            {
                const SVec crease = Normal(Cross(aNormals[k], normal), {0.0f, 0.0f, 1.0f});
                m_speed = crease * Dot(m_speed, crease);
                if (m_isOnGround)
                {
                    m_speed.z = 0.0f;
                }
            }
        }
        if (m_speed.x * wanted.x + m_speed.y * wanted.y < 0.0f)
        {
            m_speed.x = m_speed.y = 0.0f;  // he doesn't tremble in it
            return;
        }
    }
}

bool CHalfMove::FindFloor(float above, float below, Line line, SHit& hit) const
{
    static constexpr float aX[] = {0.0f, 0.75f, -0.75f, 0.0f, 0.0f};
    static constexpr float aY[] = {0.0f, 0.0f, 0.0f, 0.75f, -0.75f};
    bool isFound = false;
    for (int i = 0; i < 5; i++)
    {
        const SVec place = m_feet + SVec{aX[i] * RADIUS, aY[i] * RADIUS, 0.0f};
        SHit other;
        if (line(place + SVec{0.0f, 0.0f, above}, place - SVec{0.0f, 0.0f, below}, other) && other.normal.z > 0.05f)
        {
            // the middle one says how steep it is, the others are only for the edges
            const bool isBetter = !isFound || (other.point.z > hit.point.z + 0.02f && other.normal.z >= WALKABLE) ||
                                  (hit.normal.z < WALKABLE && other.normal.z >= WALKABLE);
            if (isBetter)
            {
                hit = other;
                isFound = true;
            }
        }
    }
    return isFound;
}

void CHalfMove::Land(const SHit& hit)
{
    const float fall = -m_speed.z;
    m_feet.z = hit.point.z;
    m_surface = hit.surface;
    Clip(hit.normal);
    if (hit.normal.z < WALKABLE || m_speed.z > RAMP_SPEED)
    {
        return;  // he slides on it, or it throws him up
    }
    // the speed forwards is the same as before it
    m_speed.z = 0.0f;
    m_isOnGround = true;
    m_carried = hit.speed;
    if (fall > SAFE_FALL)
    {
        m_events.push_back({EVENT_PAIN, 1.0f});
    }
    if (fall > PUNCH_FALL)
    {
        m_punch += std::min(fall * 0.013f, 8.0f) * 0.01745f;
    }
    if (fall > 200.0f)
    {
        m_events.push_back({EVENT_LAND, fall > SAFE_FALL * 0.5f ? 0.85f : 0.5f});
    }
}

void CHalfMove::MoveUp(float step, Line line)
{
    SHit hit;
    if (m_isOnGround)
    {
        // up the stairs, and down if it isn't too much
        const float below = GetFlatSpeed() > MAX_SPEED * 1.15f ? 0.06f : 0.24f;
        if (!FindFloor(STEP, below, line, hit) || hit.normal.z < WALKABLE)
        {
            m_isOnGround = false;
            m_speed += m_carried * (1.0f / UNIT);
            m_carried = {};
            return;
        }
        const float rise = hit.point.z - m_feet.z;
        if (rise > 0.05f)
        {
            m_viewLag = std::min(m_viewLag + rise, STEP);  // the eyes come later
        }
        m_feet.z = hit.point.z;
        m_surface = hit.surface;
        m_carried = hit.speed;
        return;
    }

    const float rise = m_speed.z * UNIT * step;
    if (rise > 0.0f)
    {
        const float top = GetHeight();
        static constexpr float aX[] = {0.0f, 0.6f, -0.6f};
        for (float x : aX)
        {
            const SVec from = m_feet + SVec{x * RADIUS, x * RADIUS, top * 0.5f};
            if (line(from, from + SVec{0.0f, 0.0f, top * 0.5f + rise + 0.03f}, hit) && hit.normal.z < 0.0f)
            {
                m_feet.z = std::max(m_feet.z, std::min(m_feet.z + rise, hit.point.z - top - 0.03f));
                Clip(hit.normal);
                return;
            }
        }
        m_feet.z += rise;
        // up a slope, faster than he goes up
        if (FindFloor(top * 0.4f, 0.0f, line, hit) && hit.point.z > m_feet.z)
        {
            Land(hit);
        }
        return;
    }
    if (FindFloor(0.3f, -rise + 0.01f, line, hit) && hit.point.z >= m_feet.z + rise - 0.01f)
    {
        Land(hit);
        return;
    }
    m_feet.z += rise;
}

// he has been put into a wall, or something has come into him
void CHalfMove::GetOut(Line line)
{
    static constexpr float aX[] = {1.0f, -1.0f, 0.0f, 0.0f, 0.707f, -0.707f, 0.707f, -0.707f};
    static constexpr float aY[] = {0.0f, 0.0f, 1.0f, -1.0f, 0.707f, 0.707f, -0.707f, -0.707f};
    const SVec from = m_feet + SVec{0.0f, 0.0f, GetHeight() * 0.55f};
    SVec out;
    for (int i = 0; i < 8; i++)
    {
        const SVec way{aX[i], aY[i], 0.0f};
        SHit hit;
        if (line(from, from + way * RADIUS, hit) && Dot(hit.normal, way) < -0.3f)
        {
            out -= way * (RADIUS - Dot(hit.point - from, way));
        }
    }
    if (Length(out) > 0.02f)
    {
        m_feet += out * 0.5f;
    }
}

bool CHalfMove::CanStand(Line line) const
{
    SHit hit;
    const SVec from = m_feet + SVec{0.0f, 0.0f, DUCKED * 0.5f};
    return !line(from, m_feet + SVec{0.0f, 0.0f, STANDING + 0.02f}, hit);
}

void CHalfMove::Duck(bool isWanted, Line line)
{
    if (isWanted && !m_isDucked)
    {
        if (!m_isOnGround)
        {
            // in the air the legs come up, so he gets over what is a bit higher than his jump
            m_isDucked = true;
            m_feet.z += DUCK_LIFT;
            m_view -= DUCK_LIFT;
        }
        else if (m_duckTime >= DUCK_TIME)
        {
            m_isDucked = true;
        }
    }
    else if (!isWanted && m_isDucked)
    {
        if (!m_isOnGround)
        {
            SHit hit;
            const SVec lower = m_feet - SVec{0.0f, 0.0f, DUCK_LIFT};
            if (!line(m_feet + SVec{0.0f, 0.0f, 0.1f}, lower, hit) && !line(m_feet, m_feet + SVec{0.0f, 0.0f, STANDING - DUCK_LIFT}, hit))
            {
                m_isDucked = false;
                m_feet = lower;
                m_view += DUCK_LIFT;
            }
        }
        else if (CanStand(line))
        {
            m_isDucked = false;
        }
    }
}

void CHalfMove::Tick(const SInput& input, float step, Line line)
{
    const SVec front{-std::sin(input.yaw), std::cos(input.yaw), 0.0f};
    const SVec right{front.y, -front.x, 0.0f};
    m_duckTime = input.isDucking ? m_duckTime + step : 0.0f;
    Duck(input.isDucking, line);

    if (!m_isOnGround)
    {
        m_speed.z -= GRAVITY * step * 0.5f;
    }
    // before the friction. That's the whole secret
    if (input.isJumping && m_isOnGround)
    {
        Jump(front);
        m_speed.z -= GRAVITY * step * 0.5f;
    }
    if (m_isOnGround)
    {
        Friction(step);
    }

    SVec way = front * input.forward + right * input.side;
    const float strength = std::min(Length(way), 1.0f);
    way = Normal(way, {});
    const float wanted = MAX_SPEED * strength * (m_isDucked && m_isOnGround ? DUCK_SPEED : 1.0f);
    if (wanted > 0.0f)
    {
        Accelerate(way, wanted, m_isOnGround ? FASTEST : AIR_CAP, step);
    }
    const float speed = Length(m_speed);
    if (speed > FASTEST)
    {
        m_speed *= FASTEST / speed;
    }

    m_feet += m_carried * step;
    Slide(step, line);
    MoveUp(step, line);
    if (!m_isOnGround)
    {
        m_speed.z -= GRAVITY * step * 0.5f;
    }
    else
    {
        m_speed.z = 0.0f;
    }
}

void CHalfMove::MakeSteps(float step)
{
    m_stepLeft -= step;
    const float speed = GetFlatSpeed();
    const float slowest = m_isDucked ? 60.0f : 120.0f;
    if (m_stepLeft > 0.0f || !m_isOnGround || speed < slowest)
    {
        return;
    }
    const bool isWalking = speed < (m_isDucked ? 80.0f : 210.0f);
    m_stepLeft = (isWalking ? 0.4f : 0.3f) + (m_isDucked ? 0.1f : 0.0f);
    m_events.push_back({EVENT_STEP, (isWalking ? 0.2f : 0.5f) * (m_isDucked ? 0.35f : 1.0f)});
}

void CHalfMove::MoveView(const SInput& input, float step)
{
    float wanted = m_isDucked ? DUCKED_EYES : EYES;
    if (!m_isDucked && m_isOnGround && m_duckTime > 0.0f)
    {
        const float done = std::min(m_duckTime / DUCK_TIME, 1.0f);
        wanted = EYES + (DUCKED_EYES - EYES) * done * done * (3.0f - 2.0f * done);
    }
    m_view += (wanted - m_view) * (1.0f - std::exp(-step * 22.0f));
    m_viewLag = std::max(m_viewLag - 150.0f * UNIT * step, 0.0f);

    // V_CalcBob
    static constexpr float CYCLE = 0.8f;
    m_bobTime = std::fmod(m_bobTime + step, CYCLE);
    const float place = m_bobTime / CYCLE;
    const float angle = place < 0.5f ? 3.14159265f * place / 0.5f : 3.14159265f + 3.14159265f * (place - 0.5f) / 0.5f;
    float bob = m_isOnGround ? GetFlatSpeed() * 0.01f : 0.0f;
    bob = std::clamp(bob * 0.3f + bob * 0.7f * std::sin(angle), -7.0f, 4.0f) * UNIT;
    m_bob += (bob - m_bob) * (1.0f - std::exp(-step * 25.0f));

    // V_CalcRoll, he leans when he goes sideways
    const SVec right{std::cos(input.yaw), std::sin(input.yaw), 0.0f};
    const float side = std::clamp(Dot(m_speed, right) / 200.0f, -1.0f, 1.0f);
    m_roll += (side * 1.6f * 0.01745f - m_roll) * (1.0f - std::exp(-step * 12.0f));
    m_punch = std::max(m_punch - (0.17f + m_punch * 0.5f) * step, 0.0f);
}

void CHalfMove::Process(const SInput& input, float step, Line line)
{
    m_events.clear();
    step = std::clamp(step, 0.0f, 0.12f);
    if (step <= 0.0f)
    {
        return;
    }
    GetOut(line);
    const int count = std::max(static_cast<int>(std::ceil(step / LONGEST_TICK)), 1);
    for (int i = 0; i < count; i++)
    {
        Tick(input, step / count, line);
    }
    MakeSteps(step);
    MoveView(input, step);
}
