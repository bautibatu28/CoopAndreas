#include "stdafx.h"
#include "CGuardScenes.h"
#include "C3dShapes.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CEmoteSync.h"
#include "CErrandVoices.h"
#include "CLocalPeds.h"
#include "CMissionHud.h"
#include "CModLog.h"
#include "CSceneTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CVenues.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"
#include "network/packets/guard.h"
#include <CCoronas.h>

using namespace ChaosTools;
using namespace GuardShared;
using SceneTools::FindFloor;
using SceneTools::Look;
using SceneTools::Smooth;

// in front of the door of the observatory, he looks to the east
const CVector CGuardScenes::PODIUM(1141.0f, -2037.0f, 69.6f);
// the road ends at the gate, to the south
const CVector CGuardScenes::HOME(133.5f, 1966.0f, 18.6f);

static constexpr float EAST = -1.5707963f;
static constexpr float WEST = 1.5707963f;
static constexpr float SOUTH = 3.1415927f;
static constexpr float NORTH = 0.0f;
static constexpr float STAGE_HEIGHT = 0.45f;
static const CVector GLINT(1119.0f, -2037.0f, 86.0f);

static constexpr int PRESIDENT_MODEL = 147;
static constexpr int KEEPER_MODEL = 166;

static CPed* pPresident = nullptr;
static CPed* pKeeper = nullptr;
static CPed* pLeader = nullptr;
static CPed* apCrowd[12]{};
static CVector podium;  // the ground there
static bool bHasFloor = false;

static int nScene = 0;  // eStage, 0 - none

static bool IsReal(CPed* pPed)
{ return pPed && CLocalPeds::IsOurs(pPed); }

static void Destroy(CPed*& pPed)
{
    if (pPed)
    {
        CLocalPeds::Destroy(pPed);
    }
}

static CVector FromPodium(float x, float y, float z)
{ return CVector(podium.x + x, podium.y + y, podium.z + z); }

static void PlayOn(CPed* pPed, const char* name, const char* file, bool isLooped, bool isKept = false)
{
    if (IsReal(pPed))
    {
        CLocalPeds::PlayAnim(pPed, name, file, 4.0f, isLooped, isKept);
    }
}

static void PutAt(CPed* pPed, const CVector& place, float heading)
{
    if (IsReal(pPed))
    {
        pPed->SetPosn(place);
        pPed->m_fCurrentRotation = pPed->m_fAimingRotation = heading;
        pPed->SetHeading(heading);
        pPed->UpdateRwMatrix();
        pPed->UpdateRwFrame();
    }
}

static CVector GetHead(CPed* pPed, const CVector& otherwise)
{
    static constexpr unsigned int HEAD = 6;
    if (!IsReal(pPed) || !pPed->m_pRwObject)
    {
        return otherwise;
    }
    RwV3d head;
    pPed->GetBonePosition(head, HEAD, true);
    return CVector(head.x, head.y, head.z);
}

// The meeting

static void ShowModel(const wchar_t* name, int& model, const CVector& place, float heading)
{
    if (model == -2)
    {
        model = CVenues::LoadModel(L"caos", name);
    }
    CMatrix matrix;
    matrix.SetRotateZ(heading);
    matrix.pos = place;
    const bool isDark = CClock::ms_nGameClockHours >= 21 || CClock::ms_nGameClockHours < 6;
    CVenues::ShowModel(model, matrix, isDark ? 0.6f : 1.0f);
}

static bool HasStage()
{
    static int nTried = 0;  // 0 - it hasn't been looked for
    if (nTried == 0)
    {
        nTried = CVenues::LoadModel(L"caos", L"palco") >= 0 ? 1 : -1;
    }
    return nTried > 0;
}

static CVector GetPresidentPlace()
{ return FromPodium(0.0f, 0.0f, 1.0f + (HasStage() ? STAGE_HEIGHT : 0.0f)); }

static CPed* CreatePresident(const CVector& place, float heading)
{ return CLocalPeds::Create(PRESIDENT_MODEL, CCustomSkins::FindHidden(L"presidente"), place, heading, 0); }

static void KeepCrowd(bool isNeeded, bool isCalm = true)
{
    static constexpr int aModels[] = {9, 14, 20, 21, 37, 46, 56, 69, 93, 98, 151, 185};
    static constexpr struct
    {
        const char* name;
        const char* file;
    } aAnims[] = {{"shout_01", "ON_LOOKERS"}, {"wave_loop", "ON_LOOKERS"}, {"shout_02", "ON_LOOKERS"}, {"IDLE_stance", "PED"}};
    static uint32_t nMadeAt = 0;
    for (size_t i = 0; i < std::size(apCrowd); i++)
    {
        if (apCrowd[i] && !CLocalPeds::IsOurs(apCrowd[i]))
        {
            apCrowd[i] = nullptr;
        }
        if (!isNeeded)
        {
            Destroy(apCrowd[i]);
        }
        else if (!apCrowd[i] && GetTickCount() - nMadeAt > 120)
        {
            nMadeAt = GetTickCount();
            const float x = 8.0f + (i % 3) * 2.1f + (i * 7 % 5) * 0.18f;
            const float y = (static_cast<int>(i / 3) - 1.5f) * 2.7f + (i * 5 % 7) * 0.22f;
            const CVector ground = FindFloor(FromPodium(x, y, 0.0f));
            apCrowd[i] = CLocalPeds::Create(aModels[i], -1, ground + CVector(0.0f, 0.0f, 1.0f), WEST + (i * 3 % 5 - 2) * 0.08f, 0);
        }
        else if (apCrowd[i] && isCalm && (GetTickCount() / 1000 + i * 3) % 9 == 0)
        {
            // each one does something, and again when it ends
            const auto& anim = aAnims[(i + GetTickCount() / 9000) % std::size(aAnims)];
            if (CLocalPeds::GetAnimPart(apCrowd[i], anim.name) >= 1.0f)
            {
                PlayOn(apCrowd[i], anim.name, anim.file, true);
            }
        }
    }
}

void CGuardScenes::ShowStage(const CVector& viewer)
{
    static int nStage = -2;
    if (GetDistance(viewer, PODIUM) > 220.0f || CGame::currArea != 0)
    {
        bHasFloor = false;
        return;
    }
    if (!bHasFloor && GetDistance(viewer, PODIUM) < 130.0f)
    {
        podium = FindFloor(PODIUM);
        bHasFloor = true;
    }
    if (HasStage())
    {
        ShowModel(L"palco", nStage, bHasFloor ? podium : PODIUM, EAST);
    }
}

void CGuardScenes::KeepMeeting(bool isNeeded, const CVector& viewer)
{
    static constexpr float SEEN_FROM = 130.0f;
    static uint32_t nTriedAt = 0;
    isNeeded = isNeeded && GetDistance(viewer, PODIUM) < SEEN_FROM && CGame::currArea == 0;
    if (!isNeeded)
    {
        KeepCrowd(false);
        Destroy(pPresident);
        Destroy(pKeeper);
        return;
    }
    if (!bHasFloor)
    {
        podium = FindFloor(PODIUM);
        bHasFloor = true;
    }
    KeepCrowd(true, nScene != STAGE_JUMP);
    if (GetTickCount() - nTriedAt < 700)
    {
        return;
    }
    if (!IsReal(pPresident))
    {
        nTriedAt = GetTickCount();
        pPresident = CreatePresident(GetPresidentPlace(), EAST);
        PlayOn(pPresident, "IDLE_CHAT", "PED", true);
    }
    else if (!IsReal(pKeeper))
    {
        nTriedAt = GetTickCount();
        pKeeper = CLocalPeds::Create(KEEPER_MODEL, -1, FindFloor(FromPodium(-1.5f, 4.6f, 0.0f)) + CVector(0.0f, 0.0f, 1.0f), EAST, 0);
    }
}

// The players, as they are seen in the scenes: they are guarding him with their suits

struct SDouble
{
    playerid_t playerid{};
    CPed* pPed = nullptr;
    int skin = -1;
    CVector place;
    float heading = 0.0f;
    bool isJumper = false;
};

static std::vector<SDouble> aDoubles;

static void DestroyDoubles()
{
    for (SDouble& other : aDoubles)
    {
        Destroy(other.pPed);
    }
    aDoubles.clear();
}

static void CreateDoubles(const CVector& around, bool isAtHome)
{
    static const CVector aPlaces[] = {CVector(-1.0f, -4.4f, 0.0f), CVector(1.2f, 4.5f, 0.0f), CVector(1.2f, -4.6f, 0.0f), CVector(-3.0f, 4.0f, 0.0f),
        CVector(-3.0f, -4.0f, 0.0f), CVector(3.2f, 4.8f, 0.0f)};
    DestroyDoubles();
    for (const playerid_t& playerid : GetEverybody())
    {
        CPlayerPed* pPed = FindPed(playerid);
        if (!pPed || GetDistance(pPed->GetPosition(), around) > 90.0f || aDoubles.size() >= std::size(aPlaces))
        {
            continue;
        }
        SDouble other;
        other.playerid = playerid;
        const size_t i = aDoubles.size();
        const CVector side = isAtHome ? CVector(4.0f + (i % 2) * 1.5f, -1.8f + i * 1.2f, 0.0f) : aPlaces[i];
        other.place = FindFloor(around + side) + CVector(0.0f, 0.0f, 1.0f);
        other.heading = isAtHome ? WEST : EAST;
        const int skin = CCustomSkins::FindByModel(pPed->m_nModelIndex);
        other.skin = CCustomSkins::FindSuit(skin);
        other.pPed = CLocalPeds::Create(KEEPER_MODEL - 1, other.skin, other.place, other.heading, 0);
        aDoubles.push_back(other);
    }
}

static void ShowPlayers(bool isShown)
{
    for (const playerid_t& playerid : GetEverybody())
    {
        if (CPlayerPed* pPed = FindPed(playerid))
        {
            pPed->m_bIsVisible = isShown;
        }
    }
}

// Each scene

static uint32_t nSceneAt = 0;
static int nStep = -1;
static playerid_t jumper{};
static bool bHasJumper = false;
static int nHum = 0;
static CVector home;
static CPed* pGuest = nullptr;  // what he really is
static uint32_t nHurtSparksAt = 0;

bool CGuardScenes::IsHappening()
{ return nScene != 0; }

static float GetSceneTime()
{ return static_cast<int32_t>(g_serverTime - nSceneAt) / 1000.0f; }

static bool IsStep(int step)  // only the first time
{
    if (nStep >= step)
    {
        return false;
    }
    nStep = step;
    return true;
}

static void SetTimeScale(float scale)
{ CTimer::ms_fTimeScale = scale; }

static float GetLinesLength(std::initializer_list<eVoice> aLines, size_t count, float pause)
{
    float time = 0.0f;
    size_t i = 0;
    for (eVoice voice : aLines)
    {
        if (i++ >= count)
        {
            break;
        }
        time += CErrandVoices::GetLength(voice) + pause;
    }
    return time;
}

// The speech

static constexpr float SPEECH_PAUSE = 0.55f;
static constexpr float SPEECH_BEGINS_AT = 1.6f;
static constexpr std::initializer_list<eVoice> SPEECH = {VOICE_PRESIDENT_1, static_cast<eVoice>(VOICE_PRESIDENT_1 + 1),
    static_cast<eVoice>(VOICE_PRESIDENT_1 + 2), static_cast<eVoice>(VOICE_PRESIDENT_1 + 13), VOICE_KEEPER_1, static_cast<eVoice>(VOICE_KEEPER_1 + 1)};
static constexpr int HIS_LINES = 4;

static float GetSpeechLine(int line)
{ return SPEECH_BEGINS_AT + GetLinesLength(SPEECH, line, SPEECH_PAUSE); }

static bool PlaySpeech()
{
    const float time = GetSceneTime();
    if (IsStep(0))
    {
        Look(FromPodium(17.0f, -9.0f, 5.5f), FromPodium(0.0f, 0.0f, 1.4f));
        CSound::Play(SOUND_START, 0.4f);
        Command<Commands::REQUEST_ANIMATION>("OTB");
    }
    int step = 1;
    for (int line = 0; line < static_cast<int>(SPEECH.size()); line++, step += 2)
    {
        const eVoice voice = *(SPEECH.begin() + line);
        const float begin = GetSpeechLine(line);
        const bool isHis = line < HIS_LINES;
        if (time > begin && IsStep(step))
        {
            CPed* pSpeaker = isHis ? pPresident : pKeeper;
            CErrandVoices::Say(voice);
            if (line == 0)
            {
                PlayOn(pSpeaker, "wtchrace_win", "OTB", false);  // both arms up, for the people who have come
            }
            else
            {
                PlayOn(pSpeaker, isHis ? "IDLE_CHAT" : "phone_talk", "PED", true);
            }
            switch (line)
            {
                case 1:
                    Look(FromPodium(3.6f, 1.6f, 2.3f), FromPodium(0.0f, 0.0f, 2.0f));
                    break;
                case 2:
                    Look(FromPodium(-3.6f, 2.4f, 3.0f), FromPodium(9.0f, -1.0f, 1.2f));
                    break;
                case 3:
                    Look(FromPodium(4.4f, -1.9f, 1.7f), FromPodium(0.0f, 0.0f, 1.9f));
                    break;
                case 4:
                    Look(FromPodium(0.9f, 6.2f, 1.75f), FromPodium(-1.5f, 4.6f, 1.6f));
                    break;
                case 5:
                    Look(FromPodium(3.4f, 3.0f, 1.5f), FromPodium(-1.5f, 4.6f, 1.5f));
                    PlayOn(pKeeper, "shout_01", "ON_LOOKERS", false);
                    break;
                default:
                    break;
            }
        }
        // he has greeted them, now he speaks
        if (line == 0 && time > begin + std::min(CErrandVoices::GetLength(voice) * 0.6f, 3.2f) && IsStep(step + 1))
        {
            PlayOn(pPresident, "IDLE_CHAT", "PED", true);
        }
        // the light of the glass, over there
        if (line == HIS_LINES && time > begin + CErrandVoices::GetLength(voice) * 0.45f && IsStep(step + 1))
        {
            Look(FromPodium(5.5f, 0.6f, 1.2f), GLINT);
        }
        // his face, before the last thing that he says
        if (line == HIS_LINES - 1 && time > begin + CErrandVoices::GetLength(voice) * 0.55f && IsStep(step + 1))
        {
            Look(FromPodium(2.2f, -0.7f, 2.05f), FromPodium(0.0f, 0.0f, 2.05f));
        }
    }
    return time > GetSpeechLine(static_cast<int>(SPEECH.size()));
}

// The key. The needle goes around once, and there is a place where it has to be stopped

static constexpr float NEEDLE_FROM = 0.55f;  // s
static constexpr float NEEDLE_TO = 3.6f;
static constexpr float ZONE = 0.085f;        // of a turn, to each side
static constexpr float BEST_ZONE = 0.022f;
static int nScore = -1;
static float fStoppedAt = -1.0f;
static bool bScoreTaken = false;
static int nTry = 0;

static float GetNeedle(float time)
{ return std::clamp((time - NEEDLE_FROM) / (NEEDLE_TO - NEEDLE_FROM), 0.0f, 1.0f); }

static float GetZone()  // the same for everybody
{
    uint32_t seed = nSceneAt * 2654435761u;
    seed ^= seed >> 15;
    return 0.52f + 0.32f * (seed % 1000) / 1000.0f;
}

static void Press()
{
    const float time = GetSceneTime();
    if (nScore >= 0 || time < NEEDLE_FROM || time > NEEDLE_TO)
    {
        return;
    }
    fStoppedAt = GetNeedle(time);
    const float away = std::fabs(fStoppedAt - GetZone());
    nScore = away > ZONE ? 0 : std::clamp(static_cast<int>(100.0f - 70.0f * away / ZONE), 1, MAX_VALUE);
    CSound::Play(nScore > 0 ? SOUND_RIGHT : SOUND_WRONG);
}

int CGuardScenes::TakeScore()
{
    if (nScene != STAGE_CHECK || bScoreTaken || nScore < 0)
    {
        return -1;
    }
    bScoreTaken = true;
    return nScore;
}

static bool PlayCheck()
{
    const float time = GetSceneTime();
    if (IsStep(0))
    {
        nScore = -1;
        fStoppedAt = -1.0f;
        bScoreTaken = false;
        SetTimeScale(0.25f);
        PlayOn(pPresident, "IDLE_CHAT", "PED", true);
        CSound::Play(SOUND_ALARM, 0.35f);
    }
    // closer and closer, with the light behind him
    const float part = Smooth(time / (CHECK_MS / 1000.0f));
    Look(FromPodium(7.6f - 3.4f * part, 2.4f - 1.2f * part, 1.5f + 0.2f * part), FromPodium(-0.8f, 0.0f, 2.1f + 0.4f * part));
    if (nScore < 0 && time > NEEDLE_TO)
    {
        nScore = 0;  // he hasn't done anything
    }
    return time > (CHECK_MS + CHECK_LATE_MS) / 1000.0f;
}

static void DrawCheck()
{
    const float time = GetSceneTime();
    if (time < 0.1f || time > NEEDLE_TO + 0.9f || !CBigFont::IsReady())
    {
        return;
    }
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float x = RsGlobal.maximumWidth * 0.5f;
    const float y = RsGlobal.maximumHeight * 0.60f;
    const float radius = 118.0f * unit;
    const float shown = Smooth(time / 0.35f) * (1.0f - Smooth((time - NEEDLE_TO - 0.4f) / 0.5f));
    static constexpr int PARTS = 96;
    const float zone = GetZone();
    for (int i = 0; i < PARTS; i++)
    {
        const float part = (i + 0.5f) / PARTS;
        const float angle = part * 6.2831853f;
        const float away = std::fabs(part - zone);
        const bool isBest = away < BEST_ZONE;
        const bool isGood = away < ZONE;
        const SShapeColor color = isBest ? SShapeColor{255.0f, 255.0f, 255.0f, shown} : isGood ? SShapeColor{90.0f, 200.0f, 90.0f, shown} : SShapeColor{0.0f, 0.0f, 0.0f, 0.55f * shown};
        const float thick = (isGood ? 22.0f : 12.0f) * unit;
        Shapes::Turned(x + std::sin(angle) * radius, y - std::cos(angle) * radius, 6.2831853f * radius / PARTS * 1.25f, thick, angle, color);
    }
    const float needle = (fStoppedAt >= 0.0f ? fStoppedAt : GetNeedle(time)) * 6.2831853f;
    const SShapeColor red = {200.0f, 30.0f, 30.0f, shown};
    Shapes::Turned(x + std::sin(needle) * radius * 0.58f, y - std::cos(needle) * radius * 0.58f, 6.0f * unit, radius * 1.05f, needle, red);
    Shapes::Turned(x, y, 16.0f * unit, 16.0f * unit, 0.78f, red);
    Shapes::Flush();
    if (CBigFont::Begin())
    {
        const std::wstring text = nScore > 0 ? L"{8cff8c}\u00A1BIEN!" : nScore == 0 ? L"{ff6450}NO LLEGASTE" : L"{ffffff}ESPACIO";
        const float width = CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, text);
        CBigFont::DrawSegments(BIG_FONT_NORMAL, text, x - width * 0.5f, y + radius + 46.0f * unit);
        CBigFont::End();
    }
}

// Whoever jumps

static constexpr float LEAP_FROM = 0.35f;
static constexpr float LEAP_TO = 2.75f;
static constexpr float SHOT_AT = 1.35f;
static constexpr float HIT_AT = 1.95f;
static constexpr float SLOW_UNTIL = 3.0f;

static SDouble* FindJumper()
{
    for (SDouble& other : aDoubles)
    {
        if (other.isJumper)
        {
            return &other;
        }
    }
    return nullptr;
}

static void Shout(const SDouble* pJumper)
{
    std::wstring name = pJumper && pJumper->skin >= 0 ? CCustomSkins::GetName(pJumper->skin) : L"";
    if (const size_t suit = name.rfind(L" traje"); suit != std::wstring::npos)
    {
        name.erase(suit);
    }
    if (const ClipPtr pClip = CChaosFiles::GetShout(name))
    {
        // as slow as everything else
        auto pSlow = std::make_shared<SClip>(*pClip);
        pSlow->rate = std::max<uint32_t>(static_cast<uint32_t>(pSlow->rate * 0.68f), 4000);
        CSound::PlayClip(pSlow, 1.0f);
    }
    const std::wstring who = bHasJumper ? GetName(jumper) : L"";
    SceneTools::ShowSubtitle((who.empty() ? L"" : L"~y~" + who + L": ") + std::wstring(L"~w~\u00A1SE\u00D1OR PRESIDENTEEEEE!"), 2.6f);
}

static CVector GetChest(const SDouble* pJumper)
{ return pJumper && IsReal(pJumper->pPed) ? pJumper->pPed->GetPosition() + CVector(0.0f, 0.0f, 0.25f) : FromPodium(-1.1f, 0.0f, 1.9f); }

static bool PlayJump()
{
    static constexpr float PAUSE = 0.5f;
    const float time = GetSceneTime();
    SDouble* pJumper = FindJumper();
    const float behind = pJumper && pJumper->place.y < podium.y ? 1.0f : -1.0f;  // which way he flies
    const CVector end = GetPresidentPlace() + CVector(-1.15f, 0.45f * behind, -0.1f);
    if (IsStep(0))
    {
        SetTimeScale(0.22f);
        Look(FromPodium(5.2f, -2.4f * behind, 1.15f), FromPodium(-0.8f, -0.4f * behind, 1.75f));
        PlayOn(pPresident, "IDLE_stance", "PED", true);
    }
    if (time > 0.15f && IsStep(1))
    {
        Shout(pJumper);
    }
    if (time > LEAP_FROM && IsStep(2) && pJumper)
    {
        PutAt(pJumper->pPed, pJumper->place, behind > 0.0f ? NORTH : SOUTH);
        PlayOn(pJumper->pPed, "EV_dive", "PED", false, true);
    }
    if (time > LEAP_FROM && time < LEAP_TO && pJumper)
    {
        const float part = (time - LEAP_FROM) / (LEAP_TO - LEAP_FROM);
        CVector now = pJumper->place + (end - pJumper->place) * Smooth(0.15f + part * 0.85f);
        now.z += 0.75f * 4.0f * part * (1.0f - part);
        PutAt(pJumper->pPed, now, behind > 0.0f ? NORTH : SOUTH);
        // the camera goes with him
        Look(FromPodium(5.2f - 1.2f * part, -2.4f * behind + 1.6f * behind * part, 1.15f + 0.35f * part), now * 0.6f + FromPodium(-0.6f, 0.0f, 1.8f) * 0.4f);
    }
    if (time > SHOT_AT && IsStep(3))
    {
        CSound::Play(SOUND_BOOM, 0.5f, 1.7f);
    }
    if (time > HIT_AT && IsStep(4))
    {
        nHurtSparksAt = std::max<uint32_t>(GetTickCount(), 1);
        CSound::Play(SOUND_IMPACT, 0.8f, 1.3f);
        PlayOn(pPresident, "KO_skid_front", "PED", false, true);
        for (SDouble& other : aDoubles)
        {
            if (!other.isJumper)
            {
                PlayOn(other.pPed, "cower", "PED", false, true);
            }
        }
        for (CPed* pPed : apCrowd)
        {
            PlayOn(pPed, "handscower", "PED", true);
        }
    }
    if (time > SLOW_UNTIL && IsStep(5))
    {
        SetTimeScale(1.0f);
        if (pJumper)
        {
            const CVector floor = FindFloor(CVector(end.x, end.y, podium.z));
            PutAt(pJumper->pPed, CVector(end.x, end.y, floor.z + 1.0f + (HasStage() ? STAGE_HEIGHT : 0.0f)), behind > 0.0f ? NORTH : SOUTH);
            PlayOn(pJumper->pPed, "KO_shot_front", "PED", false, true);
        }
        Look(FromPodium(3.4f, 2.8f, 3.1f), FromPodium(-0.6f, 0.1f, 0.9f));
    }
    const float words = SLOW_UNTIL + 1.1f;
    const eVoice hurt = static_cast<eVoice>(VOICE_PRESIDENT_1 + 3);
    const eVoice alive = static_cast<eVoice>(VOICE_KEEPER_1 + 2);
    if (time > words && IsStep(6))
    {
        CErrandVoices::Say(hurt);
        Look(FromPodium(1.9f, -1.6f, 1.6f), FromPodium(-0.2f, 0.0f, 0.75f));
    }
    const float next = words + CErrandVoices::GetLength(hurt) + PAUSE;
    if (time > next && IsStep(7))
    {
        CErrandVoices::Say(alive);
        PutAt(pKeeper, FromPodium(-1.9f, 1.7f, 1.0f + (HasStage() ? STAGE_HEIGHT : 0.0f)), EAST + 0.6f);
        PlayOn(pKeeper, "shout_01", "ON_LOOKERS", false);
        if (pJumper)
        {
            PlayOn(pJumper->pPed, "getup_front", "PED", false, true);
        }
        Look(FromPodium(3.8f, -1.2f, 1.9f), FromPodium(-1.2f, 0.8f, 1.7f));
    }
    return time > next + CErrandVoices::GetLength(alive) + 0.6f;
}

// Their ship comes for him

static constexpr float HOME_WORDS_AT = 1.4f;
static constexpr float SHIP_HEIGHT = 17.0f;
static constexpr float SHIP_COMES_S = 5.5f;
static constexpr float RISE_S = 4.2f;

struct SHomeTimes
{
    float open;     // what the keeper says
    float thanks;
    float ship;
    float leader;
    float rise;
    float goodbye;
    float leave;
    float money;
    float end;
};

static eVoice Line(eVoice first, int number)  // as they are numbered in the files
{ return static_cast<eVoice>(first + number - 1); }

static SHomeTimes GetHomeTimes()
{
    static constexpr float PAUSE = 0.6f;
    SHomeTimes times{};
    times.open = HOME_WORDS_AT;
    times.thanks = times.open + CErrandVoices::GetLength(Line(VOICE_KEEPER_1, 7)) + PAUSE;
    times.ship = times.thanks + CErrandVoices::GetLength(Line(VOICE_PRESIDENT_1, 11)) + 0.2f;
    times.leader = times.ship + 2.2f;
    times.rise = std::max(times.leader + CErrandVoices::GetLength(Line(VOICE_LEADER_1, 4)) + PAUSE, times.ship + SHIP_COMES_S + 0.4f);
    times.goodbye = times.rise + RISE_S * 0.6f;
    times.leave = std::max(times.rise + RISE_S, times.goodbye + CErrandVoices::GetLength(Line(VOICE_PRESIDENT_1, 12))) + 0.5f;
    times.money = times.leave + 2.4f;
    times.end = times.money + CErrandVoices::GetLength(Line(VOICE_KEEPER_1, 8)) + 0.9f;
    return times;
}

static CVector GetHimAtHome()
{ return CVector(home.x, home.y - 9.0f, home.z); }

static CVector GetShipPlace(float time, const SHomeTimes& times)
{
    const float down = Smooth((time - times.ship) / SHIP_COMES_S);
    const float away = std::max((time - times.leave) / 2.4f, 0.0f);
    const CVector him = GetHimAtHome();
    return CVector(him.x + 90.0f * (1.0f - down) + 420.0f * away * away, him.y - 70.0f * (1.0f - down) - 160.0f * away * away,
        him.z + SHIP_HEIGHT + 130.0f * (1.0f - down) + 300.0f * away * away + 0.35f * std::sin(time * 1.7f));
}

static bool PlayHome()
{
    static int nShip = -2;
    const float time = GetSceneTime();
    const SHomeTimes times = GetHomeTimes();
    const CVector him = GetHimAtHome();
    const auto near_ = [&](float x, float y, float z) { return him + CVector(x, y, z); };
    if (IsStep(0))
    {
        pPresident = CreatePresident(him + CVector(0.0f, 0.0f, 1.0f), NORTH);
        pKeeper = CLocalPeds::Create(KEEPER_MODEL, -1, FindFloor(near_(-2.4f, 2.6f, 0.0f)) + CVector(0.0f, 0.0f, 1.0f), SOUTH, 0);
        Look(near_(9.0f, 15.0f, 4.5f), near_(0.0f, 0.0f, 1.3f));
    }
    if (time > times.open && IsStep(1))
    {
        CErrandVoices::Say(Line(VOICE_KEEPER_1, 7));
        PlayOn(pKeeper, "IDLE_CHAT", "PED", true);
    }
    if (time > times.thanks && IsStep(2))
    {
        CErrandVoices::Say(Line(VOICE_PRESIDENT_1, 11));
        PlayOn(pKeeper, "IDLE_stance", "PED", true);
        PlayOn(pPresident, "IDLE_CHAT", "PED", true);
        Look(near_(1.1f, 2.6f, 1.75f), near_(0.0f, 0.0f, 1.6f));
    }
    if (time > times.ship && IsStep(3))
    {
        PlayOn(pPresident, "IDLE_stance", "PED", true);
        pLeader = CLocalPeds::Create(68, CCustomSkins::FindHidden(L"secta1"), FindFloor(near_(5.5f, 4.5f, 0.0f)) + CVector(0.0f, 0.0f, 1.0f), SOUTH + 0.8f, 0);
        Look(near_(-13.0f, 17.0f, 2.2f), near_(0.0f, 0.0f, SHIP_HEIGHT * 0.55f));
    }
    if (time > times.leader && IsStep(4))
    {
        CErrandVoices::Say(Line(VOICE_LEADER_1, 4));
        PlayOn(pLeader, "handsup", "PED", false, true);
    }
    if (time > times.rise && IsStep(5))
    {
        Look(near_(4.6f, 8.0f, 1.3f), near_(0.0f, 0.0f, 3.6f));
    }
    if (time > times.rise + RISE_S * 0.35f && IsStep(6))
    {
        // it is seen what he is
        const int skin = CCustomSkins::GetAlien(0);
        if (skin >= 0 && IsReal(pPresident))
        {
            const CVector place = pPresident->GetPosition();
            Destroy(pPresident);
            pGuest = CLocalPeds::Create(PRESIDENT_MODEL, skin, place, NORTH, 0);
        }
        CSound::Play(SOUND_POP, 0.7f);
    }
    if (time > times.goodbye && IsStep(7))
    {
        CErrandVoices::Say(Line(VOICE_PRESIDENT_1, 12));
    }
    if (time > times.leave && IsStep(8))
    {
        Destroy(pPresident);
        Destroy(pGuest);
        Look(near_(-16.0f, 14.0f, 1.8f), near_(30.0f, -20.0f, SHIP_HEIGHT + 14.0f));
    }
    if (time > times.money && IsStep(9))
    {
        CErrandVoices::Say(Line(VOICE_KEEPER_1, 8));
        PlayOn(pKeeper, "IDLE_CHAT", "PED", true);
        Look(near_(-1.2f, 5.0f, 1.8f), near_(-2.4f, 2.6f, 1.55f));
        PutAt(pKeeper, FindFloor(near_(-2.4f, 2.6f, 0.0f)) + CVector(0.0f, 0.0f, 1.0f), NORTH - 0.45f);
    }
    if (time > times.rise && time < times.leave)
    {
        const float part = Smooth((time - times.rise) / RISE_S);
        const CVector place = him + CVector(0.0f, 0.0f, 1.0f + (SHIP_HEIGHT - 5.0f) * part);
        PutAt(IsReal(pGuest) ? pGuest : pPresident, place, NORTH + time * 0.8f);
    }

    const bool isShipThere = time > times.ship && time < times.leave + 2.4f;
    if (isShipThere)
    {
        if (nHum == 0)
        {
            const ClipPtr pClip = CChaosFiles::GetClip(FILE_SAUCER);
            nHum = pClip ? CSound::PlayClip(pClip, 0.0f, true) : 0;
        }
        CChaosActors::PlaceSound(nHum, GetShipPlace(time, times), 220.0f, 0.85f);
        if (nShip == -2)
        {
            nShip = CVenues::LoadModel(L"caos", L"nave");
        }
        CMatrix matrix;
        matrix.SetRotateZ(time * 0.9f);
        matrix.pos = GetShipPlace(time, times);
        CVenues::ShowModel(nShip, matrix, 1.0f);
    }
    else if (nHum != 0)
    {
        CSound::StopClip(nHum);
        nHum = 0;
    }
    return time > times.end;
}

static void DrawHome()
{
    const float time = GetSceneTime();
    const SHomeTimes times = GetHomeTimes();
    if (time < times.ship || time > times.leave + 2.4f)
    {
        return;
    }
    const CVector place = GetShipPlace(time, times);
    const float light = Smooth((time - times.rise + 0.8f) / 0.7f) * (1.0f - Smooth((time - times.leave) / 0.4f));
    CCoronas::RegisterCorona(0x4D5F4E, nullptr, 90, 255, 140, static_cast<unsigned char>(130.0f + 100.0f * light), CVector(place.x, place.y, place.z - 3.4f),
        5.0f + 5.0f * light, 600.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    static constexpr int LIGHTS = 8;
    for (int i = 0; i < LIGHTS; i++)
    {
        const float angle = time * 0.9f + i * 6.28318f / LIGHTS;
        CCoronas::RegisterCorona(0x4D5F50 + i, nullptr, 90, 220, 255, 200,
            CVector(place.x + std::cos(angle) * 11.8f, place.y + std::sin(angle) * 11.8f, place.z - 0.6f), 1.5f, 600.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE,
            false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    }
    if (light > 0.0f)
    {
        const CVector him = GetHimAtHome();
        C3dShapes::AddBeam(CVector(him.x, him.y, place.z - 3.0f), him, 1.6f, 4.2f, {70.0f, 255.0f, 130.0f, 255.0f * light}, time);
    }
}

// All of them

void CGuardScenes::Begin(int stage, uint32_t startedAt, const playerid_t* pJumper)
{
    const bool wasHappening = nScene != 0;
    const bool isAtHome = stage == STAGE_HOME;
    nScene = stage;
    nSceneAt = startedAt;
    nStep = -1;
    CErrandVoices::Stop();
    if (!wasHappening)
    {
        CEmoteSync::Stop();
        SceneTools::Begin();
    }
    if (isAtHome)
    {
        Destroy(pPresident);
        Destroy(pKeeper);
        home = FindFloor(HOME);
        if (CPlayerPed* pPlayer = GetPlayer(); pPlayer && IsInVehicle(pPlayer) && pPlayer->m_pVehicle)
        {
            pPlayer->m_pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
        }
        return;
    }
    podium = FindFloor(PODIUM);
    bHasFloor = true;
    if (aDoubles.empty())
    {
        CreateDoubles(podium, false);
    }
    bHasJumper = pJumper != nullptr;
    for (SDouble& other : aDoubles)
    {
        other.isJumper = pJumper && other.playerid == *pJumper;
    }
    if (pJumper)
    {
        jumper = *pJumper;
        // he may not be here for this player, but somebody has to jump
        if (!FindJumper() && !aDoubles.empty())
        {
            aDoubles.back().isJumper = true;
        }
    }
    CModLog::Write("Presidente: empieza la escena %d, %d personajes", stage, static_cast<int>(aDoubles.size()));
}

bool CGuardScenes::Process()
{
    if (nScene == 0)
    {
        return false;
    }
    ShowPlayers(false);
    SetInvincible(true);
    if (nScene != STAGE_HOME)
    {
        ShowStage(PODIUM);
        KeepMeeting(true, PODIUM);
    }
    const bool hasEnded = nScene == STAGE_SPEECH ? PlaySpeech() : nScene == STAGE_CHECK ? PlayCheck() : nScene == STAGE_JUMP ? PlayJump() : PlayHome();
    if (hasEnded && (nScene == STAGE_JUMP || nScene == STAGE_HOME))
    {
        End();
    }
    return hasEnded;
}

void CGuardScenes::End()
{
    if (nScene == 0)
    {
        return;
    }
    const bool wasSlow = nScene == STAGE_CHECK || nScene == STAGE_JUMP;
    nScene = 0;
    if (wasSlow)
    {
        SetTimeScale(1.0f);
    }
    CErrandVoices::Stop();
    CSound::StopClip(nHum);
    nHum = 0;
    DestroyDoubles();
    KeepCrowd(false);
    Destroy(pPresident);
    Destroy(pKeeper);
    Destroy(pLeader);
    Destroy(pGuest);
    ShowPlayers(true);
    SceneTools::End();
}

void CGuardScenes::Reset()
{
    End();
    KeepMeeting(false, CVector(0.0f, 0.0f, 0.0f));
}

void CGuardScenes::Forget()
{
    if (nScene == STAGE_CHECK || nScene == STAGE_JUMP)
    {
        SetTimeScale(1.0f);
    }
    nScene = 0;
    pPresident = pKeeper = pLeader = pGuest = nullptr;
    std::fill(std::begin(apCrowd), std::end(apCrowd), nullptr);
    aDoubles.clear();
    bHasFloor = false;
}

void CGuardScenes::DrawInWorld()
{
    if (nScene == 0)
    {
        return;
    }
    const float time = GetSceneTime();
    if (nScene == STAGE_HOME)
    {
        DrawHome();
        return;
    }
    // the glass, up there
    const bool isSeen = nScene == STAGE_CHECK || nScene == STAGE_JUMP || time > GetSpeechLine(3);
    if (isSeen && (nScene != STAGE_JUMP || time < SHOT_AT + 0.3f))
    {
        const float level = 0.6f + 0.4f * std::sin(time * 5.0f);
        const bool isShot = nScene == STAGE_JUMP && time > SHOT_AT;
        CCoronas::RegisterCorona(0x4D5F70, nullptr, 255, isShot ? 190 : 250, isShot ? 90 : 235, static_cast<unsigned char>(isShot ? 255 : 210 * level), GLINT,
            isShot ? 4.5f : 1.6f, 400.0f, CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    }
    if (nScene != STAGE_JUMP)
    {
        return;
    }
    // the bullet, with what it leaves in the air
    if (time > SHOT_AT && time < HIT_AT + 0.35f)
    {
        const CVector chest = GetChest(FindJumper());
        const float part = std::clamp((time - SHOT_AT) / (HIT_AT - SHOT_AT), 0.0f, 1.0f);
        const float fade = 1.0f - Smooth((time - HIT_AT) / 0.35f);
        for (int i = 0; i < 26; i++)
        {
            const float back = part - i * 0.012f;
            if (back > 0.0f)
            {
                C3dShapes::AddGlow(GLINT + (chest - GLINT) * back, i == 0 ? 0.16f : 0.07f, {255.0f, 232.0f, 180.0f, (i == 0 ? 255.0f : 120.0f - i * 4.0f) * fade});
            }
        }
    }
    if (nHurtSparksAt != 0 && GetTickCount() - nHurtSparksAt < 900)
    {
        const float part = (GetTickCount() - nHurtSparksAt) / 900.0f;
        const CVector chest = GetChest(FindJumper());
        for (int i = 0; i < 14; i++)
        {
            const float angle = i * 2.4f;
            const float out = (0.25f + 0.1f * (i % 4)) * std::sqrt(part) * 2.0f;
            C3dShapes::AddGlow(chest + CVector(std::cos(angle) * out, std::sin(angle) * out, (i % 5 - 1.5f) * 0.25f * part), 0.06f,
                {255.0f, 210.0f, 120.0f, 230.0f * (1.0f - part)});
        }
    }
}

void CGuardScenes::Draw()
{
    if (nScene == STAGE_CHECK)
    {
        DrawCheck();
    }
}

bool CGuardScenes::WndProc(UINT message, WPARAM wParam)
{
    if (nScene != STAGE_CHECK || message != WM_KEYDOWN || wParam != VK_SPACE || CChat::m_bInputActive)
    {
        return false;
    }
    Press();
    return true;
}
