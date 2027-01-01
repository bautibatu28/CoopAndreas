#pragma once

#include <string>

// First person view, it is switched with P. The camera of the game keeps working as usual, only the position is moved
// to the eyes of the player just before the frame is rendered. On foot it works while walking and aiming. In vehicles it looks
// from the seat: the head goes with the vehicle, the mouse and the keys to look to the sides turn it
class CFirstPerson
{
public:
    static void Init();
    static void Process();

    // true - the key was for us
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);

    static bool IsEnabled() { return ms_bEnabled; }

    // while it is forced the player can't switch it, unless he is let. Then it is as it was before
    static void SetForced(bool isForced, bool canSwitch = false);
    // on foot, instead of the ones of his head. `roll` - radians. Null - the usual ones
    static void SetEyes(const CVector* pEyes, float roll = 0.0f);
    static bool IsActive() { return ms_bActive; }
    static bool HandleChatMessage(const std::wstring& text);  // /fov 90

    static void MoveCamera(CCamera* pCamera);
    static bool GetAimSource(CCamera* pCamera, CVector& source);

private:
    static void SetEnabled(bool isEnabled);
    static void Widen(const CCam& cam);
    static float ReadFov();
    static bool IsUsable(CCamera* pCamera);
    static bool IsUsableInVehicle(CPlayerPed* pPed, eCamMode mode);
    static CVector FindEyes(CPlayerPed* pPed, const CVector& front);
    static CVector FindEyesInVehicle(CPlayerPed* pPed);
    static void ProcessLook(CPlayerPed* pPed);
    static void TurnWithVehicle(CCamera* pCamera, CVehicle* pVehicle);
    static void TurnBody(CPlayerPed* pPed);

    static constexpr int TOGGLE_KEY = 'P';

    static inline bool ms_bEnabled = false;
    static inline bool ms_bForced = false;
    static inline bool ms_bCanSwitch = false;
    static inline bool ms_bEnabledBefore = false;
    static inline bool ms_bActive = false;  // the last frame was in the first person
    static inline CVector ms_vecEyes{};
    static inline CVector ms_vecOffset{};  // smoothed, relative to the ped
    static inline bool ms_bOwnEyes = false;
    static inline CVector ms_vecOwnEyes{};
    static inline float ms_fOwnRoll = 0.0f;
    static inline float ms_fFov = 0.0f;  // degrees, 0 - it hasn't been read yet
    static inline bool ms_bTurning = false;
    static inline bool ms_bWasInVehicle = false;
    static inline int ms_nSavedCarZoom = -1;

    // in a vehicle, relative to it, radians
    static inline float ms_fYaw = 0.0f;    // > 0 - to the left
    static inline float ms_fPitch = 0.0f;  // > 0 - up
    static inline float ms_fKeysYaw = 0.0f;
    static inline uint32_t ms_nMouseAt = 0;
    static inline uint32_t ms_nDizzyAt = 0;
    static inline CVehicle* ms_pVehicle = nullptr;  // never read, only compared
};
