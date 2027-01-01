#pragma once

#include <cstdint>
#include "CSpiderWalk.h"

// What the spider wants. It always knows where he is, and it never gives up: when he is too far away, or somewhere where it cannot
// get to, it goes into the ground and comes out of it next to him. Nothing can hurt it, although it can look like that.
//
// Between one attack and the next one it does things which a spider wouldn't do. They are the time which he has got to run away.
//
// Only the computer of the player who is chased does it, so he never sees it jump on him from where it isn't
class CSpiderMind
{
public:
    enum eState
    {
        STATE_EMERGE,  // out of the ground
        STATE_STALK,
        STATE_THREAT,
        STATE_CHASE,
        STATE_REST,
        STATE_CROUCH,
        STATE_LEAP,
        STATE_MISS,
        STATE_BITE,
        STATE_RETREAT,
        STATE_LEAVE,  // into the ground
        STATE_GONE,
        STATE_HIDDEN,  // it is nowhere, until it is put somewhere else
        STATE_STATUE,  // it doesn't move while he looks at it
        STATE_SNEAK,   // and when he doesn't look it comes closer, without a noise
        STATE_STAND,   // upright, like a person. It greets him
        STATE_TWIST,   // its body turns around
        STATE_JERK,    // as if there were pictures missing
        STATE_COPY,    // it goes when he goes, and stops when he stops
        STATE_DEAD,    // that is what it wants him to believe
        STATE_COUNT
    };

    enum eArrival
    {
        ARRIVE_FROM_GROUND,
        ARRIVE_STILL,     // it was already there
        ARRIVE_STANDING,  // the same, upright
    };

    static constexpr float EMERGE_TIME = 1.4f;
    static constexpr float LEAVE_TIME = 1.1f;
    static constexpr float LEAP_LONGEST = 31.0f;

    struct STarget
    {
        SpiderWalk::SVec place;  // of his feet
        SpiderWalk::SVec speed;  // m/s
        bool isInVehicle = false;
        bool isLooking = false;  // at the spider
        bool isDead = false;
    };

    void Reset(const SpiderWalk::SVec& place, const SpiderWalk::SVec& front, uint32_t seed);
    // somebody else has moved it until now
    void Take(const SpiderWalk::SVec& place, const SpiderWalk::SVec& front, const SpiderWalk::SVec& up, eState state, uint32_t seed);

    // `power` - 1 is the usual one. The first ray is stopped by everything that it can walk on, the other one only by what cannot be
    // seen through
    void Process(const STarget& target, float power, float step, SpiderWalk::Ray ray, SpiderWalk::Ray sight);
    void Leave();                // and it doesn't come back
    void Hide(float seconds);    // at once, and at least for that long
    void SetResting(bool isResting) { m_isResting = isResting; }  // it goes away, and comes back when it has finished
    bool NeedsPlace() const { return m_state == STATE_HIDDEN && m_hiddenLeft <= 0.0f && !m_isResting; }
    void Appear(const SpiderWalk::SVec& place, const SpiderWalk::SVec& front, eArrival arrival);
    bool CanBite() const;        // if he is there
    void OnBitten();             // it has got him
    void OnShot(float strength);  // 1 - a usual bullet

    eState GetState() const { return m_state; }
    float GetStateTime() const { return m_stateTime; }
    bool IsMoving() const { return m_isMoving; }
    bool HasFallen() const { return m_body.IsLost(); }
    const SpiderWalk::CCrawler& GetBody() const { return m_body; }

    // the same for everybody who knows the state
    static SpiderWalk::ePose GetPose(eState state, bool isMoving);
    static float GetDepth(eState state, float stateTime);  // m, under the ground
    static bool IsSilent(eState state);  // nothing at all can be heard
    static bool IsHidden(eState state) { return state == STATE_GONE || state == STATE_HIDDEN; }

private:
    void SetState(eState state);
    float GetRandom(float from, float to);
    bool CanSee(const STarget& target, SpiderWalk::Ray ray) const;
    float GetChaseSpeed(const STarget& target, float distance, float power) const;
    void Fall(const STarget& target, float step, SpiderWalk::Ray ray);  // if it is in the air
    void Hunt();
    void DoTrick(const STarget& target, float distance, SpiderWalk::Ray sight);
    void Sink();  // and it comes out somewhere else
    void Stalk(const STarget& target, float distance, float power, float step, SpiderWalk::Ray ray);
    void Chase(const STarget& target, float distance, float power, float step, SpiderWalk::Ray ray, SpiderWalk::Ray sight);
    void Watch(const STarget& target, float distance, float step, SpiderWalk::Ray ray);
    void Copy(const STarget& target, float distance, float step, SpiderWalk::Ray ray);
    void PlayDead(const STarget& target, float distance, float step);
    void Jump(const STarget& target);

    SpiderWalk::CCrawler m_body;
    eState m_state = STATE_GONE;
    eState m_lastTrick = STATE_GONE;
    int m_hunts = 0;  // since the last one
    float m_stateTime = 0.0f;
    uint32_t m_seed = 1;

    bool m_isMoving = false;
    bool m_isResting = false;
    bool m_isLeaving = false;  // for ever
    bool m_wasDead = false;    // he
    float m_partLeft = 0.0f;   // s, of what it is doing now: going or standing
    float m_partSpeed = 0.0f;
    float m_partSide = 0.0f;
    float m_breath = 0.0f;      // s, what it can still run
    float m_dash = 0.0f;        // s, even faster
    float m_freeze = 0.0f;      // s, it stops in the middle of the chase
    float m_untilFreeze = 5.0f;
    float m_leapPause = 0.0f;   // s
    float m_unseen = 0.0f;      // s, by him
    float m_still = 0.0f;       // s, he doesn't move
    float m_near = 0.0f;        // s, he is next to it
    float m_trickLeft = 0.0f;   // s
    float m_hiddenLeft = 0.0f;  // s
    float m_farAway = 0.0f;     // s
    float m_closest = 0.0f;     // m, since it has begun to chase him
    float m_useless = 0.0f;     // s, without getting closer
    float m_shots = 0.0f;
    float m_shotsWanted = 10.0f;
    float m_deadPause = 5.0f;   // s, until it can do it again
    bool m_isVanishing = false;  // nobody is there when he looks again
    float m_stalked = 0.0f;     // s
    float m_patience = 6.0f;    // s
};
