#include "stdafx.h"
#include "CBakery.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CLocalPeds.h"
#include "CModLog.h"
#include "CUnicode.h"
#include "CVenues.h"
#include "CWallet.h"
#include <C3dMarkers.h>
#include <CEntryExitManager.h>

using namespace ChaosTools;

// The doors

static constexpr char DOOR_NAME[] = "FDDONUT";  // of the exit, it is in the files of the game
static constexpr int AREA = 17;

struct SDoor
{
    CVector door;
    float width;  // along x
    float depth;  // along y
    CVector outside;
    float angle;  // where they look at when they leave
};

static const SDoor aDoors[] = {
    {CVector(-2768.45f, 788.81f, 51.78f), 0.9f, 1.8f, CVector(-2765.3f, 788.81f, 51.78f), 270.0f},  // San Fierro, on the hill
    {CVector(1038.12f, -1340.35f, 12.73f), 2.6f, 0.9f, CVector(1038.12f, -1336.9f, 12.73f), 0.0f},  // Los Santos
};

static uintptr_t CEntryExitManager__PostEntryExitsCreation_ptr;

static bool IsThisDoor(const CEntryExit* pEntryExit, bool isInside)
{ return _strnicmp(pEntryExit->m_szName, DOOR_NAME, 8) == 0 && (pEntryExit->m_nArea != 0) == isInside; }

static bool HasDoor(const SDoor& door)
{
    for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
    {
        if (IsThisDoor(pEntryExit, false) && (pEntryExit->m_vecExitPos - door.outside).Magnitude() < 2.0f)
        {
            return true;
        }
    }
    return false;
}

static void AddDoors(bool isLoading)
{
    if (!CEntryExitManager::mp_poolEntryExits || !CVenues::HasFiles())
    {
        return;
    }
    CEntryExit* pInside = nullptr;
    CEntryExit* pLike = nullptr;  // the door of another shop, ours have to be the same
    for (auto pEntryExit : CEntryExitManager::mp_poolEntryExits)
    {
        if (IsThisDoor(pEntryExit, true))
        {
            pInside = pEntryExit;
        }
        else if (!pLike && pEntryExit->m_nArea == 0 && _strnicmp(pEntryExit->m_szName, "FDBURG", 8) == 0)
        {
            pLike = pEntryExit;
        }
    }
    if (!pInside || !pLike)
    {
        return;
    }
    static constexpr int FLAG_LINKED_PAIR = 4;
    for (const SDoor& door : aDoors)
    {
        if (HasDoor(door))
        {
            continue;
        }
        const int index = CEntryExitManager::AddOne(door.door.x, door.door.y, door.door.z, 0.0f, door.width, door.depth, 8, door.outside.x,
            door.outside.y, door.outside.z, door.angle, 0, FLAG_LINKED_PAIR, 0, 0, 24, 2, DOOR_NAME);
        CEntryExit* pNew = index >= 0 ? CEntryExitManager::mp_poolEntryExits->GetAt(index) : nullptr;
        if (!pNew)
        {
            CModLog::Write("La panaderia no tiene lugar para otra puerta");
            return;
        }
        pNew->m_nFlags = pLike->m_nFlags;
        if (!isLoading)  // otherwise the game does it with all of them
        {
            CEntryExitManager::LinkEntryExit(pNew);
        }
        CModLog::Write("Puerta de la panaderia puesta en %.0f, %.0f", door.door.x, door.door.y);
    }
}

static void __cdecl CEntryExitManager__PostEntryExitsCreation_Hook()
{
    AddDoors(true);
    plugin::CallDyn(CEntryExitManager__PostEntryExitsCreation_ptr);
}

// Whoever serves

static constexpr float FLOOR = 999.63f;
static const CVector SELLER(380.86f, -187.9f, FLOOR + 1.0f);
static constexpr float SELLER_HEADING = 1.5708f;  // to the door side, over the counter
static const CVector CUSTOMER(378.2f, -187.9f, FLOOR + 1.0f);
static constexpr float CUSTOMER_HEADING = 270.0f;
static constexpr int MODEL_COOK = 155;  // for whoever hasn't got the skin

static CPed* pSeller = nullptr;

static int FindSellerSkin()
{
    const std::string name = CVenues::GetOption("vendedor");
    for (int i = 0; i < CCustomSkins::GetCount() && !name.empty(); i++)
    {
        if (_stricmp(CUnicode::ConvertUtf16ToUtf8(CCustomSkins::GetName(i)).c_str(), name.c_str()) == 0)
        {
            return i;
        }
    }
    return -1;
}

// What he sells

struct SBakeryMeal
{
    const char* label;
    int price;
    int health;
    int fat;
};

static const SBakeryMeal aMeals[] = {
    {"PANLOW", 2, 20, 10}, {"PANMED", 5, 40, 20}, {"PANHIG", 10, 70, 35}, {"PANHEAL", 10, 40, 0}};  // like in shopping.dat
static constexpr int MEAL_COUNT = static_cast<int>(std::size(aMeals));
static constexpr int MAX_MEALS = 11;  // a day, he throws up with the next one
static constexpr uint32_t DAY_MS = 24 * 60 * 1000;
static constexpr int SOUND_SHOW = 1145;
static constexpr int SOUND_BUY = 1054;
static constexpr int SOUND_NO = 1055;

enum eState
{
    STATE_WAITING,   // for somebody
    STATE_TRAY_IN,   // he takes the first tray
    STATE_POSE,
    STATE_LIFT_IN,
    STATE_LIFT,      // he shows it
    STATE_CHOOSING,
    STATE_RETURN,    // he takes another one
    STATE_BOUGHT,
};

static eState nState = STATE_WAITING;
static uint32_t nStateAt = 0;
static int nMeal = 0;
static int nMenu = -1;
static bool bHasLeft = true;  // the circle, since the last time
static bool bHasBought = false;
static bool bHasNoMoney = false;
static bool bIsOpen = false;
static int nEaten = 0;
static uint32_t nFirstMealAt = 0;
static bool bWasPressed = true;  // the keys which were already down don't count
static bool bNeedsToEat = false;

bool CBakery::IsBuying()
{ return nState != STATE_WAITING; }

static void SetState(eState state)
{
    nState = state;
    nStateAt = GetTickCount();
}

static uint32_t GetStateTime()
{ return GetTickCount() - nStateAt; }

static void PlaySound(int sound)
{ Command<Commands::REPORT_MISSION_AUDIO_EVENT_AT_POSITION>(CUSTOMER.x, CUSTOMER.y, CUSTOMER.z, sound); }

static void DeleteMenu()
{
    if (nMenu >= 0)
    {
        Command<Commands::DELETE_MENU>(nMenu);
        nMenu = -1;
    }
    Command<Commands::CLEAR_HELP>();
}

static void FillColumn(int column, const char* title, const char* item)
{
    static constexpr const char* NOTHING = "DUMMY";
    Command<Commands::SET_MENU_COLUMN>(nMenu, column, title, item, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING, NOTHING,
        NOTHING, NOTHING, NOTHING);
}

// the same as in the other shops
static void ShowMenu(bool isBought)
{
    DeleteMenu();
    if (!isBought)
    {
        Command<Commands::PRINT_HELP_FOREVER>("FOOD_H");
    }
    Command<Commands::CREATE_MENU>("FOODCHO", 29.0f, isBought ? 25.0f : 145.0f, 93.0f, 2, false, true, 1, &nMenu);
    if (nMenu < 0)
    {
        return;
    }
    Command<Commands::SET_MENU_COLUMN_ORIENTATION>(nMenu, 0, 1);
    FillColumn(0, "MEAL", isBought ? "BOUGHT" : aMeals[nMeal].label);
    Command<Commands::SET_MENU_COLUMN_ORIENTATION>(nMenu, 1, 2);
    FillColumn(1, "COST", "DUMMY");
    Command<Commands::SET_MENU_ITEM_WITH_NUMBER>(nMenu, 1, 0, "DOLLAR", aMeals[nMeal].price);
    Command<Commands::SET_MENU_COLUMN_WIDTH>(nMenu, 0, 140);
    Command<Commands::SET_MENU_COLUMN_WIDTH>(nMenu, 1, 46);
}

static void PlaySeller(const char* name, bool isLooped)
{ CLocalPeds::PlayAnim(pSeller, name, "FOOD", isLooped ? 1000.0f : 4.0f, isLooped, !isLooped); }

// it has started and it has ended, or something is wrong and it doesn't start at all
static bool HasPlayed(const char* name)
{ return GetStateTime() > 150 && (CLocalPeds::GetAnimPart(pSeller, name) >= 0.99f || GetStateTime() > 3000); }

static void ShowTray()
{
    static constexpr unsigned int RIGHT_HAND = 24;
    static constexpr unsigned int LEFT_HAND = 34;
    if (nState != STATE_LIFT && nState != STATE_CHOOSING && nState != STATE_BOUGHT)
    {
        return;
    }
    // without asking for the bones again it answers with the middle of his body, and the tray would be inside of him
    RwV3d right{};
    RwV3d left{};
    pSeller->GetBonePosition(right, RIGHT_HAND, true);
    pSeller->GetBonePosition(left, LEFT_HAND, true);
    const CVector middle((right.x + left.x) * 0.5f, (right.y + left.y) * 0.5f, (right.z + left.z) * 0.5f);
    if ((middle - pSeller->GetPosition()).Magnitude() > 1.5f)
    {
        return;
    }
    CMatrix matrix;
    matrix.SetRotateZ(SELLER_HEADING);
    matrix.pos = middle + matrix.up * 0.10f + CVector(0.0f, 0.0f, 0.03f);
    CVenues::ShowTray(nMeal + 1, matrix);
}

static void Begin(CPlayerPed* pPlayer)
{
    const int handle = CPools::GetPedRef(pPlayer);
    Command<Commands::SET_PLAYER_CONTROL>(0, false);
    Command<Commands::SET_MINIGAME_IN_PROGRESS>(true);
    Command<Commands::CLEAR_CHAR_TASKS_IMMEDIATELY>(handle);
    Command<Commands::SET_CURRENT_CHAR_WEAPON>(handle, 0);
    pPlayer->SetPosn(CUSTOMER);
    Command<Commands::SET_CHAR_HEADING>(handle, CUSTOMER_HEADING);
    Command<Commands::SET_FIXED_CAMERA_POSITION>(SELLER.x - 2.05f, SELLER.y, FLOOR + 1.48f, 0.0f, 0.0f, 0.0f);
    Command<Commands::POINT_CAMERA_AT_POINT>(SELLER.x - 1.05f, SELLER.y + 0.05f, FLOOR + 1.436f, 2);
    nMeal = 0;
    bHasBought = bHasNoMoney = false;
    bWasPressed = true;
    bHasLeft = false;
    PlaySeller("SHP_TRAY_IN", false);
    SetState(STATE_TRAY_IN);
}

static void End()
{
    if (nState == STATE_WAITING)
    {
        return;
    }
    DeleteMenu();
    Command<Commands::CLEAR_THIS_PRINT>("SHOPNO");
    Command<Commands::CLEAR_THIS_PRINT>("FOOD1");
    Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
    Command<Commands::SET_MINIGAME_IN_PROGRESS>(false);
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    if (CLocalPeds::IsOurs(pSeller))
    {
        PlaySeller("SHP_TRAY_LIFT_OUT", false);
    }
    bNeedsToEat = bHasBought;
    SetState(STATE_WAITING);
}

static void Show(eState state)
{
    PlaySound(SOUND_SHOW);
    PlaySeller("SHP_TRAY_LIFT", false);
    SetState(state);
}

static void Vomit(CPlayerPed* pPlayer)
{
    bHasBought = false;
    End();
    const int handle = CPools::GetPedRef(pPlayer);
    Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(handle, "EAT_VOMIT_P", "FOOD", 4.0f, false, false, false, false, -1);
    pPlayer->m_fHealth = std::max(std::min(pPlayer->m_fHealth, 10.0f), pPlayer->m_fHealth - 10.0f);
}

static void Buy(CPlayerPed* pPlayer)
{
    const SBakeryMeal& meal = aMeals[nMeal];
    if (nEaten >= MAX_MEALS)
    {
        PlaySound(SOUND_NO);
        Command<Commands::PRINT_NOW>("FOOD1", 5000, 1);
        Vomit(pPlayer);
        return;
    }
    if (!CWallet::Pay(meal.price))
    {
        if (!bHasNoMoney)
        {
            PlaySound(SOUND_NO);
            Command<Commands::PRINT_NOW>("SHOPNO", 5000, 1);
        }
        bHasNoMoney = true;
        return;
    }
    if (nEaten++ == 0)
    {
        nFirstMealAt = GetTickCount();
    }
    bHasBought = true;
    PlaySound(SOUND_BUY);
    pPlayer->m_fHealth = std::min(pPlayer->m_fHealth + meal.health, pPlayer->m_fMaxHealth);
    if (meal.fat > 0)
    {
        CStats::IncrementStat(STAT_FAT, static_cast<float>(meal.fat));
    }
    ShowMenu(true);
    SetState(STATE_BOUGHT);
}

static void ReadKeys(CPlayerPed* pPlayer)
{
    const CControllerState& state = CPad::GetPad(0)->NewState;
    const bool isLeft = state.LeftStickX < -100 || state.DPadLeft != 0;
    const bool isRight = state.LeftStickX > 100 || state.DPadRight != 0;
    const bool isYes = state.ButtonCross != 0;
    const bool isNo = state.ButtonTriangle != 0;
    const bool isPressed = isLeft || isRight || isYes || isNo;
    if (!isPressed || bWasPressed)
    {
        bWasPressed = isPressed;
        return;
    }
    bWasPressed = true;
    if (isNo)
    {
        End();
    }
    else if (isYes)
    {
        Buy(pPlayer);
    }
    else
    {
        nMeal = (nMeal + (isRight ? 1 : MEAL_COUNT - 1)) % MEAL_COUNT;
        bHasNoMoney = false;
        DeleteMenu();
        PlaySeller("SHP_TRAY_RETURN", false);
        SetState(STATE_RETURN);
    }
}

static void ProcessBuying(CPlayerPed* pPlayer)
{
    switch (nState)
    {
    case STATE_TRAY_IN:
        if (HasPlayed("SHP_TRAY_IN"))
        {
            PlaySeller("SHP_TRAY_POSE", false);
            SetState(STATE_POSE);
        }
        break;
    case STATE_POSE:
        if (HasPlayed("SHP_TRAY_POSE"))
        {
            PlaySeller("SHP_TRAY_LIFT_IN", false);
            SetState(STATE_LIFT_IN);
        }
        break;
    case STATE_LIFT_IN:
        if (HasPlayed("SHP_TRAY_LIFT_IN"))
        {
            Show(STATE_LIFT);
        }
        break;
    case STATE_RETURN:
        if (HasPlayed("SHP_TRAY_RETURN"))
        {
            Show(STATE_LIFT);
        }
        break;
    case STATE_LIFT:
        if (HasPlayed("SHP_TRAY_LIFT"))
        {
            PlaySeller("SHP_TRAY_LIFT_LOOP", true);
            ShowMenu(false);
            SetState(STATE_CHOOSING);
        }
        break;
    case STATE_CHOOSING:
        ReadKeys(pPlayer);
        break;
    case STATE_BOUGHT:
        if (GetStateTime() > 1000)
        {
            ShowMenu(false);
            bWasPressed = true;
            SetState(STATE_CHOOSING);
        }
        break;
    default:
        break;
    }
}

// the red one of the other shops
static void ShowCircle()
{
    static constexpr int ID = 0x50414E;
    static constexpr float SIZE = 0.7f;
    CTheScripts::HighlightImportantArea(ID, CUSTOMER.x - SIZE, CUSTOMER.y - SIZE, CUSTOMER.x + SIZE, CUSTOMER.y + SIZE, FLOOR + 0.03f);
    // the game has already chosen which ones it draws in this frame: the ones of the scripts, and it throws the others away
    for (int i = 0; i < 32; i++)
    {
        C3dMarker& marker = C3dMarkers::m_aMarkerArray[i];
        if (marker.m_nIdentifier == ID && marker.m_bIsUsed)
        {
            marker.m_bMustBeRenderedThisFrame = true;
        }
    }
}

static void Open()
{
    if (!CLocalPeds::IsOurs(pSeller))
    {
        pSeller = nullptr;
        static uint32_t nTriedAt = 0;
        if (GetTickCount() - nTriedAt < 1000)
        {
            return;
        }
        nTriedAt = GetTickCount();
        pSeller = CLocalPeds::Create(MODEL_COOK, FindSellerSkin(), SELLER, SELLER_HEADING, AREA);
    }
    if (!Command<Commands::HAS_ANIMATION_LOADED>("FOOD"))
    {
        Command<Commands::REQUEST_ANIMATION>("FOOD");
    }
    bIsOpen = pSeller != nullptr;
}

static void Close()
{
    End();
    if (pSeller)
    {
        CLocalPeds::Destroy(pSeller);
        Command<Commands::REMOVE_ANIMATION>("FOOD");
    }
    bIsOpen = false;
}

void CBakery::Reset()
{
    pSeller = nullptr;
    nMenu = -1;
    nState = STATE_WAITING;
    bIsOpen = false;
    nEaten = 0;
}

void CBakery::Process()
{
    static uint32_t nLookedAt = 0;
    if (GetTickCount() - nLookedAt > 5000)
    {
        nLookedAt = GetTickCount();
        AddDoors(false);
    }
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !CVenues::IsIn(AREA))
    {
        if (bIsOpen || pSeller)
        {
            Close();
        }
        return;
    }
    if (pPlayer->m_nAreaCode != AREA)  // he is going out, and the shop can still be seen
    {
        End();
        return;
    }
    Open();
    if (!bIsOpen || !Command<Commands::HAS_ANIMATION_LOADED>("FOOD"))
    {
        return;
    }
    if (nEaten > 0 && GetTickCount() - nFirstMealAt > DAY_MS)
    {
        nEaten = 0;
    }
    if (nState != STATE_WAITING && !pPlayer->IsAlive())
    {
        End();
        return;
    }
    if (nState != STATE_WAITING)
    {
        ProcessBuying(pPlayer);
        ShowTray();
        return;
    }

    if (bNeedsToEat && GetStateTime() > 300)
    {
        bNeedsToEat = false;
        Command<Commands::TASK_PLAY_ANIM>(CPools::GetPedRef(pPlayer), "EAT_BURGER", "FOOD", 4.0f, false, false, false, false, -1);
    }
    const float distance = (CVector(CUSTOMER.x, CUSTOMER.y, pPlayer->GetPosition().z) - pPlayer->GetPosition()).Magnitude();
    if (distance > 1.6f)
    {
        bHasLeft = true;
    }
    if (!Command<Commands::CAN_PLAYER_START_MISSION>(0))
    {
        return;
    }
    ShowCircle();
    if (bHasLeft && distance < 0.7f && std::abs(pPlayer->m_vecMoveSpeed.x) + std::abs(pPlayer->m_vecMoveSpeed.y) < 0.02f)
    {
        Begin(pPlayer);
    }
}

void CBakery::Init()
{
    CEntryExitManager__PostEntryExitsCreation_ptr = injector::GetBranchDestination(0x5BA1B7).as_int();
    patch::RedirectCall(0x5BA1B7, CEntryExitManager__PostEntryExitsCreation_Hook);
}
