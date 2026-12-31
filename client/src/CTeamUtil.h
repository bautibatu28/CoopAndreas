#pragma once

#include <string>
#include <vector>
#include "network/ids.h"

// The common things of the moments of the missions which are played by everybody, see CTeamPlay
namespace TeamUtil
{
// the variables of main.scm which are used from here
enum eGlobal
{
    GLOBAL_SAVE_PLACES_SHOWN = 3536,  // 0 - PSAVE1 has to make the pickups again
    GLOBAL_SAVE_PLACE_COUNT = 3540,
    GLOBAL_LOWRIDER_IS_ACTIVE = 4068,
    GLOBAL_LOWRIDER_SCORE = 4072,
    GLOBAL_ARROWS_STOP = 4176,
    GLOBAL_PARACHUTE_OPEN_NOW = 6048,
    GLOBAL_PARACHUTE_STATE = 6052,  // 0 - nothing, 1 - falling, 3 and more - it is open or already on the ground
    GLOBAL_DANCE_FLAGS = 21180,     // the last bit is set while the dance is running
    GLOBAL_DANCE_SCORE = 21184,
    GLOBAL_DANCE_STOP = 21192,
    GLOBAL_DANCE_MOVE = 21196,   // text
    GLOBAL_DANCE_STYLE = 21228,  // text
    GLOBAL_CAUGHT_BOXES = 27484
};

int& Global(eGlobal global);
std::string GetGlobalText(eGlobal global);
tScriptParam& MissionLocal(int index);

// somebody may have put another main.scm, everything would be in a different place there
bool IsKnownMainScript();

CRunningScript* FindScript(const char* name, bool isMission);
bool IsNamed(const CRunningScript* pScript, const char* name);

bool LoadModel(int model);
bool LoadWeapon(int weapon);
bool LoadAnimBlock(const char* name);

// alive, not arrested and really there
bool IsUsable(CPlayerPed* pPed);
bool IsInVehicle(CPlayerPed* pPed);
void LeaveVehicle(CPlayerPed* pPed);
void SetArea(CPlayerPed* pPed, int area);

// this player can't be hurt while there is at least one reason
enum eProtection
{
    PROTECTION_RIDE = 1,
    PROTECTION_JUMP = 2
};
void Protect(eProtection reason, bool isProtected);
bool IsProtected();

bool IsMe(playerid_t playerid);
std::string GetName(playerid_t playerid);
std::vector<CNetworkPlayer*> GetUsablePlayers();

// from the right and the front of something, `heading` in radians
CVector Rotate(const CVector& offset, float heading);

// a small box in the upper part of the screen
void DrawPanel(const std::vector<std::wstring>& lines, float progress);
std::wstring Widen(const std::string& text);
}  // namespace TeamUtil
