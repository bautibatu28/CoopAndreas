#pragma once

#include <cstdint>
#include "CSpiderWalk.h"

// What the spider wants. It comes closer when nobody expects it, it stands up to frighten, and then it runs. Nothing can
// hurt it, but it gets tired, and it can be lost: far away, inside of a building, or behind something for a while.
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
        STATE_SEARCH,
        STATE_LEAVE,  // into the ground
        STATE_GONE,
        STATE_COUNT
    };

    static constexpr float EMERGE_TIME = 1.7f;
    static constexpr float LEAVE_TIME = 1.5f;
    static constexpr float LEAP_LONGEST = 13.0f;

    struct STarget
    {
        SpiderWalk::SVec place;  // of his feet
        SpiderWalk::SVec speed;  // m/s
        bool isInVehicle = false;
        bool isHidden = false;  // he is crouching
    };

    void Reset(const SpiderWalk::SVec& place, const SpiderWalk::SVec& front, uint32_t seed);
    // somebody else has moved it until now
    void Take(const SpiderWalk::SVec& place, const SpiderWalk::SVec& front, const SpiderWalk::SVec& up, eState state, uint32_t seed);

    // `power` - 1 is the usual one. The first ray is stopped by everything that it can walk on, the other one only by what cannot be
    // seen through
    void Process(const STarget& target, float power, float step, SpiderWalk::Ray ray, SpiderWalk::Ray sight);
    void Leave();
    bool CanBite() const;  // if he is there
    void OnBitten();       // it has got him

    eState GetState() const { return m_state; }
    float GetStateTime() const { return m_stateTime; }
    bool IsMoving() const { return m_isMoving; }
    bool HasLostHim() const { return m_hasLostHim; }  // that's why it leaves
    bool HasFallen() const { return m_body.IsLost(); }  // out of the world, it has to begin again
    const SpiderWalk::CCrawler& GetBody() const { return m_body; }

    // the same for everybody who knows the state
    static SpiderWalk::ePose GetPose(eState state, bool isMoving);
    static float GetDepth(eState state, float stateTime);  // m, under the ground

private:
    void SetState(eState state);
    float GetRandom(float from, float to);
    bool CanSee(const STarget& target, SpiderWalk::Ray ray) const;
    float GetChaseSpeed(const STarget& target, float distance, float power) const;
    void Stalk(const STarget& target, float distance, float power, float step, SpiderWalk::Ray ray);
    void Chase(const STarget& target, float distance, float power, float step, SpiderWalk::Ray ray);
    void Search(const STarget& target, float distance, float step, SpiderWalk::Ray ray);
    void Jump(const STarget& target);

    SpiderWalk::CCrawler m_body;
    eState m_state = STATE_GONE;
    float m_stateTime = 0.0f;
    uint32_t m_seed = 1;

    bool m_isMoving = false;
    bool m_hasLostHim = false;
    float m_partLeft = 0.0f;  // s, of what it is doing now: going or standing
    float m_partSpeed = 0.0f;
    float m_partSide = 0.0f;
    float m_breath = 0.0f;     // s, what it can still run
    float m_leapPause = 0.0f;  // s
    float m_unseen = 0.0f;     // s
    float m_farAway = 0.0f;    // s
    float m_stalked = 0.0f;    // s
    float m_patience = 16.0f;  // s
    bool m_isBack = false;     // it has already bitten somebody
    SpiderWalk::SVec m_known;  // where he was the last time that it saw him
    SpiderWalk::SVec m_goal;
};
