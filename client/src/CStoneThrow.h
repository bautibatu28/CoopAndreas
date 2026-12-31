#pragma once

#include <algorithm>
#include <cmath>

// How a stone flies from one place to another. Everybody works it out by himself from where it leaves and how quick it is
namespace StoneThrow
{
static constexpr float GRAVITY = 9.8f;  // m/s2
static constexpr float SPEED = 33.0f;   // m/s, more or less
static constexpr float SHORTEST = 0.75f;  // s
static constexpr float LONGEST = 3.4f;

// `arc`: 1 - the lowest one, the bigger the higher it goes over whatever there is in the middle
inline float GetTime(float distance, float arc)
{ return std::clamp(distance / SPEED, SHORTEST, LONGEST) * arc; }

template <typename Vector>
Vector GetSpeed(const Vector& from, const Vector& to, float time)
{
    Vector speed;
    speed.x = (to.x - from.x) / time;
    speed.y = (to.y - from.y) / time;
    speed.z = (to.z - from.z) / time + 0.5f * GRAVITY * time;
    return speed;
}

template <typename Vector>
Vector GetPlace(const Vector& from, const Vector& speed, float time)
{
    Vector place;
    place.x = from.x + speed.x * time;
    place.y = from.y + speed.y * time;
    place.z = from.z + speed.z * time - 0.5f * GRAVITY * time * time;
    return place;
}

// how far a point is from the way between two others
template <typename Vector>
float GetDistanceToWay(const Vector& begin, const Vector& end, const Vector& point)
{
    const float x = end.x - begin.x;
    const float y = end.y - begin.y;
    const float z = end.z - begin.z;
    const float length = x * x + y * y + z * z;
    const float part = length > 0.0001f ? std::clamp(((point.x - begin.x) * x + (point.y - begin.y) * y + (point.z - begin.z) * z) / length, 0.0f, 1.0f) : 0.0f;
    const float dx = begin.x + x * part - point.x;
    const float dy = begin.y + y * part - point.y;
    const float dz = begin.z + z * part - point.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
}  // namespace StoneThrow
