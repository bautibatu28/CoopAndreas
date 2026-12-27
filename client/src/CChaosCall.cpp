#include "stdafx.h"
#include "CChaosCall.h"
#include "CChaosActions.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"

using namespace ChaosTools;
using Shapes::FromHue;

enum eCall
{
    CALL_RACCA,
    CALL_JOKE,
    CALL_PIZARRA,
    CALL_HELPER,
};

enum ePhase
{
    PHASE_NONE,
    PHASE_RINGING,
    PHASE_TALKING,
    PHASE_PAYING,
    PHASE_RAID,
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
static constexpr uint32_t PAY_MS = 15000;
static constexpr uint32_t RAID_MS = 26000;
static constexpr int PRICE = 1000;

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
static std::wstring sResult;
static uint32_t nResultUntil = 0;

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
{ return static_cast<eChaosFile>(FILE_CALL_RACCA + nCall); }

static void HangUp()
{
    CSound::StopClip(nClip);
    nClip = 0;
    CSound::Play(SOUND_HANG_UP);
    SetPhase(PHASE_NONE);
}

// What there is after each call

static void GiveHelp()
{
    static constexpr int aVehicles[] = {411, 541, 451, 415, 506, 429, 480, 560, 522};
    static constexpr int aWeapons[][2] = {{WEAPON_MINIGUN, 1000}, {WEAPON_RLAUNCHER, 25}, {WEAPON_RLAUNCHER_HS, 25},
        {WEAPON_M4, 800}, {WEAPON_SPAS12, 200}};

    CPlayerPed* pPed = GetPlayer();
    if (!pPed)
    {
        return;
    }
    int help = rand() % 4;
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

static CVector GetGround(CVector position)
{
    bool isFound = false;
    const float z = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 25.0f, &isFound, nullptr);
    if (isFound)
    {
        position.z = z;
    }
    return position;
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
    CSound::Play(SOUND_FALL, 0.8f, GetRandom(0.8f, 1.1f));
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

// nobody says anything about it
static void ProcessRaid()
{
    static constexpr size_t MAX_PLANES = 4;
    const uint32_t now = GetTickCount();
    const uint32_t time = GetPhaseTime();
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
        nNextPlaneAt = now + 2300;
        if (aPlanes.size() < MAX_PLANES)
        {
            SendPlane(pPed);
        }
    }
    if (static_cast<int32_t>(now - nNextBombAt) >= 0)
    {
        nNextBombAt = now + 700;
        const float angle = GetRandom(0.0f, 6.28f);
        const float distance = GetRandom(8.0f, 26.0f);
        CVector position = pPed->GetPosition();
        position.x += cosf(angle) * distance;
        position.y += sinf(angle) * distance;
        SBomb bomb;
        bomb.position = GetGround(position);
        bomb.fallsAt = now + 900;
        aBombs.push_back(bomb);
        CSound::Play(SOUND_FALL, 0.25f, 2.2f);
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
    const std::vector<SSubtitle>& aSubtitles = CChaosFiles::GetSubtitles(GetFile());
    fTalkLength = pClip ? pClip->GetLength() : (aSubtitles.empty() ? 3.0f : aSubtitles.back().end + 0.4f);
    nClip = pClip ? CSound::PlayClip(pClip) : 0;
}

static void FinishTalking()
{
    nClip = 0;
    switch (nCall)
    {
        case CALL_RACCA:
            CSound::Play(SOUND_HANG_UP);
            SetPhase(PHASE_RAID);
            nNextPlaneAt = GetTickCount() + 1500;
            nNextBombAt = GetTickCount() + 2500;
            break;
        case CALL_PIZARRA:
            SetPhase(PHASE_PAYING);
            CSound::Play(SOUND_VOTE_OPEN);
            break;
        case CALL_HELPER:
            SetPhase(PHASE_NONE);
            GiveHelp();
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
    if (!GetPlayer() && nPhase != PHASE_NONE && nPhase != PHASE_RAID)
    {
        CSound::Stop(SOUND_RING);
        HangUp();
        return;
    }
    switch (nPhase)
    {
        case PHASE_RINGING:
            if (GetTickCount() - nLastRingAt >= 2600)
            {
                nLastRingAt = GetTickCount();
                CSound::Play(SOUND_RING);
            }
            if (GetPhaseTime() >= RING_MS)
            {
                SetPhase(PHASE_NONE);
            }
            break;
        case PHASE_TALKING:
            ProcessTalking();
            break;
        case PHASE_PAYING:
            if (GetPhaseTime() >= PAY_MS)
            {
                AnswerPayment(false);
            }
            break;
        case PHASE_RAID:
            ProcessRaid();
            break;
        default:
            break;
    }
}

static void EndCall(SChaosRun&)
{
    CSound::Stop(SOUND_RING);
    CSound::StopClip(nClip);
    nClip = 0;
    nPhase = PHASE_NONE;
    aPlanes.clear();
    aBombs.clear();
}

bool CChaosCall::HandleKey(char key)
{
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
    if (nPhase == PHASE_PAYING)
    {
        AnswerPayment(key == 'Y');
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

static void DrawPhone()
{
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float time = GetPhaseTime() / 1000.0f;
    const bool isRinging = nPhase == PHASE_RINGING;
    const bool isPaying = nPhase == PHASE_PAYING;
    const SShapeColor green = {70.0f, 220.0f, 110.0f};
    const SShapeColor red = {240.0f, 75.0f, 75.0f};
    const SShapeColor main = isPaying ? SShapeColor{255.0f, 200.0f, 80.0f} : green;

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
        const float buttonTop = top + 84.0f * unit;
        const float buttonWidth = width * 0.44f;
        const float buttonHeight = 44.0f * unit;
        Shapes::Leaning(left + width * 0.05f, buttonTop, buttonWidth, buttonHeight, lean * 0.6f, green.Darker(0.45f), green.Darker(0.6f));
        Shapes::Leaning(left + width * 0.52f, buttonTop, buttonWidth, buttonHeight, lean * 0.6f, red.Darker(0.45f), red.Darker(0.6f));
        const float duration = static_cast<float>(isPaying ? PAY_MS : RING_MS) / 1000.0f;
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
    else if (isPaying)
    {
        CBigFont::Draw(BIG_FONT_MEDIUM, L"\u00BFLe pag\u00E1s los $" + std::to_wstring(PRICE) + L"?",
            Text(middle + 20.0f * unit, textY, FromHue(0.12f, 0.6f)));
    }
    else
    {
        wchar_t clock[16];
        const int seconds = static_cast<int>(fTalkTime);
        swprintf(clock, std::size(clock), L"%02d:%02d", seconds / 60, seconds % 60);
        CBigFont::Draw(BIG_FONT_MEDIUM, L"En llamada", Text(middle - 70.0f * unit, textY, white));
        CBigFont::Draw(BIG_FONT_NORMAL, clock, Text(middle + 110.0f * unit, textY, FromHue(0.36f, 0.5f)));
    }
    if (nPhase != PHASE_TALKING)
    {
        const float buttonY = top + 106.0f * unit;
        CBigFont::Draw(BIG_FONT_NORMAL, isPaying ? L"Y  S\u00ED, pagar" : L"Y  Atender", Text(left + width * 0.27f + lean * 0.3f, buttonY, white));
        CBigFont::Draw(BIG_FONT_NORMAL, isPaying ? L"N  No" : L"N  Cortar", Text(left + width * 0.74f + lean * 0.3f, buttonY, white));
    }
    CBigFont::End();
}

static void DrawSubtitles()
{
    for (const SSubtitle& subtitle : CChaosFiles::GetSubtitles(GetFile()))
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

void CChaosCall::Draw()
{
    if (nPhase == PHASE_RINGING || nPhase == PHASE_TALKING || nPhase == PHASE_PAYING)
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

static const SChaosEffect aEffects[] = {
    {144, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_RACCA},
    {145, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_JOKE},
    {146, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, true, BeginCall, ProcessCall, EndCall, CALL_PIZARRA},
    {147, L"Llamada", DURATION_MS, CHAOS_GROUP_CALL, false, BeginCall, ProcessCall, EndCall, CALL_HELPER},
};

const SChaosEffect* CChaosCall::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
