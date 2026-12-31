#include "stdafx.h"
#include "CShop.h"
#include "CChaosActions.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CSound.h"
#include "CWallet.h"
#include "UI/CMenuIcons.h"

using namespace ChaosTools;

struct SWeaponForSale
{
    const wchar_t* name;
    int weapon;
    int ammo;
    int price;
};

static constexpr int HAND = -1;  // more bullets for what he has in the hand

static const SWeaponForSale aWeapons[] = {
    {L"Pistola", WEAPON_PISTOL, 102, 500},
    {L"Desert Eagle", WEAPON_DESERT_EAGLE, 49, 1500},
    {L"Escopeta", WEAPON_SHOTGUN, 40, 1500},
    {L"Uzi", WEAPON_MICRO_UZI, 250, 1200},
    {L"MP5", WEAPON_MP5, 240, 2500},
    {L"AK-47", WEAPON_AK47, 240, 4000},
    {L"M4", WEAPON_M4, 300, 5000},
    {L"Balas (la de la mano)", HAND, 0, 600},
};

static const SWeaponForSale aHeavy[] = {
    {L"Francotirador", WEAPON_SNIPERRIFLE, 25, 6000},
    {L"Escopeta de combate", WEAPON_SPAS12, 63, 4500},
    {L"Granadas", WEAPON_GRENADE, 8, 2000},
    {L"Molotov", WEAPON_MOLOTOV, 8, 1500},
    {L"Bazooka", WEAPON_RLAUNCHER, 4, 12000},
    {L"Motosierra", WEAPON_CHAINSAW, 1, 2500},
    {L"Katana", WEAPON_KATANA, 1, 800},
    {L"Paraca\u00EDdas", WEAPON_PARACHUTE, 1, 300},
};

enum eShopProtection
{
    PROTECTION_ARMOUR,
    PROTECTION_HEALTH,
    PROTECTION_POLICE,
};

struct SProtection
{
    const wchar_t* name;
    int price;
};

static const SProtection aProtection[] = {{L"Chaleco", 1000}, {L"Vida", 800}, {L"Coima (sin estrellas)", 2500}};

struct SSkill
{
    const wchar_t* name;
    eStats stat;
};

static const SSkill aAim[] = {
    {L"Pistola", STAT_PISTOL_SKILL},
    {L"Desert Eagle", STAT_DESERT_EAGLE_SKILL},
    {L"Escopeta", STAT_SHOTGUN_SKILL},
    {L"Escopeta de combate", STAT_COMBAT_SHOTGUN_SKILL},
    {L"Uzi y Tec-9", STAT_MACHINE_PISTOL_SKILL},
    {L"MP5", STAT_SMG_SKILL},
    {L"AK-47", STAT_AK_47_SKILL},
    {L"M4", STAT_M4_SKILL},
};

static const SSkill aBody[] = {
    {L"Resistencia", STAT_STAMINA},
    {L"M\u00FAsculo", STAT_MUSCLE},
    {L"Pulmones", STAT_LUNG_CAPACITY},
    {L"Vida m\u00E1xima", STAT_MAX_HEALTH},
    {L"Manejo: autos", STAT_DRIVING_SKILL},
    {L"Manejo: motos", STAT_BIKE_SKILL},
    {L"Manejo: bicis", STAT_CYCLING_SKILL},
    {L"Volar", STAT_FLYING_SKILL},
};

static constexpr float SKILL_MAX = 1000.0f;
static constexpr float SKILL_STEP = 100.0f;
static constexpr int SKILL_PRICE = 500;  // of the first tenth, each one costs that much more
static constexpr uint32_t ARMOUR_PAUSE_MS = 20000;
static constexpr int PRICE_PERCENT = 150;  // of all the prices of these tables

static uint32_t nArmourAt = 0;

static void Say(const std::string& text)
{ CChat::AddMessage("{9aff9a}[Tienda] {ffffff}" + text); }

static std::string GetPlain(const std::wstring& text)
{ return CUnicode::ConvertUtf16ToUtf8(text); }

static int GetTenth(eStats stat)
{ return std::clamp(static_cast<int>((CStats::GetStatValue(stat) + 0.5f) / SKILL_STEP), 0, 10); }

static int GetPrice(int price)
{ return (price * PRICE_PERCENT / 100 + 25) / 50 * 50; }

static int GetSkillPrice(eStats stat)
{ return GetPrice(SKILL_PRICE * (GetTenth(stat) + 1)); }

static CShop::SItem MakeItem(const std::wstring& name, int price, int icon, float hue)
{
    CShop::SItem item;
    item.name = name;
    item.detail = CWallet::GetText(price);
    item.icon = icon;
    item.hue = hue;
    item.isPossible = CWallet::GetMoney() >= price;
    return item;
}

std::vector<CShop::SItem> CShop::GetItems(int section)
{
    std::vector<SItem> aItems;
    if (section == SECTION_WEAPONS || section == SECTION_HEAVY)
    {
        const SWeaponForSale* pBegin = section == SECTION_WEAPONS ? std::begin(aWeapons) : std::begin(aHeavy);
        const SWeaponForSale* pEnd = section == SECTION_WEAPONS ? std::end(aWeapons) : std::end(aHeavy);
        for (const SWeaponForSale* p = pBegin; p != pEnd; p++)
        {
            aItems.push_back(MakeItem(p->name, GetPrice(p->price), ICON_CHAOS_DEADLY, 0.02f + 0.045f * (p - pBegin)));
        }
    }
    else if (section == SECTION_PROTECTION)
    {
        for (const SProtection& item : aProtection)
        {
            aItems.push_back(MakeItem(item.name, GetPrice(item.price), ICON_CHAOS_GOOD, 0.36f + 0.09f * aItems.size()));
        }
    }
    else
    {
        const bool isAim = section == SECTION_AIM;
        for (const SSkill& skill : aAim)
        {
            const SSkill& shown = isAim ? skill : aBody[&skill - aAim];
            const int percent = std::clamp(static_cast<int>(CStats::GetStatValue(shown.stat) / SKILL_MAX * 100.0f + 0.5f), 0, 100);
            SItem item = MakeItem(std::wstring(shown.name) + L"  {ffe28c}" + std::to_wstring(percent) + L"%", GetSkillPrice(shown.stat),
                isAim ? ICON_CHAOS_CAMERA : ICON_PEDS, 0.50f + 0.045f * aItems.size());
            if (percent >= 100)
            {
                item.detail = L"lleno";
                item.isPossible = false;
            }
            aItems.push_back(item);
        }
    }
    return aItems;
}
static_assert(std::size(aAim) == std::size(aBody), "they are shown by the same loop");

static bool PayFor(const std::wstring& name, int price)
{
    if (!CWallet::Pay(price))
    {
        Say("No te alcanza para " + GetPlain(name) + ": te faltan " + GetPlain(CWallet::GetText(price - std::max(CWallet::GetMoney(), 0))));
        CSound::Play(SOUND_WRONG, 0.7f);
        return false;
    }
    CSound::Play(SOUND_COIN);
    return true;
}

static void BuyWeapon(CPlayerPed* pPed, const SWeaponForSale& item)
{
    int weapon = item.weapon;
    int ammo = item.ammo;
    if (weapon == HAND)
    {
        weapon = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot].m_eWeaponType;
        const auto isSame = [&](const SWeaponForSale& other) { return other.weapon == weapon; };
        const auto it = std::find_if(std::begin(aWeapons), std::end(aWeapons), isSame);
        const auto heavy = std::find_if(std::begin(aHeavy), std::end(aHeavy), isSame);
        ammo = it != std::end(aWeapons) ? it->ammo : (heavy != std::end(aHeavy) && weapon == WEAPON_SPAS12 ? heavy->ammo : 0);
        if (weapon == WEAPON_TEC9 || weapon == WEAPON_PISTOL_SILENCED || weapon == WEAPON_SAWNOFF || weapon == WEAPON_COUNTRYRIFLE)
        {
            ammo = weapon == WEAPON_TEC9 ? 250 : 60;
        }
        if (ammo == 0)
        {
            Say("Pon\xC3\xA9" "te en la mano el arma que quer\xC3\xA9s cargar");
            CSound::Play(SOUND_WRONG, 0.7f);
            return;
        }
    }
    if (PayFor(item.name, GetPrice(item.price)) && !GiveWeapon(pPed, weapon, ammo))
    {
        CWallet::Add(GetPrice(item.price));
        Say("Ahora no hay, te devolv\xC3\xAD la plata");
    }
}

static void BuyProtection(CPlayerPed* pPed, int index)
{
    const SProtection& item = aProtection[index];
    if (index == PROTECTION_ARMOUR)
    {
        const uint32_t passed = GetTickCount() - nArmourAt;
        if (pPed->m_fArmour >= 99.0f)
        {
            Say("Ya ten\xC3\xA9s el chaleco lleno");
        }
        else if (nArmourAt != 0 && passed < ARMOUR_PAUSE_MS)
        {
            Say("El pr\xC3\xB3ximo chaleco en " + std::to_string((ARMOUR_PAUSE_MS - passed) / 1000 + 1) + " segundos");
        }
        else if (PayFor(item.name, GetPrice(item.price)))
        {
            nArmourAt = std::max<uint32_t>(GetTickCount(), 1);
            pPed->m_fArmour = 100.0f;
        }
        return;
    }
    if (index == PROTECTION_HEALTH)
    {
        if (pPed->m_fHealth >= pPed->m_fMaxHealth - 1.0f)
        {
            Say("Ya ten\xC3\xA9s la vida llena");
        }
        else if (PayFor(item.name, GetPrice(item.price)))
        {
            pPed->m_fHealth = pPed->m_fMaxHealth;
        }
        return;
    }
    const CWanted* pWanted = FindPlayerWanted(0);
    if (!pWanted || pWanted->m_nWantedLevel == 0)
    {
        Say("No te busca nadie");
    }
    else if (PayFor(item.name, GetPrice(item.price)))
    {
        CChaosActions::SetWanted(0);
        Command<Commands::CLEAR_WANTED_LEVEL>(0);
    }
}

static void BuySkill(const SSkill& skill)
{
    const float now = CStats::GetStatValue(skill.stat);
    if (now >= SKILL_MAX - 0.5f)
    {
        Say("Esa ya la ten\xC3\xA9s al m\xC3\xA1ximo");
        return;
    }
    if (!PayFor(skill.name, GetSkillPrice(skill.stat)))
    {
        return;
    }
    // to the next tenth, not the whole of it at once
    CStats::SetStatValue(skill.stat, std::min((GetTenth(skill.stat) + 1) * SKILL_STEP, SKILL_MAX));
    CStatsSync::NotifyChanged();
    const int percent = static_cast<int>(CStats::GetStatValue(skill.stat) / SKILL_MAX * 100.0f + 0.5f);
    Say(GetPlain(skill.name) + ": " + std::to_string(percent) + "%");
}

void CShop::Buy(int section, int index)
{
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || !CNetwork::m_bAuthenticated || index < 0 || CCutsceneMgr::ms_running)
    {
        return;
    }
    CModLog::Note("tienda: %d %d", section, index);
    switch (section)
    {
        case SECTION_WEAPONS:
            if (index < static_cast<int>(std::size(aWeapons)))
            {
                BuyWeapon(pPed, aWeapons[index]);
            }
            break;
        case SECTION_HEAVY:
            if (index < static_cast<int>(std::size(aHeavy)))
            {
                BuyWeapon(pPed, aHeavy[index]);
            }
            break;
        case SECTION_PROTECTION:
            if (index < static_cast<int>(std::size(aProtection)))
            {
                BuyProtection(pPed, index);
            }
            break;
        case SECTION_AIM:
            if (index < static_cast<int>(std::size(aAim)))
            {
                BuySkill(aAim[index]);
            }
            break;
        case SECTION_BODY:
            if (index < static_cast<int>(std::size(aBody)))
            {
                BuySkill(aBody[index]);
            }
            break;
        default:
            break;
    }
}
