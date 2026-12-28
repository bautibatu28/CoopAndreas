#include "stdafx.h"
#include "CChaosChallenge.h"
#include "CChaosActions.h"
#include "CChaosFiles.h"
#include "CChaosGames.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosPhone.h"
#include "CChaosStrike.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CServerTime.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"
#include <CStats.h>
#include <cwctype>
#include <set>

using namespace ChaosTools;
using namespace ChaosShared;
using Shapes::FromHue;

enum eTask
{
    TASK_JUMP,
    TASK_DUCK,
    TASK_RUN,
    TASK_FREEZE,
    TASK_DANCE,
    TASK_KILL,
    TASK_CHAT,
    TASK_HIT,
    TASK_DRIVE,
    TASK_HORN,
    TASK_SPEED,
    TASK_COUNT
};
static_assert(TASK_COUNT <= MAX_CHALLENGE_TASK + 1);

struct STask
{
    const wchar_t* order;  // for him
    const wchar_t* told;   // for the others: "... tiene que"
    int goal;
    uint32_t limitMs;
};

static const STask aTasks[TASK_COUNT] = {
    {L"SALT\u00C1 8 VECES", L"saltar 8 veces", 8, 14000},
    {L"AGACHATE 6 VECES", L"agacharse 6 veces", 6, 14000},
    {L"CORR\u00C9: ALEJATE 80 METROS", L"alejarse 80 metros", 80, 19000},
    {L"QUIETO: NO TOQUES NADA", L"quedarse quieto", 7, 9000},
    {L"PONETE A BAILAR (CON LA B)", L"ponerse a bailar", 4, 20000},
    {L"MAT\u00C1 A 2 PEATONES", L"matar a 2 peatones", 2, 28000},
    {L"ESCRIB\u00CD EN EL CHAT (F6): ", L"escribir en el chat: ", 1, 26000},
    {L"PEG\u00C1 15 PI\u00D1AS O TIROS", L"pegar 15 veces", 15, 13000},
    {L"SUBITE A MANEJAR ALGO", L"subirse a manejar algo", 1, 24000},
    {L"TOC\u00C1 BOCINA 10 VECES", L"tocar bocina 10 veces", 10, 11000},
    {L"LLEG\u00C1 A 120 KM/H", L"llegar a 120 km/h", 120, 20000},
};

// without the accents, so it is the same with any keyboard
static const wchar_t* aPhrases[] = {L"soy un pancho", L"aguante el caos", L"perdon mama", L"me rindo", L"quiero un pancho",
    L"los amo a todos", L"soy malisimo"};

static constexpr uint32_t DURATION_MS = 60000;
static constexpr uint32_t SPIN_MS = 3800;
static constexpr uint32_t TALK_MS = 6700;
static constexpr uint32_t PUNISH_MS = 16000;
static constexpr uint32_t CELEBRATE_MS = 3500;
static constexpr uint32_t SEND_MS = 200;
static constexpr int REWARD = 10000;
static constexpr float KMH = 180.0f;  // m_vecMoveSpeed -> km/h

static bool bActive = false;
static SChaosRun current;
static playerid_t chosen{};
static bool bTold = false;  // what he has to do is known
static int nTask = 0;
static int nVariant = 0;
static int nPhase = CHALLENGE_DOING;
static int nProgress = 0;
static int nGoal = 1;
static uint32_t nEndsAt = 0;    // server time
static uint32_t nPhaseAt = 0;   // `elapsed`
static int nShownName = -1;
static int nClip = 0;
static bool bTalking = false;

// only the one who has been chosen
static CControllerState controls{};
static CControllerState lastControls{};
static uint32_t nSentAt = 0;
static uint32_t nPressedAt = 0;
static uint32_t nDancedMs = 0;
static uint32_t nLastFrame = 0;
static CVector vecOrigin;
static float fKillsBefore = 0.0f;
static std::set<int> aLiving;
static int nSeenKills = 0;
static bool bWritten = false;

static bool IsMine()
{ return IsMe(chosen); }

static std::wstring GetTold()
{
    std::wstring text = aTasks[nTask].told;
    return nTask == TASK_CHAT ? text + aPhrases[nVariant % std::size(aPhrases)] : text;
}

static std::wstring GetOrder()
{
    std::wstring text = aTasks[nTask].order;
    if (nTask == TASK_CHAT)
    {
        std::wstring phrase = aPhrases[nVariant % std::size(aPhrases)];
        std::transform(phrase.begin(), phrase.end(), phrase.begin(), [](wchar_t letter) { return static_cast<wchar_t>(towupper(letter)); });
        text += phrase;
    }
    return text;
}

static void SetPhase(int phase)
{
    nPhase = phase;
    nPhaseAt = current.elapsed;
    if (phase == CHALLENGE_DONE)
    {
        CChaosHud::Announce(IsMine() ? L"\u00A1Zafaste!" : L"\u00A1" + GetName(chosen) + L" zaf\u00F3!");
        CSound::Play(SOUND_GOOD);
    }
    else if (phase == CHALLENGE_FAILED)
    {
        if (IsMine())
        {
            CChaosGames::LaughAtLoser();
        }
        CChaosHud::Announce(IsMine() ? L"\u00A1Corr\u00E9!" : L"\u00A1" + GetName(chosen) + L" no cumpli\u00F3!");
        CSound::Play(SOUND_WRONG);
        CSound::Play(SOUND_IMPACT);
    }
}

// The one who has been chosen

static void Send()
{
    nSentAt = GetTickCount();
    Packets::Chaos::ChaosChallenge packet{};
    packet.startedAt = current.startedAt;
    packet.task = nTask;
    packet.variant = nVariant;
    packet.phase = nPhase;
    packet.progress = std::clamp(nProgress, 0, MAX_CHALLENGE_GOAL);
    packet.goal = std::clamp(nGoal, 1, MAX_CHALLENGE_GOAL);
    packet.endsAt = nEndsAt;
    GetPacketFactory().Send(packet);
}

static CVehicle* FindFreeVehicle(CPlayerPed* pPed, float maxDistance)
{
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pVehicle = pNetworkVehicle->m_pVehicle;
        if (pVehicle && pVehicle->m_matrix && HasWheels(pVehicle) && pVehicle->m_nStatus != STATUS_WRECKED &&
            !(pVehicle->m_pDriver && pVehicle->m_pDriver->IsPlayer()) &&
            GetDistance(pVehicle->GetPosition(), pPed->GetPosition()) < maxDistance)
        {
            return pVehicle;
        }
    }
    return nullptr;
}

static int CountPeds(CPlayerPed* pPed, float maxDistance)
{
    int count = 0;
    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        CPed* pOther = pPool->GetAt(i);
        count += IsRandomPed(pOther) && GetDistance(pOther->GetPosition(), pPed->GetPosition()) < maxDistance;
    }
    return count;
}

// only what is possible where he is
static bool IsPossible(int task, CPlayerPed* pPed)
{
    CVehicle* pVehicle = GetDrivenVehicle(pPed);
    const bool isOnFoot = !IsInVehicle(pPed) && !IsSwimming(pPed);
    switch (task)
    {
        case TASK_JUMP:
        case TASK_DUCK:
        case TASK_DANCE:
        case TASK_HIT:
            return isOnFoot;
        case TASK_RUN:
            return (isOnFoot || pVehicle) && IsOutside(pPed);
        case TASK_KILL:
            return CountPeds(pPed, 70.0f) >= 4;
        case TASK_DRIVE:
            return isOnFoot && IsOutside(pPed) && FindFreeVehicle(pPed, 60.0f);
        case TASK_HORN:
        case TASK_SPEED:
            return pVehicle && HasWheels(pVehicle) && IsOutside(pPed) && pVehicle->m_nVehicleSubType != VEHICLE_BMX;
        default:
            return true;
    }
}

static void ChooseTask(CPlayerPed* pPed)
{
    std::vector<int> aPossible;
    for (int task = 0; task < TASK_COUNT; task++)
    {
        if (IsPossible(task, pPed))
        {
            aPossible.push_back(task);
        }
    }
    nTask = aPossible[Roll(current, 60) % aPossible.size()];
    nVariant = static_cast<int>(Roll(current, 61) % std::size(aPhrases));
    nGoal = aTasks[nTask].goal;
    nProgress = 0;
    nEndsAt = g_serverTime + aTasks[nTask].limitMs;
    bTold = true;
    nPhase = CHALLENGE_DOING;

    vecOrigin = pPed->GetPosition();
    nPressedAt = 0;
    nDancedMs = 0;
    nLastFrame = GetTickCount();
    lastControls = controls;
    fKillsBefore = CStats::GetStatValue(STAT_PEOPLE_YOUVE_WASTED);
    aLiving.clear();
    nSeenKills = 0;
    bWritten = false;
    CModLog::Write("Caos: te toco hacer algo rapido (%d)", nTask);
}

// a key which has just been pressed. Too fast doesn't count, nobody can do it so fast
static bool IsPressed(short now, short before, uint32_t pauseMs)
{
    if (now == 0 || before != 0 || GetTickCount() - nPressedAt < pauseMs)
    {
        return false;
    }
    nPressedAt = GetTickCount();
    return true;
}

static bool IsAnythingPressed()
{
    return abs(controls.LeftStickX) > 40 || abs(controls.LeftStickY) > 40 || controls.ButtonSquare != 0 ||
           controls.ButtonCross != 0 || controls.ButtonCircle != 0 || controls.ButtonTriangle != 0 || controls.ShockButtonL != 0;
}

// the game counts them, but not always the ones which another player moves
static int CountKills(CPlayerPed* pPed)
{
    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        CPed* pOther = pPool->GetAt(i);
        if (IsRandomPed(pOther))
        {
            aLiving.insert(CPools::GetPedRef(pOther));
        }
    }
    for (auto it = aLiving.begin(); it != aLiving.end();)
    {
        CPed* pOther = CPools::GetPed(*it);
        if (pOther && pOther->IsAlive())
        {
            it++;
            continue;
        }
        const bool isMine = pOther && pOther->m_pLastEntityDamage &&
                            (pOther->m_pLastEntityDamage == pPed || (IsInVehicle(pPed) && pOther->m_pLastEntityDamage == pPed->m_pVehicle));
        nSeenKills += isMine;
        it = aLiving.erase(it);
    }
    return std::max(nSeenKills, static_cast<int>(CStats::GetStatValue(STAT_PEOPLE_YOUVE_WASTED) - fKillsBefore));
}

static void UpdateProgress(CPlayerPed* pPed)
{
    const uint32_t step = std::min<uint32_t>(GetTickCount() - nLastFrame, 100);
    nLastFrame = GetTickCount();
    const uint32_t left = static_cast<uint32_t>(std::max(static_cast<int32_t>(nEndsAt - g_serverTime), 0));
    const uint32_t passed = aTasks[nTask].limitMs - std::min(left, aTasks[nTask].limitMs);
    switch (nTask)
    {
        case TASK_JUMP:
            nProgress += pPed->m_nPedFlags.bIsStanding && IsPressed(controls.ButtonSquare, lastControls.ButtonSquare, 350);
            break;
        case TASK_DUCK:
            nProgress += IsPressed(controls.ShockButtonL, lastControls.ShockButtonL, 250);
            break;
        case TASK_RUN:
            nProgress = std::max(nProgress, static_cast<int>(GetDistance(pPed->GetPosition(), vecOrigin)));
            break;
        case TASK_FREEZE:
            if (passed > 1300 && IsAnythingPressed())
            {
                nEndsAt = g_serverTime;  // he has moved
                break;
            }
            nProgress = passed > 1300 ? static_cast<int>((passed - 1300) / 1000) : 0;
            break;
        case TASK_DANCE:
            nDancedMs += CEmoteSync::IsDancing() ? step : 0;
            nProgress = static_cast<int>(nDancedMs / 1000);
            break;
        case TASK_KILL:
            nProgress = CountKills(pPed);
            break;
        case TASK_CHAT:
            nProgress = bWritten;
            break;
        case TASK_HIT:
            nProgress += IsPressed(controls.ButtonCircle, lastControls.ButtonCircle, 120);
            break;
        case TASK_DRIVE:
            nProgress = GetDrivenVehicle(pPed) != nullptr;
            break;
        case TASK_HORN:
            nProgress += GetDrivenVehicle(pPed) && IsPressed(controls.ShockButtonL, lastControls.ShockButtonL, 120);
            break;
        case TASK_SPEED:
            if (CVehicle* pVehicle = GetDrivenVehicle(pPed))
            {
                nProgress = std::max(nProgress, static_cast<int>(pVehicle->m_vecMoveSpeed.Magnitude() * KMH));
            }
            break;
    }
    lastControls = controls;
    nProgress = std::clamp(nProgress, 0, nGoal);
}

static void Punish(SChaosRun& run, CPlayerPed* pPed)
{
    static constexpr int aModels[] = {405, 410, 436, 439, 458, 474, 492, 549};
    const uint32_t pause = static_cast<uint32_t>(850.0f / GetPower());
    if (!IsStep(run, pause))
    {
        return;
    }
    if (!CChaosStrike::CanHit(pPed) || CGame::currArea != 0)
    {
        // he has hidden in a building
        if (run.stepCount % 3 == 0)
        {
            const float angle = GetRandom(0.0f, 6.28f);
            CVector place = pPed->GetPosition();
            place.x += cosf(angle) * 5.5f;
            place.y += sinf(angle) * 5.5f;
            CChaosActions::Explode(place);
        }
        return;
    }
    if (run.stepCount % 3 == 2)
    {
        CChaosStrike::DropVehicle(aModels[rand() % std::size(aModels)], CChaosStrike::Aim(pPed, 0.0f, 9.0f), true);
        return;
    }
    CChaosStrike::DropRocket(CChaosStrike::Aim(pPed, 1.0f, 12.0f));
}

static void ProcessMine(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    if (run.elapsed < SPIN_MS + TALK_MS)
    {
        return;
    }
    if (!bTold)
    {
        if (pPed)
        {
            ChooseTask(pPed);
            Send();
        }
        return;
    }
    const int before = nPhase;
    if (nPhase == CHALLENGE_DOING)
    {
        if (!pPed)
        {
            SetPhase(CHALLENGE_FAILED);
        }
        else
        {
            const int progress = nProgress;
            UpdateProgress(pPed);
            if (nProgress > progress && nTask != TASK_RUN && nTask != TASK_SPEED)
            {
                CSound::Play(SOUND_COIN, 0.5f, 1.0f + 0.6f * nProgress / nGoal);
            }
            if (nProgress >= nGoal)
            {
                CWorld::Players[0].m_nMoney += static_cast<int>(REWARD * GetPower());
                SetPhase(CHALLENGE_DONE);
            }
            else if (static_cast<int32_t>(g_serverTime - nEndsAt) >= 0)
            {
                SetPhase(CHALLENGE_FAILED);
            }
        }
    }
    else if (nPhase == CHALLENGE_FAILED && pPed && run.elapsed - nPhaseAt < PUNISH_MS)
    {
        Punish(run, pPed);
    }
    if (nPhase != before || GetTickCount() - nSentAt >= SEND_MS)
    {
        Send();
    }
}

void CChaosChallenge::OnChatMessage(const std::wstring& text)
{
    if (!bActive || !bTold || !IsMine() || nPhase != CHALLENGE_DOING || nTask != TASK_CHAT)
    {
        return;
    }
    std::wstring plain;
    for (wchar_t letter : text)
    {
        static constexpr const wchar_t* FROM = L"\u00E1\u00E9\u00ED\u00F3\u00FA\u00FC";
        static constexpr const wchar_t* TO = L"aeiouu";
        letter = static_cast<wchar_t>(towlower(letter));
        const wchar_t* pFound = wcschr(FROM, letter);
        plain += pFound && letter != 0 ? TO[pFound - FROM] : letter;
    }
    bWritten = bWritten || plain.find(aPhrases[nVariant % std::size(aPhrases)]) != std::wstring::npos;
}

void CChaosChallenge::ReadControls(CPad* pPad)
{ controls = pPad->NewState; }

// Everybody

void CChaosChallenge::HandlePacket(const Packets::Chaos::ChaosChallenge& packet)
{
    if (!bActive || packet.startedAt != current.startedAt || IsMine() || !(packet.senderPlayerid.value == chosen) ||
        packet.task >= TASK_COUNT)
    {
        return;
    }
    bTold = true;
    nTask = packet.task;
    nVariant = packet.variant;
    nProgress = packet.progress;
    nGoal = packet.goal;
    nEndsAt = packet.endsAt;
    if (packet.phase != nPhase)
    {
        SetPhase(packet.phase);
    }
}

static void BeginChallenge(SChaosRun& run)
{
    const std::vector<playerid_t> aPlayers = GetEverybody();
    current = run;
    chosen = aPlayers[Roll(run, 5) % aPlayers.size()];
    bActive = run.elapsed < SPIN_MS + TALK_MS;  // otherwise he has just joined
    bTold = false;
    bTalking = false;
    nPhase = CHALLENGE_DOING;
    nProgress = 0;
    nGoal = 1;
    nPhaseAt = 0;
    nShownName = -1;
    nClip = 0;
    nSentAt = 0;
}

static void ProcessChallenge(SChaosRun& run)
{
    if (!bActive)
    {
        return;
    }
    current.elapsed = run.elapsed;
    if (run.elapsed >= SPIN_MS && !bTalking)
    {
        bTalking = true;
        CSound::Play(SOUND_CLICK, 0.8f);
        nClip = CSound::PlayClip(CChaosFiles::GetClip(FILE_CALL_CHOSEN));
        CSound::Play(SOUND_IMPACT, 0.7f);
    }
    if (nClip != 0)
    {
        CSound::SetClipVolume(nClip, 1.0f, 1.0f);
    }
    if (IsMine())
    {
        // he needs some time to put it away
        if (run.elapsed + 900 >= SPIN_MS && run.elapsed + 1900 < SPIN_MS + TALK_MS)
        {
            CChaosPhone::Use(run.elapsed < SPIN_MS ? PHONE_LOOKING : PHONE_TALKING);
        }
        ProcessMine(run);
    }
    static bool bShouted = false;
    if (bTold && nTask == TASK_KILL && nPhase == CHALLENGE_DOING)
    {
        if (!bShouted)
        {
            bShouted = true;
            CSound::PlayClip(CChaosFiles::GetClip(FILE_CHOSEN_KILL));
        }
    }
    else
    {
        bShouted = false;
    }

    const bool isGone = !IsMine() && !CNetworkPlayerManager::GetPlayer(chosen);
    const bool isLost = !bTold && run.elapsed > SPIN_MS + TALK_MS + 6000;
    const uint32_t inPhase = run.elapsed - nPhaseAt;
    const bool isOver = (nPhase == CHALLENGE_DONE && inPhase > CELEBRATE_MS) || (nPhase == CHALLENGE_FAILED && inPhase > PUNISH_MS + 1500);
    if (isGone || isLost || isOver)
    {
        CChaosMode::FinishEarly(run.id, run.startedAt);
    }
}

static void EndChallenge(SChaosRun&)
{
    CSound::StopClip(nClip);
    nClip = 0;
    bActive = false;
}

// Drawing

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

static void DrawFitted(eBigFont font, const std::wstring& text, float x, float y, const SShapeColor& color, float maxWidth, float scale = 1.0f)
{
    const float width = CBigFont::GetWidth(font, text) * scale;
    CBigFont::Draw(font, text, Text(x, y, color, scale * std::min(1.0f, maxWidth / std::max(width, 1.0f))));
}

// the names pass slower and slower, and it stops at his one
static void DrawSpin(float unit, float x, float top, float width)
{
    const std::vector<playerid_t> aPlayers = GetEverybody();
    const auto it = std::find(aPlayers.begin(), aPlayers.end(), chosen);
    const int last = static_cast<int>(it == aPlayers.end() ? 0 : it - aPlayers.begin());
    const float part = std::min(current.elapsed / (SPIN_MS - 700.0f), 1.0f);
    const float eased = 1.0f - (1.0f - part) * (1.0f - part) * (1.0f - part);
    const int count = static_cast<int>(aPlayers.size());
    const int steps = count * std::max(20 / count, 1) + last;
    const int step = std::min(static_cast<int>(eased * (steps + 0.999f)), steps);
    if (step != nShownName)
    {
        nShownName = step;
        CSound::Play(SOUND_TICK, 0.8f, step == steps ? 1.5f : 1.0f);
    }
    const bool isDecided = step == steps && part >= 1.0f;
    const std::wstring name = GetName(aPlayers[step % count]);
    DrawFitted(BIG_FONT_NORMAL, L"\u00BFA QUI\u00C9N LE TOCA?", x, top + 34.0f * unit, {255.0f, 220.0f, 120.0f}, width);
    DrawFitted(BIG_FONT_TITLE, name, x, top + 104.0f * unit, isDecided ? SShapeColor{255.0f, 80.0f, 70.0f} : SShapeColor{}, width,
        isDecided ? 1.05f + 0.06f * sinf(current.elapsed / 90.0f) : 0.85f);
}

void CChaosChallenge::Draw()
{
    if (!bActive || !CBigFont::IsReady())
    {
        return;
    }
    const uint32_t inPhase = current.elapsed - nPhaseAt;
    if (nPhase != CHALLENGE_DOING && inPhase > (nPhase == CHALLENGE_DONE ? CELEBRATE_MS : PUNISH_MS))
    {
        return;
    }
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float width = 860.0f * unit;
    const bool isSmall = nPhase != CHALLENGE_DOING;
    const float height = (isSmall ? 74.0f : 168.0f) * unit;
    const float lean = 18.0f * unit;
    const float x = RsGlobal.maximumWidth * 0.5f;
    const float left = x - width * 0.5f;
    const float enter = std::min(current.elapsed / 300.0f, 1.0f);
    const float top = RsGlobal.maximumHeight * 0.05f - (1.0f - enter) * (1.0f - enter) * height * 1.5f;
    const float inner = width - 90.0f * unit;

    const bool isDoing = nPhase == CHALLENGE_DOING && bTold;
    const float limit = static_cast<float>(aTasks[nTask].limitMs);
    const float leftMs = std::clamp(static_cast<float>(static_cast<int32_t>(nEndsAt - g_serverTime)), 0.0f, limit);
    const bool isHurry = isDoing && leftMs < 5000.0f;
    const SShapeColor main = nPhase == CHALLENGE_DONE ? SShapeColor{80.0f, 220.0f, 110.0f}
                             : nPhase == CHALLENGE_FAILED || isHurry ? SShapeColor{240.0f, 60.0f, 50.0f} : SShapeColor{255.0f, 170.0f, 50.0f};

    Shapes::Leaning(left + 6.0f * unit, top + 8.0f * unit, width, height, lean, {0.0f, 0.0f, 0.0f, 0.45f}, {0.0f, 0.0f, 0.0f, 0.45f});
    Shapes::Leaning(left, top, width, height, lean, {24.0f, 14.0f, 20.0f, 0.94f}, {52.0f, 16.0f, 30.0f, 0.94f});
    Shapes::Leaning(left, top, 12.0f * unit, height, lean, main, main);
    if (isDoing)
    {
        const float barTop = top + height - 40.0f * unit;
        const float barWidth = width - 130.0f * unit;
        const float barLeft = left + 65.0f * unit;
        Shapes::Box(barLeft, barTop, barWidth, 16.0f * unit, {0.0f, 0.0f, 0.0f, 0.6f});
        const float done = barWidth * std::clamp(static_cast<float>(nProgress) / nGoal, 0.0f, 1.0f);
        Shapes::Box(barLeft, barTop, done, 16.0f * unit, FromHue(0.28f, 0.8f), FromHue(0.36f, 0.8f), FromHue(0.36f, 0.8f, 0.8f), FromHue(0.28f, 0.8f, 0.8f));
        Shapes::Box(left, top + height - 7.0f * unit, width * leftMs / limit, 7.0f * unit, main);
    }
    Shapes::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    const SShapeColor white;
    const std::wstring name = GetName(chosen);
    if (nPhase == CHALLENGE_DONE)
    {
        const std::wstring money = L"$" + std::to_wstring(static_cast<int>(REWARD * GetPower()));
        DrawFitted(BIG_FONT_MEDIUM, IsMine() ? L"\u00A1Bien! +" + money : name + L" cumpli\u00F3: +" + money, x, top + height * 0.5f, main, inner);
    }
    else if (nPhase == CHALLENGE_FAILED)
    {
        DrawFitted(BIG_FONT_MEDIUM, IsMine() ? L"\u00A1VIENEN POR VOS!" : L"\u00A1Vienen por " + name + L"!", x, top + height * 0.5f, main, inner);
    }
    else if (current.elapsed < SPIN_MS)
    {
        DrawSpin(unit, x, top, inner);
    }
    else if (!isDoing)
    {
        DrawFitted(BIG_FONT_TITLE, IsMine() ? L"\u00A1TE TOC\u00D3 A VOS!" : L"\u00A1LE TOC\u00D3 A " + name + L"!", x, top + 56.0f * unit, main, inner, 0.82f);
        const float time = (current.elapsed - SPIN_MS) / 1000.0f;
        for (const SSubtitle& subtitle : CChaosFiles::GetSubtitles(FILE_CALL_CHOSEN))
        {
            if (time >= subtitle.begin && time < subtitle.end)
            {
                DrawFitted(BIG_FONT_NORMAL, subtitle.text, x, top + 122.0f * unit, {255.0f, 244.0f, 200.0f}, inner);
            }
        }
    }
    else
    {
        const std::wstring title = IsMine() ? L"\u00A1R\u00C1PIDO!" : name + L" tiene que";
        DrawFitted(BIG_FONT_NORMAL, title, x - 40.0f * unit, top + 28.0f * unit, {255.0f, 220.0f, 120.0f}, inner - 160.0f * unit);
        DrawFitted(BIG_FONT_MEDIUM, IsMine() ? GetOrder() : GetTold(), x, top + 82.0f * unit, white, inner);
        const float second = leftMs / 1000.0f;
        const float beat = isHurry ? 1.0f + 0.35f * std::max(second - floorf(second) - 0.5f, 0.0f) : 1.0f;
        CBigFont::Draw(BIG_FONT_MEDIUM, std::to_wstring(static_cast<int>(ceilf(second))), Text(left + width - 58.0f * unit, top + 34.0f * unit, main, beat));
        if (nGoal > 1)
        {
            CBigFont::Draw(BIG_FONT_SMALL, std::to_wstring(nProgress) + L" / " + std::to_wstring(nGoal), Text(x, top + height - 32.0f * unit, white));
        }
    }
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    // the same name as the other calls, so it is a surprise
    {157, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginChallenge, ProcessChallenge, EndChallenge},
};

const SChaosEffect* CChaosChallenge::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
