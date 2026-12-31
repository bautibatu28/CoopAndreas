#include "stdafx.h"
#include "CChaosAbduction.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosCall.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CMissionHud.h"
#include <CHudColours.h>
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CSkinSync.h"
#include "CSound.h"
#include "CVenues.h"
#include "CWallet.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"
#include <CCoronas.h>
#include <map>
#include <set>

using namespace ChaosTools;
using namespace ChaosShared;

// ms since the beginning, the same for everybody
static constexpr uint32_t RING_AT = 600;
static constexpr uint32_t SAUCER_AT = 12500;
static constexpr uint32_t BEAM_AT = 17500;
static constexpr uint32_t LIFT_AT = 18600;
static constexpr uint32_t WHITE_AT = 24000;
static constexpr uint32_t LAB_AT = 25200;
static constexpr uint32_t RESULT_AT = 32000;
static constexpr uint32_t ESCAPE_AT = 37000;
static constexpr uint32_t TIMEOUT_AT = 105000;
static constexpr uint32_t DURATION_MS = 108000;

static constexpr float SAUCER_RADIUS = 13.0f;
static constexpr float SAUCER_HEIGHT = 30.0f;
static constexpr float LIFT_HEIGHT = 24.0f;
static constexpr int PRIZE = 8000;
static constexpr unsigned int CORONA_ID = 0x0F0A1000;

// The corridor of the control room of Area 69: a guard walks there in one of the missions, so there is nothing in the way
static const CVector LAB_START(248.83f, 1834.6f, 6.55f);
static const CVector LAB_END(248.55f, 1810.6f, 6.56f);

struct SMe
{
    bool isIn = false;       // he takes part in it
    bool isLifted = false;
    bool isInLab = false;
    bool isOut = false;      // he has been there, and it is over for him
    CVector home;            // where he was
    int homeArea = 0;
    int result = -1;
};

static bool bActive = false;
static SChaosRun current;
static SMe me;
static bool bRung = false;
static bool bHungUp = false;
static std::map<uint32_t, CVector> aAnchors;  // where each one was when the light has caught him
static std::set<uint32_t> aOut;               // only the host needs it
static int nHum = 0;
static float fPedDensity = 1.0f;

// the aliens, only on the computer of the host
static std::vector<int> aAliens;
static int nAliensLeft = 0;
static uint32_t nNextAlienAt = 0;
static uint32_t nOrderedAt = 0;

static float Smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static float GetPart(uint32_t from, uint32_t duration)
{ return std::clamp((static_cast<float>(current.elapsed) - from) / duration, 0.0f, 1.0f); }

static float GetClock()
{ return GetTickCount() % 3600000 / 1000.0f; }

static CVector GetFloor(const CVector& place)
{
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(place.x, place.y, place.z + 1.6f, &isFound, nullptr);
    return CVector(place.x, place.y, (isFound && fabsf(ground - place.z) < 2.0f ? ground : place.z) + 1.05f);
}

bool CChaosAbduction::IsHappening()
{ return bActive && me.isIn && !me.isOut && current.elapsed < TIMEOUT_AT; }

static bool IsHeld()
{ return bActive && me.isIn && !me.isOut && ((current.elapsed >= BEAM_AT && !me.isInLab) || (me.isInLab && current.elapsed < ESCAPE_AT)); }

bool CChaosAbduction::HoldControls(CPad* pPad)
{
    if (!IsHeld() || CCutsceneMgr::ms_running || FrontEndMenuManager.m_bMenuActive)
    {
        return false;
    }
    CControllerState& state = pPad->NewState;
    CControllerState held{};
    held.Start = state.Start;
    held.RightStickX = state.RightStickX;  // he can look around
    held.RightStickY = state.RightStickY;
    state = held;
    return true;
}

static void ShowArea(CPlayerPed* pPed, int area)
{
    pPed->m_nAreaCode = static_cast<unsigned char>(area);
    Command<Commands::SET_AREA_VISIBLE>(area);
}

static void GoToLab(CPlayerPed* pPed)
{
    const int index = static_cast<int>(std::distance(aAnchors.begin(), aAnchors.find(CNetworkPlayerManager::m_localPlayerId.value())));
    ShowArea(pPed, 0);
    Command<Commands::FORCE_INTERIOR_LIGHTING_FOR_PLAYER>(0, true);
    Command<Commands::REQUEST_COLLISION>(LAB_START.x, LAB_START.y);
    Command<Commands::LOAD_SCENE>(LAB_START.x, LAB_START.y, LAB_START.z + 1.0f);
    const CVector place(LAB_START.x + (index % 2 == 0 ? -0.35f : 0.35f), LAB_START.y - 0.9f * (index % 4), LAB_START.z);
    Teleport(pPed, GetFloor(place));
    pPed->m_fCurrentRotation = pPed->m_fAimingRotation = 3.14159f;  // to the other end
    pPed->SetHeading(3.14159f);
    TheCamera.RestoreWithJumpCut();
    ProtectFromFall(4000);
    me.isInLab = true;
    fPedDensity = CPopulation::PedDensityMultiplier;
    CPopulation::PedDensityMultiplier = 0.0f;
    CModLog::Write("Ovni: estas en el laboratorio");
}

// `isExact`: something else has stopped it, he has to be where he was
static void GoBack(bool hasEscaped, bool isExact)
{
    CPlayerPed* pPed = GetPlayer();
    const bool wasInLab = me.isInLab;
    me.isInLab = false;
    me.isOut = true;
    SetInvincible(false);
    CSkinSync::SetTemporary(CSkinSync::NO_TEMPORARY_SKIN);
    if (wasInLab)
    {
        Command<Commands::FORCE_INTERIOR_LIGHTING_FOR_PLAYER>(0, false);
        CPopulation::PedDensityMultiplier = fPedDensity;
    }
    if (!pPed || !wasInLab)
    {
        return;
    }
    CEmoteSync::Stop();
    Command<Commands::REQUEST_COLLISION>(me.home.x, me.home.y);
    Command<Commands::LOAD_SCENE>(me.home.x, me.home.y, me.home.z);
    ShowArea(pPed, me.homeArea);
    CVector place = me.home;
    if (me.homeArea == 0 && !isExact)
    {
        place.z += 190.0f;
        GiveWeapon(pPed, WEAPON_PARACHUTE, 1);
    }
    else
    {
        place.z += 0.3f;
    }
    Teleport(pPed, place);
    TheCamera.RestoreWithJumpCut();
    ProtectFromFall(9000);
    if (hasEscaped)
    {
        CWallet::Add(PRIZE);
        MissionHud::Passed(PRIZE);
    }
    else if (!isExact)
    {
        MissionHud::Tell(L"Los ~r~aliens~w~ se aburrieron de vos.");
    }
}

static void TellOut()
{
    aOut.insert(CNetworkPlayerManager::m_localPlayerId.value());
    Packets::Chaos::ChaosGame packet{};
    packet.startedAt = current.startedAt;
    packet.game = GAME_ESCAPE;
    packet.values[0] = 1;
    GetPacketFactory().Send(packet);
}

void CChaosAbduction::HandlePacket(const Packets::Chaos::ChaosGame& packet)
{
    if (bActive && packet.startedAt == current.startedAt && packet.values[0] == 1)
    {
        aOut.insert(packet.senderPlayerid.value.value());
    }
}

// What they have done to him

static void Experiment(CPlayerPed* pPed)
{
    static constexpr int KIDNEY = 1500;
    me.result = static_cast<int>(Roll(current, 700 + CNetworkPlayerManager::m_localPlayerId.value()) % 3);
    const int alien = CCustomSkins::GetAlien(static_cast<int>(Roll(current, 710) % 4));
    if (me.result == 0 && (alien < 0 || CCustomSkins::HasFailed(alien)))
    {
        me.result = 1;
    }
    if (me.result == 0)
    {
        CSkinSync::SetTemporary(CCustomSkins::GetModel(alien));
    }
    else if (me.result == 1)
    {
        pPed->m_fHealth = std::max(pPed->m_fHealth * 0.7f, std::min(pPed->m_fHealth, 25.0f));
        CWallet::Add(KIDNEY);
    }
    else
    {
        GiveWeapon(pPed, WEAPON_SPAS12, 50);
    }
    CSound::Play(me.result == 1 ? SOUND_BAD : SOUND_FUNNY);
}

// The host

static void SpawnAlien(int index)
{
    static constexpr int BASE_MODEL = 70;  // a scientist, for whoever hasn't got the files
    if (!LoadModel(BASE_MODEL))
    {
        return;
    }
    const float part = 0.22f + 0.66f * std::fmod(index * 0.618f, 1.0f);
    CVector place(LAB_START.x + (LAB_END.x - LAB_START.x) * part + (index % 2 == 0 ? -0.55f : 0.55f),
        LAB_START.y + (LAB_END.y - LAB_START.y) * part, LAB_START.z);
    CPed* pPed = CPopulation::AddPed(PED_TYPE_CIVMALE, BASE_MODEL, GetFloor(place), false);
    if (!pPed)
    {
        return;
    }
    const int handle = CPools::GetPedRef(pPed);
    pPed->m_fMaxHealth = pPed->m_fHealth = 55.0f;
    pPed->m_fCurrentRotation = pPed->m_fAimingRotation = 0.0f;  // they look at the ones who have just come
    pPed->SetHeading(0.0f);
    if (index % 4 == 3)
    {
        GiveWeapon(pPed, WEAPON_NIGHTSTICK, 1);
    }
    MakeFearless(pPed);
    Command<Commands::TASK_STAND_STILL>(handle, 20000);
    CChaosActors::Cast(pPed, ACTOR_ALIEN, index % 4);
    aAliens.push_back(handle);
}

static void ProcessAliens()
{
    if (!CLocalPlayer::m_bIsHost || !me.isInLab)
    {
        return;
    }
    const uint32_t now = GetTickCount();
    if (nAliensLeft > 0 && current.elapsed > LAB_AT + 900 && static_cast<int32_t>(now - nNextAlienAt) >= 0)
    {
        nNextAlienAt = now + 130;
        nAliensLeft--;
        SpawnAlien(nAliensLeft);
    }
    if (current.elapsed < ESCAPE_AT || now - nOrderedAt < 2000)
    {
        return;
    }
    nOrderedAt = now;
    for (int handle : aAliens)
    {
        CPed* pPed = CPools::GetPed(handle);
        if (!IsRandomPed(pPed) || pPed->m_pIntelligence->m_TaskMgr.FindActiveTaskByType(TASK_COMPLEX_KILL_PED_ON_FOOT))
        {
            continue;
        }
        if (CPlayerPed* pTarget = FindNearestPlayer(pPed->GetPosition(), 45.0f))
        {
            Command<Commands::TASK_KILL_CHAR_ON_FOOT>(handle, CPools::GetPedRef(pTarget));
        }
    }
}

// Everybody

static void BeginAbduction(SChaosRun& run)
{
    bActive = true;
    current = run;
    me = SMe();
    me.isIn = run.elapsed < SAUCER_AT;
    bRung = bHungUp = false;
    aAnchors.clear();
    aOut.clear();
    nHum = 0;
    aAliens.clear();
    nAliensLeft = std::min(7 + 2 * static_cast<int>(GetEverybody().size()), 15);
    nNextAlienAt = nOrderedAt = 0;
}

static void ProcessCallFromSpace()
{
    if (current.elapsed >= BEAM_AT)
    {
        if (!bHungUp)
        {
            bHungUp = true;
            CChaosCall::HangUpFromSpace();
        }
        return;
    }
    if (!bRung && current.elapsed >= RING_AT)
    {
        bRung = true;
        CChaosCall::RingFromSpace();
    }
    if (bRung)
    {
        CChaosCall::ProcessFromSpace();
    }
}

// a model from the folder of the chaos mode, < 0 - whoever plays hasn't got it
static int GetShip()
{
    static int nShip = -2;
    if (nShip == -2)
    {
        nShip = CVenues::LoadModel(L"caos", L"nave");
    }
    return nShip;
}

static CVector GetSaucerPlace(const CVector& anchor)
{
    const float come = Smooth(GetPart(SAUCER_AT, BEAM_AT - SAUCER_AT - 500));
    const float time = GetClock();
    return CVector(anchor.x + (1.0f - come) * 150.0f, anchor.y + (1.0f - come) * 95.0f,
        anchor.z + SAUCER_HEIGHT + (1.0f - come) * 85.0f + 0.5f * sinf(time * 1.3f));
}

static void ProcessHum()
{
    const bool isNeeded = current.elapsed >= SAUCER_AT && current.elapsed < LAB_AT;
    if (!isNeeded)
    {
        CSound::StopClip(nHum);
        nHum = 0;
        return;
    }
    if (nHum == 0)
    {
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_SAUCER))
        {
            nHum = CSound::PlayClip(pClip, 0.0f, true);
        }
        nHum = nHum == 0 ? -1 : nHum;
    }
    const auto anchor = aAnchors.find(CNetworkPlayerManager::m_localPlayerId.value());
    if (nHum > 0 && anchor != aAnchors.end())
    {
        CChaosActors::PlaceSound(nHum, GetSaucerPlace(anchor->second), 190.0f, 0.9f);
    }
}

// the model has to be asked for before the world is drawn
static void ShowShips()
{
    if (!bActive || current.elapsed < SAUCER_AT || current.elapsed >= LAB_AT || GetShip() < 0)
    {
        return;
    }
    std::vector<CVector> aPlaces;
    for (const auto& anchor : aAnchors)
    {
        const CVector place = GetSaucerPlace(anchor.second);
        if (std::any_of(aPlaces.begin(), aPlaces.end(), [&](const CVector& other) { return GetDistance(other, place) < SAUCER_RADIUS * 1.6f; }))
        {
            continue;
        }
        aPlaces.push_back(place);
        CMatrix matrix;
        matrix.SetRotateZ(GetClock() * 0.9f);
        matrix.pos = place;
        CVenues::ShowModel(GetShip(), matrix, 1.0f);
    }
}

static void UpdateAnchors()
{
    if (current.elapsed >= BEAM_AT)
    {
        return;
    }
    for (const auto& player : GetPlayers())
    {
        if (IsOutside(player.second))
        {
            aAnchors[player.first] = player.second->GetPosition();
        }
    }
}

static void Lift(CPlayerPed* pPed)
{
    if (!me.isLifted)
    {
        me.isLifted = true;
        CEmoteSync::Stop();
        me.homeArea = pPed->m_nAreaCode;
        me.home = pPed->GetPosition();
        if (IsInVehicle(pPed))
        {
            const CVector side = pPed->m_pVehicle->m_matrix->right;
            me.home.x -= side.x * 2.2f;
            me.home.y -= side.y * 2.2f;
            me.home.z += 0.5f;
            Teleport(pPed, me.home);
        }
        aAnchors[CNetworkPlayerManager::m_localPlayerId.value()] = me.home;
    }
    if (me.homeArea != 0 || current.elapsed < LIFT_AT)
    {
        return;  // there is a roof
    }
    const float rise = Smooth(GetPart(LIFT_AT, WHITE_AT + 900 - LIFT_AT));
    CVector place = me.home;
    place.z += rise * LIFT_HEIGHT;
    pPed->m_nPedFlags.bIsStanding = false;
    pPed->m_nPedFlags.bWasStanding = false;
    pPed->SetPosn(place);
    pPed->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
    pPed->m_fCurrentRotation += CTimer::ms_fTimeStep * 0.02f;
    pPed->m_fAimingRotation = pPed->m_fCurrentRotation;
    ProtectFromFall(3000);
}

static void ProcessLab(CPlayerPed* pPed)
{
    static uint32_t nClearedAt = 0;
    if (GetTickCount() - nClearedAt > 400)
    {
        // the army doesn't have to know that he is there
        nClearedAt = GetTickCount();
        Command<Commands::CLEAR_WANTED_LEVEL>(0);
    }
    if (me.result < 0 && current.elapsed >= RESULT_AT)
    {
        Experiment(pPed);
    }
    if (current.elapsed < ESCAPE_AT)
    {
        return;
    }
    SetInvincible(false);
    if (GetDistance(pPed->GetPosition(), CVector(LAB_END.x, LAB_END.y, LAB_END.z + 1.0f)) < 1.7f)
    {
        GoBack(true, false);
        TellOut();
    }
    else if (current.elapsed >= TIMEOUT_AT)
    {
        GoBack(false, false);
        TellOut();
    }
}

static void ProcessAbduction(SChaosRun& run)
{
    current.elapsed = run.elapsed;
    UpdateAnchors();
    ProcessHum();
    CPlayerPed* pPed = GetPlayer();
    if (me.isIn && !me.isOut)
    {
        ProcessCallFromSpace();
        if (!pPed)
        {
            // he has died: the hospital takes care of him
            if (current.elapsed >= BEAM_AT || me.isInLab)
            {
                GoBack(false, true);
                TellOut();
            }
        }
        else if (me.isInLab)
        {
            ProcessLab(pPed);
        }
        else if (current.elapsed >= BEAM_AT)
        {
            SetInvincible(true);
            Lift(pPed);
            if (current.elapsed >= LAB_AT)
            {
                GoToLab(pPed);
            }
        }
    }
    ProcessAliens();
    if (CLocalPlayer::m_bIsHost && current.elapsed > ESCAPE_AT + 2000)
    {
        const std::vector<playerid_t> aIds = GetEverybody();
        if (std::all_of(aIds.begin(), aIds.end(), [](const playerid_t& id) { return aOut.count(id.value()) != 0 || aAnchors.count(id.value()) == 0; }))
        {
            CChaosMode::FinishEarly(run.id, run.startedAt);
        }
    }
}

static void EndAbduction(SChaosRun&)
{
    if (me.isIn && !me.isOut)
    {
        CChaosCall::HangUpFromSpace();
        GoBack(false, current.elapsed < TIMEOUT_AT - 1500);
    }
    CSound::StopClip(nHum);
    nHum = 0;
    aAliens.clear();  // nobody is there anymore, so the game removes them
    nAliensLeft = 0;
    bActive = false;
}

static bool CanStart()
{
    CPlayerPed* pPed = GetPlayer();
    return pPed && IsOutside(pPed) && CGame::currArea == 0 && !IsSwimming(pPed);
}

// What is seen

void CChaosAbduction::DrawInWorld()
{
    if (!bActive)
    {
        return;
    }
    const float time = GetClock();
    if (current.elapsed >= SAUCER_AT && current.elapsed < LAB_AT)
    {
        std::vector<CVector> aSaucers;
        const float power = 0.35f + 0.65f * Smooth(GetPart(SAUCER_AT + 2500, 1500));
        const float light = Smooth(GetPart(BEAM_AT, 700));
        for (const auto& anchor : aAnchors)
        {
            const CVector place = GetSaucerPlace(anchor.second);
            // the ones who are together share it
            const bool isShared = std::any_of(aSaucers.begin(), aSaucers.end(), [&](const CVector& other) { return GetDistance(other, place) < SAUCER_RADIUS * 1.6f; });
            if (!isShared)
            {
                aSaucers.push_back(place);
                const float tilt = 0.10f * (1.0f - Smooth(GetPart(SAUCER_AT, BEAM_AT - SAUCER_AT))) + 0.02f;
                if (GetShip() < 0)
                {
                    C3dShapes::AddSaucer(place, SAUCER_RADIUS, time * 0.9f, tilt, power, time);
                }
                CCoronas::RegisterCorona(CORONA_ID + anchor.first % 64, nullptr, 90, 255, 140, static_cast<unsigned char>(120.0f + 100.0f * light),
                    CVector(place.x, place.y, place.z - SAUCER_RADIUS * 0.2f), 5.0f + 5.0f * light, 450.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0,
                    0.0f, false, 1.5f, 0, 255.0f, false, false);
            }
            if (light > 0.0f)
            {
                const CVector top(anchor.second.x, anchor.second.y, place.z - SAUCER_RADIUS * 0.17f);
                const CVector bottom(anchor.second.x, anchor.second.y, anchor.second.z - 1.0f);
                C3dShapes::AddBeam(top, bottom, 1.6f, 4.2f, {70.0f, 255.0f, 130.0f, 255.0f * light}, time);
            }
        }
    }
    if (me.isInLab && current.elapsed >= ESCAPE_AT)
    {
        C3dShapes::AddPortal(CVector(LAB_END.x, LAB_END.y, LAB_END.z + 1.15f), 1.25f, {90.0f, 255.0f, 220.0f, 255.0f}, time);
    }
}

static void Cover(const SShapeColor& color)
{ Shapes::Box(0.0f, 0.0f, static_cast<float>(RsGlobal.maximumWidth), static_cast<float>(RsGlobal.maximumHeight), color); }

void CChaosAbduction::Draw()
{
    if (!bActive || !me.isIn)
    {
        return;
    }
    // the sky gets green, slowly
    const float green = Smooth(GetPart(SAUCER_AT - 2500, 4000)) * (current.elapsed < LAB_AT ? 1.0f : 0.0f);
    if (green > 0.0f)
    {
        Cover({30.0f, 190.0f, 80.0f, 0.17f * green});
    }
    if (me.isInLab)
    {
        Cover({40.0f, 255.0f, 150.0f, 0.05f + 0.02f * sinf(GetClock() * 1.5f)});
    }
    // everything goes white and comes back, without any flash
    const float white = current.elapsed < LAB_AT ? Smooth(GetPart(WHITE_AT, LAB_AT - WHITE_AT)) : 1.0f - Smooth(GetPart(LAB_AT + 500, 1800));
    if (white > 0.0f && !me.isOut)
    {
        Cover({235.0f, 255.0f, 240.0f, white});
    }
    Shapes::Flush();

    if (!me.isInLab)
    {
        return;
    }
    if (current.elapsed > LAB_AT + 2200 && current.elapsed < RESULT_AT)
    {
        CChaosHud::DrawMessage(L"{9affc8}EXPERIMENTO CON HUMANOS N\u00BA " + std::to_wstring(1000 + Roll(current, 720) % 9000), 0.24f);
    }
    else if (current.elapsed >= RESULT_AT && current.elapsed < ESCAPE_AT)
    {
        static const wchar_t* aResults[] = {L"{9affc8}\u00A1TE CONVIRTIERON EN ALIEN!", L"{ff7a6a}TE SACARON UN RI\u00D1\u00D3N {ffffff}(te dieron $1.500)",
            L"{ffe28c}SE OLVIDARON UNA ESCOPETA. ES TUYA"};
        CChaosHud::DrawMessage(aResults[std::clamp(me.result, 0, 2)], 0.24f);
    }
    else if (current.elapsed >= ESCAPE_AT)
    {
        const int seconds = static_cast<int>((TIMEOUT_AT - std::min(current.elapsed, TIMEOUT_AT)) / 1000);
        CPlayerPed* pPed = GetPlayer();
        const int distance = pPed ? static_cast<int>(GetDistance(pPed->GetPosition(), LAB_END)) : 0;
        wchar_t clock[16];
        swprintf(clock, std::size(clock), L"%d:%02d", seconds / 60, seconds % 60);
        MissionHud::DrawValue(0, L"Tiempo", clock, seconds < 15 ? HUD_COLOUR_RED : HUD_COLOUR_BLUELIGHT);
        MissionHud::DrawValue(1, L"Portal", std::to_wstring(distance) + L" m", HUD_COLOUR_WHITE);
        static uint32_t nToldAt = 0;
        if (nToldAt == 0 || GetTickCount() - nToldAt > 60000)
        {
            nToldAt = std::max<uint32_t>(GetTickCount(), 1);
            MissionHud::Tell(L"Escap\u00E1: lleg\u00E1 al ~y~portal~w~ antes de que se termine el tiempo.", 8.0f);
        }
    }
}

static const SChaosEffect aEffects[] = {
    {CChaosAbduction::EFFECT, L"N\u00FAmero desconocido", DURATION_MS, CHAOS_GROUP_CALL, false, BeginAbduction, ProcessAbduction, EndAbduction, 0, CanStart},
};

const SChaosEffect* CChaosAbduction::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
