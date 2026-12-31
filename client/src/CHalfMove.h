#pragma once

#include <vector>
#include "CSpiderWalk.h"

// How the player of Half-Life moves: he keeps his speed while he doesn't touch the ground, and he can turn it in the air, so
// whoever jumps again and again gets faster and faster. The speeds are in the units of that game, an inch per second, and the
// places in metres.
//
// It doesn't know anything about this game, it is only told what a line hits. So it can be tried without it
class CHalfMove
{
public:
    using SVec = SpiderWalk::SVec;

    static constexpr float UNIT = 0.0254f;  // m

    struct SInput
    {
        float forward = 0.0f;  // -1..1
        float side = 0.0f;     // > 0 - to the right
        float yaw = 0.0f;      // radians, 0 - to the north, > 0 - to the left
        bool isJumping = false;
        bool isDucking = false;
    };

    struct SHit
    {
        SVec point;
        SVec normal;  // against the line
        SVec speed;   // m/s, of what it has hit
        int surface = 0;
    };
    using Line = bool (*)(const SVec& from, const SVec& to, SHit& hit);

    enum eEvent
    {
        EVENT_STEP,
        EVENT_JUMP,
        EVENT_LONG_JUMP,
        EVENT_LAND,
        EVENT_PAIN,  // he has fallen from too high
    };
    struct SEvent
    {
        eEvent event = EVENT_STEP;
        float volume = 0.0f;
    };

    void Reset(const SVec& feet, const SVec& speed);  // m/s
    void Process(const SInput& input, float step, Line line);
    void Push(const SVec& speed);  // units per second
    // an explosion, `force` - units per second in the middle of it
    float Blast(const SVec& place, float radius, float force);  // how much of it has got him, 0..1

    const SVec& GetFeet() const { return m_feet; }
    const SVec& GetSpeed() const { return m_speed; }  // units per second
    float GetFlatSpeed() const;
    bool IsOnGround() const { return m_isOnGround; }
    bool IsDucked() const { return m_isDucked; }
    int GetSurface() const { return m_surface; }
    float GetHeight() const;  // m, of the whole body
    SVec GetEyes() const;
    float GetRoll() const { return m_roll + m_punch; }  // radians, of the view
    const std::vector<SEvent>& GetEvents() const { return m_events; }

private:
    void Tick(const SInput& input, float step, Line line);
    void Duck(bool isWanted, Line line);
    bool CanStand(Line line) const;
    void Jump(const SVec& front);
    void Friction(float step);
    void Accelerate(const SVec& way, float wanted, float cap, float step);
    void Clip(const SVec& normal);
    void Slide(float step, Line line);
    bool Sweep(const SVec& way, float distance, Line line, float& free, SHit& hit) const;
    bool FindFloor(float above, float below, Line line, SHit& hit) const;
    void MoveUp(float step, Line line);
    void Land(const SHit& hit);
    void GetOut(Line line);
    void MakeSteps(float step);
    void MoveView(const SInput& input, float step);

    SVec m_feet;
    SVec m_speed;
    SVec m_carried;  // m/s, of what he stands on
    bool m_isOnGround = false;
    bool m_isDucked = false;
    float m_duckTime = 0.0f;  // s, since he has begun
    int m_surface = 0;
    float m_stepLeft = 0.0f;  // s
    float m_view = 0.0f;      // m, over the feet
    float m_viewLag = 0.0f;   // m, after a stair
    float m_bobTime = 0.0f;
    float m_bob = 0.0f;
    float m_roll = 0.0f;
    float m_punch = 0.0f;
    float m_time = 0.0f;
    std::vector<SEvent> m_events;
};
