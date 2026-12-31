#pragma once

// What is seen in the mission of the president: his speech, the shot, whoever jumps, and how it ends. Everybody who is there sees
// it at the same time, with actors of his own: the real players aren't shown meanwhile
class CGuardScenes
{
public:
    static const CVector PODIUM;
    static const CVector HOME;  // where they take him to

    // him, the people who listen to him and what there is around them, while somebody is near
    static void KeepMeeting(bool isNeeded, const CVector& viewer);

    static void ShowStage(const CVector& viewer);  // where he speaks, it stays there afterwards

    static void Begin(int stage, uint32_t startedAt, const playerid_t* pJumper);  // GuardShared::eStage
    static bool IsHappening();
    static bool Process();  // true - it has just ended, whoever is seeing it has got the camera again
    static void End();
    static void Reset();
    static void Forget();  // the game has thrown everything away by itself

    static void DrawInWorld();
    static void Draw();
    static bool WndProc(UINT message, WPARAM wParam);
    // of this player, once. -1 - he can still press the key
    static int TakeScore();
};
