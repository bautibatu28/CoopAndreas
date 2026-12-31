#include "stdafx.h"
#include "CChaosCall.h"
#include "C3dShapes.h"
#include "CChaosActions.h"
#include "CChaosCrew.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosPhone.h"
#include "CChaosPranks.h"
#include "CChaosStrike.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "CWallet.h"
#include "UI/CShapes.h"
#include <map>

using namespace ChaosTools;
using Shapes::FromHue;

enum eCall
{
    CALL_RACCA,
    CALL_JOKE,
    CALL_PIZARRA,
    CALL_HELPER,
    CALL_BANK,
    CALL_PRIZE,
    CALL_PIZZA,
    CALL_MOTHER,
    CALL_ARMY,
    CALL_DEBT,
    CALL_GIRLS,
    CALL_FAN,
    CALL_SURVEY,
    CALL_HOLD,
    CALL_DRIVER,
    CALL_PACKAGE,
    CALL_GARAGE,
    CALL_ALIEN,
};

enum ePhase
{
    PHASE_NONE,
    PHASE_RINGING,
    PHASE_TALKING,
    PHASE_ASKING,
    PHASE_RAID,
    PHASE_HOLDING,   // the music of the waiting line
    PHASE_RIDING,    // in the taxi
    PHASE_CARRYING,  // the package
};

struct SPlane
{
    int vehicle = 0;  // handle
    CVector direction;
    float speed = 0.0f;
    uint32_t createdAt = 0;
};

struct SBomb
{
    CVector position;
    uint32_t fallsAt = 0;
};

static constexpr uint32_t RING_MS = 18000;
static constexpr uint32_t ASK_MS = 15000;
static constexpr uint32_t RAID_MS = 26000;
static constexpr int PRICE = 1000;
static constexpr int DEBT = 3000;
static constexpr int DOORS = 3;
static constexpr uint32_t HOLD_MS = 25000;
static constexpr int HOLD_PRIZE = 6000;
static constexpr uint32_t RIDE_MS = 24000;
static constexpr int RIDE_PRICE = 400;
static constexpr uint32_t CARRY_MS = 60000;
static constexpr int CARRY_PRIZE = 8000;

static ePhase nPhase = PHASE_NONE;
static int nCall = CALL_JOKE;
static uint32_t nPhaseAt = 0;  // GetTickCount
static uint32_t nLastRingAt = 0;
static int nClip = 0;
static float fTalkTime = 0.0f;
static float fTalkLength = 0.0f;
static std::vector<SPlane> aPlanes;
static std::vector<SBomb> aBombs;
static uint32_t nNextPlaneAt = 0;
static uint32_t nNextBombAt = 0;
static int nDelivered = 0;
static std::wstring sResult;
static uint32_t nResultUntil = 0;
static uint32_t nAnswerAt = 0;  // by itself, 0 - it waits for the player
static int nTaxi = 0;           // handle
static CVector vecGoal;         // of the package
static uint32_t nTickedAt = 0;
static int nGarageModel = 0;    // the last vehicle that he has driven
static int nGaragePrimary = 0;
static int nGarageSecondary = 0;

static uint32_t GetPhaseTime()
{ return GetTickCount() - nPhaseAt; }

static void SetPhase(ePhase phase)
{
    nPhase = phase;
    nPhaseAt = GetTickCount();
}

static void SayResult(const std::wstring& text)
{
    sResult = text;
    nResultUntil = GetTickCount() + 3500;
}

static eChaosFile GetFile()
{ return static_cast<eChaosFile>(nCall < CALL_GIRLS ? FILE_CALL_RACCA + nCall : FILE_CALL_GIRLS + (nCall - CALL_GIRLS)); }

// Who calls can be changed together with the voice, in the same file as the subtitles. Without it - `usual`
static std::wstring GetWords(const char* key, const std::wstring& usual, int money)
{
    static const std::wstring MONEY = L"{plata}";
    std::wstring text = CChaosFiles::GetWords(GetFile(), key);
    if (text.empty())
    {
        text = usual;
    }
    const size_t place = text.find(MONEY);
    return place == std::wstring::npos ? text : text.replace(place, MONEY.size(), L"$" + std::to_wstring(money));
}

// what they say if somebody doesn't have the files
static const std::vector<SSubtitle>& GetSubtitles()
{
    static const std::map<int, std::vector<SSubtitle>> aDefault = {
        {CALL_BANK, {{0.0f, 5.0f, L"Hola, lo llamo del banco. D\u00EDgame el c\u00F3digo que le lleg\u00F3 reci\u00E9n"}}},
        {CALL_PRIZE, {{0.0f, 4.0f, L"\u00A1Felicitaciones, sali\u00F3 sorteado! Elija una puerta"}}},
        {CALL_PIZZA, {{0.0f, 4.0f, L"Ac\u00E1 est\u00E1 su pedido: treinta pizzas. Ah\u00ED se las tiro"}}},
        {CALL_MOTHER, {{0.0f, 4.0f, L"\u00BFComiste? \u00BFEst\u00E1s abrigado? \u00A1Volv\u00E9 ya mismo a casa!"}}},
        {CALL_ARMY, {{0.0f, 4.0f, L"\u00C1guila uno a base. Objetivo a la vista. Fuego a discreci\u00F3n"}}},
        {CALL_DEBT, {{0.0f, 4.0f, L"Hola, \u00BFhablo con Rub\u00E9n? Rub\u00E9n me debe plata"}}},
        {CALL_GIRLS, {{0.0f, 5.0f, L"Las chicas van para all\u00E1, y van todas enojadas. Empez\u00E1 a correr"}}},
        {CALL_FAN, {{0.0f, 5.0f, L"Habla el fan n\u00FAmero uno. \u00BFLa banc\u00E1s, s\u00ED o no?"}}},
        {CALL_SURVEY, {{0.0f, 5.0f, L"Es por una encuesta: del uno al tres, \u00BFqu\u00E9 tan feliz est\u00E1 con su vida?"}}},
        {CALL_HOLD, {{0.0f, 4.0f, L"Su llamada es muy importante. Si aguanta sin cortar, lo vamos a compensar"}}},
        {CALL_DRIVER, {{0.0f, 4.0f, L"Soy el rem\u00EDs, estoy en la puerta. Agarrate fuerte, que no tengo frenos"}}},
        {CALL_PACKAGE, {{0.0f, 4.0f, L"Llev\u00E1 el paquete a la marca del mapa. Ten\u00E9s un minuto"}}},
        {CALL_GARAGE, {{0.0f, 4.0f, L"Su auto ya est\u00E1 listo. Ah\u00ED se lo mando"}}},
        {CALL_ALIEN, {{0.0f, 5.0f, L"zn\u00F6rk glaaxi b\u00FCp b\u00FCp... HUMANO... grbl mm\u00F1ak"}}},
    };
    const std::vector<SSubtitle>& aSubtitles = CChaosFiles::GetSubtitles(GetFile());
    const auto it = aDefault.find(nCall);
    return aSubtitles.empty() && it != aDefault.end() ? it->second : aSubtitles;
}

static void HangUp()
{
    CSound::StopClip(nClip);
    nClip = 0;
    CSound::Play(SOUND_HANG_UP);
    SetPhase(PHASE_NONE);
}

// What there is after each call

static void GiveHelp(int wanted = -1)
{
    static constexpr int aVehicles[] = {411, 541, 451, 415, 506, 429, 480, 560, 522};
    static constexpr int aWeapons[][2] = {{WEAPON_MINIGUN, 1000}, {WEAPON_RLAUNCHER, 25}, {WEAPON_RLAUNCHER_HS, 25},
        {WEAPON_M4, 800}, {WEAPON_SPAS12, 200}};

    CPlayerPed* pPed = GetPlayer();
    if (!pPed)
    {
        return;
    }
    int help = wanted >= 0 ? wanted : rand() % 4;
    const bool canHaveVehicle = IsOutside(pPed) && CGame::currArea == 0 && !IsInVehicle(pPed) && !IsSwimming(pPed) &&
                                CanCreateVehicle();
    if (help == 0 && canHaveVehicle)
    {
        const int model = aVehicles[rand() % std::size(aVehicles)];
        if (LoadModel(model))
        {
            CCheat::VehicleCheat(model);
            SayResult(L"{9aff9a}\u00A1Un auto de regalo!");
            CSound::Play(SOUND_GOOD);
            return;
        }
    }
    if (help == 1)
    {
        const auto& weapon = aWeapons[rand() % std::size(aWeapons)];
        if (GiveWeapon(pPed, weapon[0], weapon[1]))
        {
            SayResult(L"{9aff9a}\u00A1Un arma de regalo!");
            CSound::Play(SOUND_GOOD);
            return;
        }
    }
    if (help == 2)
    {
        pPed->m_fHealth = std::max(pPed->m_fHealth, pPed->m_fMaxHealth);
        pPed->m_fArmour = 100.0f;
        SayResult(L"{9aff9a}\u00A1Vida y chaleco llenos!");
        CSound::Play(SOUND_GOOD);
        return;
    }
    const int money = (10 + rand() % 21) * 1000;
    CWorld::Players[0].m_nMoney += money;
    SayResult(L"{9aff9a}+$" + std::to_wstring(money));
    CSound::Play(SOUND_COIN);
}

static void AnswerPayment(bool isPaying)
{
    int& money = CWorld::Players[0].m_nMoney;
    SetPhase(PHASE_NONE);
    if (isPaying && money >= PRICE)
    {
        money -= PRICE;
        SayResult(L"{ffc850}Pagaste $" + std::to_wstring(PRICE));
        CSound::Play(SOUND_COIN);
        return;
    }
    if (isPaying)
    {
        SayResult(L"{ff5050}No te alcanza");
    }
    CSound::Play(SOUND_WRONG);
    CChaosActions::SetWanted(6);
}

static std::wstring GetMoneyText(int money)
{ return (money < 0 ? L"-$" : L"+$") + std::to_wstring(abs(money)); }

// a part of what he has, but not less than something
static int GetShare(int percent, int minimum)
{
    const int money = std::max(CWorld::Players[0].m_nMoney, 0);
    return std::max(static_cast<int>(static_cast<int64_t>(money) * percent / 100), std::min(minimum, money));
}

static void AnswerBank(bool isGivingCode)
{
    // sometimes it is the bank
    const bool isReal = rand() % 4 == 0;
    int change = 0;
    std::wstring text;
    if (isGivingCode)
    {
        change = isReal ? GetShare(10, 0) + 5000 : -GetShare(25, 1500);
        text = isReal ? L"{9aff9a}Era el banco de verdad: " : L"{ff5050}\u00A1Era una estafa! ";
    }
    else
    {
        change = isReal ? -GetShare(10, 1000) : 2000;
        text = isReal ? L"{ff5050}Era el banco de verdad: " : L"{9aff9a}\u00A1Zafaste, era una estafa! ";
    }
    CWorld::Players[0].m_nMoney += change;
    SayResult(text + GetMoneyText(change));
    CSound::Play(change < 0 ? SOUND_WRONG : SOUND_COIN);
}

static void OpenDoor(int door)
{
    // what is behind each one is decided now, he couldn't have known it
    const int behind = (door + rand()) % DOORS;
    CPlayerPed* pPed = GetPlayer();
    if (behind == 0)
    {
        const int money = (15 + rand() % 26) * 1000;
        CWorld::Players[0].m_nMoney += money;
        SayResult(L"{9aff9a}Plata: " + GetMoneyText(money));
        CSound::Play(SOUND_COIN);
        return;
    }
    if (behind == 1 || !CChaosStrike::CanHit(pPed) || CGame::currArea != 0)
    {
        GiveHelp(rand() % 2);
        return;
    }
    static constexpr int aModels[] = {409, 420, 423, 457, 483, 588};
    SayResult(L"{ff5050}\u00A1Era una bomba! \u00A1CORR\u00C9!");
    CSound::Play(SOUND_WRONG);
    CChaosStrike::DropVehicle(aModels[rand() % std::size(aModels)], CChaosStrike::Aim(pPed, 0.0f, 2.0f), true);
    for (int i = 0; i < 3; i++)
    {
        CChaosStrike::DropRocket(CChaosStrike::Aim(pPed, 4.0f, 11.0f));
    }
}

static void GoHome()
{
    static constexpr int FARE = 500;
    CPlayerPed* pPed = GetPlayer();
    if (!pPed)
    {
        return;
    }
    static const CVector HOME(2492.5f, -1667.5f, 13.4f);  // Grove Street
    if (IsOutside(pPed) && CGame::currArea == 0)
    {
        CVector place = HOME;
        place.x += 1.4f * (CNetworkPlayerManager::m_localPlayerId.value() % 4);
        Command<Commands::LOAD_SCENE>(place.x, place.y, place.z);
        Teleport(pPed, place);
        ProtectFromFall(4000);
    }
    pPed->m_fHealth = std::max(pPed->m_fHealth, pPed->m_fMaxHealth);
    CWorld::Players[0].m_nMoney += FARE;
    SayResult(L"{9aff9a}" + GetWords("final", L"Te dio de comer y {plata} para el bondi", FARE));
    CSound::Play(SOUND_GOOD);
}

// the ones from around the corner
static void SendThugs()
{
    static constexpr size_t MAX_THUGS = 7;
    static constexpr int aWeapons[] = {WEAPON_BASEBALLBAT, WEAPON_BASEBALLBAT, WEAPON_KATANA, WEAPON_PISTOL};

    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !CChaosStrike::CanHit(pPlayer))
    {
        return;
    }
    size_t count = 0;
    for (CPed* pPed : GetOwnPeds(120.0f))
    {
        if (count >= MAX_THUGS || !IsOutside(pPed))
        {
            continue;
        }
        const float angle = 6.28f * count / MAX_THUGS;
        CVector place = pPlayer->GetPosition();
        place.x += cosf(angle) * 11.0f;
        place.y += sinf(angle) * 11.0f;
        const CVector ground = GetGround(place);
        if (fabsf(ground.z - pPlayer->GetPosition().z) > 5.0f || !GiveWeapon(pPed, aWeapons[count % std::size(aWeapons)], 120))
        {
            continue;
        }
        pPed->Teleport(CVector(ground.x, ground.y, ground.z + 1.0f), false);
        pPed->UpdateRwMatrix();
        pPed->m_nWeaponAccuracy = 30;
        MakeFearless(pPed);
        Command<Commands::TASK_KILL_CHAR_ON_FOOT>(CPools::GetPedRef(pPed), CPools::GetPedRef(pPlayer));
        count++;
    }
    if (count < 3 && CGame::currArea == 0)
    {
        CChaosStrike::DropVehicle(405, CChaosStrike::Aim(pPlayer, 1.0f, 5.0f), true);
    }
}

static void AnswerDebt(bool isPaying)
{
    int& money = CWorld::Players[0].m_nMoney;
    if (isPaying)
    {
        const int paid = std::min(std::max(money, 0), DEBT);
        money -= paid;
        SayResult(L"{ffc850}" + GetWords("si", L"Pagaste la deuda de Rub\u00E9n: -{plata}", paid));
        CSound::Play(SOUND_COIN);
        return;
    }
    SayResult(L"{ff5050}" + GetWords("no", L"No te crey\u00F3: te mand\u00F3 a los muchachos", 0));
    CSound::Play(SOUND_WRONG);
    SendThugs();
}

static void AnswerSurvey(int answer)
{
    CPlayerPed* pPed = GetPlayer();
    if (answer == 0)
    {
        static constexpr int GIFT = 3000;
        if (pPed)
        {
            pPed->m_fHealth = std::max(pPed->m_fHealth, pPed->m_fMaxHealth);
        }
        CWallet::Add(GIFT);
        SayResult(L"{9aff9a}Tom\u00E1, para que te alegres: +" + CWallet::GetText(GIFT));
        CSound::Play(SOUND_COIN);
        return;
    }
    if (answer == 1)
    {
        GiveHelp(1);
        return;
    }
    SayResult(L"{ff5050}\u00BFAh, s\u00ED? A ver cu\u00E1nto te dura");
    CSound::Play(SOUND_WRONG);
    CChaosActions::SetWanted(4);
}

static void AnswerFan(bool isFriend)
{
    if (!CChaosCrew::SendFan(isFriend))
    {
        SayResult(L"{ffc850}No te encontr\u00F3");
        return;
    }
    SayResult((isFriend ? L"{9aff9a}" : L"{ff5050}") + GetWords(isFriend ? "si" : "no",
        isFriend ? L"\u00A1Bien! Ahora te sigue a todos lados" : L"Respuesta equivocada: te viene a buscar", 0));
    CSound::Play(isFriend ? SOUND_GOOD : SOUND_WRONG);
}

// `answer`: 0 - no, 1 - yes, or the door
static void AnswerQuestion(int answer)
{
    if (nCall == CALL_PIZARRA)
    {
        AnswerPayment(answer != 0);
        return;
    }
    SetPhase(PHASE_NONE);
    switch (nCall)
    {
        case CALL_BANK:
            AnswerBank(answer != 0);
            break;
        case CALL_PRIZE:
            OpenDoor(answer);
            break;
        case CALL_DEBT:
            AnswerDebt(answer != 0);
            break;
        case CALL_FAN:
            AnswerFan(answer != 0);
            break;
        case CALL_SURVEY:
            AnswerSurvey(answer);
            break;
        default:
            break;
    }
}

static void SetDirection(CVehicle* pVehicle, const CVector& front)
{
    const float length = std::max(sqrtf(front.x * front.x + front.y * front.y), 0.01f);
    const CVector right(front.y / length, -front.x / length, 0.0f);
    CMatrix& matrix = *pVehicle->m_matrix;
    matrix.right = right;
    matrix.up = front;
    matrix.at = CVector(right.y * front.z - right.z * front.y, right.z * front.x - right.x * front.z,
        right.x * front.y - right.y * front.x);
}

static void SendPlane(CPlayerPed* pPed)
{
    // Shamal, Beagle, Dodo, Nevada, Rustler, AT-400
    static constexpr int aModels[] = {519, 511, 593, 553, 476, 577};

    const float angle = GetRandom(0.0f, 6.28f);
    CVector target = pPed->GetPosition();
    const float miss = GetRandom(3.0f, 20.0f);
    const float missAngle = GetRandom(0.0f, 6.28f);
    target.x += cosf(missAngle) * miss;
    target.y += sinf(missAngle) * miss;
    const CVector from(target.x + cosf(angle) * 125.0f, target.y + sinf(angle) * 125.0f, target.z + 95.0f);

    CVector direction(target.x - from.x, target.y - from.y, target.z - from.z);
    const float length = direction.Magnitude();
    direction = CVector(direction.x / length, direction.y / length, direction.z / length);

    CVehicle* pVehicle = CreateVehicle(aModels[rand() % std::size(aModels)], from, 0.0f);
    if (!pVehicle)
    {
        return;
    }
    WakeUp(pVehicle);
    SetDirection(pVehicle, direction);

    SPlane plane;
    plane.vehicle = CPools::GetVehicleRef(pVehicle);
    plane.direction = direction;
    plane.speed = GetRandom(0.95f, 1.25f);
    plane.createdAt = GetTickCount();
    pVehicle->m_vecMoveSpeed = CVector(direction.x * plane.speed, direction.y * plane.speed, direction.z * plane.speed);
    aPlanes.push_back(plane);
}

static void ProcessPlanes()
{
    for (size_t i = 0; i < aPlanes.size();)
    {
        const SPlane plane = aPlanes[i];
        CVehicle* pVehicle = CPools::GetVehicle(plane.vehicle);
        const uint32_t age = GetTickCount() - plane.createdAt;
        bool isGone = !pVehicle || !pVehicle->m_matrix || pVehicle->m_nStatus == STATUS_WRECKED;
        if (!isGone)
        {
            const CVector position = pVehicle->GetPosition();
            const bool hasHit = age > 500 && pVehicle->m_fDamageIntensity > 0.0f;
            if (hasHit || age > 6000 || position.z < GetGround(position).z + 2.5f)
            {
                CChaosActions::ExplodeVehicle(pVehicle);
                isGone = true;
            }
            else
            {
                WakeUp(pVehicle);
                SetDirection(pVehicle, plane.direction);
                pVehicle->m_vecMoveSpeed = CVector(
                    plane.direction.x * plane.speed, plane.direction.y * plane.speed, plane.direction.z * plane.speed);
                pVehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
            }
        }
        if (isGone)
        {
            aPlanes.erase(aPlanes.begin() + i);
            continue;
        }
        i++;
    }
}

static void ProcessBombs()
{
    const uint32_t now = GetTickCount();
    for (size_t i = 0; i < aBombs.size();)
    {
        if (static_cast<int32_t>(now - aBombs[i].fallsAt) >= 0)
        {
            CChaosActions::Explode(aBombs[i].position);
            aBombs.erase(aBombs.begin() + i);
            continue;
        }
        i++;
    }
}

// thirty pizzas, or what the army has
static void ProcessDelivery()
{
    static constexpr uint32_t DELIVERY_MS = 13000;
    static constexpr int aDelivery[] = {448, 448, 448, 588, 423};  // Pizzaboy, Hotdog, Mr Whoopee
    static constexpr int TANK = 432;

    const uint32_t now = GetTickCount();
    CPlayerPed* pPed = GetPlayer();
    if (GetPhaseTime() > DELIVERY_MS)
    {
        SetPhase(PHASE_NONE);
        return;
    }
    if (!CChaosStrike::CanHit(pPed) || CGame::currArea != 0 || static_cast<int32_t>(now - nNextBombAt) < 0)
    {
        return;
    }
    nDelivered++;
    if (nCall == CALL_PIZZA)
    {
        nNextBombAt = now + static_cast<uint32_t>(800.0f / GetPower());
        CChaosStrike::DropVehicle(aDelivery[rand() % std::size(aDelivery)], CChaosStrike::Aim(pPed, 1.0f, 13.0f), nDelivered % 3 == 0);
        return;
    }
    nNextBombAt = now + static_cast<uint32_t>(900.0f / GetPower());
    if (nDelivered == 4)
    {
        CChaosStrike::DropVehicle(TANK, CChaosStrike::Aim(pPed, 9.0f, 14.0f), false);
        return;
    }
    CChaosStrike::DropRocket(CChaosStrike::Aim(pPed, 2.0f, 15.0f));
}

// The taxi

static bool BeginRide()
{
    static constexpr int aDrivers[] = {7, 14, 15, 26, 44, 61, 182, 206};
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer) || CGame::currArea != 0 || IsSwimming(pPlayer))
    {
        return false;
    }
    const CVector position = pPlayer->GetPosition();
    CVector road;
    float degrees = 0.0f;
    Command<Commands::GET_CLOSEST_CAR_NODE_WITH_HEADING>(position.x, position.y, position.z, &road.x, &road.y, &road.z, &degrees);
    const int driverModel = aDrivers[rand() % std::size(aDrivers)];
    if (GetDistance(road, position) > 90.0f || !LoadModel(driverModel))
    {
        return false;
    }
    CVehicle* pVehicle = CreateVehicle(rand() % 2 == 0 ? 420 : 438, CVector(road.x, road.y, road.z + 1.0f), degrees * 0.0174533f);
    if (!pVehicle)
    {
        return false;
    }
    CPed* pDriver = CPopulation::AddPed(PED_TYPE_CIVMALE, driverModel, CVector(road.x + 3.0f, road.y, road.z + 1.0f), false);
    if (!pDriver)
    {
        return false;
    }
    nTaxi = CPools::GetVehicleRef(pVehicle);
    CEmoteSync::Stop();
    CChaosPhone::Reset();  // he needs his hands
    if (IsInVehicle(pPlayer))
    {
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(pPlayer), road.x - 3.0f, road.y, road.z + 1.0f);
    }
    Command<Commands::WARP_CHAR_INTO_CAR>(CPools::GetPedRef(pDriver), nTaxi);
    Command<Commands::WARP_CHAR_INTO_CAR_AS_PASSENGER>(CPools::GetPedRef(pPlayer), nTaxi, 1);
    if (!pVehicle->m_pDriver)
    {
        return false;
    }
    pVehicle->m_nVehicleFlags.bEngineOn = true;
    pVehicle->m_nStatus = STATUS_PHYSICS;
    CCarCtrl::JoinCarWithRoadSystem(pVehicle);
    pVehicle->m_autoPilot.m_nCarMission = MISSION_CRUISE;
    pVehicle->m_autoPilot.m_nCarDrivingStyle = DRIVINGSTYLE_AVOID_CARS;
    pVehicle->m_autoPilot.m_nCruiseSpeed = 62;
    return true;
}

static void EndRide(bool isArrived)
{
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pVehicle = nTaxi != 0 ? CPools::GetVehicle(nTaxi) : nullptr;
    if (pVehicle && pVehicle->m_pDriver && !pVehicle->m_pDriver->IsPlayer())
    {
        pVehicle->m_autoPilot.m_nCruiseSpeed = isArrived ? 0 : 25;
        pVehicle->m_autoPilot.m_nCarDrivingStyle = DRIVINGSTYLE_STOP_FOR_CARS;
    }
    if (isArrived && pPlayer && pVehicle && IsInVehicle(pPlayer) && pPlayer->m_pVehicle == pVehicle)
    {
        pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
        Command<Commands::TASK_LEAVE_ANY_CAR>(CPools::GetPedRef(pPlayer));
        const int price = std::min(RIDE_PRICE, std::max(CWallet::GetMoney(), 0));
        CWallet::Add(-price);
        SayResult(L"{ffc850}Llegamos. Son " + CWallet::GetText(price));
        CSound::Play(SOUND_COIN);
        ProtectFromFall(3000);
    }
    nTaxi = 0;
    SetPhase(PHASE_NONE);
}

static void ProcessRide()
{
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pVehicle = CPools::GetVehicle(nTaxi);
    const uint32_t time = GetPhaseTime();
    if (!pPlayer || !pVehicle || pVehicle->m_nStatus == STATUS_WRECKED || (time > 2500 && !IsInVehicle(pPlayer)))
    {
        EndRide(false);
        return;
    }
    if (time > RIDE_MS)
    {
        EndRide(true);
        return;
    }
    // he doesn't care about anything
    if (pVehicle->m_pDriver && !pVehicle->m_pDriver->IsPlayer())
    {
        pVehicle->m_autoPilot.m_nCruiseSpeed = 62;
        const float speed = pVehicle->m_vecMoveSpeed.Magnitude();
        if (speed > 0.15f && speed < 1.1f)
        {
            const float push = 1.0f + 0.004f * std::min(CTimer::ms_fTimeStep, 3.0f);
            pVehicle->m_vecMoveSpeed.x *= push;
            pVehicle->m_vecMoveSpeed.y *= push;
        }
        if (rand() % 90 == 0)
        {
            pVehicle->m_nHornCounter = 40;
        }
    }
}

// The package

static bool BeginCarrying()
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer) || CGame::currArea != 0)
    {
        return false;
    }
    const CVector position = pPlayer->GetPosition();
    const bool isDriving = IsInVehicle(pPlayer);
    const float wanted = isDriving ? 620.0f : 210.0f;
    float best = 100000.0f;
    for (int i = 0; i < 14; i++)
    {
        const float angle = GetRandom(0.0f, 6.28f);
        CVector road;
        Command<Commands::GET_CLOSEST_CAR_NODE>(position.x + cosf(angle) * wanted, position.y + sinf(angle) * wanted, position.z, &road.x, &road.y, &road.z);
        const float mistake = fabsf(GetDistance(road, position) - wanted);
        if (mistake < best)
        {
            best = mistake;
            vecGoal = road;
        }
    }
    nTickedAt = GetTickCount();
    return best < wanted * 0.5f;
}

static void ProcessCarrying()
{
    CPlayerPed* pPlayer = GetPlayer();
    const uint32_t time = GetPhaseTime();
    if (!pPlayer)
    {
        SetPhase(PHASE_NONE);
        return;
    }
    const CVector position = pPlayer->GetPosition();
    const float x = position.x - vecGoal.x;
    const float y = position.y - vecGoal.y;
    if (sqrtf(x * x + y * y) < 6.5f && fabsf(position.z - vecGoal.z) < 12.0f)
    {
        CWallet::Add(CARRY_PRIZE);
        SayResult(L"{9aff9a}\u00A1Entregado! +" + CWallet::GetText(CARRY_PRIZE));
        CSound::Play(SOUND_COIN);
        SetPhase(PHASE_NONE);
        return;
    }
    if (time >= CARRY_MS)
    {
        SetPhase(PHASE_NONE);
        SayResult(L"{ff5050}Era normal, dijo...");
        CChaosActions::Explode(position);
        CChaosActions::Explode(CVector(position.x + 2.0f, position.y - 1.5f, position.z));
        pPlayer->m_fHealth = std::max(pPlayer->m_fHealth * 0.45f, std::min(pPlayer->m_fHealth, 10.0f));
        if (!IsInVehicle(pPlayer))
        {
            ProtectFromFall(4000);
            Launch(pPlayer, 0.42f);
        }
        return;
    }
    // tick, tock, and faster
    const uint32_t left = CARRY_MS - time;
    const uint32_t pause = left < 8000 ? 250 : (left < 20000 ? 500 : 1000);
    if (GetTickCount() - nTickedAt >= pause)
    {
        nTickedAt = GetTickCount();
        CSound::Play(SOUND_TICK, 0.7f, left < 8000 ? 1.5f : 1.0f);
    }
}

// What the garage gives back

void CChaosCall::RememberVehicle()
{
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pVehicle = pPlayer ? GetDrivenVehicle(pPlayer) : nullptr;
    if (pVehicle)
    {
        const eVehicleType type = CUtil::GetVehicleType(pVehicle);
        if (type == VEHICLE_AUTOMOBILE || type == VEHICLE_BIKE)
        {
            nGarageModel = pVehicle->m_nModelIndex;
            nGaragePrimary = pVehicle->m_nPrimaryColor;
            nGarageSecondary = pVehicle->m_nSecondaryColor;
        }
    }
}

static void AddMod(int vehicle, int mod)
{
    int handle = 0;
    Command<Commands::REQUEST_VEHICLE_MOD>(mod);
    CStreaming::LoadAllRequestedModels(false);
    if (Command<Commands::HAS_VEHICLE_MOD_LOADED>(mod))
    {
        Command<Commands::ADD_VEHICLE_MOD>(vehicle, mod, &handle);
        Command<Commands::MARK_VEHICLE_MOD_AS_NO_LONGER_NEEDED>(mod);
    }
}

static void BringVehicle()
{
    static constexpr int aWheels[] = {1073, 1074, 1075, 1076, 1077, 1078, 1079, 1080, 1081, 1082, 1083, 1084, 1085, 1096, 1097, 1098};
    static constexpr int aColors[] = {3, 6, 79, 86, 126, 135, 147, 181, 211, 229, 1, 0};
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer || !IsOutside(pPlayer) || CGame::currArea != 0 || IsSwimming(pPlayer))
    {
        SayResult(L"{ffc850}No te lo pudieron llevar ah\u00ED");
        return;
    }
    const int model = nGarageModel != 0 ? nGarageModel : 404;
    const CVector position = pPlayer->GetPosition();
    const CVector side = pPlayer->m_matrix->right;
    const CVector place(position.x + side.x * 4.5f, position.y + side.y * 4.5f, position.z + 0.6f);
    const bool isTuned = rand() % 100 < 55;
    const float heading = GetRandom(0.0f, 6.28f);
    CVehicle* pVehicle = CreateVehicle(model, isTuned ? place : CVector(place.x + side.x * 2.0f, place.y + side.y * 2.0f, place.z + 16.0f), heading);
    if (!pVehicle)
    {
        SayResult(L"{ffc850}Al final no arrancaba");
        return;
    }
    const int handle = CPools::GetVehicleRef(pVehicle);
    const bool isCar = CUtil::GetVehicleType(pVehicle) == VEHICLE_AUTOMOBILE;
    if (isTuned)
    {
        Command<Commands::CHANGE_CAR_COLOUR>(handle, aColors[rand() % std::size(aColors)], aColors[rand() % std::size(aColors)]);
        if (isCar)
        {
            AddMod(handle, 1010);  // the biggest nitro
            AddMod(handle, aWheels[rand() % std::size(aWheels)]);
        }
        SayResult(L"{9aff9a}\u00A1Qued\u00F3 como nuevo! Con nitro y todo");
        CSound::Play(SOUND_GOOD);
        return;
    }
    Command<Commands::CHANGE_CAR_COLOUR>(handle, nGaragePrimary, nGarageSecondary);
    WakeUp(pVehicle);
    pVehicle->m_vecMoveSpeed.z = -0.2f;
    if (isCar)
    {
        for (int part = 0; part < 6; part++)
        {
            Command<Commands::POP_CAR_DOOR>(handle, part, 1);
        }
        for (int tyre = 0; tyre < 4; tyre++)
        {
            Command<Commands::BURST_CAR_TYRE>(handle, tyre);
        }
    }
    pVehicle->m_fHealth = 330.0f;  // it smokes
    SayResult(L"{ff5050}Los tornillos eran importantes");
    CSound::Play(SOUND_WRONG);
}

// The waiting line

static int GetPlaceInLine()
{ return std::max(4 - static_cast<int>(GetPhaseTime() * 4 / HOLD_MS), 1); }

static void ProcessHolding()
{
    CSound::SetClipVolume(nClip, 0.8f, 0.8f);
    if (GetPhaseTime() < HOLD_MS)
    {
        return;
    }
    HangUp();
    CWallet::Add(HOLD_PRIZE);
    SayResult(L"{9aff9a}Gracias por esperar: +" + CWallet::GetText(HOLD_PRIZE));
    CSound::Play(SOUND_COIN);
}

// nobody says anything about it
static void ProcessRaid()
{
    static constexpr size_t MAX_PLANES = 5;
    const uint32_t now = GetTickCount();
    const uint32_t time = GetPhaseTime();
    if (nCall == CALL_PIZZA || nCall == CALL_ARMY)
    {
        ProcessDelivery();
        return;
    }
    if (time > RAID_MS && aPlanes.empty() && aBombs.empty())
    {
        SetPhase(PHASE_NONE);
        return;
    }
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || time > RAID_MS || !IsOutside(pPed) || CGame::currArea != 0)
    {
        return;
    }
    if (static_cast<int32_t>(now - nNextPlaneAt) >= 0)
    {
        nNextPlaneAt = now + static_cast<uint32_t>(2300.0f / GetPower());
        if (aPlanes.size() < MAX_PLANES)
        {
            SendPlane(pPed);
        }
    }
    if (static_cast<int32_t>(now - nNextBombAt) >= 0)
    {
        nNextBombAt = now + static_cast<uint32_t>(700.0f / GetPower());
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(8.0f, 26.0f);
        CVector position = pPed->GetPosition();
        position.x += cosf(angle) * distance;
        position.y += sinf(angle) * distance;
        SBomb bomb;
        bomb.position = GetGround(position);
        bomb.fallsAt = now + 900;
        aBombs.push_back(bomb);
    }
}

// The call itself

static void Answer()
{
    SetPhase(PHASE_TALKING);
    CSound::Stop(SOUND_RING);
    CSound::Play(SOUND_CLICK, 0.7f);
    fTalkTime = 0.0f;
    const ClipPtr pClip = CChaosFiles::GetClip(GetFile());
    const std::vector<SSubtitle>& aSubtitles = GetSubtitles();
    fTalkLength = pClip ? pClip->GetLength() : (aSubtitles.empty() ? 3.0f : aSubtitles.back().end + 0.4f);
    nClip = pClip ? CSound::PlayClip(pClip) : 0;
}

static void FinishTalking()
{
    nClip = 0;
    nDelivered = 0;
    switch (nCall)
    {
        case CALL_RACCA:
        case CALL_PIZZA:
        case CALL_ARMY:
            CSound::Play(SOUND_HANG_UP);
            SetPhase(PHASE_RAID);
            nNextPlaneAt = GetTickCount() + 1500;
            nNextBombAt = GetTickCount() + 2500;
            break;
        case CALL_PIZARRA:
        case CALL_BANK:
        case CALL_PRIZE:
        case CALL_DEBT:
        case CALL_FAN:
        case CALL_SURVEY:
            SetPhase(PHASE_ASKING);
            CSound::Play(SOUND_VOTE_OPEN);
            break;
        case CALL_GIRLS:
            HangUp();
            CChaosCrew::SendGirls();
            SayResult(CChaosPranks::GetDedication());
            break;
        case CALL_HOLD:
            SetPhase(PHASE_HOLDING);
            if (const ClipPtr pMusic = CChaosFiles::GetClip(FILE_HOLD_MUSIC))
            {
                nClip = CSound::PlayClip(pMusic, 0.8f, true);
            }
            break;
        case CALL_DRIVER:
            HangUp();
            if (BeginRide())
            {
                SetPhase(PHASE_RIDING);
            }
            else
            {
                SayResult(L"{ffc850}El rem\u00EDs no te encontr\u00F3");
            }
            break;
        case CALL_PACKAGE:
            HangUp();
            if (BeginCarrying())
            {
                SetPhase(PHASE_CARRYING);
            }
            else
            {
                SayResult(L"{ffc850}Se perdi\u00F3 el paquete");
            }
            break;
        case CALL_GARAGE:
            HangUp();
            BringVehicle();
            break;
        case CALL_HELPER:
            SetPhase(PHASE_NONE);
            GiveHelp();
            break;
        case CALL_MOTHER:
            HangUp();
            GoHome();
            break;
        default:
            HangUp();
            break;
    }
}

static void ProcessTalking()
{
    CSound::SetClipVolume(nClip, 1.0f, 1.0f);
    // the sound says where it is. If there is no sound, the clock does
    const float clock = GetPhaseTime() / 1000.0f;
    const float time = CSound::GetClipTime(nClip);
    fTalkTime = time >= 0.0f ? time : clock;
    if ((time < 0.0f && clock > std::min(fTalkLength, 1.0f)) ? clock >= fTalkLength : clock > fTalkLength + 3.0f)
    {
        FinishTalking();
    }
}

static void BeginCall(SChaosRun& run)
{
    nPhase = PHASE_NONE;
    nCall = GetParam(run);
    aPlanes.clear();
    aBombs.clear();
    nAnswerAt = 0;
    if (run.elapsed < RING_MS / 2)
    {
        SetPhase(PHASE_RINGING);
        nLastRingAt = GetTickCount() - 60000;
    }
}

static void ProcessCall(SChaosRun&)
{
    ProcessPlanes();
    ProcessBombs();

    // whoever dies hangs up
    if (!GetPlayer() && nPhase != PHASE_NONE && nPhase != PHASE_RAID && nPhase != PHASE_RIDING && nPhase != PHASE_CARRYING)
    {
        CSound::Stop(SOUND_RING);
        HangUp();
        return;
    }
    switch (nPhase)
    {
        case PHASE_RINGING:
            CChaosPhone::Use(ChaosShared::PHONE_LOOKING);
            if (GetTickCount() - nLastRingAt >= 2600)
            {
                nLastRingAt = GetTickCount();
                CSound::Play(SOUND_RING);
            }
            if (nAnswerAt != 0 && GetPhaseTime() >= nAnswerAt)
            {
                Answer();
            }
            else if (GetPhaseTime() >= RING_MS)
            {
                SetPhase(PHASE_NONE);
            }
            break;
        case PHASE_TALKING:
            CChaosPhone::Use(ChaosShared::PHONE_TALKING);
            ProcessTalking();
            break;
        case PHASE_ASKING:
            CChaosPhone::Use(ChaosShared::PHONE_TALKING);
            if (GetPhaseTime() >= ASK_MS)
            {
                if (nCall == CALL_PRIZE || nCall == CALL_SURVEY)
                {
                    SayResult(L"{ffc850}Se cans\u00F3 de esperarte");
                    HangUp();
                    break;
                }
                AnswerQuestion(0);
            }
            break;
        case PHASE_RAID:
            ProcessRaid();
            break;
        case PHASE_HOLDING:
            CChaosPhone::Use(ChaosShared::PHONE_TALKING);
            ProcessHolding();
            break;
        case PHASE_RIDING:
            ProcessRide();
            break;
        case PHASE_CARRYING:
            ProcessCarrying();
            break;
        default:
            break;
    }
}

static void EndCall(SChaosRun&)
{
    if (nPhase == PHASE_RIDING)
    {
        EndRide(true);
    }
    CSound::Stop(SOUND_RING);
    CSound::StopClip(nClip);
    nClip = 0;
    nPhase = PHASE_NONE;
    aPlanes.clear();
    aBombs.clear();
}

bool CChaosCall::HandleKey(char key)
{
    if (nPhase == PHASE_ASKING && (nCall == CALL_PRIZE || nCall == CALL_SURVEY) && key >= '1' && key < '1' + DOORS)
    {
        AnswerQuestion(key - '1');
        return true;
    }
    if (key != 'Y' && key != 'N')
    {
        return false;
    }
    if (nPhase == PHASE_RINGING)
    {
        if (key == 'Y')
        {
            Answer();
        }
        else
        {
            CSound::Stop(SOUND_RING);
            HangUp();
        }
        return true;
    }
    if (nPhase == PHASE_HOLDING && key == 'N')
    {
        HangUp();
        SayResult(L"{ff5050}Cortaste, y eras el pr\u00F3ximo");
        return true;
    }
    if (nPhase == PHASE_ASKING && nCall != CALL_PRIZE && nCall != CALL_SURVEY)
    {
        AnswerQuestion(key == 'Y');
        return true;
    }
    return false;
}

// The phone on the screen

static SBigText Text(float x, float y, const SShapeColor& color, float scale = 1.0f)
{
    SBigText text;
    text.x = x;
    text.y = y;
    text.scale = scale;
    text.red = static_cast<uint8_t>(color.red);
    text.green = static_cast<uint8_t>(color.green);
    text.blue = static_cast<uint8_t>(color.blue);
    return text;
}

// a handset: a bar with a piece at each end
static void DrawHandset(float x, float y, float size, float angle, const SShapeColor& color)
{
    const float c = cosf(angle);
    const float s = sinf(angle);
    Shapes::Turned(x, y, size, size * 0.26f, angle, color);
    for (float side : {-1.0f, 1.0f})
    {
        const float offsetX = side * size * 0.38f;
        const float offsetY = size * 0.2f;
        Shapes::Turned(x + offsetX * c - offsetY * s, y + offsetX * s + offsetY * c, size * 0.27f, size * 0.3f, angle, color);
    }
}

struct SButton
{
    std::wstring text;
    SShapeColor color;
};

static std::vector<SButton> GetButtons()
{
    static const SShapeColor GREEN = {70.0f, 220.0f, 110.0f};
    static const SShapeColor RED = {240.0f, 75.0f, 75.0f};
    if (nPhase == PHASE_RINGING)
    {
        return {{L"Y  Atender", GREEN}, {L"N  Cortar", RED}};
    }
    if (nPhase == PHASE_HOLDING)
    {
        return {{L"N  Cortar", RED}};
    }
    switch (nCall)
    {
        case CALL_PIZARRA:
            return {{L"Y  S\u00ED, pagar", GREEN}, {L"N  No", RED}};
        case CALL_BANK:
            return {{L"Y  S\u00ED, se lo doy", GREEN}, {L"N  Ni loco", RED}};
        case CALL_DEBT:
            return {{L"Y  S\u00ED, soy yo", GREEN}, {L"N  No, equivocado", RED}};
        case CALL_FAN:
            return {{L"Y  S\u00ED, aguante", GREEN}, {L"N  No", RED}};
        case CALL_SURVEY:
        case CALL_PRIZE:
            return {{L"1", FromHue(0.0f, 0.75f)}, {L"2", FromHue(0.14f, 0.75f)}, {L"3", FromHue(0.58f, 0.75f)}};
        default:
            return {};
    }
}

static std::wstring GetQuestion()
{
    switch (nCall)
    {
        case CALL_PIZARRA:
            return L"\u00BFLe pag\u00E1s los $" + std::to_wstring(PRICE) + L"?";
        case CALL_BANK:
            return L"\u00BFLe das el c\u00F3digo?";
        case CALL_DEBT:
            return GetWords("pregunta", L"\u00BFSos Rub\u00E9n? Debe {plata}", DEBT);
        case CALL_PRIZE:
            return L"\u00BFQu\u00E9 puerta?";
        case CALL_FAN:
            return GetWords("pregunta", L"\u00BFLa banc\u00E1s?", 0);
        case CALL_SURVEY:
            return GetWords("pregunta", L"\u00BFQu\u00E9 tan feliz est\u00E1s?", 0);
        default:
            return L"";
    }
}

static void DrawPhone()
{
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float time = GetPhaseTime() / 1000.0f;
    const bool isRinging = nPhase == PHASE_RINGING;
    const bool isAsking = nPhase == PHASE_ASKING || nPhase == PHASE_HOLDING;
    const SShapeColor green = {70.0f, 220.0f, 110.0f};
    const SShapeColor main = isAsking ? SShapeColor{255.0f, 200.0f, 80.0f} : green;
    const std::vector<SButton> aButtons = nPhase == PHASE_TALKING ? std::vector<SButton>() : GetButtons();

    const float width = 640.0f * unit;
    const float height = (nPhase == PHASE_TALKING ? 84.0f : 146.0f) * unit;
    const float lean = 16.0f * unit;
    const float enter = std::min(time / 0.25f, 1.0f);
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = RsGlobal.maximumHeight * 0.66f + (isRinging ? (1.0f - enter) * (1.0f - enter) * 120.0f * unit : 0.0f);
    const float middle = left + width * 0.5f + lean * 0.5f;

    Shapes::Leaning(left + 5.0f * unit, top + 6.0f * unit, width, height, lean, {0.0f, 0.0f, 0.0f, 0.4f}, {0.0f, 0.0f, 0.0f, 0.4f});
    Shapes::Leaning(left, top, width, height, lean, {18.0f, 22.0f, 34.0f, 0.94f}, {30.0f, 20.0f, 46.0f, 0.94f});
    Shapes::Leaning(left, top, 9.0f * unit, height, lean, main, main);

    // it shakes while it rings
    const float iconX = left + 70.0f * unit;
    const float iconY = top + 42.0f * unit;
    const bool isShaking = isRinging && fmodf(time, 2.6f) < 1.4f;
    const float shake = isShaking ? sinf(time * 45.0f) * 0.25f : 0.0f;
    if (isRinging)
    {
        const float wave = fmodf(time * 0.8f, 1.0f);
        const float size = (40.0f + 44.0f * wave) * unit;
        Shapes::Turned(iconX, iconY, size, size, 0.785f, main.WithAlpha(0.35f * (1.0f - wave)));
    }
    DrawHandset(iconX, iconY, 46.0f * unit, -0.6f + shake, main);

    // next to each other, all of them as wide
    const float buttonTop = top + 84.0f * unit;
    const float buttonSpace = width * 0.9f / std::max<size_t>(aButtons.size(), 1);
    if (nPhase == PHASE_TALKING)
    {
        // it follows the voice more or less
        for (int i = 0; i < 7; i++)
        {
            const float level = 0.25f + 0.75f * fabsf(sinf(fTalkTime * (7.0f + i * 1.7f) + i * 1.3f));
            const float barHeight = 40.0f * unit * level;
            Shapes::Box(left + width - (120.0f - i * 13.0f) * unit, top + height * 0.5f - barHeight * 0.5f, 7.0f * unit, barHeight,
                FromHue(0.36f + i * 0.03f, 0.7f));
        }
    }
    else
    {
        for (size_t i = 0; i < aButtons.size(); i++)
        {
            Shapes::Leaning(left + width * 0.05f + buttonSpace * i, buttonTop, buttonSpace - 18.0f * unit, 44.0f * unit, lean * 0.6f,
                aButtons[i].color.Darker(0.45f), aButtons[i].color.Darker(0.6f));
        }
        const float duration = static_cast<float>(nPhase == PHASE_HOLDING ? HOLD_MS : (isAsking ? ASK_MS : RING_MS)) / 1000.0f;
        Shapes::Box(left, top + height - 5.0f * unit, width * std::clamp(1.0f - time / duration, 0.0f, 1.0f), 5.0f * unit, main);
    }
    Shapes::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    const SShapeColor white;
    const float textY = top + 42.0f * unit;
    if (isRinging)
    {
        CBigFont::Draw(BIG_FONT_MEDIUM, L"Llamada entrante", Text(middle + 20.0f * unit, textY, white));
    }
    else if (nPhase == PHASE_HOLDING)
    {
        const std::wstring line = L"Sos el n\u00FAmero " + std::to_wstring(GetPlaceInLine()) + L" en la fila";
        CBigFont::Draw(BIG_FONT_MEDIUM, line, Text(middle + 20.0f * unit, textY, FromHue(0.12f, 0.6f)));
    }
    else if (isAsking)
    {
        CBigFont::Draw(BIG_FONT_MEDIUM, GetQuestion(), Text(middle + 20.0f * unit, textY, FromHue(0.12f, 0.6f)));
    }
    else
    {
        wchar_t clock[16];
        const int seconds = static_cast<int>(fTalkTime);
        swprintf(clock, std::size(clock), L"%02d:%02d", seconds / 60, seconds % 60);
        CBigFont::Draw(BIG_FONT_MEDIUM, L"En llamada", Text(middle - 70.0f * unit, textY, white));
        CBigFont::Draw(BIG_FONT_NORMAL, clock, Text(middle + 110.0f * unit, textY, FromHue(0.36f, 0.5f)));
    }
    for (size_t i = 0; i < aButtons.size(); i++)
    {
        CBigFont::Draw(BIG_FONT_NORMAL, aButtons[i].text,
            Text(left + width * 0.05f + buttonSpace * (i + 0.5f) - 9.0f * unit + lean * 0.3f, top + 106.0f * unit, white));
    }
    CBigFont::End();
}

static void DrawSubtitles()
{
    for (const SSubtitle& subtitle : GetSubtitles())
    {
        if (fTalkTime < subtitle.begin || fTalkTime >= subtitle.end || !CBigFont::Begin())
        {
            continue;
        }
        const float maxWidth = RsGlobal.maximumWidth * 0.86f;
        const float width = CBigFont::GetWidth(BIG_FONT_MEDIUM, subtitle.text);
        const float fit = std::min(1.0f, maxWidth / std::max(width, 1.0f));
        const float appear = std::min((fTalkTime - subtitle.begin) / 0.12f, 1.0f);
        SBigText text = Text(RsGlobal.maximumWidth * 0.5f, RsGlobal.maximumHeight * 0.79f, {255.0f, 244.0f, 200.0f}, fit * (0.9f + 0.1f * appear));
        text.alpha = appear;
        CBigFont::Draw(BIG_FONT_MEDIUM, subtitle.text, text);
        CBigFont::End();
    }
}

// what is left of the minute, and how far it is
static void DrawCarrying()
{
    const CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return;
    }
    const int seconds = static_cast<int>((CARRY_MS - std::min(GetPhaseTime(), CARRY_MS)) / 1000);
    const int distance = static_cast<int>(GetDistance(const_cast<CPlayerPed*>(pPlayer)->GetPosition(), vecGoal));
    const std::wstring color = seconds < 10 ? L"{ff5050}" : (seconds < 25 ? L"{ffc850}" : L"{9aff9a}");
    CChaosHud::DrawMessage(L"{ffffff}Paquete: " + color + std::to_wstring(seconds) + L" s {ffffff}- " + std::to_wstring(distance) + L" m", 0.16f);
}

void CChaosCall::DrawInWorld()
{
    if (nPhase == PHASE_CARRYING)
    {
        C3dShapes::AddColumn(GetGround(vecGoal), 3.2f, 45.0f, {255.0f, 190.0f, 60.0f, 255.0f}, GetTickCount() % 1000000 / 1000.0f);
    }
}

void CChaosCall::DrawOnMap()
{
    if (nPhase != PHASE_CARRYING)
    {
        return;
    }
    CVector2D radar;
    CRadar::TransformRealWorldPointToRadarSpace(radar, vecGoal);
    CRadar::LimitRadarPoint(radar);
    CVector2D screen;
    CRadar::TransformRadarPointToScreenSpace(screen, radar);
    CRadar::DrawRadarSprite(eRadarSprite::RADAR_SPRITE_WAYPOINT, screen.x, screen.y, 255);
}

void CChaosCall::RingFromSpace()
{
    CSound::StopClip(nClip);
    nClip = 0;
    nCall = CALL_ALIEN;
    SetPhase(PHASE_RINGING);
    nLastRingAt = GetTickCount() - 60000;
    nAnswerAt = 4200;
}

void CChaosCall::ProcessFromSpace()
{
    SChaosRun run;
    ProcessCall(run);
}

void CChaosCall::HangUpFromSpace()
{
    if (nPhase != PHASE_NONE)
    {
        SChaosRun run;
        EndCall(run);
    }
}

void CChaosCall::Draw()
{
    if (nPhase == PHASE_CARRYING)
    {
        DrawCarrying();
    }
    if (nPhase == PHASE_RINGING || nPhase == PHASE_TALKING || nPhase == PHASE_ASKING || nPhase == PHASE_HOLDING)
    {
        DrawPhone();
    }
    if (nPhase == PHASE_TALKING)
    {
        DrawSubtitles();
    }
    if (static_cast<int32_t>(nResultUntil - GetTickCount()) > 0)
    {
        CChaosHud::DrawMessage(sResult, 0.68f);
    }
}

static constexpr uint32_t DURATION_MS = 60000;

// it only happens to the one for whom somebody has paid
static bool IsNeverRandom()
{ return false; }

static constexpr uint32_t LONG_MS = 85000;  // with what comes after the call

static const SChaosEffect aEffects[] = {
    {144, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_RACCA},
    {145, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_JOKE},
    {146, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_PIZARRA},
    {147, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_HELPER},
    {151, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_BANK},
    {152, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_PRIZE},
    {153, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_PIZZA},
    {154, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_MOTHER},
    {155, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_ARMY},
    {156, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_DEBT},
    {163, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_GIRLS, IsNeverRandom},
    {164, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_FAN},
    {165, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_SURVEY},
    {166, L"Llamada", LONG_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_HOLD},
    {167, L"Llamada", LONG_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_DRIVER},
    {168, L"Llamada", LONG_MS + 20000, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_PACKAGE},
    {169, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_GARAGE},
};

const SChaosEffect* CChaosCall::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
