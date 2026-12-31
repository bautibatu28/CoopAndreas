#include "stdafx.h"
#include "CWeaponIcons.h"
#include "CModLog.h"
#include "CVenues.h"

static constexpr int WEAPON_COUNT = 47;
static RwTexture* apIcons[WEAPON_COUNT]{};
static bool bRead = false;

RwTexture* CWeaponIcons::Get(int weaponType)
{ return weaponType >= 0 && weaponType < WEAPON_COUNT ? apIcons[weaponType] : nullptr; }

void CWeaponIcons::Process()
{
    if (bRead || !FindPlayerPed(0))
    {
        return;
    }
    bRead = true;
    int count = 0;
    for (int i = 0; i < WEAPON_COUNT; i++)
    {
        apIcons[i] = CVenues::LoadPicture(L"mapa", L"armas", ("arma_" + std::to_string(i)).c_str());
        count += apIcons[i] != nullptr;
    }
    CModLog::Write("Iconos de las armas: %d nuevos", count);
}

// CHud::DrawWeaponIcon looks for the icon in the textures of the weapon
static RwTexture* __cdecl FindIcon_Hook(RwTexDictionary* pTextures, unsigned int hash)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (RwTexture* pIcon = pPed ? CWeaponIcons::Get(pPed->m_aWeapons[pPed->m_nActiveWeaponSlot].m_eWeaponType) : nullptr)
    {
        // they are bigger than what is seen
        RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, reinterpret_cast<void*>(rwFILTERLINEARMIPLINEAR));
        return pIcon;
    }
    return plugin::CallAndReturn<RwTexture*, 0x734E50, RwTexDictionary*, unsigned int>(pTextures, hash);
}

void CWeaponIcons::Init()
{ patch::RedirectCall(0x58D84B, FindIcon_Hook); }
