#include "stdafx.h"
#include "CGuard.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CErrandVoices.h"
#include "CGuardChase.h"
#include "CGuardScenes.h"
#include "CLocalPeds.h"
#include "CMissionHud.h"
#include "CModLog.h"
#include "CSceneTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CWallet.h"
#include <CHudColours.h>
#include <CIplStore.h>

using namespace ChaosTools;
using namespace GuardShared;

static constexpr int PRIZE = 50000;
static constexpr float HEAR_DISTANCE = 32.0f;     // from the podium
static constexpr float SCENE_DISTANCE = 90.0f;
static constexpr float HOME_DISTANCE = 260.0f;
static constexpr uint32_t WAIT_FOR_OTHERS_MS = 60000;

static constexpr int CAR_MODEL = 409;
static constexpr int ESCORT_MODEL = 490;
static const CVector CAR_PLACE(1238.0f, -2037.0f, 60.5f);
static constexpr float CAR_HEADING = -1.5707963f;
static constexpr int HIS_SEAT = 2;               // behind, on the right
static constexpr float CAR_HEALTH = 3000.0f;     // a normal one has got 1000
static constexpr float CAR_BURNS = 255.0f;       // it is lost with this much
static constexpr float CAR_ARMOUR = 0.45f;       // of the damage it doesn't feel this part

static Packets::Guard::GuardState state;
static bool bKnown = false;
static bool bAmHere = false;       // he has seen how it began, or he has got on the car
static uint32_t nToldAt = 0;
static uint32_t nStageAt = 0;      // GetTickCount
static bool bHasWatched = false;   // the scene of this stage

static void Tell(int event, int value = 0)
{
    Packets::Guard::GuardEvent packet{};
    packet.event = event;
    packet.value = value;
    GetPacketFactory().Send(packet);
}

static bool IsTimeTo(uint32_t& last, uint32_t pause)
{
    const uint32_t now = GetTickCount();
    if (last != 0 && now - last < pause)
    {
        return false;
    }
    last = std::max<uint32_t>(now, 1);
    return true;
}

static bool HasPassed(uint32_t ms)
{ return state.startedAt == 0 || static_cast<int32_t>(g_serverTime - state.startedAt) > static_cast<int32_t>(ms); }

static bool IsWaiting()
{ return state.stage == STAGE_WAITING || (state.stage == STAGE_LOST && HasPassed(AGAIN_MS)); }

static bool IsElsewhere()
{ return CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running || CCutsceneMgr::ms_cutsceneProcessing; }

bool CGuard::IsBusy()
{ return CGuardScenes::IsHappening() || (bKnown && bAmHere && state.stage >= STAGE_SPEECH && state.stage <= STAGE_HOME); }

// His car

static CPed* pHim = nullptr;  // each player has got his own one, sitting there

static CVehicle* FindCar()
{
    CNetworkVehicle* pNetworkVehicle = state.hasCar ? CNetworkVehicleManager::GetVehicle(state.car) : nullptr;
    CVehicle* pVehicle = pNetworkVehicle ? pNetworkVehicle->m_pVehicle : nullptr;
    return pVehicle && pVehicle->m_matrix ? pVehicle : nullptr;
}

static void TakeHimOut()
{
    if (!pHim)
    {
        return;
    }
    if (CLocalPeds::IsOurs(pHim) && IsInVehicle(pHim))
    {
        const CVector place = pHim->GetPosition();
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(pHim), place.x, place.y, place.z + 2.0f);
    }
    CLocalPeds::Destroy(pHim);
}

static void KeepHimInside(CVehicle* pCar)
{
    static uint32_t nTriedAt = 0;
    if (!pCar || pCar->m_nStatus == STATUS_WRECKED)
    {
        TakeHimOut();
        return;
    }
    if (pHim && CLocalPeds::IsOurs(pHim) && IsInVehicle(pHim) && pHim->m_pVehicle == pCar)
    {
        return;
    }
    if (!IsTimeTo(nTriedAt, 1500) || GetDistance(pCar->GetPosition(), TheCamera.GetPosition()) > 120.0f)
    {
        return;
    }
    TakeHimOut();
    if (pCar->m_nMaxPassengers <= HIS_SEAT || pCar->m_apPassengers[HIS_SEAT])
    {
        return;
    }
    static constexpr int MODEL = 147;
    pHim = CLocalPeds::Create(MODEL, CCustomSkins::FindHidden(L"presidente"), pCar->GetPosition() + CVector(0.0f, 0.0f, 3.0f), 0.0f, 0);
    if (pHim)
    {
        const int handle = CPools::GetPedRef(pHim);
        Command<Commands::FREEZE_CHAR_POSITION>(handle, false);
        Command<Commands::CLEAR_CHAR_TASKS_IMMEDIATELY>(handle);
        Command<Commands::WARP_CHAR_INTO_CAR_AS_PASSENGER>(handle, CPools::GetVehicleRef(pCar), HIS_SEAT);
    }
}

// Only who has to bring it
static void BringCar()
{
    static uint32_t nTriedAt = 0;
    if (state.hasCar || !state.hasOwner || !IsMe(state.owner) || !IsTimeTo(nTriedAt, 1500))
    {
        return;
    }
    const CVector ground = SceneTools::FindFloor(CAR_PLACE);
    CVehicle* pCar = CreateVehicle(CAR_MODEL, ground + CVector(0.0f, 0.0f, 1.2f), CAR_HEADING);
    CNetworkVehicle* pNetworkVehicle = pCar ? CNetworkVehicleManager::GetVehicle(pCar) : nullptr;
    if (!pNetworkVehicle)
    {
        CModLog::Write("Presidente: no pude traer la limusina");
        return;
    }
    pCar->m_nCreatedBy = MISSION_VEHICLE;  // the game doesn't take it away
    pCar->m_nPrimaryColor = pCar->m_nSecondaryColor = 0;
    pCar->m_fHealth = CAR_HEALTH;
    const int escorts = GetPlayers().size() > 3 ? 2 : 1;
    for (int i = 0; i < escorts; i++)
    {
        const CVector place = SceneTools::FindFloor(CAR_PLACE + CVector(-9.0f, i == 0 ? -5.0f : 5.0f, 0.0f));
        if (CVehicle* pEscort = CreateVehicle(ESCORT_MODEL, place + CVector(0.0f, 0.0f, 1.2f), CAR_HEADING))
        {
            pEscort->m_nPrimaryColor = pEscort->m_nSecondaryColor = 0;
            pEscort->m_fHealth = 1800.0f;
        }
    }
    Packets::Guard::GuardEvent packet{};
    packet.event = EVENT_CAR;
    packet.car = pNetworkVehicle->m_vehicleId;
    GetPacketFactory().Send(packet);
    CModLog::Write("Presidente: la limusina esta lista");
}

static float GetCarPart(const CVehicle* pCar)
{ return std::clamp((pCar->m_fHealth - CAR_BURNS) / (CAR_HEALTH - CAR_BURNS), 0.0f, 1.0f); }

// Whoever drives it, or who has brought it if there is nobody inside
static bool IsMine(CPlayerPed* pPlayer, CVehicle* pCar)
{
    if (pCar->m_pDriver)
    {
        return pCar->m_pDriver == pPlayer;
    }
    return state.hasOwner && IsMe(state.owner);
}

static float fLastHealth = 0.0f;
static uint32_t nTurnedAt = 0;
static uint32_t nWetAt = 0;
static uint32_t nAloneAt = 0;

static void ProtectCar(CPlayerPed* pPlayer, CVehicle* pCar)
{
    static uint32_t nTyresAt = 0;
    const uint32_t now = GetTickCount();
    if (IsTimeTo(nTyresAt, 2000))
    {
        Command<Commands::SET_CAN_BURST_CAR_TYRES>(CPools::GetVehicleRef(pCar), false);
        pCar->m_nPhysicalFlags.bExplosionProof = 1;
        pCar->m_nPhysicalFlags.bFireProof = 1;
    }
    if (!IsMine(pPlayer, pCar))
    {
        fLastHealth = pCar->m_fHealth;
        nTurnedAt = nWetAt = 0;
        return;
    }
    if (fLastHealth > 0.0f && pCar->m_fHealth < fLastHealth)
    {
        pCar->m_fHealth += (fLastHealth - pCar->m_fHealth) * CAR_ARMOUR;
    }
    fLastHealth = pCar->m_fHealth;

    // on its roof they wouldn't get anywhere
    const bool isTurned = pCar->m_matrix->at.z < 0.2f && pCar->m_vecMoveSpeed.Magnitude() < 0.08f;
    nTurnedAt = !isTurned ? 0 : nTurnedAt == 0 ? std::max<uint32_t>(now, 1) : nTurnedAt;
    if (nTurnedAt != 0 && now - nTurnedAt > 2500)
    {
        nTurnedAt = 0;
        const CVector place = pCar->GetPosition();
        const float heading = std::atan2(-pCar->m_matrix->up.x, pCar->m_matrix->up.y);
        pCar->SetPosn(place + CVector(0.0f, 0.0f, 1.2f));
        pCar->SetOrientation(0.0f, 0.0f, heading);
        pCar->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
    }

    const bool isWet = pCar->m_nPhysicalFlags.bSubmergedInWater;
    nWetAt = !isWet ? 0 : nWetAt == 0 ? std::max<uint32_t>(now, 1) : nWetAt;
    const bool isLost = pCar->m_nStatus == STATUS_WRECKED || pCar->m_fHealth <= CAR_BURNS || (nWetAt != 0 && now - nWetAt > 4000);
    if (isLost && IsTimeTo(nToldAt, 1500))
    {
        Tell(EVENT_LOST);
    }
}

// Nobody is with him, or it isn't anywhere any more
static void CheckAlone(CVehicle* pCar)
{
    static constexpr float WITH_HIM = 260.0f;
    static constexpr uint32_t ALONE_MS = 75000;
    const uint32_t now = GetTickCount();
    if (!state.hasOwner || !IsMe(state.owner))
    {
        nAloneAt = 0;
        return;
    }
    const bool isAlone = !HasPassed(15000) ? false : !pCar || !FindNearestPlayer(pCar->GetPosition(), WITH_HIM);
    nAloneAt = !isAlone ? 0 : nAloneAt == 0 ? std::max<uint32_t>(now, 1) : nAloneAt;
    // a car that isn't here can be next to somebody else, who would have told it
    if (nAloneAt != 0 && now - nAloneAt > ALONE_MS && IsTimeTo(nToldAt, 1500))
    {
        CModLog::Write("Presidente: quedo solo");
        Tell(EVENT_LOST);
    }
}

// The bridges are closed until the story of the game opens them. He can go where he wants to, and the police too

static bool abWereClosed[2]{};
static bool bOpened = false;
static constexpr const char* aBarriers[2] = {"barriers1", "barriers2"};

static void OpenBridges(bool isOpen)
{
    if (isOpen == bOpened)
    {
        return;
    }
    bOpened = isOpen;
    for (int i = 0; i < 2; i++)
    {
        const int slot = CIplStore::FindIplSlot(aBarriers[i]);
        if (slot < 0 || !CIplStore::ms_pPool || !CIplStore::ms_pPool->GetAt(slot))
        {
            continue;
        }
        if (isOpen)
        {
            abWereClosed[i] = CIplStore::ms_pPool->GetAt(slot)->field_2D != 0;  // it is loaded
            if (abWereClosed[i])
            {
                CIplStore::RemoveIplAndIgnore(slot);
            }
        }
        else if (abWereClosed[i])
        {
            CIplStore::RequestIplAndIgnore(slot);
            abWereClosed[i] = false;
        }
    }
    CModLog::Write("Presidente: puentes %s", isOpen ? "abiertos" : "como estaban");
}

static void SendPoliceAway(CPlayerPed* pPlayer)
{
    if (CWanted* pWanted = pPlayer->m_pPlayerData ? pPlayer->m_pPlayerData->m_pWanted : nullptr; pWanted && pWanted->m_nWantedLevel > 0)
    {
        pWanted->SetWantedLevel(0);
    }
}

// What is said on the way

static uint32_t nTalkedAt = 0;
static uint32_t nLinesSaid = 0;
static float fHealthBefore = 0.0f;

static eVoice Line(eVoice first, int number)
{ return static_cast<eVoice>(first + number - 1); }

static bool Say(int bit, eVoice voice, uint32_t pause = 2500)
{
    if (nLinesSaid & 1u << bit || CErrandVoices::IsTalking() || GetTickCount() - nTalkedAt < pause)
    {
        return false;
    }
    nLinesSaid |= 1u << bit;
    CErrandVoices::Say(voice);
    nTalkedAt = GetTickCount() + static_cast<uint32_t>(CErrandVoices::GetLength(voice) * 1000.0f);
    return true;
}

static void Talk(CPlayerPed* pPlayer, CVehicle* pCar)
{
    const uint32_t time = GetTickCount() - nStageAt;
    if (!state.hasLeft)
    {
        if (time > 1500)
        {
            Say(0, Line(VOICE_LEADER_1, 1));
        }
        if (nLinesSaid & 1u)
        {
            Say(1, Line(VOICE_KEEPER_1, 4), 900);
        }
        if (nLinesSaid & 2u && pCar && GetDistance(pPlayer->GetPosition(), pCar->GetPosition()) < 22.0f)
        {
            Say(2, Line(VOICE_PRESIDENT_1, 5));
        }
        return;
    }
    if (!pCar || GetDistance(pPlayer->GetPosition(), pCar->GetPosition()) > 90.0f)
    {
        return;
    }
    const CVector position = pCar->GetPosition();
    const float whole = GetDistance(CAR_PLACE, CGuardScenes::HOME);
    const float part = 1.0f - GetDistance(position, CGuardScenes::HOME) / whole;
    const int cars = CGuardChase::CountCars(position, 80.0f);
    static bool bBlock = false;
    static uint32_t nHitAt = 0;
    bBlock = CGuardChase::HasNewBlock() || bBlock;
    if (Say(3, Line(VOICE_PRESIDENT_1, 6), 600))
    {
        return;
    }
    if (bBlock)
    {
        // it is said each time that the road is closed
        nLinesSaid &= ~(1u << 4);
        if (Say(4, Line(VOICE_KEEPER_1, 6), 400))
        {
            bBlock = false;
        }
        return;
    }
    if (fHealthBefore - pCar->m_fHealth > 130.0f && GetTickCount() - nHitAt > 45000)
    {
        nLinesSaid &= ~(1u << 5);
        if (Say(5, Line(VOICE_PRESIDENT_1, 10), 1500))
        {
            nHitAt = GetTickCount();
        }
    }
    static uint32_t nHealthAt = 0;
    if (IsTimeTo(nHealthAt, 1500))
    {
        fHealthBefore = pCar->m_fHealth;
    }
    if (cars >= 1 && Say(6, Line(VOICE_PRESIDENT_1, 8)))
    {
        return;
    }
    if (cars >= 2 && Say(7, Line(VOICE_KEEPER_1, 5), 5000))
    {
        return;
    }
    if (part > 0.22f && cars >= 1 && Say(8, Line(VOICE_LEADER_1, 2), 6000))
    {
        return;
    }
    if (part > 0.38f && Say(9, Line(VOICE_PRESIDENT_1, 7), 8000))
    {
        return;
    }
    if (part > 0.6f && Say(10, Line(VOICE_PRESIDENT_1, 9), 8000))
    {
        return;
    }
    if (part > 0.8f)
    {
        Say(11, Line(VOICE_LEADER_1, 3), 6000);
    }
}

// What has to be done now

static void TellWhatToDo(CPlayerPed* pPlayer, CVehicle* pCar)
{
    static uint32_t nWrittenAt = 0;
    static int nWritten = 0;
    const CVehicle* pMine = IsInVehicle(pPlayer) ? pPlayer->m_pVehicle : nullptr;
    const float distance = pCar ? GetDistance(pPlayer->GetPosition(), pCar->GetPosition()) : 100000.0f;
    const int what = pCar && pMine == pCar ? 1 : !state.hasLeft ? 2 : distance > 170.0f ? 3 : 4;
    if (what == nWritten && GetTickCount() - nWrittenAt < (what == 1 || what == 4 ? 90000u : 14000u))
    {
        return;
    }
    // not over what somebody is saying
    if (CErrandVoices::IsTalking())
    {
        return;
    }
    nWritten = what;
    nWrittenAt = GetTickCount();
    switch (what)
    {
        case 1:
            MissionHud::Tell(L"Llev\u00E1 al presidente al ~y~\u00C1rea 51~w~.");
            break;
        case 2:
            MissionHud::Tell(L"Lleg\u00E1 a la ~b~limusina~w~. El presidente ya est\u00E1 adentro.");
            if (static uint32_t nHelpedAt = 0; IsTimeTo(nHelpedAt, 5 * 60 * 1000))
            {
                MissionHud::Help(L"Uno maneja y los dem\u00E1s suben con la ~y~G~w~. El que no entra va en la camioneta negra.");
            }
            break;
        case 3:
            MissionHud::Tell(L"Volv\u00E9 con el ~b~presidente~w~.");
            break;
        default:
            MissionHud::Tell(L"Segu\u00ED a la ~b~limusina~w~ y proteg\u00E9 al presidente.");
            break;
    }
}

// Whoever has died wakes up far away: he comes back next to the others
static void BringBack(CPlayerPed* pPlayer, CVehicle* pCar)
{
    static uint32_t nFarAt = 0;
    static uint32_t nHelpAt = 0;
    const uint32_t now = GetTickCount();
    const bool isFar = state.hasLeft && bAmHere && (!pCar || GetDistance(pPlayer->GetPosition(), pCar->GetPosition()) > 320.0f);
    nFarAt = !isFar ? 0 : nFarAt == 0 ? std::max<uint32_t>(now, 1) : nFarAt;
    if (nFarAt != 0 && now - nFarAt > 6000 && IsTimeTo(nHelpAt, 60000))
    {
        MissionHud::Help(L"\u00BFTe quedaste atr\u00E1s? Escrib\u00ED ~y~/tp~w~ y el nombre de un amigo para volver con ellos.");
    }
}

static void ProcessEscort(CPlayerPed* pPlayer)
{
    BringCar();
    CVehicle* pCar = FindCar();
    KeepHimInside(pCar);
    const bool isInside = pCar && IsInVehicle(pPlayer) && pPlayer->m_pVehicle == pCar;
    bAmHere = bAmHere || isInside;
    if (!bAmHere)
    {
        return;
    }
    SendPoliceAway(pPlayer);
    CGuardChase::Process(pPlayer, pCar, state.hasLeft);
    Talk(pPlayer, pCar);
    TellWhatToDo(pPlayer, pCar);
    BringBack(pPlayer, pCar);
    CheckAlone(pCar);
    if (!pCar)
    {
        return;
    }
    ProtectCar(pPlayer, pCar);
    if (GetDrivenVehicle(pPlayer) != pCar)
    {
        return;
    }
    static uint32_t nLeftAt = 0;
    if (!state.hasLeft && GetDistance(pCar->GetPosition(), CAR_PLACE) > 45.0f && IsTimeTo(nLeftAt, 1500))
    {
        Tell(EVENT_LEFT);
    }
    const CVector way = pCar->GetPosition() - CGuardScenes::HOME;
    if (state.hasLeft && std::sqrt(way.x * way.x + way.y * way.y) < 11.0f && std::fabs(way.z) < 8.0f && pCar->m_vecMoveSpeed.Magnitude() < 0.12f &&
        IsTimeTo(nToldAt, 1500))
    {
        Tell(EVENT_ARRIVED);
    }
}

// Before it begins

static bool IsAnybodyMissing()
{
    for (const auto& playerid : GetEverybody())
    {
        CPlayerPed* pPed = FindPed(playerid);
        if (!pPed || GetDistance(pPed->GetPosition(), CGuardScenes::PODIUM) > 60.0f)
        {
            return true;
        }
    }
    return false;
}

static void ProcessMeeting(CPlayerPed* pPlayer)
{
    static uint32_t nWaitingAt = 0;
    static uint32_t nHintAt = 0;
    const int hour = CClock::ms_nGameClockHours;
    const bool isThere = IsWaiting() && hour >= 8 && hour < 21 && !CTheScripts::IsPlayerOnAMission();
    CGuardScenes::KeepMeeting(isThere, pPlayer->GetPosition());
    if (state.stage != STAGE_OVER)
    {
        CGuardScenes::ShowStage(pPlayer->GetPosition());
    }
    const float distance = GetDistance(pPlayer->GetPosition(), CGuardScenes::PODIUM);
    if (!isThere || IsElsewhere() || distance > HEAR_DISTANCE || IsInVehicle(pPlayer) || CGame::currArea != 0)
    {
        nWaitingAt = 0;
        return;
    }
    const uint32_t now = GetTickCount();
    nWaitingAt = nWaitingAt == 0 ? std::max<uint32_t>(now, 1) : nWaitingAt;
    if (IsAnybodyMissing() && now - nWaitingAt < WAIT_FOR_OTHERS_MS)
    {
        if (IsTimeTo(nHintAt, 12000))
        {
            MissionHud::Tell(L"El presidente est\u00E1 por hablar. Esper\u00E1 a los ~b~dem\u00E1s~w~.");
        }
        return;
    }
    if (now - nWaitingAt > 1500 && IsTimeTo(nToldAt, 3000))
    {
        Tell(EVENT_ARRIVE);
    }
}

// What the server tells

static void Leave()
{
    TakeHimOut();
    CGuardChase::End();
    OpenBridges(false);
    fLastHealth = 0.0f;
    nAloneAt = nTurnedAt = nWetAt = 0;
}

static uint32_t nNewsAt = 0;

void CGuard::HandlePacket(const Packets::Guard::GuardState& packet)
{
    const int before = state.stage;
    const uint32_t startedBefore = state.startedAt;
    const bool wasKnown = bKnown;
    state = packet;
    bKnown = true;
    if (state.stage == before && state.startedAt == startedBefore)
    {
        return;
    }
    nStageAt = GetTickCount();
    nToldAt = 0;
    bHasWatched = false;
    CPlayerPed* pPlayer = GetPlayer();
    const bool canWatch = wasKnown && pPlayer && !IsElsewhere() && CGame::currArea == 0 && state.startedAt != 0;
    switch (state.stage)
    {
        case STAGE_SPEECH:
            bAmHere = false;
            if (canWatch && GetDistance(pPlayer->GetPosition(), CGuardScenes::PODIUM) < SCENE_DISTANCE)
            {
                bAmHere = true;
                Tell(EVENT_HERE);
                CGuardScenes::Begin(STAGE_SPEECH, state.startedAt, nullptr);
            }
            break;
        case STAGE_CHECK:
            if (CGuardScenes::IsHappening())
            {
                CGuardScenes::Begin(STAGE_CHECK, state.startedAt, nullptr);
                if (state.tries > 0)
                {
                    MissionHud::Tell(L"\u00A1Err\u00F3! ~r~Va a tirar de nuevo.", 2.5f);
                }
                else
                {
                    MissionHud::Tell(L"Fren\u00E1 la aguja en la parte ~g~verde~w~ con ~y~ESPACIO~w~ para salvarlo.", 3.5f);
                }
            }
            break;
        case STAGE_JUMP:
            if (CGuardScenes::IsHappening())
            {
                bHasWatched = true;
                CGuardScenes::Begin(STAGE_JUMP, state.startedAt, state.hasJumper ? &state.jumper : nullptr);
            }
            break;
        case STAGE_ESCORT:
            CGuardScenes::End();
            nLinesSaid = 0;
            nTalkedAt = 0;
            fHealthBefore = 0.0f;
            if (bAmHere)
            {
                CGuardChase::Begin();
                OpenBridges(true);
            }
            break;
        case STAGE_HOME:
            Leave();
            if (canWatch && GetDistance(pPlayer->GetPosition(), CGuardScenes::HOME) < HOME_DISTANCE)
            {
                bAmHere = bHasWatched = true;
                CGuardScenes::Begin(STAGE_HOME, state.startedAt, nullptr);
            }
            break;
        case STAGE_LOST:
            CGuardScenes::End();
            Leave();
            if (bAmHere)
            {
                CErrandVoices::Say(Line(VOICE_PRESIDENT_1, 13));
                MissionHud::Failed(L"Perdieron al ~r~presidente~w~. Para empezar de nuevo, vuelvan al ~y~Observatorio~w~.");
                nTalkedAt = std::max<uint32_t>(GetTickCount(), 1);
            }
            break;
        case STAGE_OVER:
            CGuardScenes::End();
            Leave();
            if (bAmHere && wasKnown)
            {
                CWallet::Add(PRIZE);
                MissionHud::Passed(PRIZE);
                nNewsAt = std::max<uint32_t>(GetTickCount() + 60000, 1);
            }
            bAmHere = false;
            break;
        default:
            CGuardScenes::End();
            Leave();
            break;
    }
}

// Every frame

static void ProcessNews()
{
    static int nLine = 0;
    if (nNewsAt == 0 || static_cast<int32_t>(GetTickCount() - nNewsAt) < 0 || CErrandVoices::IsTalking() || IsElsewhere())
    {
        return;
    }
    CErrandVoices::Say(static_cast<eVoice>(VOICE_LAST_NEWS_FIRST + nLine));
    nNewsAt = GetTickCount() + 400;
    if (++nLine > VOICE_LAST_NEWS_LAST - VOICE_LAST_NEWS_FIRST)
    {
        nLine = 0;
        nNewsAt = 0;
    }
}

void CGuard::Process()
{
    if (!bKnown || !CServerTime::IsSynced())
    {
        return;
    }
    if (CGuardScenes::IsHappening())
    {
        const int score = CGuardScenes::TakeScore();
        if (score >= 0)
        {
            Tell(EVENT_SCORE, score);
        }
        const int stage = state.stage;
        if (CGuardScenes::Process() && (stage == STAGE_JUMP || stage == STAGE_HOME || IsTimeTo(nToldAt, 1500)))
        {
            Tell(EVENT_NEXT, stage);
        }
        // the ones who have to go on aren't there
        if (stage != state.stage || GetTickCount() - nStageAt > 180000)
        {
            CGuardScenes::End();
        }
    }
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return;
    }
    if (!CGuardScenes::IsHappening())
    {
        ProcessMeeting(pPlayer);
    }
    if (state.stage == STAGE_ESCORT && !IsElsewhere())
    {
        ProcessEscort(pPlayer);
    }
    else if (state.stage == STAGE_LOST && bAmHere && nTalkedAt != 0 && !CErrandVoices::IsTalking())
    {
        nTalkedAt = 0;
        CErrandVoices::Say(Line(VOICE_KEEPER_1, 9));
    }
    // what he has told can have been lost, or there is nobody who can see it to the end
    const bool canGoOn = bHasWatched || GetTickCount() - nStageAt > 75000;
    if ((state.stage == STAGE_JUMP || state.stage == STAGE_HOME) && bAmHere && canGoOn && !CGuardScenes::IsHappening() && IsTimeTo(nToldAt, 3000))
    {
        Tell(EVENT_NEXT, state.stage);
    }
    ProcessNews();
}

void CGuard::DrawInWorld()
{ CGuardScenes::DrawInWorld(); }

void CGuard::Draw()
{
    CGuardScenes::Draw();
    if (!bKnown || !bAmHere || state.stage != STAGE_ESCORT || CGuardScenes::IsHappening() || MissionHud::IsHidden())
    {
        return;
    }
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pCar = FindCar();
    if (!pPlayer)
    {
        return;
    }
    if (pCar)
    {
        MissionHud::DrawBar(0, L"Limusina", GetCarPart(pCar), GetCarPart(pCar) > 0.3f ? HUD_COLOUR_BLUELIGHT : HUD_COLOUR_RED);
        if (!IsInVehicle(pPlayer) || pPlayer->m_pVehicle != pCar)
        {
            MissionHud::MarkVehicle(25, pCar, false);
        }
    }
    MissionHud::MarkPlace(26, CVector(CGuardScenes::HOME.x, CGuardScenes::HOME.y, CGuardScenes::HOME.z - 1.0f), 7.0f);
    CGuardChase::DrawMarks();
}

void CGuard::DrawOnMap()
{
    if (!bKnown || !bAmHere || state.stage != STAGE_ESCORT || CGuardScenes::IsHappening())
    {
        return;
    }
    CPlayerPed* pPlayer = GetPlayer();
    CVehicle* pCar = FindCar();
    const bool isInside = pCar && pPlayer && IsInVehicle(pPlayer) && pPlayer->m_pVehicle == pCar;
    if (isInside || state.hasLeft)
    {
        MissionHud::DrawDot(CGuardScenes::HOME, BLIP_COLOUR_DESTINATION);
    }
    if (pCar && !isInside)
    {
        MissionHud::DrawDot(pCar->GetPosition(), BLIP_COLOUR_BLUE);
    }
    else if (!pCar && !state.hasLeft)
    {
        MissionHud::DrawDot(CAR_PLACE, BLIP_COLOUR_BLUE);
    }
}

bool CGuard::WndProc(UINT message, WPARAM wParam)
{ return CGuardScenes::WndProc(message, wParam); }

void CGuard::Reset()
{
    CGuardScenes::Reset();
    Leave();
    state = Packets::Guard::GuardState();
    bKnown = bAmHere = false;
    nNewsAt = 0;
}

void CGuard::HandleRestart()
{
    CGuardScenes::Forget();
    CGuardChase::Forget();
    pHim = nullptr;
    bOpened = false;
    abWereClosed[0] = abWereClosed[1] = false;
    bAmHere = false;
}
