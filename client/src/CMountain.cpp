#include "stdafx.h"
#include "CMountain.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CLocalPeds.h"
#include "CModLog.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CVenues.h"
#include "CWallet.h"
#include <CCoronas.h>
#include <CMessages.h>
#include <map>

using namespace ChaosTools;
using namespace StoryShared;

// Places. The heights are looked for when somebody is there

static const CVector aSpots[SPOT_COUNT] = {CVector(-2797.0f, -1524.0f, 139.5f), CVector(-2096.2f, -1714.6f, 201.0f), CVector(-2767.9f, -1634.1f, 140.4f)};
static const CVector POT(-2341.5f, -1603.5f, 483.0f);
static constexpr float COOK_HEADING = 3.14159f;  // he looks to the south

static constexpr float CLAIM_DISTANCE = 85.0f;
static constexpr float SCENE_DISTANCE = 300.0f;
static constexpr float COOK_SCENE_DISTANCE = 90.0f;
static constexpr float POT_DISTANCE = 11.0f;
static constexpr float SMOKE_DISTANCE = 900.0f;
static constexpr int PRIZE = 15000;
static constexpr float MORE_HEALTH = 70.0f;  // of the stat, for ever
static constexpr uint32_t CALL_AFTER_MS = 100000;
static constexpr uint32_t WAIT_FOR_OTHERS_MS = 60000;
static constexpr uint32_t STEW_PAUSE_MS = 5 * 60 * 1000;

static Packets::Story::StoryState state;
static bool bKnown = false;

static CVector FindFloor(const CVector& place)
{
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(place.x, place.y, place.z + 4.0f, &isFound, nullptr);
    return CVector(place.x, place.y, isFound && std::abs(ground - place.z) < 9.0f ? ground : place.z);
}

static bool IsNight()
{ return CClock::ms_nGameClockHours >= 22 || CClock::ms_nGameClockHours < 5; }

static void Tell(int event, const CVector& place, float heading)
{
    Packets::Story::StoryEvent packet{};
    packet.event = event;
    packet.place = place;
    packet.heading = heading;
    GetPacketFactory().Send(packet);
}

// it begins a moment after the packet, so it can be in the future
static bool HasBegunFor(uint32_t ms)
{ return state.startedAt == 0 || static_cast<int32_t>(g_serverTime - state.startedAt) > static_cast<int32_t>(ms); }

static bool IsMine()
{ return state.hasOwner && IsMe(state.owner); }

// The subtitles of the game itself

static char* GetGameText(const std::wstring& text)
{
    static std::map<std::wstring, std::string> aTexts;  // the game keeps the pointers
    static const std::pair<wchar_t, char> aLetters[] = {{0xE1, '\x98'}, {0xE9, '\x9E'}, {0xED, '\xA2'}, {0xF3, '\xA6'}, {0xFA, '\xAA'},
        {0xF1, '\xAE'}, {0xC1, '\x81'}, {0xC9, '\x87'}, {0xCD, '\x8B'}, {0xD3, '\x8F'}, {0xDA, '\x93'}, {0xD1, '\xAD'}, {0xBF, '\xAF'},
        {0xA1, '^'}};
    std::string& result = aTexts[text];
    if (result.empty())
    {
        for (wchar_t letter : text)
        {
            const auto it = std::find_if(std::begin(aLetters), std::end(aLetters), [letter](const auto& pair) { return pair.first == letter; });
            result += it != std::end(aLetters) ? it->second : letter < 128 ? static_cast<char>(letter) : ' ';
        }
    }
    return result.data();
}

static void ShowSubtitles(eChaosFile file, float time)
{
    static const SSubtitle* pShown = nullptr;
    const SSubtitle* pNow = nullptr;
    for (const SSubtitle& subtitle : CChaosFiles::GetSubtitles(file))
    {
        if (time >= subtitle.begin && time < subtitle.end)
        {
            pNow = &subtitle;
        }
    }
    if (pNow && pNow != pShown)
    {
        CMessages::AddMessageJumpQ(GetGameText(pNow->text), static_cast<unsigned int>((pNow->end - time) * 1000.0f), 1, false);
    }
    pShown = pNow;
}

static float GetClipLength(eChaosFile file, float usual)
{
    const ClipPtr pClip = CChaosFiles::GetClip(file);
    return pClip ? pClip->GetLength() : usual;
}

// A scene which everybody who is there sees at the same time

enum eScene
{
    SCENE_NONE,
    SCENE_TAKEN,
    SCENE_COOK,
};

static eScene nScene = SCENE_NONE;
static uint32_t nSceneAt = 0;  // server time
static CVector scenePlace;
static float fSceneHeading = 0.0f;
static CPed* pActor = nullptr;
static int nStep = -1;
static int nVoice = 0;
static int nHum = 0;
static int nShip = -2;
static bool bPlayed = false;  // his voice
static uint32_t nCallAt = 0;

bool CMountain::IsInScene()
{ return nScene != SCENE_NONE; }

static float GetSceneTime()
{ return static_cast<int32_t>(g_serverTime - nSceneAt) / 1000.0f; }

static float Smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

static CVector GetAround(float angle, float distance, float height)
{
    const float a = fSceneHeading + angle;
    return CVector(scenePlace.x - std::sin(a) * distance, scenePlace.y + std::cos(a) * distance, scenePlace.z + height);
}

static void Look(const CVector& from, const CVector& to)
{
    // not from the inside of the mountain
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(from.x, from.y, from.z + 25.0f, &isFound, nullptr);
    const float height = isFound ? std::max(from.z, ground + 0.8f) : from.z;
    Command<Commands::SET_FIXED_CAMERA_POSITION>(from.x, from.y, height, 0.0f, 0.0f, 0.0f);
    Command<Commands::POINT_CAMERA_AT_POINT>(to.x, to.y, to.z, 2);
}

static void BeginScene(eScene scene, CPlayerPed* pPlayer)
{
    nScene = scene;
    nSceneAt = state.startedAt;
    scenePlace = state.place;
    fSceneHeading = state.heading;
    nStep = -1;
    bPlayed = false;
    Command<Commands::SET_PLAYER_CONTROL>(0, false);
    Command<Commands::SWITCH_WIDESCREEN>(true);
    SetInvincible(true);
    const int skin = CCustomSkins::FindHidden(scene == SCENE_TAKEN ? L"bigfoot" : L"yeti");
    pActor = CLocalPeds::Create(scene == SCENE_TAKEN ? 7 : 168, skin, scenePlace + CVector(0.0f, 0.0f, 1.0f), fSceneHeading, 0);
    CModLog::Write("Montana: empieza la escena %d", scene);
}

static void EndScene()
{
    if (nScene == SCENE_NONE)
    {
        return;
    }
    nScene = SCENE_NONE;
    CLocalPeds::Destroy(pActor);
    CSound::StopClip(nVoice);
    CSound::StopClip(nHum);
    nVoice = nHum = 0;
    Command<Commands::SWITCH_WIDESCREEN>(false);
    Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    SetInvincible(false);
    ProtectFromFall(3000);
}

static bool IsStep(int step)  // only the first time
{
    if (nStep >= step)
    {
        return false;
    }
    nStep = step;
    return true;
}

static void GivePrize()
{
    CWallet::Add(PRIZE);
    CSound::Play(SOUND_COIN);
    CChaosHud::Announce(L"+" + CWallet::GetText(PRIZE));
}

static void GiveStew(CPlayerPed* pPlayer)
{
    CStats::SetStatValue(STAT_MAX_HEALTH, std::min(CStats::GetStatValue(STAT_MAX_HEALTH) + MORE_HEALTH, 1000.0f));
    if (pPlayer->IsAlive())
    {
        pPlayer->m_fMaxHealth = std::max(pPlayer->m_fMaxHealth, CStats::GetFatAndMuscleModifier(STAT_MOD_10));
        pPlayer->m_fHealth = pPlayer->m_fMaxHealth;
    }
    CSound::Play(SOUND_GOOD);
    CChaosHud::Announce(L"El guiso te hizo bien: ten\u00E9s m\u00E1s vida para siempre");
    nCallAt = GetTickCount() + CALL_AFTER_MS;
}

// The others take him away

static constexpr float VOICE_AT = 3.0f;
static constexpr float SHIP_AT = 2.0f;
static constexpr float SHIP_STAYS_AT = 8.0f;
static constexpr float BEAM_AT = 8.6f;
static constexpr float RISE_AT = 9.4f;
static constexpr float RISE_ENDS_AT = 13.0f;
static constexpr float LEAVE_AT = 13.6f;
static constexpr float SCENE_ENDS_AT = 16.5f;
static constexpr float SHIP_HEIGHT = 17.0f;

static CVector GetShipPlace(float time)
{
    const float down = Smooth((time - SHIP_AT) / (SHIP_STAYS_AT - SHIP_AT));
    const float away = Smooth((time - LEAVE_AT) / 2.6f);
    return CVector(scenePlace.x + 60.0f * (1.0f - down) - 260.0f * away * away, scenePlace.y - 90.0f * (1.0f - down) + 340.0f * away * away,
        scenePlace.z + SHIP_HEIGHT + 120.0f * (1.0f - down) + 260.0f * away * away + 0.35f * std::sin(time * 1.7f));
}

static bool IsShipThere(float time)
{ return nScene == SCENE_TAKEN && time > SHIP_AT && time < LEAVE_AT + 2.6f; }

static void PlayTaken(CPlayerPed* pPlayer)
{
    const float time = GetSceneTime();
    if (IsStep(0))
    {
        Look(GetAround(0.55f, 5.2f, 1.3f), GetAround(0.0f, 0.0f, 0.6f));
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_BEAST_FALLS))
        {
            CSound::PlayClip(pClip, 0.9f);
        }
        if (pActor)
        {
            CLocalPeds::PlayAnim(pActor, "KO_shot_front", "PED", 4.0f, false, true);
        }
    }
    if (time > VOICE_AT - 0.2f && IsStep(1))
    {
        Look(GetAround(-0.35f, 2.7f, 0.9f), GetAround(3.14159f, 0.6f, 0.35f));
        if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_BEAST_SPEAKS))
        {
            nVoice = CSound::PlayClip(pClip, 1.0f);
        }
    }
    if (time > VOICE_AT - 0.2f && time < SHIP_STAYS_AT + 1.0f)
    {
        ShowSubtitles(FILE_BEAST_SPEAKS, time - VOICE_AT + 0.2f);
    }
    if (time > SHIP_STAYS_AT + 0.2f && IsStep(2))
    {
        Look(GetAround(0.9f, 24.0f, 3.0f), GetAround(0.0f, 0.0f, SHIP_HEIGHT * 0.52f));
    }

    if (IsShipThere(time))
    {
        if (nHum == 0)
        {
            if (const ClipPtr pClip = CChaosFiles::GetClip(FILE_SAUCER))
            {
                nHum = CSound::PlayClip(pClip, 0.0f, true);
            }
        }
        CChaosActors::PlaceSound(nHum, GetShipPlace(time), 220.0f, 0.9f);
        if (nShip == -2)
        {
            nShip = CVenues::LoadModel(L"caos", L"nave");
        }
        CMatrix matrix;
        matrix.SetRotateZ(time * 0.9f);
        matrix.pos = GetShipPlace(time);
        CVenues::ShowModel(nShip, matrix, 1.0f);
    }
    else if (nHum != 0)
    {
        CSound::StopClip(nHum);
        nHum = 0;
    }

    if (pActor && CLocalPeds::IsOurs(pActor) && time > RISE_AT)
    {
        const float part = Smooth((time - RISE_AT) / (RISE_ENDS_AT - RISE_AT));
        pActor->SetPosn(scenePlace + CVector(0.0f, 0.0f, 1.0f + (SHIP_HEIGHT - 5.0f) * part));
        if (time > RISE_ENDS_AT)
        {
            CLocalPeds::Destroy(pActor);
        }
    }

    if (time > SCENE_ENDS_AT)
    {
        EndScene();
        GivePrize();
    }
}

static void DrawTaken(float time)
{
    const CVector place = GetShipPlace(time);
    const float light = Smooth((time - BEAM_AT) / 0.7f) * (1.0f - Smooth((time - RISE_ENDS_AT) / 0.5f));
    if (nShip < 0)
    {
        C3dShapes::AddSaucer(place, 13.0f, time * 0.9f, 0.02f, 1.0f, time);
    }
    CCoronas::RegisterCorona(0x4D4F4E, nullptr, 90, 255, 140, static_cast<unsigned char>(130.0f + 100.0f * light), CVector(place.x, place.y, place.z - 3.4f),
        5.0f + 5.0f * light, 600.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    static constexpr int LIGHTS = 8;
    for (int i = 0; i < LIGHTS; i++)
    {
        const float angle = time * 0.9f + i * 6.28318f / LIGHTS;
        const bool isOn = static_cast<int>(time * 4.0f + i) % 3 != 0;
        CCoronas::RegisterCorona(0x4D4F50 + i, nullptr, isOn ? 255 : 90, isOn ? 90 : 220, isOn ? 70 : 255, 200,
            CVector(place.x + std::cos(angle) * 11.8f, place.y + std::sin(angle) * 11.8f, place.z - 0.6f), 1.5f, 600.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE,
            false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    }
    if (light > 0.0f)
    {
        C3dShapes::AddBeam(CVector(scenePlace.x, scenePlace.y, place.z - 3.0f), scenePlace, 1.6f, 4.2f, {70.0f, 255.0f, 130.0f, 255.0f * light}, time);
    }
}

// The owner of the house tells it

static constexpr int LINES = 8;
static constexpr float LINE_PAUSE = 0.45f;
static constexpr float COOK_BEGINS_AT = 1.0f;

static float GetLineBegin(int line)
{
    static constexpr float aUsual[LINES] = {4.6f, 4.0f, 5.4f, 4.3f, 4.6f, 6.2f, 4.9f, 6.9f};
    float time = COOK_BEGINS_AT;
    for (int i = 0; i < line; i++)
    {
        time += GetClipLength(static_cast<eChaosFile>(FILE_COOK_FIRST + i), aUsual[i]) + LINE_PAUSE;
    }
    return time;
}

static void PlayCook(CPlayerPed* pPlayer)
{
    const float time = GetSceneTime();
    if (IsStep(0))
    {
        Look(GetAround(0.5f, 4.6f, 1.9f), GetAround(0.0f, 0.0f, 1.2f));
    }
    for (int line = 0; line < LINES; line++)
    {
        const float begin = GetLineBegin(line);
        if (time < begin || time >= GetLineBegin(line + 1) - LINE_PAUSE * 0.5f)
        {
            continue;
        }
        const eChaosFile file = static_cast<eChaosFile>(FILE_COOK_FIRST + line);
        if (IsStep(line + 1))
        {
            // from another side each time
            static const CVector aFrom[] = {CVector(0.5f, 4.6f, 1.9f), CVector(-0.25f, 2.3f, 1.65f), CVector(-0.9f, 6.0f, 2.4f), CVector(0.3f, 1.9f, 1.6f)};
            const CVector& from = aFrom[line % std::size(aFrom)];
            Look(GetAround(from.x, from.y, from.z), GetAround(0.0f, 0.0f, from.y < 3.0f ? 1.5f : 1.2f));
            if (const ClipPtr pClip = CChaosFiles::GetClip(file))
            {
                nVoice = CSound::PlayClip(pClip, 1.0f);
            }
            if (pActor && CLocalPeds::IsOurs(pActor))
            {
                CLocalPeds::PlayAnim(pActor, "IDLE_CHAT", "PED", 4.0f, true, false);
            }
        }
        ShowSubtitles(file, time - begin);
    }
    const float end = GetLineBegin(LINES);
    if (time > end && IsStep(LINES + 1))
    {
        Command<Commands::DO_FADE>(700, 0);
    }
    if (time > end + 1.2f)
    {
        EndScene();
        Command<Commands::DO_FADE>(900, 1);
        GiveStew(pPlayer);
    }
}

// He walks there at night. Only on one of the computers, the others see him

static int nBeast = 0;  // the handle
static uint32_t nBornAt = 0;
static uint32_t nOrderedAt = 0;
static uint32_t nAloneAt = 0;
static uint32_t nClaimedAt = 0;

static float fAllowed = 0.0f;  // the damage he can take now
static uint32_t nAllowedAt = 0;

static CPed* GetOwnBeast()
{ return nBeast != 0 ? CPools::GetPed(nBeast) : nullptr; }

float CMountain::LimitDamage(const CPed* pPed, float amount)
{
    static constexpr float SHORTEST_FIGHT = 100.0f;  // s, from the full health to nothing
    static constexpr float AT_ONCE = 0.05f;          // of the full health
    if (nBeast == 0 || !pPed || pPed != GetOwnBeast())
    {
        return amount;
    }
    const uint32_t now = GetTickCount();
    fAllowed = std::min(fAllowed + pPed->m_fMaxHealth * (now - nAllowedAt) / 1000.0f / SHORTEST_FIGHT, pPed->m_fMaxHealth * AT_ONCE);
    nAllowedAt = now;
    amount = std::clamp(amount, 0.0f, fAllowed);
    fAllowed -= amount;
    return amount;
}

static void SendAway(bool isTold)
{
    if (GetOwnBeast())
    {
        Command<Commands::DELETE_CHAR>(nBeast);
    }
    nBeast = 0;
    if (isTold && IsMine())
    {
        Tell(EVENT_RELEASE, CVector(0.0f, 0.0f, 0.0f), 0.0f);
        state.hasOwner = false;
        nClaimedAt = GetTickCount();
    }
}

// where he appears: in one of his places, or where another player has left him
static bool IsWounded()
{ return state.stage == STAGE_BEAST && state.heading > 0.0f; }

static CVector GetBirthPlace()
{ return IsWounded() ? state.place : aSpots[std::clamp(state.spot, 0, SPOT_COUNT - 1)]; }

// This player is dead or far away, but there is somebody else fighting with him: he goes on from there
static bool HandOver()
{
    static constexpr float FAR_AWAY = 150.0f;
    static constexpr float NEXT_TO_HIM = 100.0f;
    CPed* pBeast = GetOwnBeast();
    if (!pBeast || !pBeast->IsAlive())
    {
        return false;
    }
    const CVector position = pBeast->GetPosition();
    CPlayerPed* pMe = GetPlayer();
    if (pMe && (pMe->GetPosition() - position).Magnitude() < FAR_AWAY)
    {
        return false;
    }
    const uint32_t myId = CNetworkPlayerManager::m_localPlayerId.value();
    const auto aPlayers = GetPlayers();
    const bool hasSomebody = std::any_of(aPlayers.begin(), aPlayers.end(),
        [&](const auto& player) { return player.first != myId && (player.second->GetPosition() - position).Magnitude() < NEXT_TO_HIM; });
    if (!hasSomebody)
    {
        return false;
    }
    const float part = std::clamp(pBeast->m_fHealth / std::max(pBeast->m_fMaxHealth, 1.0f), 0.1f, 1.0f);
    const CVector floor = FindFloor(position + CVector(0.0f, 0.0f, -1.0f));
    Command<Commands::DELETE_CHAR>(nBeast);
    nBeast = 0;
    Tell(EVENT_RELEASE, floor, part);
    state.hasOwner = false;
    nClaimedAt = GetTickCount() + 15000;  // not this one again
    CModLog::Write("Montana: sigue otro jugador, le queda %.0f%%", part * 100.0f);
    return true;
}

static void Bear(const CVector& spot)
{
    static constexpr int BASE_MODEL = 7;
    if (GetTickCount() - nBornAt < 3000 || !LoadModel(BASE_MODEL))
    {
        return;
    }
    nBornAt = GetTickCount();
    CPed* pPed = CPopulation::AddPed(PED_TYPE_CIVMALE, BASE_MODEL, FindFloor(spot) + CVector(0.0f, 0.0f, 1.1f), false);
    if (!pPed)
    {
        SendAway(true);
        return;
    }
    int players = 0;
    for (const auto& player : GetPlayers())
    {
        players += (player.second->GetPosition() - spot).Magnitude() < 250.0f ? 1 : 0;
    }
    nBeast = CPools::GetPedRef(pPed);
    pPed->m_nCreatedBy = 2;  // the game doesn't throw him away by itself
    pPed->m_fMaxHealth = pPed->m_fHealth = std::min(3200.0f + 1800.0f * std::max(players - 1, 0), 10400.0f);
    if (IsWounded())
    {
        pPed->m_fHealth = std::max(pPed->m_fMaxHealth * state.heading, 1.0f);
    }
    fAllowed = 0.0f;
    nAllowedAt = GetTickCount();
    Command<Commands::SET_CHAR_SUFFERS_CRITICAL_HITS>(nBeast, false);
    Command<Commands::SET_CHAR_CANT_BE_DRAGGED_OUT>(nBeast, true);
    Command<Commands::SET_CHAR_ONLY_DAMAGED_BY_PLAYER>(nBeast, true);
    CChaosActors::Cast(pPed, ChaosShared::ACTOR_BEAST);
    nAloneAt = nOrderedAt = GetTickCount();
    CModLog::Write("Montana: esta en el lugar %d", state.spot);
}

static void ProcessOwnBeast(CPlayerPed* pPlayer)
{
    const CVector& spot = aSpots[std::clamp(state.spot, 0, SPOT_COUNT - 1)];
    CPed* pBeast = GetOwnBeast();
    if (!pBeast)
    {
        if (nBeast != 0)  // somebody has deleted him
        {
            SendAway(true);
        }
        else if ((IsNight() || IsWounded()) && (pPlayer->GetPosition() - GetBirthPlace()).Magnitude() < CLAIM_DISTANCE * 1.6f)
        {
            Bear(GetBirthPlace());
        }
        else
        {
            SendAway(true);
        }
        return;
    }

    const uint32_t now = GetTickCount();
    const CVector position = pBeast->GetPosition();
    if (pBeast->m_fHealth <= pBeast->m_fMaxHealth * 0.09f || !pBeast->IsAlive())
    {
        const float heading = pBeast->m_fCurrentRotation;
        const CVector floor = FindFloor(position + CVector(0.0f, 0.0f, -1.0f));
        CModLog::Write("Montana: cayo despues de %u s", static_cast<unsigned int>((now - nBornAt) / 1000));
        Command<Commands::DELETE_CHAR>(nBeast);
        nBeast = 0;
        Tell(EVENT_BEATEN, floor, heading);
        return;
    }
    if (HandOver())
    {
        return;
    }
    CPlayerPed* pTarget = FindNearestPlayer(position, 170.0f);
    nAloneAt = pTarget ? now : nAloneAt;
    const bool isLost = (position - spot).Magnitude() > 320.0f || pBeast->m_nPhysicalFlags.bSubmergedInWater;
    if (now - nAloneAt > 9000 || (isLost && !FindNearestPlayer(position, 40.0f)) || (!IsNight() && !FindNearestPlayer(position, 90.0f)))
    {
        SendAway(true);
        return;
    }
    if (now - nOrderedAt < 3500)
    {
        return;
    }
    nOrderedAt = now;
    CPlayerPed* pVictim = FindNearestPlayer(position, 48.0f);
    if (pVictim)
    {
        Command<Commands::TASK_KILL_CHAR_ON_FOOT>(nBeast, CPools::GetPedRef(pVictim));
    }
    else if (now - nBornAt > 6000 && now / 3500 % 5 == 0)
    {
        Command<Commands::TASK_WANDER_STANDARD>(nBeast);
    }
}

// What each one hears and feels

static uint32_t nFoughtAt = 0;  // whoever has fought gets the prize, although he wakes up in the hospital

static bool HasFought()
{ return nFoughtAt != 0 && GetTickCount() - nFoughtAt < 10 * 60 * 1000; }

static void ProcessBeast(CPlayerPed* pPlayer)
{
    static int nSound = 0;
    static uint32_t nSoundAt = 0;
    static uint32_t nHitAt = 0;
    static bool bHasRoared = false;
    CPed* pBeast = CChaosActors::Find(ChaosShared::ACTOR_BEAST);
    if (!pBeast || !pBeast->IsAlive())
    {
        CSound::StopClip(nSound);
        nSound = 0;
        bHasRoared = false;
        return;
    }
    const uint32_t now = GetTickCount();
    const CVector position = pBeast->GetPosition();
    CVector way = pPlayer->GetPosition() - position;
    const float distance = way.Magnitude();

    if (distance < 60.0f)
    {
        nFoughtAt = std::max<uint32_t>(now, 1);
    }
    CChaosActors::PlaceSound(nSound, position, 230.0f, 1.0f);
    const auto play = [&](eChaosFile file, uint32_t pause)
    {
        CSound::StopClip(nSound);
        const ClipPtr pClip = CChaosFiles::GetClip(file);
        nSound = pClip ? CSound::PlayClip(pClip, 0.0f) : 0;
        nSoundAt = now + pause;
    };
    if (distance < 48.0f && !bHasRoared)
    {
        bHasRoared = true;
        play(FILE_BEAST_ROARS, 4000);
    }
    else if (static_cast<int32_t>(now - nSoundAt) >= 0)
    {
        if (distance > 48.0f)
        {
            play(FILE_BEAST_FAR, 9000 + now % 7000);
        }
        else
        {
            play(now / 1000 % 5 == 0 ? FILE_BEAST_ROARS : now % 2 == 0 ? FILE_BEAST_GRUNT : FILE_BEAST_GRUNT_2, 2500 + now % 3000);
        }
    }

    // his arm is as long as a man
    const CVector ahead(-std::sin(pBeast->m_fCurrentRotation), std::cos(pBeast->m_fCurrentRotation), 0.0f);
    const bool isInFront = way.x * ahead.x + way.y * ahead.y > 0.2f * distance;
    CVehicle* pVehicle = IsInVehicle(pPlayer) ? GetDrivenVehicle(pPlayer) : nullptr;
    if (now - nHitAt < 2600 || std::abs(way.z) > 2.0f || !isInFront || distance > (pVehicle ? 4.0f : 2.1f) || (IsInVehicle(pPlayer) && !pVehicle))
    {
        return;
    }
    nHitAt = now;
    play(FILE_BEAST_HIT, 2500);
    CSound::Play(SOUND_IMPACT);
    const CVector push(way.x / std::max(distance, 0.5f) * 0.28f, way.y / std::max(distance, 0.5f) * 0.28f, 0.16f);
    if (pVehicle)
    {
        pVehicle->m_vecMoveSpeed += push * 0.9f;
        pVehicle->m_fHealth = std::max(pVehicle->m_fHealth - 130.0f, 260.0f);
        return;
    }
    ProtectFromFall(2500);
    const int handle = CPools::GetPedRef(pPlayer);
    Command<Commands::DAMAGE_CHAR>(handle, static_cast<int>(std::max(pPlayer->m_fMaxHealth * 0.24f, 20.0f)), true);
    if (pPlayer->m_fHealth > 0.0f)
    {
        Command<Commands::TASK_FALL_AND_GET_UP>(handle, false, 1200);
        pPlayer->m_vecMoveSpeed += push;
    }
}

// The house of the cook

static int nPot = -2;
static int nSmoke = -1;
static CVector pot;
static bool bHasFloor = false;
static uint32_t nWaitingAt = 0;
static uint32_t nHintAt = 0;
static uint32_t nAteAt = 0;

static void StopSmoke()
{
    if (nSmoke != -1)
    {
        Command<Commands::KILL_FX_SYSTEM>(nSmoke);
        nSmoke = -1;
    }
}

static bool IsAnybodyMissing()
{
    for (const auto& playerid : GetEverybody())
    {
        CPlayerPed* pPed = FindPed(playerid);
        if (!pPed || (pPed->GetPosition() - pot).Magnitude() > 55.0f)
        {
            return true;
        }
    }
    return false;
}

static void ProcessHouse(CPlayerPed* pPlayer)
{
    const bool hasPot = state.stage != STAGE_BEAST && (state.stage == STAGE_NOBODY || HasBegunFor(20000));
    const float distance = (pPlayer->GetPosition() - POT).Magnitude();
    if (!hasPot || distance > SMOKE_DISTANCE || CGame::currArea != 0)
    {
        StopSmoke();
        bHasFloor = false;
        return;
    }
    if (!bHasFloor && distance < 120.0f)
    {
        pot = FindFloor(POT);
        bHasFloor = true;
    }
    else if (!bHasFloor)
    {
        pot = POT;
    }
    if (distance < 300.0f)
    {
        if (nPot == -2)
        {
            nPot = CVenues::LoadModel(L"caos", L"olla");
        }
        CMatrix matrix;
        matrix.SetUnity();
        matrix.pos = pot;
        CVenues::ShowModel(nPot, matrix, IsNight() ? 0.7f : 1.0f);
    }
    // the smoke can be seen from far away while he is waiting for them, there isn't anything else that tells it
    static uint32_t nSmokeAt = 0;
    if (nSmoke == -1 && state.stage == STAGE_COOK && GetTickCount() - nSmokeAt > 3000)
    {
        nSmokeAt = GetTickCount();
        Command<Commands::CREATE_FX_SYSTEM>("WS_factorysmoke", pot.x, pot.y, pot.z + 0.8f, 1, &nSmoke);
        if (nSmoke != -1)
        {
            Command<Commands::PLAY_FX_SYSTEM>(nSmoke);
        }
    }
    else if (state.stage != STAGE_COOK)
    {
        StopSmoke();
    }

    const uint32_t now = GetTickCount();
    const float near_ = (pPlayer->GetPosition() - pot).Magnitude();
    if (state.stage == STAGE_COOK)
    {
        if (near_ > POT_DISTANCE || IsInVehicle(pPlayer) || nScene != SCENE_NONE || CTheScripts::IsPlayerOnAMission() ||
            !HasBegunFor(COOK_AFTER_MS + 500))
        {
            nWaitingAt = 0;
            return;
        }
        nWaitingAt = nWaitingAt == 0 ? now : nWaitingAt;
        if (IsAnybodyMissing() && now - nWaitingAt < WAIT_FOR_OTHERS_MS)
        {
            if (now - nHintAt > 12000)
            {
                nHintAt = now;
                CChaosHud::Announce(L"Se escucha a alguien adentro... Esperen a los dem\u00E1s, esto pasa una sola vez");
            }
            return;
        }
        if (now - nClaimedAt > 3000)
        {
            nClaimedAt = now;
            Tell(EVENT_COOK, CVector(pot.x, pot.y + 1.9f, pot.z), COOK_HEADING);
        }
        return;
    }
    // what is left in the pot
    if (near_ < 2.0f && !IsInVehicle(pPlayer) && nScene == SCENE_NONE && pPlayer->m_fHealth < pPlayer->m_fMaxHealth - 1.0f &&
        (nAteAt == 0 || now - nAteAt > STEW_PAUSE_MS))
    {
        nAteAt = now;
        pPlayer->m_fHealth = pPlayer->m_fMaxHealth;
        CSound::Play(SOUND_GOOD);
        CChaosHud::Announce(L"Todav\u00EDa quedaba guiso");
    }
}

// Somebody knew it all the time

static void ProcessCall(CPlayerPed* pPlayer)
{
    static int nTalk = 0;
    static uint32_t nTalkAt = 0;
    const uint32_t now = GetTickCount();
    if (nTalkAt != 0)
    {
        const float time = (now - nTalkAt) / 1000.0f - 2.4f;  // it rings first
        if (time >= 0.0f && nTalk == 0)
        {
            const ClipPtr pClip = CChaosFiles::GetClip(FILE_TOLD_YOU);
            nTalk = pClip ? CSound::PlayClip(pClip, 1.0f) : -1;
        }
        if (time >= 0.0f)
        {
            ShowSubtitles(FILE_TOLD_YOU, time);
        }
        if (time > GetClipLength(FILE_TOLD_YOU, 2.2f) + 0.4f)
        {
            CSound::Play(SOUND_HANG_UP);
            if (!IsInVehicle(pPlayer))
            {
                Command<Commands::TASK_USE_MOBILE_PHONE>(CPools::GetPedRef(pPlayer), false);
            }
            nTalkAt = 0;
            nTalk = 0;
        }
        return;
    }
    if (nCallAt == 0 || static_cast<int32_t>(now - nCallAt) < 0 || nScene != SCENE_NONE || CCutsceneMgr::ms_running ||
        CTheScripts::IsPlayerOnAMission())
    {
        return;
    }
    nCallAt = 0;
    nTalkAt = now;
    CSound::Play(SOUND_RING);
    const std::wstring who = CChaosFiles::GetWords(FILE_TOLD_YOU, "quien");
    CChaosHud::Announce(who.empty() ? L"Te llaman por tel\u00E9fono" : L"Te llama " + who);
    if (!IsInVehicle(pPlayer) && !IsSwimming(pPlayer))
    {
        Command<Commands::TASK_USE_MOBILE_PHONE>(CPools::GetPedRef(pPlayer), true);
    }
}

void CMountain::HandlePacket(const Packets::Story::StoryState& packet)
{
    const bool isNew = bKnown && packet.stage != state.stage;
    if (packet.stage == STAGE_BEAST && packet.hasOwner && !IsMe(packet.owner) && nBeast != 0)
    {
        SendAway(false);
    }
    state = packet;
    bKnown = true;
    CPlayerPed* pPlayer = FindPlayerPed(0);  // also if he is dead
    if (!isNew || !pPlayer || !pPlayer->m_matrix || packet.startedAt == 0)
    {
        return;
    }
    const float distance = (pPlayer->GetPosition() - packet.place).Magnitude();
    if (!pPlayer->IsAlive() || nScene != SCENE_NONE || CCutsceneMgr::ms_running || CGame::currArea != 0 || CTheScripts::IsPlayerOnAMission())
    {
        // he can't see it, but he was there: it happens only once
        if (packet.stage == STAGE_COOK && (distance < SCENE_DISTANCE || HasFought()))
        {
            GivePrize();
        }
        else if (packet.stage == STAGE_NOBODY && distance < COOK_SCENE_DISTANCE)
        {
            GiveStew(pPlayer);
        }
        return;
    }
    if (packet.stage == STAGE_COOK && distance < SCENE_DISTANCE)
    {
        BeginScene(SCENE_TAKEN, pPlayer);
    }
    else if (packet.stage == STAGE_COOK && HasFought())
    {
        GivePrize();
    }
    else if (packet.stage == STAGE_NOBODY && distance < COOK_SCENE_DISTANCE)
    {
        BeginScene(SCENE_COOK, pPlayer);
    }
}

void CMountain::Reset()
{
    EndScene();
    SendAway(false);
    StopSmoke();
    state = Packets::Story::StoryState();
    bKnown = false;
    nCallAt = 0;
}

// a new game or a saved one: he isn't there any more
void CMountain::HandleRestart()
{
    nBeast = 0;
    nSmoke = -1;
    bHasFloor = false;
    if (IsMine())
    {
        Tell(EVENT_RELEASE, CVector(0.0f, 0.0f, 0.0f), 0.0f);
        state.hasOwner = false;
    }
}

void CMountain::Process()
{
    CPlayerPed* pPlayer = GetPlayer();
    if (!bKnown || !CServerTime::IsSynced())
    {
        return;
    }
    if (!pPlayer)
    {
        EndScene();
        if (IsMine())
        {
            HandOver();
        }
        return;
    }
    if (nScene != SCENE_NONE)
    {
        nScene == SCENE_TAKEN ? PlayTaken(pPlayer) : PlayCook(pPlayer);
    }
    ProcessCall(pPlayer);
    ProcessHouse(pPlayer);
    if (state.stage != STAGE_BEAST)
    {
        ProcessBeast(pPlayer);  // it stops the sounds
        return;
    }
    if (IsMine())
    {
        ProcessOwnBeast(pPlayer);
    }
    else if (!state.hasOwner && (IsNight() || IsWounded()) && CGame::currArea == 0 && !CTheScripts::IsPlayerOnAMission() && !CCutsceneMgr::ms_running &&
             CCustomSkins::FindHidden(L"bigfoot") >= 0 && static_cast<int32_t>(GetTickCount() - nClaimedAt) > (IsWounded() ? 500 : 4000) &&
             (pPlayer->GetPosition() - GetBirthPlace()).Magnitude() < CLAIM_DISTANCE * (IsWounded() ? 1.4f : 1.0f))
    {
        nClaimedAt = GetTickCount();
        Tell(EVENT_CLAIM, CVector(0.0f, 0.0f, 0.0f), 0.0f);
    }
    ProcessBeast(pPlayer);
}

void CMountain::DrawInWorld()
{
    const float time = GetSceneTime();
    if (IsShipThere(time))
    {
        DrawTaken(time);
    }
}
