#pragma once

#include <array>
#include <vector>

// How a big spider walks. There is no animation: each leg stays where it has stepped until the body has gone too far away from
// it, then it looks for another place to step on, and the joints follow. The body hangs from the legs.
//
// It doesn't know anything about the game, it is only told what a line hits. So it can be tried without the game
namespace SpiderWalk
{
struct SVec
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    SVec operator+(const SVec& other) const { return {x + other.x, y + other.y, z + other.z}; }
    SVec operator-(const SVec& other) const { return {x - other.x, y - other.y, z - other.z}; }
    SVec operator*(float scale) const { return {x * scale, y * scale, z * scale}; }
    SVec operator-() const { return {-x, -y, -z}; }
    SVec& operator+=(const SVec& other) { return *this = *this + other; }
    SVec& operator-=(const SVec& other) { return *this = *this - other; }
    SVec& operator*=(float scale) { return *this = *this * scale; }
};

float Dot(const SVec& a, const SVec& b);
SVec Cross(const SVec& a, const SVec& b);
float Length(const SVec& a);
SVec Normal(const SVec& a, const SVec& otherwise);
SVec Mix(const SVec& a, const SVec& b, float part);
SVec Flatten(const SVec& a, const SVec& up);  // what is left of it on the plane

// right = front x up
struct SFrame
{
    SVec right{1.0f, 0.0f, 0.0f};
    SVec front{0.0f, 1.0f, 0.0f};
    SVec up{0.0f, 0.0f, 1.0f};
    SVec place;

    SVec ToWorld(const SVec& local) const { return place + Turn(local); }
    SVec Turn(const SVec& local) const { return right * local.x + front * local.y + up * local.z; }
    static SFrame Make(const SVec& place, const SVec& front, const SVec& up);
};

struct SHit
{
    SVec point;
    SVec normal;  // against the line
};

using Ray = bool (*)(const SVec& from, const SVec& to, SHit& hit);

// Where it goes. It stays on whatever there is: the ground, a wall, a roof. Only one of the computers does it
class CCrawler
{
public:
    void Reset(const SVec& place, const SVec& front);
    // true - it has moved. The goal is where it wants to be, m/s, rad/s
    bool Crawl(const SVec& goal, float speed, float turn, float step, Ray ray);
    void Turn(const SVec& goal, float turn, float step);
    // through the air, it lands there after `time` if nothing is in the way
    void Leap(const SVec& target, float time);

    bool IsInAir() const { return m_isInAir; }
    bool IsOnWall() const { return m_up.z < 0.5f; }
    bool HasLanded() const { return m_hasLanded; }  // in this step
    bool IsLost() const { return m_isLost; }        // it has fallen out of the world
    float GetStuckTime() const { return m_stuck; }
    const SVec& GetPlace() const { return m_place; }
    const SVec& GetUp() const { return m_up; }
    const SVec& GetFront() const { return m_front; }

private:
    SVec GetWish(const SVec& goal);
    bool IsWall(const SVec& way, float reach, Ray ray, SHit& hit) const;
    bool CanClimb(const SHit& wall, Ray ray) const;
    SVec Avoid(const SVec& way, Ray ray);
    bool Follow(float distance, Ray ray);
    void Settle(const SHit& hit);
    void Fly(float step, Ray ray);

    SVec m_place;
    SVec m_up{0.0f, 0.0f, 1.0f};
    SVec m_front{0.0f, 1.0f, 0.0f};
    SVec m_speed;  // only in the air
    bool m_isInAir = false;
    bool m_hasLanded = false;
    bool m_isLost = false;
    float m_airTime = 0.0f;
    float m_airWanted = 0.0f;

    SVec m_detour;
    float m_detourLeft = 0.0f;  // s
    float m_side = 1.0f;

    SVec m_checked;
    float m_checkedDistance = 0.0f;
    float m_checkLeft = 0.0f;
    float m_stuck = 0.0f;
};

static constexpr int LEGS = 8;      // 0, 1 - the front ones. The even ones are on the left
static constexpr int SEGMENTS = 3;  // of each leg

struct SLegPlan
{
    SVec hip;   // from the centre of the body
    SVec rest;  // where the foot is when it stands, from the same place: the height doesn't matter
    float aLengths[SEGMENTS]{};
};

struct SPlan
{
    std::array<SLegPlan, LEGS> legs;
    float height = 1.3f;     // of the centre of the body over the ground
    SVec waist;              // where the abdomen begins, from the centre
    std::array<SVec, 2> palps;  // the two short arms next to the mouth
    std::array<float, 2> palpLengths{0.62f, 0.62f};
    float reach = 1.0f;         // m, how far from its place a foot can be before it takes a step

    static SPlan GetDefault();
};

enum ePose
{
    POSE_WALK,
    POSE_STALK,   // low, slowly
    POSE_THREAT,  // it stands up with the front legs in the air
    POSE_CROUCH,  // before the jump
    POSE_LEAP,
    POSE_BITE,
    POSE_FROZEN,  // nothing moves, as if it was a picture
    POSE_JERK,    // on tiptoe, and it is only seen from time to time, as in a film with pictures missing
    POSE_STAND,   // upright, like a person
    POSE_TWIST,   // the body turns around and the feet stay where they are
    POSE_DEAD,    // on its back, with the legs folded
    POSE_COUNT
};

struct SStep  // a foot which has touched the ground in this frame
{
    SVec place;
    SVec normal;
    float strength = 0.0f;  // 0..1
    int leg = 0;
};

// Every computer does it by itself, from the place and the direction of the body
class CWalker
{
public:
    void Reset(const SPlan& plan, const SVec& place, const SVec& front, const SVec& up, Ray ray);
    // `depth` - m, how much of it is under the ground
    void Process(const SVec& place, const SVec& front, const SVec& up, ePose pose, float poseTime, float depth, float step, Ray ray);

    const SFrame& GetBody() const { return m_body; }        // the centre of the front part
    const SFrame& GetAbdomen() const { return m_abdomen; }  // from the waist, backwards
    // the front of the frame goes along the segment, up is its upper side
    const SFrame& GetSegment(int leg, int segment) const { return m_aSegments[leg][segment]; }
    const SFrame& GetPalp(int side, int segment) const { return m_aPalps[side][segment]; }
    const SVec& GetFoot(int leg) const { return m_aLegs[leg].foot; }
    bool IsStepping(int leg) const { return m_aLegs[leg].isStepping || m_aLegs[leg].isFree; }
    float GetFangs() const { return m_fangs; }  // 0 - closed, 1 - open
    float GetBreath() const { return m_breath; }  // the size of the abdomen
    const std::vector<SStep>& GetSteps() const { return m_steps; }
    float GetSpeed() const { return Length(m_speed); }
    void Flinch(float strength);  // something has hit it

    static constexpr float TWIST_CLICK = 0.42f;  // s, it turns a bit each time
    static constexpr int TWIST_CLICKS = 6;
    static constexpr float GREETS_FROM = 1.5f;  // s, when it stands
    static constexpr float GREETS_TO = 4.1f;

private:
    struct SLeg
    {
        SVec foot;
        SVec from;
        SVec to;
        SVec normal{0.0f, 0.0f, 1.0f};
        bool isStepping = false;
        bool isFree = false;  // it doesn't stand on anything
        bool hasGround = false;
        float time = 0.0f;
        float length = 0.0f;  // s
        float rested = 0.0f;  // s, since the last step
        bool isPushing = false;  // it is still on the ground, but the body has already jumped
    };

    void Advance(const SVec& place, const SVec& front, const SVec& up, ePose pose, float poseTime, float depth, float step, Ray ray);
    SVec GetRest(int leg) const;
    bool FindGround(int leg, const SVec& wanted, Ray ray, SHit& hit) const;
    void MoveBase(const SVec& place, const SVec& front, const SVec& up, float step);
    void MoveBody(ePose pose, float poseTime, float depth, float step);
    void MoveLegs(ePose pose, float poseTime, float depth, float step, Ray ray);
    bool CanStep(int leg, float hurry) const;
    bool GetFreePlace(int leg, ePose pose, float poseTime, SVec& place) const;
    void BeginStep(int leg);
    void Bend(int leg);
    void MovePalps(ePose pose);
    float GetNoise(int salt) const;  // -1..1, slowly

    SPlan m_plan;
    SFrame m_base;  // on the ground, below the body
    SFrame m_body;
    SFrame m_abdomen;
    std::array<SLeg, LEGS> m_aLegs;
    std::array<std::array<SFrame, SEGMENTS>, LEGS> m_aSegments;
    std::array<std::array<SFrame, 2>, 2> m_aPalps;
    std::vector<SStep> m_steps;

    SVec m_lastPlace;
    SVec m_offset;  // what is left of a sudden change
    SVec m_speed;
    float m_turning = 0.0f;  // rad/s
    float m_height = 0.0f;
    float m_heightSpeed = 0.0f;
    float m_pitch = 0.0f;
    float m_roll = 0.0f;
    float m_posePitch = 0.0f;
    float m_poseFront = 0.0f;
    float m_flying = 0.0f;  // the pitch while it is in the air
    float m_fallSpeed = 0.0f;  // m/s, upwards
    ePose m_lastPose = POSE_WALK;
    float m_tail = 0.0f;  // the pitch of the abdomen
    float m_tailSpeed = 0.0f;
    float m_tailSide = 0.0f;
    float m_fangs = 0.0f;
    float m_breath = 1.0f;
    float m_time = 0.0f;
    float m_flip = 0.0f;  // rad, around the long axis. Half a turn - it is on its back
    float m_curl = 0.0f;  // 1 - the legs are folded over the belly
    float m_held = 0.0f;  // s, since the last picture
    bool m_isUpright = false;
};

// a leg of two segments from `from` to `to`, it bends towards `up`. The joint in the middle
SVec BendTwo(const SVec& from, const SVec& to, float first, float second, const SVec& up);
}  // namespace SpiderWalk
