#pragma once

// First person view, it is switched with P. The camera of the game keeps working as usual, only the position is moved
// to the eyes of the player just before the frame is rendered. On foot it works while walking and aiming, in vehicles it
// replaces the bumper camera
class CFirstPerson
{
public:
    static void Init();
    static void Process();

    // true - the key was for us
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);

    static bool IsEnabled() { return ms_bEnabled; }

    // while it is forced the player can't switch it, then it is as it was before
    static void SetForced(bool isForced);

    static void MoveCamera(CCamera* pCamera);
    static bool GetAimSource(CCamera* pCamera, CVector& source);

private:
    static void SetEnabled(bool isEnabled);
    static bool IsUsable(CCamera* pCamera);
    static CVector FindEyes(CPlayerPed* pPed, const CVector& front);
    static void TurnBody(CPlayerPed* pPed);

    static constexpr int TOGGLE_KEY = 'P';

    static inline bool ms_bEnabled = false;
    static inline bool ms_bForced = false;
    static inline bool ms_bEnabledBefore = false;
    static inline bool ms_bActive = false;  // the last frame was in the first person
    static inline CVector ms_vecEyes{};
    static inline CVector ms_vecOffset{};  // smoothed, relative to the ped
    static inline bool ms_bTurning = false;
    static inline bool ms_bWasInVehicle = false;
    static inline int ms_nSavedCarZoom = -1;
};
