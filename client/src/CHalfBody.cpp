#include "stdafx.h"
#include "CHalfBody.h"
#include <algorithm>
#include <cmath>

using SpiderWalk::Cross;
using SpiderWalk::Dot;
using SpiderWalk::Length;
using SpiderWalk::Mix;
using SpiderWalk::Normal;
using SpiderWalk::SVec;

static constexpr float HALF_TURN = 3.14159265f;
static constexpr float GROUND = -0.985f;      // m, from the middle of the pedestrian
static constexpr float ANKLE_UP = 0.14f;      // from the ball of the foot, when it is flat
static constexpr float ANKLE_BACK = 0.11f;
static constexpr float BALL_UP = 0.02f;
static constexpr float RUN_SPEED = 8.1f;      // m/s, 320 units
static constexpr float STAND_TURN = 0.95f;    // radians, more than this and he moves his feet
static const SVec UP{0.0f, 0.0f, 1.0f};

enum eHalfBone
{
    HALF_ROOT = 0,
    HALF_PELVIS = 1,
    HALF_SPINE = 2,
    HALF_CHEST = 3,
    HALF_NECK = 4,
    HALF_HEAD = 5,
    HALF_RIGHT_CLAVICLE = 21,
    HALF_RIGHT_ARM = 22,
    HALF_RIGHT_FOREARM = 23,
    HALF_RIGHT_HAND = 24,
    HALF_RIGHT_FINGERS = 25,
    HALF_RIGHT_TIPS = 26,
    HALF_LEFT_CLAVICLE = 31,
    HALF_LEFT_ARM = 32,
    HALF_LEFT_FOREARM = 33,
    HALF_LEFT_HAND = 34,
    HALF_LEFT_FINGERS = 35,
    HALF_LEFT_TIPS = 36,
    HALF_LEFT_THIGH = 41,
    HALF_RIGHT_THIGH = 51
};

static float Wrap(float angle)
{
    while (angle > HALF_TURN)
    {
        angle -= 2.0f * HALF_TURN;
    }
    while (angle < -HALF_TURN)
    {
        angle += 2.0f * HALF_TURN;
    }
    return angle;
}

static float Follow(float value, float goal, float rate, float step)
{ return value + (goal - value) * (1.0f - std::exp(-rate * step)); }

static float GetSmooth(float from, float to, float value)
{
    const float part = std::clamp((value - from) / (to - from), 0.0f, 1.0f);
    return part * part * (3.0f - 2.0f * part);
}

static float MixFloat(float a, float b, float part)
{ return a + (b - a) * part; }

static SVec GetWay(float yaw)
{ return {-std::sin(yaw), std::cos(yaw), 0.0f}; }

void CHalfBody::Reset(float yaw)
{
    *this = CHalfBody();
    m_standing = yaw;
    m_state.yaw = yaw;
}

void CHalfBody::Process(const SState& state, float step)
{
    step = std::clamp(step, 0.0f, 0.1f);
    // whoever jumps again at once is never seen on the ground
    const bool hasBounced = !m_state.isOnGround && !state.isOnGround && m_state.speed.z < 0.0f && state.speed.z > 2.5f;
    const bool hasLanded = !m_state.isOnGround && state.isOnGround;
    if (hasBounced || (m_state.isOnGround && !state.isOnGround))
    {
        m_lead = -m_lead;
    }
    if (hasLanded)
    {
        m_land = std::clamp(-m_state.speed.z / 6.0f, 0.3f, 1.5f);
    }
    m_state = state;
    m_time += step;
    m_sinceShot += step;

    const SVec flat{state.speed.x, state.speed.y, 0.0f};
    m_speed = Length(flat);
    const bool isMoving = m_speed > 0.45f;
    m_moving = Follow(m_moving, isMoving ? 1.0f : 0.0f, 11.0f, step);
    m_air = Follow(m_air, state.isOnGround ? 0.0f : 1.0f, state.isOnGround ? 15.0f : 11.0f, step);
    m_duck = Follow(m_duck, state.isDucked ? 1.0f : 0.0f, 13.0f, step);
    m_dive = Follow(m_dive, state.isLongJump && !state.isOnGround ? 1.0f : 0.0f, state.isLongJump ? 9.0f : 12.0f, step);
    m_rise = Follow(m_rise, std::clamp(state.speed.z / 6.2f, -1.0f, 1.0f), 26.0f, step);
    m_falling = Follow(m_falling, !state.isOnGround && state.speed.z < -10.5f ? 1.0f : 0.0f, 6.0f, step);
    // what he carries weighs: it stays behind when he jumps and when he lands
    const float pulled = state.isOnGround ? 0.0f : std::clamp(state.speed.z / 6.2f, -1.0f, 1.0f);
    m_weight = Follow(m_weight, pulled, 15.0f, step);
    m_leadSide = Follow(m_leadSide, static_cast<float>(m_lead), m_air < 0.3f ? 40.0f : 15.0f, step);
    m_land = std::max(m_land - step * 3.3f, 0.0f);
    m_kick = std::max(m_kick - step * 3.4f, 0.0f);
    m_hurt = std::max(m_hurt - step * 3.0f, 0.0f);
    m_pitch = Follow(m_pitch, state.pitch, 18.0f, step);

    // the legs
    if (isMoving)
    {
        float way = Wrap(std::atan2(-state.speed.x, state.speed.y) - state.yaw);
        // not at the first moment, otherwise they would turn again and again when he goes exactly to the side
        const float limit = m_isBackwards ? 1.45f : 1.85f;
        m_isBackwards = std::fabs(way) > limit;
        if (m_isBackwards)
        {
            way = Wrap(way + HALF_TURN);
        }
        // the short way, but never with the feet behind
        m_legs = Follow(m_legs, std::clamp(way, -1.9f, 1.9f), 12.0f, step);
        m_standing = state.yaw + m_legs * 0.35f;
        m_isTurning = false;
    }
    else
    {
        m_isBackwards = false;
        const float behind = Wrap(m_standing - state.yaw);
        m_isTurning = m_isTurning ? std::fabs(behind) > 0.12f : std::fabs(behind) > STAND_TURN;
        if (m_isTurning)
        {
            m_standing = state.yaw + behind * std::exp(-7.0f * step);
        }
        m_standing = state.yaw + std::clamp(Wrap(m_standing - state.yaw), -1.35f, 1.35f);
        m_legs = Follow(m_legs, Wrap(m_standing - state.yaw), m_moving > 0.1f ? 12.0f : 40.0f, step);
    }
    m_turn = Follow(m_turn, m_isTurning ? 1.0f : 0.0f, 14.0f, step);

    const float slowest = state.isDucked ? 1.1f : 1.3f;
    const float turns = state.isDucked ? std::clamp(m_speed / 1.5f, slowest, 2.0f) : std::clamp(0.75f + m_speed / 5.4f, slowest, 2.9f);
    const float rate = isMoving && state.isOnGround ? turns * (m_isBackwards ? -1.0f : 1.0f) : m_isTurning ? 2.2f : m_falling > 0.1f ? 1.9f : isMoving ? 0.35f : 0.0f;
    m_phase += rate * step;
    m_phase -= std::floor(m_phase);

    const SVec change = step > 0.0f ? (flat - m_before) * (1.0f / step) : SVec();
    m_before = flat;
    const SVec wanted = state.isOnGround ? change * 0.006f : SVec();
    m_lean = Mix(m_lean, Length(wanted) > 0.16f ? Normal(wanted, {}) * 0.16f : wanted, 1.0f - std::exp(-7.0f * step));
}

CHalfBody::SRot CHalfBody::GetUpright(float yaw, const SVec& lean)
{
    SRot rot;
    rot.x = Normal(UP + lean, UP);
    const SVec way = GetWay(yaw);
    rot.y = Normal(way - rot.x * Dot(way, rot.x), {0.0f, 1.0f, 0.0f});
    rot.z = Cross(rot.x, rot.y);
    return rot;
}

// the turn of a bone from its parent, like the movements of the game have it
CHalfBody::SQuat CHalfBody::GetTurn(const SRot& bone, const SRot& parent)
{
    const float a00 = Dot(bone.x, parent.x), a01 = Dot(bone.x, parent.y), a02 = Dot(bone.x, parent.z);
    const float a10 = Dot(bone.y, parent.x), a11 = Dot(bone.y, parent.y), a12 = Dot(bone.y, parent.z);
    const float a20 = Dot(bone.z, parent.x), a21 = Dot(bone.z, parent.y), a22 = Dot(bone.z, parent.z);
    SQuat q;
    const float trace = a00 + a11 + a22;
    if (trace > 0.0f)
    {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q = {(a12 - a21) / s, (a20 - a02) / s, (a01 - a10) / s, 0.25f * s};
    }
    else if (a00 > a11 && a00 > a22)
    {
        const float s = std::sqrt(std::max(1.0f + a00 - a11 - a22, 1e-9f)) * 2.0f;
        q = {0.25f * s, (a01 + a10) / s, (a02 + a20) / s, (a12 - a21) / s};
    }
    else if (a11 > a22)
    {
        const float s = std::sqrt(std::max(1.0f + a11 - a00 - a22, 1e-9f)) * 2.0f;
        q = {(a01 + a10) / s, 0.25f * s, (a12 + a21) / s, (a20 - a02) / s};
    }
    else
    {
        const float s = std::sqrt(std::max(1.0f + a22 - a00 - a11, 1e-9f)) * 2.0f;
        q = {(a02 + a20) / s, (a12 + a21) / s, 0.25f * s, (a01 - a10) / s};
    }
    const float length = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return length > 1e-6f ? SQuat{q.x / length, q.y / length, q.z / length, q.w / length} : SQuat();
}

// An arm or a leg: the joint in the middle goes towards the pole. `to` comes nearer if it is too far
void CHalfBody::BendLimb(const SVec& from, SVec& to, float upper, float lower, const SVec& pole, SRot& first, SRot& second)
{
    SVec way = to - from;
    const float reach = std::clamp(Length(way), (upper + lower) * 0.4f, (upper + lower) * 0.985f);
    way = Normal(way, UP * -1.0f);
    to = from + way * reach;
    const float along = (upper * upper - lower * lower + reach * reach) / (2.0f * reach);
    const float out = std::sqrt(std::max(upper * upper - along * along, 0.0f));
    const SVec side = Normal(pole - way * Dot(pole, way), {1.0f, 0.0f, 0.0f});
    const SVec joint = from + way * along + side * out;
    first.x = Normal(joint - from, way);
    second.x = Normal(to - joint, way);
    // the axis of the joint is the same for both
    const SVec hinge = Normal(Cross(way, side), {1.0f, 0.0f, 0.0f});
    first.z = second.z = hinge;
    first.y = Cross(first.z, first.x);
    second.y = Cross(second.z, second.x);
}

// One step of a leg. The foot which is on the ground goes back as fast as he goes forward
CHalfBody::SFoot CHalfBody::GetStep(float phase, float side) const
{
    const float run = std::clamp((m_speed - 1.8f) / 3.5f, 0.0f, 1.0f) * (1.0f - m_duck);
    const float down = MixFloat(0.6f, 0.37f, run);  // how long it is on the ground
    const float turns = std::clamp(0.75f + m_speed / 5.4f, 1.1f, 2.9f);
    const float half = std::clamp(m_speed * down / turns * 0.5f, 0.1f, MixFloat(0.3f, 0.5f, run));
    const float front = half * 0.92f;
    const float back = -half * 1.08f;
    SFoot foot;
    foot.ball.x = side * MixFloat(0.12f, 0.075f, run);
    if (phase < down)
    {
        const float part = phase / down;
        foot.ball.y = MixFloat(front, back, part) + ANKLE_BACK * 0.5f;
        foot.ball.z = BALL_UP;
        foot.tip = MixFloat(-0.2f * run - 0.12f, 0.0f, GetSmooth(0.0f, 0.22f, part)) + GetSmooth(0.5f, 1.0f, part) * MixFloat(0.45f, 0.85f, run);
        foot.toe = std::min(foot.tip, 0.0f);
        foot.ball.z += std::max(-foot.tip, 0.0f) * 0.1f;
    }
    else
    {
        const float part = (phase - down) / (1.0f - down);
        foot.ball.y = MixFloat(back, front, GetSmooth(0.0f, 1.0f, part * 0.94f + 0.03f)) + ANKLE_BACK * 0.5f;
        // first the heel goes up behind him, then the knee in front
        const float behind = std::sin(std::min(part / 0.62f, 1.0f) * HALF_TURN);
        const float ahead = std::sin(std::clamp((part - 0.25f) / 0.75f, 0.0f, 1.0f) * HALF_TURN);
        foot.ball.z = BALL_UP + behind * MixFloat(0.07f, 0.3f, run) + ahead * MixFloat(0.05f, 0.2f, run);
        foot.tip = MixFloat(MixFloat(0.45f, 0.85f, run), -0.2f * run - 0.12f, GetSmooth(0.15f, 0.95f, part)) + behind * 0.5f * run;
        foot.toe = foot.tip * 0.8f;
    }
    return foot;
}

CHalfBody::SFoot CHalfBody::GetFoot(int side) const
{
    const float sign = static_cast<float>(side);
    const auto blend = [](const SFoot& a, const SFoot& b, float part)
    {
        SFoot foot;
        foot.ball = Mix(a.ball, b.ball, part);
        foot.tip = MixFloat(a.tip, b.tip, part);
        foot.toe = MixFloat(a.toe, b.toe, part);
        return foot;
    };
    // he stands with the left one in front
    SFoot standing;
    standing.ball = {sign * 0.15f, side > 0 ? -0.1f : 0.24f, BALL_UP};
    SFoot squatting;
    squatting.ball = {sign * 0.17f, side > 0 ? -0.14f : 0.3f, BALL_UP};
    squatting.tip = side > 0 ? 0.75f : 0.0f;
    SFoot foot = blend(standing, squatting, m_duck);
    const float phase = m_phase + (side > 0 ? 0.0f : 0.5f);
    if (m_turn > 0.01f)
    {
        foot.ball.z += std::max(std::sin(phase * 2.0f * HALF_TURN), 0.0f) * 0.11f * m_turn;
    }
    foot = blend(foot, GetStep(phase - std::floor(phase), sign), m_moving);

    // The jump: he pushes with one leg while the other knee goes up, then both are under him, and at the end they look for the ground.
    // Where he is in it depends on how fast he goes up or down
    struct SKey
    {
        float forward;
        float up;
        float tip;
    };
    static constexpr SKey aLeading[] = {{0.3f, 0.34f, 0.45f}, {0.38f, 0.52f, 0.5f}, {0.32f, 0.58f, 0.3f}, {0.36f, 0.32f, -0.05f}, {0.34f, 0.1f, -0.25f}};
    static constexpr SKey aPushing[] = {{-0.46f, 0.1f, 1.15f}, {-0.42f, 0.44f, 1.45f}, {-0.12f, 0.5f, 1.1f}, {0.08f, 0.28f, 0.4f}, {0.0f, 0.12f, 0.15f}};
    const float moment = (0.5f - 0.5f * m_rise) * 4.0f;
    const int key = std::clamp(static_cast<int>(moment), 0, 3);
    const float part = std::clamp(moment - key, 0.0f, 1.0f);
    const float leading = 0.5f + 0.5f * sign * m_leadSide;  // in the next jump it is the other one
    const auto follow = [&](const SKey (&aKeys)[5], float SKey::* value)
    {
        const float a = aKeys[std::max(key - 1, 0)].*value;
        const float b = aKeys[key].*value;
        const float c = aKeys[key + 1].*value;
        const float d = aKeys[std::min(key + 2, 4)].*value;
        return b + 0.5f * part * (c - a + part * (2.0f * a - 5.0f * b + 4.0f * c - d + part * (3.0f * (b - c) + d - a)));
    };
    const auto curve = [&](float SKey::* value) { return MixFloat(follow(aPushing, value), follow(aLeading, value), leading); };
    const float fast = MixFloat(0.45f, 1.0f, std::clamp(m_speed / RUN_SPEED, 0.0f, 1.0f));
    SFoot flying;
    flying.ball = {sign * 0.11f, curve(&SKey::forward) * fast, std::max(curve(&SKey::up), BALL_UP)};
    flying.tip = curve(&SKey::tip);
    // from very high: he moves them like somebody who runs without a floor
    const float pedal = phase * 2.0f * HALF_TURN;
    flying.ball.y += std::sin(pedal) * 0.3f * m_falling;
    flying.ball.z += (0.2f + std::cos(pedal) * 0.16f) * m_falling;
    flying.toe = flying.tip;
    // with the legs up he jumps higher
    flying.ball.z = MixFloat(flying.ball.z, std::max(flying.ball.z, MixFloat(0.42f, 0.5f, leading)), m_duck * (1.0f - m_dive));
    flying.ball.y = MixFloat(flying.ball.y, MixFloat(-0.1f, 0.3f, leading), 0.5f * m_duck * (1.0f - m_dive));
    return blend(foot, flying, m_air);
}

void CHalfBody::Pose(const SRig& rig, float bodyYaw, SPose& pose) const
{
    std::array<SRot, BONES> rots;
    std::array<SVec, BONES> places;
    pose.isMoved.fill(false);
    const auto find = [&](int id)
    {
        for (int i = 0; i < BONES; i++)
        {
            if (rig.ids[i] == id)
            {
                return i;
            }
        }
        return -1;
    };
    const auto place = [&](int index)
    {
        const int parent = rig.parents[index];
        const SVec& offset = rig.offsets[index];
        places[index] = places[parent] + rots[parent].x * offset.x + rots[parent].y * offset.y + rots[parent].z * offset.z;
    };
    const auto put = [&](int id, const SRot& rot)
    {
        const int index = find(id);
        if (index < 0 || rig.parents[index] < 0)
        {
            return;
        }
        place(index);
        rots[index] = rot;
        pose.turns[index] = GetTurn(rot, rots[rig.parents[index]]);
        pose.isMoved[index] = true;
    };
    const int root = find(HALF_ROOT);
    const int pelvis = find(HALF_PELVIS);
    if (root < 0 || pelvis < 0)
    {
        return;
    }

    // Everything is worked out looking at where he aims: x - to the right, y - forward
    const float run = std::clamp(m_speed / RUN_SPEED, 0.0f, 1.0f) * m_moving * (1.0f - m_air);
    const float steps = m_phase * 4.0f * HALF_TURN;
    const SVec gone = GetWay(m_legs) * (m_isBackwards ? -1.0f : 1.0f);
    const float cosYaw = std::cos(m_state.yaw);
    const float sinYaw = std::sin(m_state.yaw);
    const SVec leaning{m_lean.x * cosYaw + m_lean.y * sinYaw, m_lean.y * cosYaw - m_lean.x * sinYaw, 0.0f};
    const float breath = std::sin(m_time * 1.7f) * (1.0f - run);

    float height = MixFloat(-0.07f, -0.1f, m_moving);
    height = MixFloat(height, -0.47f + 0.02f * m_moving, m_duck * (1.0f - m_air));
    height -= std::cos(steps - 0.37f * 2.0f * HALF_TURN) * 0.04f * run * (1.0f - m_duck * 0.6f);
    const float landed = std::sin(std::min(m_land, 1.0f) * HALF_TURN) * std::max(m_land, 1.0f) * (1.0f - m_air);
    height -= landed * 0.2f;
    height += m_air * (0.05f - 0.06f * m_duck) + breath * 0.004f;
    height = MixFloat(height, -0.12f, m_dive);

    const SVec ahead{0.0f, 1.0f, 0.0f};
    SVec lean = gone * (0.16f * run) + leaning * (1.0f - m_air) + ahead * (0.3f * m_duck * (1.0f - 0.4f * m_air) + 0.02f * m_air);
    const float tucked = m_air * (1.0f - m_rise * m_rise);
    lean += ahead * (0.3f * landed + 0.2f * tucked - 0.08f * m_air * std::max(m_rise, 0.0f));
    const float sway = std::sin(m_phase * 2.0f * HALF_TURN);

    SRot rootRot;
    rootRot.x = ahead;
    rootRot.y = {-1.0f, 0.0f, 0.0f};
    rootRot.z = UP;
    rots[root] = rootRot;
    const SVec hips = SVec{0.0f, -0.03f, height} - gone * (0.03f * run);
    places[root] = hips - (rootRot.x * rig.offsets[pelvis].x + rootRot.y * rig.offsets[pelvis].y + rootRot.z * rig.offsets[pelvis].z);

    // the long jump: he lies in the air
    const SVec lying = ahead * 2.7f;
    const float legYaw = m_legs * (1.0f - m_dive);
    SRot hip = GetUpright(legYaw - sway * 0.13f * run, Mix(lean * 0.55f, lying, m_dive) + GetWay(legYaw + HALF_TURN * 0.5f) * (std::cos(m_phase * 2.0f * HALF_TURN) * 0.05f * run));
    put(HALF_PELVIS, hip);

    // the left shoulder is in front when he holds something long
    const bool isArmed = m_state.hold != HOLD_NOTHING && m_state.hold != HOLD_MELEE;
    const float aside = m_state.hold == HOLD_ROCKET ? -0.42f : m_state.hold == HOLD_LONG ? -0.5f : m_state.hold == HOLD_SHORT ? -0.12f : 0.0f;
    const float kick = m_kick * m_kick * (m_state.hold == HOLD_ROCKET ? 1.0f : 0.45f);
    const float hurt = std::sin(m_hurt * HALF_TURN) * 0.3f;
    const SVec aimed = ahead * (-0.42f * m_pitch);
    const SVec pushed = ahead * (-0.24f * kick + hurt) + SVec{0.5f * hurt * m_hurtSide, 0.0f, 0.0f};
    const float chestYaw = aside + sway * (isArmed ? 0.04f : 0.16f) * run + hurt * 0.5f * m_hurtSide + kick * -0.12f;
    put(HALF_SPINE, GetUpright(MixFloat(legYaw, chestYaw, 0.5f), Mix(lean * 0.85f + aimed * 0.4f + pushed * 0.5f, lying * 0.8f, m_dive)));
    put(HALF_CHEST, GetUpright(MixFloat(legYaw, chestYaw, 0.94f), Mix(lean + aimed * 0.85f + pushed, lying * 0.55f, m_dive) + SVec{0.0f, breath * 0.012f, 0.0f}));
    const SVec look = Normal(ahead + UP * std::tan(std::clamp(m_pitch * 0.85f, -1.1f, 1.1f)), ahead);
    SRot head;
    head.y = look;
    head.x = Normal(UP - look * look.z, UP);
    head.z = Cross(head.x, head.y);
    SRot neck = GetUpright(chestYaw * 0.4f, lean * 0.7f + aimed * 0.8f + pushed * 0.6f + ahead * 0.3f);
    put(HALF_NECK, neck);
    // on the weapon, when he aims with it
    if (isArmed)
    {
        const float cheek = m_state.hold == HOLD_SHORT ? 0.02f : 0.1f;
        head.x = Normal(head.x + SVec{cheek, 0.0f, 0.0f}, UP);
        head.z = Normal(Cross(head.x, head.y), head.z);
        head.y = Cross(head.z, head.x);
    }
    put(HALF_HEAD, head);

    // the arms
    const SRot& chest = rots[find(HALF_CHEST)];
    SRot rightClavicle;
    rightClavicle.x = Normal(chest.z * -1.0f + chest.y * (isArmed ? 0.12f : 0.0f) + chest.x * 0.04f, chest.z * -1.0f);
    rightClavicle.y = Normal(chest.y * -1.0f - rightClavicle.x * Dot(chest.y * -1.0f, rightClavicle.x), chest.y * -1.0f);
    rightClavicle.z = Cross(rightClavicle.x, rightClavicle.y);
    SRot leftClavicle;
    leftClavicle.x = Normal(chest.z + chest.y * (isArmed ? 0.42f : 0.0f) + chest.x * 0.02f, chest.z);
    leftClavicle.y = Normal(chest.y * -1.0f - leftClavicle.x * Dot(chest.y * -1.0f, leftClavicle.x), chest.y * -1.0f);
    leftClavicle.z = Cross(leftClavicle.x, leftClavicle.y);
    put(HALF_RIGHT_CLAVICLE, rightClavicle);
    put(HALF_LEFT_CLAVICLE, leftClavicle);

    // where the weapon points
    const float tilt = m_pitch + kick * 0.2f;
    SRot aim;
    aim.x = {0.0f, std::cos(tilt), std::sin(tilt)};
    aim.z = {0.0f, -std::sin(tilt), std::cos(tilt)};
    aim.y = {-1.0f, 0.0f, 0.0f};
    // another rocket: the front goes down and to the side for a moment
    const bool isLoading = m_state.hold == HOLD_ROCKET;
    const float loading = isLoading ? GetSmooth(0.16f, 0.34f, m_sinceShot) * (1.0f - GetSmooth(0.55f, 0.8f, m_sinceShot)) : 0.0f;

    const int rightArm = find(HALF_RIGHT_ARM);
    const int leftArm = find(HALF_LEFT_ARM);
    const int rightForearm = find(HALF_RIGHT_FOREARM);
    const int leftForearm = find(HALF_LEFT_FOREARM);
    const int rightHand = find(HALF_RIGHT_HAND);
    const int leftHand = find(HALF_LEFT_HAND);
    if (rightArm < 0 || leftArm < 0 || rightForearm < 0 || leftForearm < 0 || rightHand < 0 || leftHand < 0)
    {
        return;
    }
    place(rightArm);
    place(leftArm);
    const SVec shoulder = places[rightArm];
    // in the axes of the weapon, from his right shoulder: forward, to the left, up
    const auto from = [&](float forward, float left, float up) { return shoulder + aim.x * forward + aim.y * left + aim.z * up; };
    SVec right;
    SVec leftPlace;
    SRot rightGrip = aim;
    SRot leftGrip;
    // where the elbows look: it has to turn with the weapon, otherwise an arm would be turned inside out when he looks up
    SVec rightPole{0.35f, -1.0f, -0.1f};
    SVec leftPole{-0.35f, -1.0f, -0.1f};
    if (isArmed)
    {
        const float open = m_state.hold == HOLD_SHORT ? 0.45f : 0.95f;
        rightPole = aim.y * -open - aim.z * 0.75f - aim.x * 0.1f;
        leftPole = aim.y * 0.4f - aim.z * 0.95f;
    }
    const float back = kick * 0.1f;
    const float swing = std::sin(m_phase * 2.0f * HALF_TURN) * run;
    switch (m_state.hold)
    {
        case HOLD_ROCKET:
            right = from(0.23f - back, 0.0f, -0.02f);
            leftPlace = from(0.43f - back - loading * 0.05f, 0.13f + loading * 0.05f, -0.03f + loading * 0.1f);
            leftGrip.x = Normal(aim.x * 0.45f - aim.y * 0.85f + aim.z * 0.25f, aim.x);
            leftGrip.y = aim.z;
            break;
        case HOLD_LONG:
            right = from(0.2f - back, 0.06f, -0.1f);
            leftPlace = from(0.47f - back, 0.13f, -0.1f);
            leftGrip.x = Normal(aim.x * 0.75f - aim.y * 0.6f + aim.z * 0.1f, aim.x);
            leftGrip.y = aim.z;
            break;
        case HOLD_SHORT:
            right = from(0.47f - back, 0.15f, 0.02f + kick * 0.05f);
            leftPlace = from(0.42f - back, 0.24f, -0.04f + kick * 0.05f);
            leftGrip.x = Normal(aim.x * 0.85f - aim.y * 0.5f, aim.x);
            leftGrip.y = Normal(aim.z * 0.6f - aim.y * 0.8f, aim.z);
            break;
        case HOLD_MELEE:
            right = shoulder + SVec{0.1f, 0.24f - swing * 0.08f, -0.06f};
            rightGrip.x = Normal({-0.1f, 0.45f, 0.9f}, UP);
            rightGrip.y = {-1.0f, 0.0f, 0.0f};
            leftPlace = places[leftArm] + SVec{0.02f, 0.2f + swing * 0.14f, -0.3f + swing * 0.05f};
            leftGrip.x = {0.3f, 0.9f, 0.3f};
            leftGrip.y = {0.95f, -0.3f, 0.0f};
            break;
        default:
            right = shoulder + SVec{0.0f, 0.16f - swing * 0.24f, -0.3f + std::fabs(swing) * 0.06f};
            leftPlace = places[leftArm] + SVec{0.0f, 0.16f + swing * 0.24f, -0.3f + std::fabs(swing) * 0.06f};
            rightGrip.x = Normal({-0.15f, 0.85f, 0.35f}, ahead);
            rightGrip.y = {-1.0f, 0.0f, 0.0f};
            leftGrip.x = Normal({0.15f, 0.85f, 0.35f}, ahead);
            leftGrip.y = {1.0f, 0.0f, 0.0f};
            break;
    }
    const SVec carried = UP * (-0.05f * m_weight - 0.06f * landed);
    right += carried;
    leftPlace += carried;
    if (!isArmed)
    {
        // he opens his arms
        const float open = m_air * (0.5f + 0.5f * m_falling);
        right += SVec{0.34f, -0.04f, 0.3f} * open;
        leftPlace += SVec{-0.34f, -0.04f, 0.3f} * open;
    }
    const auto straighten = [](SRot& rot)
    {
        rot.y = Normal(rot.y - rot.x * Dot(rot.y, rot.x), UP);
        rot.z = Cross(rot.x, rot.y);
    };
    straighten(rightGrip);
    straighten(leftGrip);
    SRot upper;
    SRot lower;
    BendLimb(shoulder, right, Length(rig.offsets[rightForearm]), Length(rig.offsets[rightHand]), rightPole, upper, lower);
    put(HALF_RIGHT_ARM, upper);
    put(HALF_RIGHT_FOREARM, lower);
    put(HALF_RIGHT_HAND, rightGrip);
    BendLimb(places[leftArm], leftPlace, Length(rig.offsets[leftForearm]), Length(rig.offsets[leftHand]), leftPole, upper, lower);
    put(HALF_LEFT_ARM, upper);
    put(HALF_LEFT_FOREARM, lower);
    put(HALF_LEFT_HAND, leftGrip);
    // the fingers close towards the palm
    const auto curl = [&](int id, float angle)
    {
        const int index = find(id);
        if (index >= 0 && rig.parents[index] >= 0)
        {
            const SRot& hand = rots[rig.parents[index]];
            SRot finger;
            finger.x = hand.x * std::cos(angle) + hand.y * std::sin(angle);
            finger.y = hand.y * std::cos(angle) - hand.x * std::sin(angle);
            finger.z = hand.z;
            put(id, finger);
        }
    };
    const float closed = m_state.hold == HOLD_NOTHING ? 1.1f : 0.95f;
    curl(HALF_RIGHT_FINGERS, closed);
    curl(HALF_RIGHT_TIPS, closed);
    curl(HALF_LEFT_FINGERS, isArmed ? 0.55f : closed);
    curl(HALF_LEFT_TIPS, isArmed ? 0.6f : closed);

    // the legs
    const SVec way = GetWay(legYaw);
    const SVec side{way.y, -way.x, 0.0f};
    for (int leg = 0; leg < 2; leg++)
    {
        const int thigh = leg == 0 ? HALF_RIGHT_THIGH : HALF_LEFT_THIGH;
        const int thighIndex = find(thigh);
        const int calfIndex = find(thigh + 1);
        const int ankleIndex = find(thigh + 2);
        if (thighIndex < 0 || calfIndex < 0 || ankleIndex < 0)
        {
            continue;
        }
        place(thighIndex);
        const SFoot foot = GetFoot(leg == 0 ? 1 : -1);
        // it goes forward, up; the sole looks down
        SVec toes = way * std::cos(foot.tip) - UP * std::sin(foot.tip);
        SVec sole = UP * std::cos(foot.tip) + way * std::sin(foot.tip);
        SVec ankle = SVec{0.0f, 0.0f, GROUND} + side * foot.ball.x + way * foot.ball.y + UP * foot.ball.z - toes * ANKLE_BACK + sole * ANKLE_UP;
        float toe = foot.toe;
        if (m_dive > 0.001f)
        {
            // straight behind him, one a bit lower than the other
            const SVec behind = hip.x * -0.79f + hip.y * (leg == 0 ? 0.08f : -0.1f) + side * (leg == 0 ? 0.06f : -0.06f);
            ankle = Mix(ankle, places[thighIndex] + behind, m_dive);
            toes = Normal(Mix(toes, hip.x * -0.9f + hip.y * 0.4f, m_dive), toes);
            sole = Normal(Mix(sole, hip.x * 0.35f + hip.y * 0.9f, m_dive), sole);
        }
        // square to the leg, so it is never turned inside out, wherever the foot is
        const SVec knee = Cross(side, Normal(ankle - places[thighIndex], UP * -1.0f)) + side * ((leg == 0 ? 0.16f : -0.16f) * (1.0f + m_duck));
        BendLimb(places[thighIndex], ankle, Length(rig.offsets[calfIndex]), Length(rig.offsets[ankleIndex]), knee, upper, lower);
        put(thigh, upper);
        put(thigh + 1, lower);
        SRot ankleRot;
        ankleRot.x = sole * -1.0f;
        ankleRot.y = Normal(toes - ankleRot.x * Dot(toes, ankleRot.x), toes);
        ankleRot.z = Cross(ankleRot.x, ankleRot.y);
        put(thigh + 2, ankleRot);
        toe = foot.tip - toe;  // from the foot
        SRot toeRot;
        toeRot.x = ankleRot.y * std::cos(toe) - ankleRot.x * std::sin(toe);
        toeRot.z = ankleRot.z;
        toeRot.y = Cross(toeRot.z, toeRot.x);
        put(thigh + 3, toeRot);
    }

    // and now as his pedestrian is turned
    const float turned = m_state.yaw - bodyYaw;
    const float c = std::cos(turned);
    const float s = std::sin(turned);
    const SVec middle = places[root];
    pose.root = {middle.x * c - middle.y * s, middle.x * s + middle.y * c, middle.z};
    SRot rootTurned;
    rootTurned.x = {-s, c, 0.0f};
    rootTurned.y = {-c, -s, 0.0f};
    rootTurned.z = UP;
    pose.turns[root] = GetTurn(rootTurned, SRot());
    pose.isMoved[root] = true;
}
