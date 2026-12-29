#include "stdafx.h"
#include "CErrand.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CCurse.h"
#include "CCustomSkins.h"
#include "CEmoteSync.h"
#include "CErrandCrew.h"
#include "CErrandPlaces.h"
#include "CErrandVoices.h"
#include "CLocalPeds.h"
#include "CModLog.h"
#include "CMountain.h"
#include "CSceneTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CUnicode.h"
#include "CVenues.h"
#include "CWallet.h"
#include "UI/CBigFont.h"
#include "UI/CChat.h"
#include "UI/CShapes.h"
#include "CChaosActions.h"
#include <map>

using namespace ChaosTools;
using namespace ErrandShared;
using namespace ErrandPlaces;
using SceneTools::FindFloor;
using SceneTools::Look;
using SceneTools::Smooth;

static constexpr int TRAMP_MODEL = 137;
static constexpr int EMOTE_DIG = 90;
static constexpr float SEEN_FROM = 95.0f;
static constexpr float TALK_DISTANCE = 3.4f;
static constexpr float DIG_DISTANCE = 2.6f;
static constexpr float SCENE_DISTANCE = 110.0f;
static constexpr float RETURN_DISTANCE = 24.0f;
static constexpr uint32_t WAIT_FOR_OTHERS_MS = 60000;
static constexpr uint32_t NEWS_AFTER_MS = 75000;
static constexpr int FLAME_AMMO = 400;

static Packets::Errand::ErrandState state;
static bool bKnown = false;
static bool bKeyDown = false;
static uint32_t nToldAt = 0;

static void Tell(int event, int place = 0, int value = 0)
{
    Packets::Errand::ErrandEvent packet{};
    packet.event = event;
    packet.place = place;
    packet.value = std::clamp(value, 0, MAX_VALUE);
    GetPacketFactory().Send(packet);
}

// it begins a moment after the packet, so it can be in the future
static float GetStageTime()
{ return state.startedAt == 0 ? 100000.0f : static_cast<int32_t>(g_serverTime - state.startedAt) / 1000.0f; }

static bool IsElsewhere()  // in one of the missions of the game
{ return CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running || CMountain::IsInScene(); }

static int CountPlayersNear(const CVector& place, float distance)
{
    const auto aPlayers = GetPlayers();
    return static_cast<int>(std::count_if(aPlayers.begin(), aPlayers.end(),
        [&](const auto& player) { return GetDistance(player.second->GetPosition(), place) < distance; }));
}

// Smoke, fire and the things that aren't in the game

struct SFx
{
    int handle = -1;
    uint32_t askedAt = 0;
};

static void StopFx(SFx& fx)
{
    if (fx.handle != -1)
    {
        Command<Commands::KILL_FX_SYSTEM>(fx.handle);
        fx.handle = -1;
    }
}

static void KeepFx(SFx& fx, const char* name, const CVector& place, bool isNeeded)
{
    if (!isNeeded)
    {
        StopFx(fx);
        return;
    }
    if (fx.handle != -1 || GetTickCount() - fx.askedAt < 3000)
    {
        return;
    }
    fx.askedAt = GetTickCount();
    Command<Commands::CREATE_FX_SYSTEM>(name, place.x, place.y, place.z, 1, &fx.handle);
    if (fx.handle != -1)
    {
        Command<Commands::PLAY_FX_SYSTEM>(fx.handle);
    }
}

static void PlayFxOnce(const char* name, const CVector& place)
{
    int handle = -1;
    Command<Commands::CREATE_FX_SYSTEM>(name, place.x, place.y, place.z, 1, &handle);
    if (handle != -1)
    {
        Command<Commands::PLAY_AND_KILL_FX_SYSTEM>(handle);
    }
}

static void ShowModel(const wchar_t* name, int& model, const CVector& place, float heading, float size = 1.0f)
{
    if (model == -2)
    {
        model = CVenues::LoadModel(L"caos", name);
    }
    CMatrix matrix;
    matrix.SetRotateZ(heading);
    matrix.right *= size;
    matrix.up *= size;
    matrix.at *= size;
    matrix.pos = place;
    const bool isDark = CClock::ms_nGameClockHours >= 21 || CClock::ms_nGameClockHours < 6;
    CVenues::ShowModel(model, matrix, isDark ? 0.55f : 0.95f);
}

// The tramp. He is in the same place in all the scenes, each player has got his own one

static CPed* pTramp = nullptr;
static uint32_t nTrampAt = 0;
static SFx stoveFire;
static CVector vecTramp;
static CVector vecPot;
static int nPot = -2;
static int nBag = -2;
static int nMound = -2;
static int nFrying = 0;

static bool IsTrampReal()
{
    if (pTramp && !CLocalPeds::IsOurs(pTramp))
    {
        pTramp = nullptr;
    }
    return pTramp != nullptr;
}

static void KeepTramp(bool isNeeded)
{
    if (!isNeeded)
    {
        if (IsTrampReal())
        {
            CLocalPeds::Destroy(pTramp);
        }
        return;
    }
    if (IsTrampReal() || GetTickCount() - nTrampAt < 700)
    {
        return;
    }
    nTrampAt = GetTickCount();
    vecTramp = FindFloor(HOBO);
    pTramp = CLocalPeds::Create(TRAMP_MODEL, CCustomSkins::FindHidden(L"vagabundo"), vecTramp + CVector(0.0f, 0.0f, 1.0f), HOBO_HEADING, 0);
}

// the pot with the oil
static void KeepStove(bool isNeeded, const CVector& viewer)
{
    static bool bHasFloor = false;
    const float distance = GetDistance(viewer, POT);
    isNeeded = isNeeded && distance < 120.0f && CGame::currArea == 0;
    if (!isNeeded)
    {
        bHasFloor = false;
        StopFx(stoveFire);
        CSound::StopClip(nFrying);
        nFrying = 0;
        return;
    }
    if (!bHasFloor)
    {
        vecPot = FindFloor(POT);
        bHasFloor = true;
    }
    ShowModel(L"olla", nPot, vecPot, 0.6f);
    KeepFx(stoveFire, "fire", vecPot + CVector(0.0f, 0.0f, 0.1f), true);
    if (nFrying == 0)
    {
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_FRYING))
        {
            nFrying = CSound::PlayClip(pClip, 0.0f, true);
        }
    }
    CChaosActors::PlaceSound(nFrying, vecPot, 32.0f, 0.55f);
}

// The scenes. Everybody who is there sees them at the same time

enum eScene
{
    SCENE_NONE,
    SCENE_OFFER,
    SCENE_RETURN,
    SCENE_LAST,
};

static eScene nScene = SCENE_NONE;
static uint32_t nSceneAt = 0;  // server time
static int nStep = -1;
static CPed* apRising[3]{};
static uint32_t nNewsAt = 0;

static constexpr float LINE_PAUSE = 0.5f;
static constexpr float RISE_S = 5.0f;
static constexpr float SCENE_BEGINS_AT = 0.9f;

static float GetSceneTime()
{ return static_cast<int32_t>(g_serverTime - nSceneAt) / 1000.0f; }

static float GetLineBegin(eVoice first, int line)
{
    float time = SCENE_BEGINS_AT;
    for (int i = 0; i < line; i++)
    {
        time += CErrandVoices::GetLength(static_cast<eVoice>(first + i)) + LINE_PAUSE;
    }
    return time;
}

static float GetReturnLength()  // also for whoever doesn't see it: nobody comes out before
{ return GetLineBegin(VOICE_RETURN_FIRST, 4) + RISE_S; }

static constexpr float VANISHES_AFTER = 0.7f;
static constexpr float CLEARS_FOR = 6.5f;

static float GetVanishTime()
{ return SCENE_BEGINS_AT + 1.4f + CErrandVoices::GetLength(VOICE_TASTE) + 1.6f + CErrandVoices::GetLength(VOICE_LAST_WORDS) + VANISHES_AFTER; }

static bool IsStep(int step)  // only the first time
{
    if (nStep >= step)
    {
        return false;
    }
    nStep = step;
    return true;
}

static CVector Around(float angle, float distance, float height)
{ return SceneTools::GetAround(vecTramp, HOBO_HEADING, angle, distance, height); }

static void DestroyRising()
{
    for (CPed*& pPed : apRising)
    {
        if (pPed)
        {
            CLocalPeds::Destroy(pPed);
        }
    }
}

static void BeginScene(eScene scene)
{
    nScene = scene;
    nSceneAt = state.startedAt;
    nStep = -1;
    vecTramp = FindFloor(HOBO);
    CEmoteSync::Stop();
    SceneTools::Begin();
    CModLog::Write("Milanesas: empieza la escena %d", scene);
}

static void EndScene()
{
    if (nScene == SCENE_NONE)
    {
        return;
    }
    nScene = SCENE_NONE;
    DestroyRising();
    CErrandVoices::Stop();
    SceneTools::End();
}

static void Talk(const char* anim, const char* file)
{
    if (IsTrampReal())
    {
        CLocalPeds::PlayAnim(pTramp, anim, file, 4.0f, true, false);
    }
}

static void PlayOffer()
{
    static const CVector aFrom[] = {CVector(0.45f, 3.3f, 1.65f), CVector(-0.3f, 1.7f, 1.6f), CVector(-0.9f, 5.0f, 2.2f), CVector(0.25f, 1.5f, 1.55f),
        CVector(0.0f, 1.1f, 1.6f)};
    static constexpr int LINES = 5;
    const float time = GetSceneTime();
    for (int line = 0; line < LINES; line++)
    {
        if (time >= GetLineBegin(VOICE_OFFER_FIRST, line) - 0.3f && IsStep(line * 2))
        {
            const CVector& from = aFrom[line];
            Look(Around(from.x, from.y, from.z), Around(0.0f, 0.0f, from.y < 2.0f ? 1.5f : 1.2f));
        }
        if (time >= GetLineBegin(VOICE_OFFER_FIRST, line) && IsStep(line * 2 + 1))
        {
            CErrandVoices::Say(static_cast<eVoice>(VOICE_OFFER_FIRST + line));
            Talk("IDLE_CHAT", "PED");
        }
    }
    if (time > GetLineBegin(VOICE_OFFER_FIRST, LINES))
    {
        EndScene();
        CSound::Play(SOUND_MENU_CHOOSE);
        CChaosHud::Announce(L"Ten\u00E9s las bolsas. Escrib\u00ED /milanesas para ver las pistas");
    }
}

static void PlayReturn()
{
    static constexpr int LINES = 4;
    const float time = GetSceneTime();
    const SErrandPlace& place = aPlaces[SITE_FIGHT];
    for (int line = 0; line < LINES; line++)
    {
        const float begin = GetLineBegin(VOICE_RETURN_FIRST, line);
        if (time >= begin - 0.3f && IsStep(line * 2))
        {
            if (line == 1)
            {
                // the graves with their light, from the gate
                Look(GATE_VIEW, FindFloor(place.centre) + CVector(0.0f, 0.0f, 1.0f));
            }
            else
            {
                static const CVector aFrom[] = {CVector(0.5f, 4.2f, 1.5f), CVector(), CVector(-0.35f, 2.0f, 1.55f), CVector(0.12f, 1.05f, 1.62f)};
                Look(Around(aFrom[line].x, aFrom[line].y, aFrom[line].z), Around(0.0f, 0.0f, line == 0 ? 1.2f : 1.55f));
            }
        }
        if (time >= begin && IsStep(line * 2 + 1))
        {
            CErrandVoices::Say(static_cast<eVoice>(VOICE_RETURN_FIRST + line));
            Talk("IDLE_CHAT", "PED");
        }
    }
    // they come up slowly
    const float rise = time - GetLineBegin(VOICE_RETURN_FIRST, LINES);
    if (rise > -0.2f && IsStep(LINES * 2))
    {
        const CVector first = FindFloor(place.aSpots[0]);
        const CVector from = SceneTools::GetAround(first, place.heading, -0.35f, 4.6f, 0.7f);
        Look(from, FindFloor(place.aSpots[1]) + CVector(0.0f, 0.0f, 0.7f));
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_DEAD_1))
        {
            CSound::PlayClip(pClip, 0.9f);
        }
    }
    if (rise > 0.0f)
    {
        for (int i = 0; i < static_cast<int>(std::size(apRising)); i++)
        {
            const CVector floor = FindFloor(place.aSpots[i]);
            if (!apRising[i] && IsStep(LINES * 2 + 1 + i))
            {
                wchar_t name[16];
                swprintf(name, std::size(name), L"muerto%d", i + 1);
                apRising[i] = CLocalPeds::Create(78, CCustomSkins::FindHidden(name), floor - CVector(0.0f, 0.0f, 1.2f), place.heading + 0.4f * (i - 1), 0);
                PlayFxOnce("wallbust", floor);
            }
            if (apRising[i] && CLocalPeds::IsOurs(apRising[i]))
            {
                const float part = Smooth((rise - 0.5f * i) / (RISE_S - 1.3f));
                apRising[i]->SetPosn(floor + CVector(0.05f * std::sin(rise * 9.0f + i), 0.0f, -1.2f + 2.2f * part));
            }
        }
    }
    if (time > GetReturnLength())
    {
        EndScene();
        CChaosHud::Announce(L"Est\u00E1n empanados: las balas casi no les hacen nada. \u00A1Agarr\u00E1 el lanzallamas de la olla y fre\u00EDlos!");
        CSound::Play(SOUND_BAD);
    }
}

static void PlayLast()
{
    const float time = GetSceneTime();
    const float words = SCENE_BEGINS_AT + 1.4f + CErrandVoices::GetLength(VOICE_TASTE) + 1.6f;
    if (IsStep(0))
    {
        Look(Around(0.6f, 3.6f, 1.2f), Around(0.0f, 0.0f, 1.1f));
        Talk("IDLE_stance", "PED");
    }
    if (time > SCENE_BEGINS_AT + 1.4f && IsStep(1))
    {
        CErrandVoices::Say(VOICE_TASTE);
        if (IsTrampReal())
        {
            CLocalPeds::PlayAnim(pTramp, "EAT_Burger", "FOOD", 4.0f, false, false);
        }
    }
    if (time > words - 0.9f && IsStep(2))
    {
        Look(Around(-0.12f, 1.15f, 1.62f), Around(0.0f, 0.0f, 1.58f));
    }
    if (time > words && IsStep(3))
    {
        CErrandVoices::Say(VOICE_LAST_WORDS);
        Talk("IDLE_CHAT", "PED");
    }
    if (time > GetVanishTime() && IsStep(4))
    {
        PlayFxOnce("wallbust", vecTramp + CVector(0.0f, 0.0f, 0.8f));
        KeepTramp(false);
        CSound::Play(SOUND_POP);
        Look(Around(0.8f, 9.0f, 1.0f), Around(0.0f, 0.0f, 7.0f));  // the sky
    }
    if (time > GetVanishTime() + CLEARS_FOR)
    {
        EndScene();
    }
}

static void PlayScene()
{
    switch (nScene)
    {
        case SCENE_OFFER:
            PlayOffer();
            break;
        case SCENE_RETURN:
            PlayReturn();
            break;
        case SCENE_LAST:
            PlayLast();
            break;
        default:
            break;
    }
}

// Somebody who wants to earn some money

static std::wstring sPrompt;
static float fPromptPart = -1.0f;

static void ProcessOffer(CPlayerPed* pPlayer)
{
    static uint32_t nGreetedAt = 0;
    const int hour = CClock::ms_nGameClockHours;
    const float distance = GetDistance(pPlayer->GetPosition(), HOBO);
    const bool isThere = hour >= 13 && hour < 17 && distance < SEEN_FROM && CGame::currArea == 0;
    KeepTramp(isThere);
    KeepStove(isThere, pPlayer->GetPosition());
    if (!isThere || !IsTrampReal() || IsElsewhere())
    {
        return;
    }
    const uint32_t now = GetTickCount();
    if (distance < 13.0f && (nGreetedAt == 0 || now - nGreetedAt > 30000))
    {
        nGreetedAt = std::max<uint32_t>(now, 1);
        CErrandVoices::Say(VOICE_HELLO, pTramp);
        CLocalPeds::PlayAnim(pTramp, "IDLE_CHAT", "PED", 4.0f, true, false);
    }
    if (distance < TALK_DISTANCE && !IsInVehicle(pPlayer))
    {
        sPrompt = L"{ffc850}Y{ffffff}  Aceptar el trabajo";
        if (bKeyDown && now - nToldAt > 1500)
        {
            nToldAt = now;
            Tell(EVENT_ACCEPT);
        }
    }
}

// The cemeteries

struct SSite
{
    SFx smoke;
    CVector grave;
    bool hasFloor = false;
    uint32_t arrivedAt = 0;
};

static SSite aSites[SITE_COUNT];
static uint32_t nDugAt = 0;
static uint32_t nHurtAt = 0;
static float fLastHealth = 0.0f;
static bool bDigging = false;

static void StopDigging()
{
    if (bDigging)
    {
        bDigging = false;
        CEmoteSync::Stop();
    }
}

static void ProcessDigging(int site, CPlayerPed* pPlayer)
{
    const auto& where = state.aPlaces[site];
    const uint32_t now = GetTickCount();
    const std::wstring key = L"{ffc850}Y{ffffff}  ";
    if (where.isStolen)
    {
        sPrompt = L"{ff6a5a}Se llevaron la bolsa. {ffffff}Corr\u00E9 al hippie y tocalo";
        StopDigging();
        return;
    }
    if (IsTaken(site) && where.hasBegun && where.waiting + where.alive > 0)
    {
        sPrompt = L"{ff6a5a}Est\u00E1n usando el pozo. {ffffff}Primero hay que sacarlos";
        StopDigging();
        return;
    }
    fPromptPart = static_cast<float>(where.progress) / DIG_STEPS;
    sPrompt = key + (where.progress == 0 ? L"Manten\u00E9 apretado para enterrar las milanesas" : L"Segu\u00ED cavando");
    if (!bKeyDown || (nHurtAt != 0 && now - nHurtAt < 1100))
    {
        StopDigging();
        return;
    }
    if (!bDigging)
    {
        bDigging = true;
        CVector way = aSites[site].grave - pPlayer->GetPosition();
        pPlayer->m_fAimingRotation = pPlayer->m_fCurrentRotation = std::atan2(-way.x, way.y);
        CEmoteSync::Start(EMOTE_DIG);
        nDugAt = now;
        return;
    }
    if (now - nDugAt < DIG_STEP_MS)
    {
        return;
    }
    nDugAt = now;
    Tell(EVENT_DIG, site, std::max(CountPlayersNear(aSites[site].grave, 60.0f), 1));
    if (const ClipPtr pClip = CChaosFiles::GetClip(rand() % 2 == 0 ? FILE_DIG_1 : FILE_DIG_2))
    {
        CSound::PlayClip(pClip, 0.55f);
    }
    if (site == SITE_VINEWOOD && CErrandCrew::IsWatched(pPlayer->GetPosition(), 17.0f))
    {
        static uint32_t nSeenAt = 0;
        if (nSeenAt == 0 || now - nSeenAt > 25000)
        {
            nSeenAt = std::max<uint32_t>(now, 1);
            CErrandVoices::Say(VOICE_GUARD, CChaosActors::Find(ChaosShared::ACTOR_GUARD));
            CChaosActions::SetWanted(2);
        }
    }
}

// Whoever only looks

static CPed* pWitness = nullptr;
static uint32_t nWitnessAt = 0;
static bool bWitnessed = false;

static void ProcessWitness(CPlayerPed* pPlayer)
{
    static constexpr float STANDS_S = 3.6f;
    static constexpr float RUNS_S = 7.0f;
    if (pWitness && !CLocalPeds::IsOurs(pWitness))
    {
        pWitness = nullptr;
    }
    if (!bWitnessed && state.aPlaces[SITE_GHOST_TOWN].progress >= DIG_STEPS / 2 && !(state.done & 1 << SITE_GHOST_TOWN) &&
        GetDistance(pPlayer->GetPosition(), aPlaces[SITE_GHOST_TOWN].centre) < 60.0f)
    {
        bWitnessed = true;
        nWitnessAt = GetTickCount();
        const CVector to = aSites[SITE_GHOST_TOWN].grave - WITNESS;
        pWitness = CLocalPeds::Create(WITNESS_MODEL, -1, FindFloor(WITNESS) + CVector(0.0f, 0.0f, 1.0f), std::atan2(-to.x, to.y), 0);
        CErrandVoices::Say(VOICE_WITNESS, pWitness);
        if (pWitness)
        {
            CLocalPeds::PlayAnim(pWitness, "IDLE_CHAT", "PED", 4.0f, true, false);
        }
    }
    if (!pWitness)
    {
        return;
    }
    const float time = (GetTickCount() - nWitnessAt) / 1000.0f - STANDS_S;
    if (time > RUNS_S)
    {
        CLocalPeds::Destroy(pWitness);
        return;
    }
    if (time > 0.0f)
    {
        static CPed* pRunning = nullptr;
        if (pRunning != pWitness)
        {
            pRunning = pWitness;
            CLocalPeds::PlayAnim(pWitness, "sprint_panic", "PED", 8.0f, true, false);
        }
        CVector way = WITNESS_GOES - WITNESS;
        way *= 1.0f / std::max(way.Magnitude(), 0.1f);
        const CVector place = FindFloor(WITNESS + way * (6.4f * time));
        const float heading = std::atan2(-way.x, way.y);
        pWitness->m_fCurrentRotation = pWitness->m_fAimingRotation = heading;
        pWitness->SetPosn(place + CVector(0.0f, 0.0f, 1.0f));
        pWitness->SetHeading(heading);
    }
}

static CPed* apCrew[2]{};  // of the television

static void ProcessReporter(CPlayerPed* pPlayer)
{
    static uint32_t nTalkedAt = 0;
    static int nLine = 0;
    const float distance = GetDistance(pPlayer->GetPosition(), REPORTER);
    const bool isNeeded = state.stage == STAGE_DELIVER && !(state.done & 1 << SITE_VINEWOOD) && distance < SEEN_FROM && CGame::currArea == 0;
    static uint32_t nMadeAt = 0;
    for (int i = 0; i < 2; i++)
    {
        if (apCrew[i] && !CLocalPeds::IsOurs(apCrew[i]))
        {
            apCrew[i] = nullptr;
        }
        if (!isNeeded && apCrew[i])
        {
            CLocalPeds::Destroy(apCrew[i]);
        }
        else if (isNeeded && !apCrew[i] && GetTickCount() - nMadeAt > 800)
        {
            nMadeAt = GetTickCount();
            const CVector place = i == 0 ? REPORTER : SceneTools::GetAround(REPORTER, REPORTER_HEADING, 0.0f, 2.6f, 0.0f);
            apCrew[i] = CLocalPeds::Create(i == 0 ? 187 : 60, -1, FindFloor(place) + CVector(0.0f, 0.0f, 1.0f), REPORTER_HEADING + (i == 0 ? 0.0f : 3.14159f), 0);
            if (apCrew[i])
            {
                CLocalPeds::PlayAnim(apCrew[i], i == 0 ? "IDLE_CHAT" : "IDLE_stance", "PED", 4.0f, true, false);
            }
        }
    }
    if (!isNeeded || !apCrew[0] || distance > 34.0f || CErrandVoices::IsTalking() || GetTickCount() - nTalkedAt < 9000)
    {
        return;
    }
    nTalkedAt = GetTickCount();
    // the last one is for whoever is digging
    const bool isDug = state.aPlaces[SITE_VINEWOOD].progress > 3;
    CErrandVoices::Say(isDug && nLine != 3 ? VOICE_REPORTER_LAST : static_cast<eVoice>(VOICE_REPORTER_FIRST + nLine % 3), apCrew[0]);
    nLine = isDug && nLine != 3 ? 3 : (nLine + 1) % 3;
}

// the first time that somebody of each group is seen
static void ProcessGroups()
{
    static uint32_t aSaidAt[4]{};
    static constexpr struct
    {
        int actor;
        eVoice first;
        eVoice second;
    } aGroups[] = {{ChaosShared::ACTOR_PRIEST, VOICE_PRIEST, VOICE_PRIEST_2}, {ChaosShared::ACTOR_HIPPIE, VOICE_HIPPIE, VOICE_HIPPIE},
        {ChaosShared::ACTOR_THIEF, VOICE_THIEF, VOICE_THIEF}, {ChaosShared::ACTOR_SOY, VOICE_SOY, VOICE_SOY_2}};
    for (size_t i = 0; i < std::size(aGroups); i++)
    {
        const uint32_t now = GetTickCount();
        if (CErrandVoices::IsTalking() || (aSaidAt[i] != 0 && now - aSaidAt[i] < 17000))
        {
            continue;
        }
        CPed* pPed = CChaosActors::Find(aGroups[i].actor);
        if (!pPed || !pPed->IsAlive() || GetDistance(pPed->GetPosition(), TheCamera.GetPosition()) > 26.0f)
        {
            continue;
        }
        CErrandVoices::Say(aSaidAt[i] == 0 || now - aSaidAt[i] > 120000 || rand() % 2 == 0 ? aGroups[i].first : aGroups[i].second, pPed);
        aSaidAt[i] = std::max<uint32_t>(now, 1);
    }
}

static void ProcessSites(CPlayerPed* pPlayer)
{
    const CVector position = pPlayer->GetPosition();
    const uint32_t now = GetTickCount();
    bool isAtGrave = false;
    for (int i = 0; i < SITE_COUNT; i++)
    {
        SSite& site = aSites[i];
        const bool isDone = (state.done & 1 << i) != 0;
        const float distance = GetDistance(position, aPlaces[i].grave);
        const bool isNear = distance < 160.0f && CGame::currArea == 0;
        if (!isNear)
        {
            site.hasFloor = false;
            StopFx(site.smoke);
            continue;
        }
        if (!site.hasFloor && distance < 110.0f)
        {
            site.grave = FindFloor(aPlaces[i].grave);
            site.hasFloor = true;
        }
        if (!site.hasFloor)
        {
            continue;
        }
        const bool isOpen = state.stage == STAGE_DELIVER && !isDone;
        KeepFx(site.smoke, "vent2", site.grave + CVector(0.0f, 0.0f, 0.1f), isOpen);
        if (isDone || state.aPlaces[i].progress > 0)
        {
            ShowModel(L"tumba", nMound, site.grave - CVector(0.0f, 0.0f, isDone ? 0.0f : 0.22f * (1.0f - static_cast<float>(state.aPlaces[i].progress) / DIG_STEPS)),
                aPlaces[i].heading, 1.4f);
        }
        if (!isOpen || IsElsewhere())
        {
            continue;
        }
        if (!state.aPlaces[i].hasBegun && (i == SITE_VINEWOOD || i == SITE_PALOMINO) && distance < 80.0f && now - site.arrivedAt > 4000)
        {
            site.arrivedAt = now;
            Tell(EVENT_ARRIVE, i, std::max(CountPlayersNear(aPlaces[i].centre, 120.0f), 1));
        }
        if (GetDistance(position, site.grave + CVector(0.0f, 0.0f, 1.0f)) < DIG_DISTANCE && !IsInVehicle(pPlayer))
        {
            isAtGrave = true;
            ProcessDigging(i, pPlayer);
        }
    }
    if (!isAtGrave)
    {
        StopDigging();
    }
    ProcessWitness(pPlayer);
    ProcessReporter(pPlayer);
}

// the bag in the hand of everybody who has come on foot
static void ShowBags()
{
    static constexpr unsigned int RIGHT_HAND = 24;
    if (state.stage != STAGE_DELIVER)
    {
        return;
    }
    const auto show = [](CPed* pPed)
    {
        RwV3d hand{};
        pPed->GetBonePosition(hand, RIGHT_HAND, true);
        const CVector place(hand.x, hand.y, hand.z - 0.1f);
        if (GetDistance(place, pPed->GetPosition()) < 1.4f)
        {
            ShowModel(L"bolsa", nBag, place, pPed->m_fCurrentRotation);
        }
    };
    for (int i = 0; i < SITE_COUNT; i++)
    {
        if (state.done & 1 << i || GetDistance(TheCamera.GetPosition(), aPlaces[i].centre) > 130.0f)
        {
            continue;
        }
        if (state.aPlaces[i].isStolen)
        {
            CPed* pThief = CChaosActors::Find(ChaosShared::ACTOR_THIEF);
            if (pThief && pThief->IsAlive())
            {
                show(pThief);
            }
            continue;
        }
        for (const auto& player : GetPlayers())
        {
            if (!IsInVehicle(player.second) && player.second->GetWeapon().m_eWeaponType == WEAPON_UNARMED &&
                GetDistance(player.second->GetPosition(), aPlaces[i].centre) < aPlaces[i].reach + 25.0f)
            {
                show(player.second);
            }
        }
    }
}

// They wait for whoever has fed them

static SFx aGraveSmoke[3];

static bool IsAnybodyMissing()
{
    for (const auto& playerid : GetEverybody())
    {
        CPlayerPed* pPed = FindPed(playerid);
        if (!pPed || GetDistance(pPed->GetPosition(), HOBO) > 75.0f)
        {
            return true;
        }
    }
    return false;
}

static void ProcessReturn(CPlayerPed* pPlayer)
{
    static uint32_t nWaitingAt = 0;
    static uint32_t nHintAt = 0;
    const uint32_t now = GetTickCount();
    const float distance = GetDistance(pPlayer->GetPosition(), HOBO);
    if (distance > RETURN_DISTANCE || CGame::currArea != 0 || IsElsewhere() || GetStageTime() * 1000.0f < WAKE_UP_MS + 500)
    {
        nWaitingAt = 0;
        return;
    }
    nWaitingAt = nWaitingAt == 0 ? std::max<uint32_t>(now, 1) : nWaitingAt;
    if (IsAnybodyMissing() && now - nWaitingAt < WAIT_FOR_OTHERS_MS)
    {
        if (nHintAt == 0 || now - nHintAt > 12000)
        {
            nHintAt = std::max<uint32_t>(now, 1);
            CChaosHud::Announce(L"Est\u00E1 esperando a los dem\u00E1s para pagarles");
        }
        return;
    }
    if (now - nToldAt > 3000)
    {
        nToldAt = now;
        Tell(EVENT_RETURN, SITE_FIGHT, std::max(CountPlayersNear(HOBO, 130.0f), 1));
    }
}

// the oil is the only thing that can stop them
static void ProcessFlames(CPlayerPed* pPlayer)
{
    static uint32_t nTakenAt = 0;
    if (state.stage != STAGE_FIGHT || nScene != SCENE_NONE || IsInVehicle(pPlayer) || GetDistance(pPlayer->GetPosition(), vecPot + CVector(0.0f, 0.0f, 1.0f)) > 2.6f)
    {
        return;
    }
    const CWeapon& weapon = pPlayer->m_aWeapons[7];  // where the big ones are
    const bool hasEnough = weapon.m_eWeaponType == WEAPON_FTHROWER && weapon.m_nTotalAmmo > static_cast<unsigned int>(FLAME_AMMO / 3);
    if (hasEnough || (nTakenAt != 0 && GetTickCount() - nTakenAt < 4000))
    {
        return;
    }
    nTakenAt = std::max<uint32_t>(GetTickCount(), 1);
    if (GiveWeapon(pPlayer, WEAPON_FTHROWER, FLAME_AMMO))
    {
        CSound::Play(SOUND_GOOD);
        CChaosHud::Announce(L"\u00A1A fre\u00EDrlos!");
    }
}

// What is left of them, well done. Each player has got his own ones

struct SMeal
{
    CVector place;
    uint32_t bornAt = 0;
};

static std::vector<SMeal> aMeals;
static std::map<int, CVector> aDead;  // handle -> where he was

static void ProcessDead(CPlayerPed* pPlayer)
{
    static uint32_t nGroanAt = 0;
    static int nFryingDead = 0;
    static constexpr uint32_t MEAL_MS = 25000;
    const uint32_t now = GetTickCount();
    std::map<int, CVector> aNow;
    CPed* pBurning = nullptr;
    for (CPed* pPed : CChaosActors::FindAll(ChaosShared::ACTOR_DEAD))
    {
        aNow[CPools::GetPedRef(pPed)] = pPed->GetPosition();
        pBurning = pPed->m_pFire ? pPed : pBurning;
        if (GetTickCount() - nGroanAt > 2600 && rand() % 6 == 0)
        {
            nGroanAt = now + rand() % 1500;
            if (const ClipPtr pClip = CChaosFiles::GetClip(static_cast<eChaosFile>(FILE_DEAD_1 + rand() % 4)))
            {
                CChaosActors::PlaceSound(CSound::PlayClip(pClip, 0.0f), pPed->GetPosition(), 55.0f, 0.9f);
            }
        }
    }
    for (const auto& dead : aDead)
    {
        CPed* pPed = aNow.count(dead.first) == 0 ? CPools::GetPed(dead.first) : nullptr;
        if (!pPed || pPed->IsAlive())
        {
            continue;
        }
        if (aMeals.size() < 20)
        {
            aMeals.push_back({dead.second, now});
        }
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_DEAD_DIES))
        {
            CChaosActors::PlaceSound(CSound::PlayClip(pClip, 0.0f), dead.second, 60.0f, 1.0f);
        }
    }
    aDead = std::move(aNow);

    if (pBurning && nFryingDead == 0)
    {
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_FRYING))
        {
            nFryingDead = CSound::PlayClip(pClip, 0.0f, true);
        }
    }
    else if (!pBurning)
    {
        CSound::StopClip(nFryingDead);
        nFryingDead = 0;
    }
    if (pBurning)
    {
        CChaosActors::PlaceSound(nFryingDead, pBurning->GetPosition(), 45.0f, 1.0f);
    }

    for (size_t i = 0; i < aMeals.size();)
    {
        const SMeal& meal = aMeals[i];
        const float distance = GetDistance(pPlayer->GetPosition(), meal.place);
        const bool isEaten = distance < 1.5f && !IsInVehicle(pPlayer) && pPlayer->m_fHealth < pPlayer->m_fMaxHealth - 1.0f;
        if (isEaten)
        {
            pPlayer->m_fHealth = std::min(pPlayer->m_fHealth + 25.0f, pPlayer->m_fMaxHealth);
            CSound::Play(SOUND_COIN, 0.7f, 0.8f);
        }
        if (isEaten || now - meal.bornAt > MEAL_MS)
        {
            aMeals.erase(aMeals.begin() + i);
            continue;
        }
        CMatrix matrix;
        const float time = (now - meal.bornAt) / 1000.0f;
        matrix.SetRotate(1.1f, 0.0f, time * 1.8f);
        const float size = 2.2f * Smooth(time * 2.0f);
        matrix.right *= size;
        matrix.up *= size;
        matrix.at *= size;
        matrix.pos = meal.place + CVector(0.0f, 0.0f, -0.35f + 0.08f * std::sin(time * 2.5f));
        CVenues::ShowModel(CCurse::GetFood(), matrix, 1.0f);
        i++;
    }
}

static void KeepGraves(const CVector& viewer)
{
    const bool isNeeded = (state.stage == STAGE_CURSED || state.stage == STAGE_FIGHT) && GetDistance(viewer, aPlaces[SITE_FIGHT].centre) < 150.0f &&
                          CGame::currArea == 0;
    for (size_t i = 0; i < std::size(aGraveSmoke); i++)
    {
        KeepFx(aGraveSmoke[i], "vent", aPlaces[SITE_FIGHT].aSpots[i * 2], isNeeded);
    }
}

// The news, a while after it

static void ProcessNews()
{
    static int nLine = 0;
    if (nNewsAt == 0 || static_cast<int32_t>(GetTickCount() - nNewsAt) < 0 || CErrandVoices::IsTalking() || IsElsewhere())
    {
        return;
    }
    CErrandVoices::Say(static_cast<eVoice>(VOICE_NEWS_FIRST + nLine));
    nNewsAt = GetTickCount() + 400;
    if (++nLine > VOICE_NEWS_LAST - VOICE_NEWS_FIRST)
    {
        nLine = 0;
        nNewsAt = 0;
    }
}

// What the server tells

static bool bAwake = false;  // it still has to be said

static void OnDelivered(int before)
{
    for (int i = 0; i < SITE_COUNT; i++)
    {
        const int bit = 1 << i;
        if (!(state.done & bit) || before & bit)
        {
            continue;
        }
        const int pay = state.wasHot ? PAY_HOT : PAY_COLD;
        CWallet::Add(pay);
        CSound::Play(SOUND_COIN);
        CChaosHud::Announce(std::wstring(aPlaces[i].name) + L": " + std::to_wstring(CountBits(state.done)) + L" de " + std::to_wstring(SITE_COUNT) +
                            (state.wasHot ? L". Llegaron calientes, +" : L". Llegaron fr\u00EDas, +") + CWallet::GetText(pay));
        CModLog::Write("Milanesas: entregada la %d", i);
    }
}

void CErrand::HandlePacket(const Packets::Errand::ErrandState& packet)
{
    const Packets::Errand::ErrandState before = state;
    const bool wasKnown = bKnown;
    state = packet;
    bKnown = true;
    if (!wasKnown)
    {
        return;
    }
    if (state.done != before.done && before.stage == STAGE_DELIVER)
    {
        OnDelivered(before.done);
    }
    if (state.stage == before.stage)
    {
        if (state.stage == STAGE_FIGHT && state.wave != before.wave)
        {
            CSound::Play(SOUND_ALARM, 0.6f);
        }
        return;
    }

    CPlayerPed* pPlayer = GetPlayer();
    const bool canWatch = pPlayer && nScene == SCENE_NONE && !IsElsewhere() && CGame::currArea == 0 && state.startedAt != 0;
    const float distance = pPlayer ? GetDistance(pPlayer->GetPosition(), HOBO) : 100000.0f;
    switch (state.stage)
    {
        case STAGE_DELIVER:
            if (canWatch && distance < SCENE_DISTANCE)
            {
                BeginScene(SCENE_OFFER);
            }
            else
            {
                CChaosHud::Announce(L"Aceptaron un trabajo raro: entregar milanesas. Escrib\u00ED /milanesas para ver las pistas");
            }
            break;
        case STAGE_CURSED:
            bAwake = true;
            break;
        case STAGE_FIGHT:
            if (canWatch && distance < SCENE_DISTANCE)
            {
                BeginScene(SCENE_RETURN);
            }
            break;
        case STAGE_OVER:
            CWallet::Add(PAY_AT_THE_END);
            CSound::Play(SOUND_COIN);
            CChaosHud::Announce(L"\u00A1Terminaron las entregas! +" + CWallet::GetText(PAY_AT_THE_END));
            nNewsAt = std::max<uint32_t>(GetTickCount() + NEWS_AFTER_MS, 1);
            if (canWatch && distance < SCENE_DISTANCE)
            {
                BeginScene(SCENE_LAST);
            }
            break;
        default:
            break;
    }
}

// Every frame

static float GetWantedCurse()
{
    if (CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running)
    {
        return 0.0f;
    }
    if (state.stage == STAGE_CURSED)
    {
        return GetStageTime() > 1.5f ? 1.0f : 0.0f;
    }
    if (state.stage == STAGE_OVER)
    {
        return GetStageTime() < GetVanishTime() ? 1.0f : 0.0f;
    }
    return state.stage == STAGE_FIGHT ? 1.0f : 0.0f;
}

static void ProcessCurse()
{
    const float before = CCurse::GetPower();
    CCurse::Process(GetWantedCurse(), state.stage == STAGE_CURSED && nScene == SCENE_NONE && !IsElsewhere());
    if (state.stage == STAGE_OVER && before > 0.0f && GetStageTime() > GetVanishTime() && GetStageTime() < GetVanishTime() + 1.0f)
    {
        // the sun rises
        CClock::ms_nGameClockHours = 5;
        CClock::ms_nGameClockMinutes = 50;
    }
    if (bAwake && GetStageTime() > 4.0f && !CErrandVoices::IsTalking() && !IsElsewhere())
    {
        bAwake = false;
        CErrandVoices::Say(VOICE_AWAKE);
    }
}

bool CErrand::IsBusy()
{ return nScene != SCENE_NONE || (bKnown && state.stage == STAGE_FIGHT); }

void CErrand::Process()
{
    sPrompt.clear();
    fPromptPart = -1.0f;
    if (!bKnown || !CServerTime::IsSynced())
    {
        return;
    }
    if (bKeyDown && (!(GetAsyncKeyState('Y') & 0x8000) || CChat::m_bInputActive || FrontEndMenuManager.m_bMenuActive))
    {
        bKeyDown = false;
    }
    CErrandVoices::Process();
    ProcessCurse();
    CPlayerPed* pPlayer = GetPlayer();
    const bool hasFightBegun = state.stage != STAGE_FIGHT ||
                               (GetStageTime() > GetReturnLength() && static_cast<int32_t>(g_serverTime - state.waveAt) > (state.wave == 0 ? 0 : 4000));
    CErrandCrew::Process(state, nScene == SCENE_NONE && !IsElsewhere() && hasFightBegun);
    if (!pPlayer)
    {
        EndScene();
        StopDigging();
        fLastHealth = 0.0f;
        return;
    }
    if (pPlayer->m_fHealth < fLastHealth - 0.5f)
    {
        nHurtAt = std::max<uint32_t>(GetTickCount(), 1);
    }
    fLastHealth = pPlayer->m_fHealth;

    const CVector viewer = pPlayer->GetPosition();
    if (state.stage == STAGE_OFFER)
    {
        ProcessOffer(pPlayer);
    }
    else
    {
        const bool isNear = GetDistance(viewer, HOBO) < SEEN_FROM && CGame::currArea == 0;
        const bool isWaiting = state.stage == STAGE_CURSED || (state.stage == STAGE_FIGHT && GetStageTime() < GetReturnLength());
        const bool isLeaving = nScene == SCENE_OFFER || (nScene == SCENE_LAST && GetSceneTime() < GetVanishTime());
        KeepTramp(isNear && (isWaiting || isLeaving));
        KeepStove(state.stage == STAGE_CURSED || state.stage == STAGE_FIGHT || nScene == SCENE_OFFER || nScene == SCENE_LAST, viewer);
    }
    PlayScene();
    ProcessSites(pPlayer);
    ShowBags();
    KeepGraves(viewer);
    ProcessDead(pPlayer);
    ProcessNews();
    if (nScene == SCENE_NONE)
    {
        ProcessGroups();
        if (state.stage == STAGE_CURSED)
        {
            ProcessReturn(pPlayer);
        }
        ProcessFlames(pPlayer);
    }
}

void CErrand::DrawInWorld()
{
    CCurse::DrawInWorld();
    const float power = CCurse::GetPower();
    if (!bKnown || CGame::currArea != 0)
    {
        return;
    }
    const CVector viewer = TheCamera.GetPosition();
    const float time = (g_serverTime % 3600000) / 1000.0f;
    for (int i = 0; i < SITE_COUNT; i++)
    {
        if (!aSites[i].hasFloor)
        {
            continue;
        }
        const bool isOpen = state.stage == STAGE_DELIVER && !(state.done & 1 << i);
        if (isOpen && GetDistance(viewer, aSites[i].grave) < 60.0f)
        {
            // it is still warm down there
            C3dShapes::AddColumn(aSites[i].grave, 0.55f, 1.1f, {255.0f, 176.0f, 70.0f, 70.0f}, time * 0.4f);
        }
        else if (power > 0.05f)
        {
            C3dShapes::AddColumn(aSites[i].grave, 1.1f, 60.0f, {255.0f, 40.0f, 14.0f, 120.0f * power}, time * 0.4f);
        }
    }
    if (power > 0.05f && GetDistance(viewer, aPlaces[SITE_FIGHT].centre) < 420.0f)
    {
        for (const CVector& spot : aPlaces[SITE_FIGHT].aSpots)
        {
            C3dShapes::AddColumn(spot, 0.9f, 26.0f, {255.0f, 46.0f, 16.0f, 150.0f * power}, time * 0.4f);
        }
    }
}

// The screen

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

static void DrawPrompt()
{
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float textWidth = CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, sPrompt);
    const float width = std::max(textWidth + 70.0f * unit, 420.0f * unit);
    const float height = (fPromptPart >= 0.0f ? 78.0f : 58.0f) * unit;
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = RsGlobal.maximumHeight * 0.70f;
    Shapes::Leaning(left, top, width, height, 14.0f * unit, {20.0f, 13.0f, 9.0f, 0.86f}, {40.0f, 22.0f, 12.0f, 0.86f});
    Shapes::Leaning(left, top, 8.0f * unit, height, 14.0f * unit, {232.0f, 164.0f, 60.0f}, {232.0f, 164.0f, 60.0f});
    if (fPromptPart >= 0.0f)
    {
        const float barLeft = left + 34.0f * unit;
        const float barWidth = width - 68.0f * unit;
        Shapes::Box(barLeft, top + height - 20.0f * unit, barWidth, 8.0f * unit, {255.0f, 255.0f, 255.0f, 0.18f});
        Shapes::Box(barLeft, top + height - 20.0f * unit, barWidth * std::clamp(fPromptPart, 0.0f, 1.0f), 8.0f * unit, {232.0f, 164.0f, 60.0f});
    }
    Shapes::Flush();
    if (CBigFont::Begin())
    {
        CBigFont::DrawSegments(BIG_FONT_NORMAL, sPrompt, left + (width - textWidth) * 0.5f, top + 30.0f * unit);
        CBigFont::End();
    }
}

// how warm they are, over the radar
static void DrawHeat()
{
    static constexpr float SHOWN_COLD_S = 12.0f;
    if (state.stage != STAGE_DELIVER || state.hotSince == 0 || CTheScripts::IsPlayerOnAMission())
    {
        return;
    }
    const float left = (static_cast<float>(HOT_MS) - static_cast<int32_t>(g_serverTime - state.hotSince)) / 1000.0f;
    if (left < -SHOWN_COLD_S)
    {
        return;
    }
    const float part = std::clamp(left * 1000.0f / HOT_MS, 0.0f, 1.0f);
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float width = 250.0f * unit;
    const float x = 60.0f * unit;
    const float y = RsGlobal.maximumHeight * 0.655f;
    const SShapeColor hot = {240.0f, 120.0f, 40.0f};
    const SShapeColor cold = {110.0f, 180.0f, 235.0f};
    const SShapeColor color = cold.Mix(hot, std::min(part * 1.8f, 1.0f));
    Shapes::Box(x, y, width, 34.0f * unit, {14.0f, 10.0f, 8.0f, 0.62f});
    Shapes::Box(x, y + 28.0f * unit, width * part, 6.0f * unit, color);
    Shapes::Flush();
    if (CBigFont::Begin())
    {
        const int seconds = std::max(static_cast<int>(left), 0);
        wchar_t clock[48];
        swprintf(clock, std::size(clock), left > 0.0f ? L"Milanesas calientes  %d:%02d" : L"Las milanesas se enfriaron", seconds / 60, seconds % 60);
        const float textWidth = CBigFont::GetWidth(BIG_FONT_SMALL, clock);
        CBigFont::Draw(BIG_FONT_SMALL, clock, Text(x + width * 0.5f, y + 14.0f * unit, color, std::min(1.0f, (width - 16.0f * unit) / std::max(textWidth, 1.0f))));
        CBigFont::End();
    }
}

static void DrawFight()
{
    if (state.stage != STAGE_FIGHT || GetStageTime() < GetReturnLength() || GetDistance(TheCamera.GetPosition(), aPlaces[SITE_FIGHT].centre) > 220.0f)
    {
        return;
    }
    const auto& where = state.aPlaces[SITE_FIGHT];
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const std::wstring text = L"{ff6a3a}Tanda " + std::to_wstring(state.wave + 1) + L" de " + std::to_wstring(WAVE_COUNT) + L"   {ffffff}Faltan fre\u00EDr " +
                              std::to_wstring(where.waiting + where.alive);
    const float textWidth = CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, text);
    const float width = textWidth + 70.0f * unit;
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = RsGlobal.maximumHeight * 0.05f;
    Shapes::Leaning(left, top, width, 54.0f * unit, 14.0f * unit, {26.0f, 4.0f, 4.0f, 0.86f}, {58.0f, 8.0f, 6.0f, 0.86f});
    Shapes::Flush();
    if (CBigFont::Begin())
    {
        CBigFont::DrawSegments(BIG_FONT_NORMAL, text, left + 35.0f * unit, top + 27.0f * unit);
        CBigFont::End();
    }
}

void CErrand::Draw()
{
    if (!bKnown || !CBigFont::IsReady() || nScene != SCENE_NONE || FrontEndMenuManager.m_bMenuActive)
    {
        return;
    }
    DrawHeat();
    DrawFight();
    if (!sPrompt.empty())
    {
        DrawPrompt();
    }
}

// The keyboard

bool CErrand::WndProc(UINT message, WPARAM wParam, LPARAM)
{
    if (message == WM_KEYDOWN && wParam == 'Y' && !CChat::m_bInputActive && !FrontEndMenuManager.m_bMenuActive && !sPrompt.empty())
    {
        bKeyDown = true;
        return true;
    }
    if ((message == WM_KEYUP && wParam == 'Y') || message == WM_KILLFOCUS)
    {
        bKeyDown = false;
    }
    return false;
}

bool CErrand::HandleChatMessage(const std::wstring& text)
{
    if (_wcsicmp(text.c_str(), L"/milanesas") != 0)
    {
        return false;
    }
    const auto say = [](const std::wstring& line) { CChat::AddMessage("{e8a43c}[Milanesas] {ffffff}%s", CUnicode::ConvertUtf16ToUtf8(line).c_str()); };
    if (!bKnown || state.stage == STAGE_OFFER)
    {
        say(L"Todav\u00EDa nadie acept\u00F3 el trabajo. Escuchen las noticias de la radio");
        return true;
    }
    if (state.stage != STAGE_DELIVER)
    {
        say(state.stage == STAGE_OVER ? L"Ya est\u00E1n todas entregadas" : L"Ya comieron todos. Sigan a la luna, que les falta cobrar");
        return true;
    }
    say(L"Van " + std::to_wstring(CountBits(state.done)) + L" de " + std::to_wstring(SITE_COUNT) + L". Busquen la tumba que larga humo. Las que faltan:");
    for (int i = 0; i < SITE_COUNT; i++)
    {
        if (!(state.done & 1 << i))
        {
            say(std::wstring(L"- ") + aPlaces[i].clue);
        }
    }
    return true;
}

// The end of everything

void CErrand::Reset()
{
    EndScene();
    StopDigging();
    KeepTramp(false);
    KeepStove(false, CVector(0.0f, 0.0f, 0.0f));
    if (pWitness)
    {
        CLocalPeds::Destroy(pWitness);
    }
    for (CPed*& pPed : apCrew)
    {
        if (pPed)
        {
            CLocalPeds::Destroy(pPed);
        }
    }
    for (SSite& site : aSites)
    {
        StopFx(site.smoke);
        site.hasFloor = false;
    }
    for (SFx& fx : aGraveSmoke)
    {
        StopFx(fx);
    }
    CErrandCrew::Reset(false);
    CErrandVoices::Stop();
    CCurse::Reset();
    aMeals.clear();
    aDead.clear();
    state = Packets::Errand::ErrandState();
    bKnown = bAwake = bWitnessed = bKeyDown = false;
    nNewsAt = 0;
}

// a new game or a saved one: whoever was there is gone
void CErrand::HandleRestart()
{
    pTramp = pWitness = nullptr;
    apCrew[0] = apCrew[1] = nullptr;
    for (CPed*& pPed : apRising)
    {
        pPed = nullptr;
    }
    for (SSite& site : aSites)
    {
        site.smoke.handle = -1;
        site.hasFloor = false;
    }
    for (SFx& fx : aGraveSmoke)
    {
        fx.handle = -1;
    }
    stoveFire.handle = -1;
    aMeals.clear();
    aDead.clear();
    bDigging = false;
    CErrandCrew::Forget();
    CCurse::Forget();
}
