#include "stdafx.h"
#include "CMenuPages.h"
#include "CChaosPranks.h"
#include "CChaosTools.h"
#include "CMenuIcons.h"
#include "CShop.h"
#include "CTeleport.h"
#include "CWallet.h"

static constexpr float BACK_HUE = 0.6f;
static constexpr float DONE_HUE = 0.38f;
static constexpr size_t MAX_PEOPLE = 8;

static playerid_t victim{};

static void Add(CMenuPages::SContent& content, int key, const std::wstring& name, int icon, float hue, const std::wstring& detail = L"", bool isOff = false)
{
    CMenuPages::SRow row;
    row.key = key;
    row.name = name;
    row.detail = detail;
    row.icon = icon;
    row.hue = hue;
    row.isOff = isOff;
    content.aRows.push_back(row);
}

static void AddPeople(CMenuPages::SContent& content)
{
    const std::vector<playerid_t> aIds = CTeleport::GetOthers();
    for (size_t i = 0; i < aIds.size() && i < MAX_PEOPLE; i++)
    {
        CPlayerPed* pPed = ChaosTools::FindPed(aIds[i]);
        CPlayerPed* pMine = ChaosTools::GetPlayer();
        std::wstring detail;
        if (pPed && pMine)
        {
            detail = std::to_wstring(static_cast<int>(ChaosTools::GetDistance(pPed->GetPosition(), pMine->GetPosition()))) + L" m";
        }
        Add(content, static_cast<int>(i) + 1, ChaosTools::GetName(aIds[i]), ICON_PEDS, 0.08f + 0.11f * i, detail);
    }
    if (aIds.empty())
    {
        Add(content, -1, L"No hay nadie m\u00E1s", ICON_UNKNOWN, 0.6f);
    }
}

static int GetSection(int page)
{
    switch (page)
    {
        case CMenuPages::PAGE_WEAPONS:
            return CShop::SECTION_WEAPONS;
        case CMenuPages::PAGE_HEAVY:
            return CShop::SECTION_HEAVY;
        case CMenuPages::PAGE_PROTECTION:
            return CShop::SECTION_PROTECTION;
        case CMenuPages::PAGE_AIM:
            return CShop::SECTION_AIM;
        default:
            return CShop::SECTION_BODY;
    }
}

CMenuPages::SContent CMenuPages::Get(int page)
{
    SContent content;
    const std::wstring money = L"Ten\u00E9s " + CWallet::GetText(CWallet::GetMoney());
    switch (page)
    {
        case PAGE_TELEPORT:
            content.title = L"TELETRANSPORTE";
            content.icon = ICON_CHAOS_PLACE;
            content.hue = 0.55f;
            Add(content, 1, L"Ir con un amigo", ICON_TOGETHER, 0.55f);
            Add(content, 2, L"A la marca del mapa", ICON_CHAOS_PLACE, 0.12f);
            Add(content, 3, L"A Grove Street", ICON_CJ, 0.36f);
            if (CLocalPlayer::m_bIsHost)
            {
                Add(content, 4, L"Traer a uno", ICON_PEDS, 0.78f);
                Add(content, 5, L"Traer a todos", ICON_CHAOS_RANDOM, 0.92f);
            }
            break;
        case PAGE_GO:
        case PAGE_BRING:
        case PAGE_PRANK_WHO:
            content.title = page == PAGE_GO ? L"IR CON..." : (page == PAGE_BRING ? L"TRAER A..." : L"\u00BFA QUI\u00C9N?");
            content.icon = page == PAGE_PRANK_WHO ? ICON_CHAOS_DEADLY : ICON_PEDS;
            content.hue = page == PAGE_PRANK_WHO ? 0.92f : 0.55f;
            AddPeople(content);
            break;
        case PAGE_SHOP:
            content.title = L"TIENDA";
            content.icon = ICON_CHAOS_GOOD;
            content.hue = 0.36f;
            content.footer = money;
            Add(content, 1, L"Armas", ICON_CHAOS_DEADLY, 0.02f);
            Add(content, 2, L"M\u00E1s armas", ICON_CHAOS_DEADLY, 0.09f);
            Add(content, 3, L"Protecci\u00F3n", ICON_CHAOS_GOOD, 0.38f);
            Add(content, 4, L"Punter\u00EDa", ICON_CHAOS_CAMERA, 0.55f);
            Add(content, 5, L"Cuerpo y manejo", ICON_PEDS, 0.68f);
            Add(content, 6, L"Maldades", ICON_CHAOS_CALL, 0.92f);
            break;
        case PAGE_PRANKS:
            content.title = L"PARA " + ChaosTools::GetName(victim);
            content.icon = ICON_CHAOS_DEADLY;
            content.hue = 0.92f;
            content.footer = money;
            for (int i = 0; i < ChaosShared::PRANK_COUNT; i++)
            {
                const CChaosPranks::SPrank& prank = CChaosPranks::Get(i);
                Add(content, i + 1, prank.name, prank.icon, prank.hue, CWallet::GetText(prank.price), CWallet::GetMoney() < prank.price);
            }
            break;
        default:
        {
            static const wchar_t* aTitles[CShop::SECTION_COUNT] = {L"ARMAS", L"M\u00C1S ARMAS", L"PROTECCI\u00D3N", L"PUNTER\u00CDA", L"CUERPO Y MANEJO"};
            const int section = GetSection(page);
            content.title = aTitles[section];
            content.icon = section <= CShop::SECTION_HEAVY ? ICON_CHAOS_DEADLY : (section == CShop::SECTION_PROTECTION ? ICON_CHAOS_GOOD : ICON_CHAOS_CAMERA);
            content.hue = section <= CShop::SECTION_HEAVY ? 0.02f : (section == CShop::SECTION_PROTECTION ? 0.38f : 0.58f);
            content.footer = section >= CShop::SECTION_AIM ? money + L". Cada compra sube un 10%" : money;
            int key = 1;
            for (const CShop::SItem& item : CShop::GetItems(section))
            {
                Add(content, key++, item.name, item.icon, item.hue, item.detail, !item.isPossible);
            }
            break;
        }
    }
    Add(content, 9, L"Volver", ICON_BACK, BACK_HUE);
    Add(content, 0, L"Listo", ICON_DONE, DONE_HUE);
    return content;
}

static bool GetPerson(int number, playerid_t& playerid)
{
    const std::vector<playerid_t> aIds = CTeleport::GetOthers();
    if (number < 1 || number > static_cast<int>(std::min(aIds.size(), MAX_PEOPLE)))
    {
        return false;
    }
    playerid = aIds[number - 1];
    return true;
}

int CMenuPages::Choose(int page, int number)
{
    if (number == 0)
    {
        return CLOSE;
    }
    if (number == 9)
    {
        switch (page)
        {
            case PAGE_TELEPORT:
            case PAGE_SHOP:
                return ROOT;
            case PAGE_GO:
            case PAGE_BRING:
                return PAGE_TELEPORT;
            case PAGE_PRANKS:
                return PAGE_PRANK_WHO;
            default:
                return PAGE_SHOP;
        }
    }
    playerid_t playerid{};
    switch (page)
    {
        case PAGE_TELEPORT:
            switch (number)
            {
                case 1:
                    return PAGE_GO;
                case 2:
                    CTeleport::GoToMark();
                    return CLOSE;
                case 3:
                    CTeleport::GoHome();
                    return CLOSE;
                case 4:
                    return CLocalPlayer::m_bIsHost ? static_cast<int>(PAGE_BRING) : STAY;
                case 5:
                    if (!CLocalPlayer::m_bIsHost)
                    {
                        return STAY;
                    }
                    CTeleport::BringEverybody();
                    return CLOSE;
                default:
                    return STAY;
            }
        case PAGE_GO:
            if (GetPerson(number, playerid))
            {
                CTeleport::GoTo(playerid);
                return CLOSE;
            }
            return STAY;
        case PAGE_BRING:
            if (GetPerson(number, playerid))
            {
                CTeleport::Bring(playerid);
                return CLOSE;
            }
            return STAY;
        case PAGE_SHOP:
        {
            static constexpr int aPages[] = {PAGE_WEAPONS, PAGE_HEAVY, PAGE_PROTECTION, PAGE_AIM, PAGE_BODY, PAGE_PRANK_WHO};
            return number <= static_cast<int>(std::size(aPages)) ? aPages[number - 1] : STAY;
        }
        case PAGE_PRANK_WHO:
            if (GetPerson(number, playerid))
            {
                victim = playerid;
                return PAGE_PRANKS;
            }
            return STAY;
        case PAGE_PRANKS:
            if (number <= ChaosShared::PRANK_COUNT && CChaosPranks::Buy(number - 1, victim))
            {
                return CLOSE;
            }
            return STAY;
        default:
            CShop::Buy(GetSection(page), number - 1);
            return STAY;  // he may want something else
    }
}
