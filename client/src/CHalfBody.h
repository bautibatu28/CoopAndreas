#pragma once

#include <array>
#include "CSpiderWalk.h"

// The body of a player of Half-Life, as the others see it. The chest looks where he aims, whatever his legs do: they turn towards
// the way he goes, and run backwards when that is nearer. In the air they stay up. There are no files with movements, each joint is
// worked out in every frame, so it fits any speed and any skin with the usual bones.
//
// It doesn't know anything about the game, it only gives the turns of the bones. So it can be tried without it
class CHalfBody
{
public:
    using SVec = SpiderWalk::SVec;

    static constexpr int BONES = 32;

    enum eHold
    {
        HOLD_NOTHING,
        HOLD_SHORT,   // a pistol
        HOLD_LONG,    // at the shoulder
        HOLD_ROCKET,  // on the shoulder
        HOLD_MELEE
    };

    struct SState
    {
        SVec speed;          // m/s
        float yaw = 0.0f;    // where he aims, radians, 0 - to the north, > 0 - to the left
        float pitch = 0.0f;  // > 0 - up
        bool isOnGround = true;
        bool isDucked = false;
        bool isLongJump = false;
        eHold hold = HOLD_NOTHING;
    };

    struct SQuat
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 1.0f;
    };

    // in the order of the game
    struct SRig
    {
        std::array<int, BONES> ids{};
        std::array<int, BONES> parents{};    // -1 - none
        std::array<SVec, BONES> offsets{};   // from the parent, in its axes
    };

    struct SPose
    {
        std::array<SQuat, BONES> turns;
        std::array<bool, BONES> isMoved{};  // the rest stay as they were
        SVec root;                          // the place of the first one
    };

    void Reset(float yaw);
    void Process(const SState& state, float step);
    void Shoot() { m_kick = 1.0f; m_sinceShot = 0.0f; }
    void Hurt() { m_hurt = 1.0f; m_hurtSide = -m_hurtSide; }

    // `bodyYaw` - of the pedestrian itself. The places are relative to him, his feet are 1 m below
    void Pose(const SRig& rig, float bodyYaw, SPose& pose) const;

private:
    struct SRot  // the three axes of a bone
    {
        SVec x{1.0f, 0.0f, 0.0f};
        SVec y{0.0f, 1.0f, 0.0f};
        SVec z{0.0f, 0.0f, 1.0f};
    };
    struct SFoot
    {
        SVec ball;           // in the axes of the legs: to the right, forward, above the ground
        float tip = 0.0f;    // radians, the heel is up
        float toe = 0.0f;    // the same for the toes
    };

    static SRot GetUpright(float yaw, const SVec& lean);
    static SQuat GetTurn(const SRot& bone, const SRot& parent);
    static void BendLimb(const SVec& from, SVec& to, float upper, float lower, const SVec& pole, SRot& first, SRot& second);
    SFoot GetFoot(int side) const;
    SFoot GetStep(float phase, float side) const;

    SState m_state;
    float m_time = 0.0f;
    float m_phase = 0.0f;      // of the right leg, 0..1
    float m_speed = 0.0f;      // m/s, flat
    float m_legs = 0.0f;       // radians, where the legs look, from where he aims
    float m_standing = 0.0f;   // the same while he stands, but in the world
    bool m_isBackwards = false;
    bool m_isTurning = false;
    float m_turn = 0.0f;       // he lifts his feet to turn
    float m_moving = 0.0f;     // 0..1, all of them
    float m_air = 0.0f;
    float m_duck = 0.0f;
    float m_dive = 0.0f;
    float m_rise = 0.0f;       // -1 - falls, 1 - goes up
    float m_falling = 0.0f;    // from very high
    float m_weight = 0.0f;
    int m_lead = 1;            // the leg which is in front in this jump, 1 - the right one
    float m_leadSide = 1.0f;
    float m_land = 0.0f;
    float m_kick = 0.0f;
    float m_sinceShot = 10.0f;
    float m_hurt = 0.0f;
    float m_hurtSide = 1.0f;
    float m_pitch = 0.0f;
    SVec m_lean;               // the chest follows how the speed changes
    SVec m_before;
};
