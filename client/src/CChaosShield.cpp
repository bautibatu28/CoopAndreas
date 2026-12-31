#include "stdafx.h"
#include "CChaosShield.h"
#include "CChaosTools.h"
#include "CErrandCrew.h"
#include "CMountain.h"

// CPedDamageResponseCalculator
struct SDamage
{
    CEntity* pDamager;
    float amount;
    int piece;
    int weapon;
    bool isSpeaking;
};

static constexpr float MAX_PART = 0.25f;
static constexpr uint32_t TOGETHER_MS = 1100;
static constexpr float VEHICLE_DAMAGE = 270.0f;  // out of 1000

static bool bActive = false;
static float fTaken = 0.0f;
static uint32_t nTakenAt = 0;
static uint32_t nWreckedAt = 0;
static uintptr_t AccountForPedDamageStats_ptr;

static bool IsExplosive(int weapon)
{
    static constexpr int aWeapons[] = {WEAPON_GRENADE, WEAPON_RLAUNCHER, WEAPON_RLAUNCHER_HS, WEAPON_SATCHEL_CHARGE, 51};  // 51 - any explosion
    return std::find(std::begin(aWeapons), std::end(aWeapons), weapon) != std::end(aWeapons);
}

static bool IsPlayer(CEntity* pEntity)
{ return pEntity && pEntity->m_nType == ENTITY_TYPE_PED && static_cast<CPed*>(pEntity)->IsPlayer(); }

// before the armour takes its part of it
static void __fastcall AccountForPedDamageStats_Hook(SDamage* This, SKIP_EDX, CPed* pPed, void* pResponse)
{
    reinterpret_cast<void(__thiscall*)(SDamage*, CPed*, void*)>(AccountForPedDamageStats_ptr)(This, pPed, pResponse);
    This->amount = CMountain::LimitDamage(pPed, This->amount, This->pDamager);
    This->amount = CErrandCrew::ChangeDamage(pPed, This->amount, This->weapon);
    if (!bActive || !pPed || pPed != FindPlayerPed(0) || !IsExplosive(This->weapon) || (IsPlayer(This->pDamager) && This->pDamager != pPed))
    {
        return;
    }
    if (GetTickCount() - nTakenAt > TOGETHER_MS)
    {
        nTakenAt = GetTickCount();
        fTaken = 0.0f;
    }
    const float limit = std::max(pPed->m_fMaxHealth, 100.0f) * MAX_PART;
    This->amount = std::clamp(This->amount, 0.0f, std::max(limit - fTaken, 0.0f));
    fTaken += This->amount;
}

void CChaosShield::Init()
{
    // CPedDamageResponseCalculator::ComputeDamageResponse -> AccountForPedDamageStats
    AccountForPedDamageStats_ptr = injector::GetBranchDestination(0x4B5B10).as_int();
    patch::RedirectCall(0x4B5B10, AccountForPedDamageStats_Hook);
}

void CChaosShield::SetActive(bool isActive)
{ bActive = isActive; }

void CChaosShield::Process()
{
    // he has survived, but he is still sitting in what is left of the vehicle
    CPlayerPed* pPed = ChaosTools::GetPlayer();
    if (!bActive || !pPed || !ChaosTools::IsInVehicle(pPed) || pPed->m_pVehicle->m_nStatus != STATUS_WRECKED)
    {
        nWreckedAt = 0;
        return;
    }
    if (nWreckedAt == 0)
    {
        nWreckedAt = std::max<uint32_t>(GetTickCount(), 1);
    }
    else if (GetTickCount() - nWreckedAt > 250)
    {
        nWreckedAt = 0;
        CVector place = pPed->m_pVehicle->GetPosition();
        place.x += 2.6f;
        place.z += 0.8f;
        ChaosTools::Teleport(pPed, place);
        ChaosTools::ProtectFromFall(2500);
    }
}

void CChaosShield::Explode(int type, const CVector& position, float shake)
{
    static constexpr float REACH = 11.0f;
    CPlayerPed* pPed = ChaosTools::GetPlayer();
    CVehicle* pVehicle = bActive && pPed && ChaosTools::IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
    const bool wasProof = pVehicle && pVehicle->m_nPhysicalFlags.bExplosionProof;
    if (pVehicle)
    {
        pVehicle->m_nPhysicalFlags.bExplosionProof = 1;
    }
    // CExplosion::AddExplosion of the SDK sends a pointer to the position, but the game wants the position itself
    plugin::Call<0x736A50, CEntity*, CEntity*, int, CVector, unsigned int, unsigned char, float, unsigned char>(
        nullptr, nullptr, type, position, 0, 1, shake, 0);
    if (!pVehicle)
    {
        return;
    }
    pVehicle->m_nPhysicalFlags.bExplosionProof = wasProof ? 1 : 0;
    const float distance = ChaosTools::GetDistance(pVehicle->GetPosition(), position);
    if (!wasProof && distance < REACH && ChaosTools::GetDrivenVehicle(pPed) == pVehicle && pVehicle->m_nStatus != STATUS_WRECKED)
    {
        const float part = 1.0f - distance / REACH;
        pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - VEHICLE_DAMAGE * part, 1.0f);
        pVehicle->m_vecMoveSpeed.z += 0.12f * part;
    }
}
