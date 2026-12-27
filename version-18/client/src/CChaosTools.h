#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "CChaosEffects.h"

// What the effects of the chaos mode have in common
namespace ChaosTools
{
// The player. Null if he is dead or isn't ready yet
CPlayerPed* GetPlayer();
bool IsInVehicle(CPed* pPed);
CVehicle* GetDrivenVehicle(CPed* pPed);
bool IsSwimming(CPed* pPed);
bool IsOutside(CPed* pPed);
void Teleport(CPlayerPed* pPed, const CVector& position);

// nobody would survive most of the effects otherwise
void ProtectFromFall(uint32_t durationMs);
void SetInvincible(bool isInvincible);
void ProcessProofs();

// this one and the others, only the ones who are alive, in the same order for everybody
std::vector<std::pair<uint32_t, CPlayerPed*>> GetPlayers();
CPlayerPed* FindNearestPlayer(const CVector& position, float maxDistance, CVehicle* pNotInVehicle = nullptr);

// The vehicles and the pedestrians which this player moves
std::vector<CVehicle*> GetOwnVehicles(float maxDistance);
std::vector<CPed*> GetOwnPeds(float maxDistance, bool isInVehicle = false);

template <typename Function>
void ForEachOwnVehicle(float maxDistance, Function function)
{
    for (CVehicle* pVehicle : GetOwnVehicles(maxDistance))
    {
        function(pVehicle);
    }
}

template <typename Function>
void ForEachOwnPed(float maxDistance, Function function)
{
    for (CPed* pPed : GetOwnPeds(maxDistance))
    {
        function(pPed);
    }
}

bool IsTrain(CVehicle* pVehicle);
bool HasWheels(CVehicle* pVehicle);
bool IsRandomPed(CPed* pPed);
void WakeUp(CVehicle* pVehicle);
void Launch(CPed* pPed, float speed);
void Launch(CVehicle* pVehicle, float speed);
bool CanCreateVehicle();
CVehicle* CreateVehicle(int model, const CVector& position, float heading);
bool GiveWeapon(CPed* pPed, int weapon, int ammo);
void Explode(const CVector& position);
bool LoadModel(int model);

float GetDistance(const CVector& a, const CVector& b);
float GetRandom(float from, float to);
// the same for everybody
uint32_t Roll(const SChaosRun& run, uint32_t salt);
float Roll(const SChaosRun& run, uint32_t salt, float from, float to);
// true - it is time to do it once more
bool IsStep(SChaosRun& run, uint32_t intervalMs);
int GetParam(const SChaosRun& run);

void Deform(RwMatrix* pMatrix, const CMatrix& axes, const CVector& center, const CVector& scale);

void DrawBox(float left, float top, float width, float height, const CRGBA& color);
int GetTextWidth(const std::wstring& text);
void DrawMessage(const std::wstring& text, float place);  // `place`: 0 - the top of the screen, 1 - the bottom
}  // namespace ChaosTools
