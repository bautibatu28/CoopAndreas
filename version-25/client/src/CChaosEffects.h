#pragma once

#include <cstdint>

// one effect which is happening right now
struct SChaosRun
{
    int id = 0;
    uint32_t seed = 0;       // the same for everybody
    uint32_t startedAt = 0;  // server time
    uint32_t elapsed = 0;    // ms

    bool isBroken = false;  // it has failed, don't touch it again
    uint32_t nextStepAt = 0;  // `elapsed` of the next step, for what is done from time to time
    int stepCount = 0;
    float saved[2]{};  // what there was before
};

// only one of them at a time, they would fight over the same thing
enum eChaosGroup
{
    CHAOS_GROUP_NONE,
    CHAOS_GROUP_GRAVITY,
    CHAOS_GROUP_TIME,
    CHAOS_GROUP_CONTROLS,
    CHAOS_GROUP_SKIN,
    CHAOS_GROUP_SIZE,
    CHAOS_GROUP_CAMERA,
    CHAOS_GROUP_SCREEN,
    CHAOS_GROUP_VEHICLES,
    CHAOS_GROUP_PEDS,
    CHAOS_GROUP_PLACE,
    CHAOS_GROUP_VEHICLE_LOOK,
    CHAOS_GROUP_SKY,
    CHAOS_GROUP_CALL,
    CHAOS_GROUP_HUNT,
};

struct SChaosEffect
{
    using Function = void (*)(SChaosRun& run);

    int id;  // it is sent over the network, never reuse it
    const wchar_t* name;
    uint32_t durationMs;  // 0 - it is done at once
    eChaosGroup group;
    bool isDeadly;
    Function pBegin;
    Function pProcess;
    Function pEnd;
    int param = 0;
    bool (*pCanStart)() = nullptr;  // asked only from the host
};

// What can happen in the chaos mode.
//
// Every player does it to himself, to the vehicle he drives, and to the pedestrians and vehicles which are synced by him. The
// others get the result in the usual way, so nothing else has to be sent
class CChaosEffects
{
public:
    static constexpr int EFFECT_THREE_AT_ONCE = 75;
    // a warning, and then many of them. The host adds them, and it is never chosen like the others
    static constexpr int EFFECT_EXPLOSION = 135;

    static void Init();

    static const SChaosEffect* Find(int id);
    static const SChaosEffect* GetAll(int& count);

    // before and after all the effects in every frame
    static void BeginFrame();
    static void EndFrame();

    static void DrawScreen();
    static void ModifyControls();
    static void MoveCamera(CCamera* pCamera);
};
