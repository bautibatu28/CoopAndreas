#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "CChaosEffects.h"

// What the effects of the chaos mode have in common
namespace ChaosTools
{
// How hard everything is: 1 - the usual, the bigger the worse. The host chooses it for everybody
float GetPower();
void SetPower(int power);  // ChaosShared::ePower
// ms, the effects last longer when it is harder, so there are many of them at the same time
uint32_t GetDuration(const SChaosEffect& effect);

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
void ProtectFromBlasts(uint32_t durationMs);  // and from falling
void ProcessProofs();

// this one and the others, only the ones who are alive, in the same order for everybody
std::vector<std::pair<uint32_t, CPlayerPed*>> GetPlayers();
CPlayerPed* FindNearestPlayer(const CVector& position, float maxDistance, CVehicle* pNotInVehicle = nullptr);

// All of them, also the ones who are dead now, in the same order for everybody. So everybody can choose the same one
std::vector<playerid_t> GetEverybody();
bool IsMe(const playerid_t& playerid);
CPlayerPed* FindPed(const playerid_t& playerid);  // null if he isn't here
std::wstring GetName(const playerid_t& playerid);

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
// Anybody from the street puts his hands up when somebody aims at him, and stays looking at the dead, whatever he has been told to
// do. This one only does what he is told to
void MakeFearless(CPed* pPed);
void Explode(const CVector& position);
void ExplodeRocket(const CVector& position);  // a bigger one
CVector GetGround(CVector position);  // the same place if there is nothing below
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
}  // namespace ChaosTools
