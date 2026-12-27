#pragma once

// What the drinks and the joints do to the local player. Nothing here changes the speed of the game, so it stays in
// sync with the others. They see the player stagger, because the movement keys are synced as usual
class CIntoxication
{
public:
    static void Init();
    static void Reset();
    static void Process();
    static void Draw();

    static void AddAlcohol(float amount);
    static void AddWeed(float amount);

    static float GetAlcohol() { return ms_fAlcohol; }
    static float GetWeed() { return ms_fWeed; }
    static void Set(float alcohol, float weed);

private:
    static void __cdecl UpdatePads_Hook();
    static void Stagger();

    static inline float ms_fAlcohol = 0.0f;  // [0; 1]
    static inline float ms_fWeed = 0.0f;     // [0; 1]
    static inline uint32_t ms_nLastProcessedAt = 0;
    static inline bool ms_bCameraAffected = false;
    static inline bool ms_bSteeringAffected = false;
};
