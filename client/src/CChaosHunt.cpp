#include "stdafx.h"
#include "CChaosHunt.h"
#include "CChaosAbduction.h"
#include "CChaosHitmen.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CPoster.h"
#include "UI/CShapes.h"

using namespace ChaosTools;
using namespace ChaosShared;

static constexpr uint32_t SPIN_MS = 3800;
static constexpr uint32_t POSTER_MS = 6800;  // until it goes away
static constexpr uint32_t HIDING_MS = 15000;
static constexpr uint32_t HUNT_MS = 120000;
static constexpr uint32_t INSIDE_MS = 45000;  // he can't stay in the buildings longer than that
static constexpr uint32_t RESULT_MS = 5500;
static constexpr uint32_t LATE_MS = 25000;  // he was dead, or he doesn't answer
static constexpr uint32_t DURATION_MS = POSTER_MS + HIDING_MS + HUNT_MS + INSIDE_MS + RESULT_MS + LATE_MS;
static constexpr uint32_t SEND_MS = 250;
static constexpr uint32_t SILENCE_MS = 15000;
static constexpr uint32_t REMEMBER_MS = 12000;  // who has hurt him, if he dies because of it a bit later
static_assert(HUNT_MS <= MAX_HUNT_MS && HIDING_MS <= MAX_HUNT_MS);

static constexpr int FIRST_PRICE = 10000;
static constexpr int LAST_PRICE = 30000;
static constexpr int RISE = 2000;
static constexpr uint32_t RISE_MS = 10000;

static bool bActive = false;
static SChaosRun current;
static playerid_t wanted{};
static playerid_t killer{};
static std::wstring sName;  // he may be gone already
static bool bStarted = false;  // it is known how it goes
static int nPhase = HUNT_HIDING;
static uint32_t nPhaseAt = 0;  // `elapsed`
static uint32_t nLeftMs = 0;
static bool bInside = false;
static bool bAlone = false;
static uint32_t nHeardAt = 0;
static uint32_t nLastFrame = 0;
static uint32_t nOverAt = 0;  // which one has already ended, an old state may still come
static uint32_t nArmedAt = 0;  // when it was checked, or when the hitmen were called
static int nShownName = -1;
static int nShownPrice = 0;

// only the one who is wanted
static uint32_t nSentAt = 0;
static uint32_t nInsideMs = 0;
static bool bProtected = false;
static bool bArmed = false;
static playerid_t attacker{};
static uint32_t nAttackedAt = 0;
static uint32_t nOthersAt = 0;  // when somebody who isn't a player did it
static bool bOthers = false;
static float fVehicleHealth = 0.0f;

static bool IsMine()
{ return IsMe(wanted); }

static bool IsOver()
{ return bStarted && nPhase != HUNT_HIDING && nPhase != HUNT_ON; }

static int GetPrice()
{
    if (!bStarted || nPhase == HUNT_HIDING)
    {
        return FIRST_PRICE;
    }
    const uint32_t passed = HUNT_MS - std::min(nLeftMs, HUNT_MS);
    return std::min(FIRST_PRICE + static_cast<int>(passed / RISE_MS) * RISE, LAST_PRICE);
}

static std::wstring GetMoneyText(int money)
{
    std::wstring text = std::to_wstring(money);
    for (int i = static_cast<int>(text.size()) - 3; i > 0; i -= 3)
    {
        text.insert(i, L".");
    }
    return L"$" + text;
}

// It would be over at once, or nobody could find him, or everybody has something else to do
bool CChaosHunt::AreEnemies(int effect, int other)
{
    static constexpr int aSpoiling[] = {
        35, 36, 38, 48, 49, 73, 88, 89, 114, 118, 130, 132, 133, 148, 149, 150, 158, 159, 170, 171, 172, 173, 174, 175, 176, 177,
        CChaosEffects::EFFECT_THREE_AT_ONCE};
    // the saucer takes everybody to another place, nothing else can move them then or hold their hands
    if (effect == CChaosAbduction::EFFECT || other == CChaosAbduction::EFFECT)
    {
        static constexpr int aBusy[] = {24, 28, 29, 88, 89, 107, 108, 116, 132, 133, 148, 149, 150, 158, 159, 171, 172, 173, 174, 176, 177};
        const SChaosEffect* pBusy = CChaosEffects::Find(effect == CChaosAbduction::EFFECT ? other : effect);
        return pBusy && (pBusy->group == CHAOS_GROUP_PLACE || pBusy->group == CHAOS_GROUP_SKIN || pBusy->id == EFFECT ||
                            std::find(std::begin(aBusy), std::end(aBusy), pBusy->id) != std::end(aBusy));
    }
    if (effect != EFFECT && other != EFFECT)
    {
        return false;
    }
    const SChaosEffect* pOther = CChaosEffects::Find(effect == EFFECT ? other : effect);
    return pOther && (pOther->group == CHAOS_GROUP_CALL ||
                         std::find(std::begin(aSpoiling), std::end(aSpoiling), pOther->id) != std::end(aSpoiling));
}

bool CChaosHunt::IsHappening()
{ return bActive; }

bool CChaosHunt::IsHiddenOnMap(const playerid_t& playerid)
{ return bActive && playerid == wanted && current.elapsed >= SPIN_MS && (!bStarted || nPhase == HUNT_HIDING); }

bool CChaosHunt::IsWantedOnMap(const playerid_t& playerid)
{ return bActive && bStarted && nPhase == HUNT_ON && playerid == wanted; }

// The weapons

static bool HasGun(CPed* pPed)
{
    for (int slot = 2; slot <= 7; slot++)
    {
        if (pPed->m_aWeapons[slot].m_eWeaponType != 0 && pPed->m_aWeapons[slot].m_nTotalAmmo > 0)
        {
            return true;
        }
    }
    return false;
}

// once for the one who is wanted, and the others whenever they have nothing. They have to be on foot
static void Arm(CPlayerPed* pPed)
{
    if (IsInVehicle(pPed) || (IsMine() ? bArmed : HasGun(pPed)))
    {
        return;
    }
    bArmed = true;
    CEmoteSync::Stop();
    GiveWeapon(pPed, IsMine() ? WEAPON_M4 : WEAPON_PISTOL, IsMine() ? 300 : 150);
}

// How it goes

static void GetPaid(int money)
{
    CWorld::Players[0].m_nMoney += money;
    CSound::Play(SOUND_COIN);
}

static void Protect(bool isProtected)
{
    if (bProtected != isProtected)
    {
        bProtected = isProtected;
        SetInvincible(isProtected);
    }
}

static std::wstring GetResult()
{
    const std::wstring money = GetMoneyText(GetPrice());
    switch (nPhase)
    {
        case HUNT_KILLED:
            return IsMe(killer) ? L"\u00A1Lo cazaste! +" + money : GetName(killer) + L" cobr\u00F3 " + money;
        case HUNT_ESCAPED:
            return IsMine() ? L"\u00A1Zafaste! +" + money : sName + L" se escap\u00F3 y cobr\u00F3 " + money;
        case HUNT_KILLED_BY_OTHERS:
            return bAlone ? L"Te cazaron los sicarios" : L"Lo mat\u00F3 otro: no cobra nadie";
        case HUNT_HID_TOO_LONG:
            return IsMine() ? L"Te escondiste demasiado: no cobra nadie" : L"Se escondi\u00F3 demasiado: no cobra nadie";
        default:
            return IsMine() ? L"Te mataste solo, qu\u00E9 salame" : sName + L" se mat\u00F3 solo, qu\u00E9 salame";
    }
}

static void SetPhase(int phase)
{
    nPhase = phase;
    nPhaseAt = current.elapsed;
    switch (phase)
    {
        case HUNT_HIDING:
            CSound::Play(SOUND_IMPACT, 0.6f);
            if (IsMine())
            {
                CChaosHud::Announce(L"\u00A1Escapate!");
            }
            return;
        case HUNT_ON:
            CChaosHud::Announce(IsMine() ? L"\u00A1Ya vienen!" : L"\u00A1A cazar!");
            CSound::Play(SOUND_VOTE_OPEN);
            CSound::Play(SOUND_IMPACT);
            return;
        case HUNT_KILLED:
            CChaosHud::Announce(IsMe(killer) ? L"\u00A1Lo cazaste!"
                                : IsMine()   ? L"\u00A1Te caz\u00F3 " + GetName(killer) + L"!"
                                             : L"\u00A1" + GetName(killer) + L" lo caz\u00F3!");
            if (IsMe(killer))
            {
                GetPaid(GetPrice());
            }
            CSound::Play(IsMe(killer) ? SOUND_START : SOUND_WRONG);
            break;
        case HUNT_ESCAPED:
            CChaosHud::Announce(IsMine() ? L"\u00A1Zafaste!" : L"\u00A1Se escap\u00F3!");
            if (IsMine())
            {
                GetPaid(GetPrice());
            }
            CSound::Play(IsMine() ? SOUND_START : SOUND_WRONG);
            break;
        default:
            CChaosHud::Announce(L"\u00A1No cobra nadie!");
            CSound::Play(SOUND_WRONG);
            break;
    }
    nOverAt = current.startedAt;
    CModLog::Write("Se busca: termino (%d), el precio era %d", nPhase, GetPrice());
}

// The one who is wanted

static void Send()
{
    nSentAt = GetTickCount();
    Packets::Chaos::ChaosHunt packet{};
    packet.startedAt = current.startedAt;
    packet.phase = nPhase;
    packet.leftMs = static_cast<int32_t>(std::min<uint32_t>(nLeftMs, MAX_HUNT_MS));
    packet.isInside = bInside;
    packet.killerPlayerid = killer;
    GetPacketFactory().Send(packet);
}

// Only the addresses are compared, it may not exist anymore
static playerid_t FindAttacker(CEntity* pEntity)
{
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (pPed && (pEntity == pPed || pEntity == GetDrivenVehicle(pPed)))
        {
            return pNetworkPlayer->m_playerId;
        }
    }
    return {};
}

static void Remember(CEntity* pEntity, CPlayerPed* pPed)
{
    if (!pEntity)
    {
        return;
    }
    const playerid_t found = FindAttacker(pEntity);
    if (found.valid())
    {
        attacker = found;
        nAttackedAt = GetTickCount();
    }
    else if (pEntity != pPed && !(IsInVehicle(pPed) && pEntity == pPed->m_pVehicle))
    {
        bOthers = true;
        nOthersAt = GetTickCount();
    }
}

static void WatchDamage(CPlayerPed* pPed)
{
    // the same as CLEAR_CHAR_LAST_DAMAGE_ENTITY of the scripts, so the next one is seen even if it is the same one
    Remember(pPed->m_pLastEntityDamage, pPed);
    pPed->m_pLastEntityDamage = nullptr;

    CVehicle* pVehicle = IsInVehicle(pPed) ? pPed->m_pVehicle : nullptr;
    if (pVehicle && pVehicle->m_fHealth < fVehicleHealth - 1.0f)
    {
        Remember(pVehicle->m_pLastDamageEntity, pPed);
    }
    fVehicleHealth = pVehicle ? pVehicle->m_fHealth : 0.0f;
}

static void Die()
{
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        WatchDamage(pPed);
    }
    const uint32_t now = GetTickCount();
    if (attacker.valid() && now - nAttackedAt < REMEMBER_MS)
    {
        killer = attacker;
        SetPhase(HUNT_KILLED);
        return;
    }
    SetPhase(bOthers && now - nOthersAt < REMEMBER_MS ? HUNT_KILLED_BY_OTHERS : HUNT_DIED);
}

static void ProcessMine(uint32_t step)
{
    CPlayerPed* pPed = GetPlayer();
    if (current.elapsed < POSTER_MS || (!bStarted && !pPed))
    {
        return;
    }
    const int before = nPhase;
    bool isNew = false;
    if (!bStarted)
    {
        bStarted = true;
        isNew = true;
        nLeftMs = HIDING_MS;
        attacker = {};
        bOthers = false;
        fVehicleHealth = 0.0f;
        Protect(true);
        SetPhase(HUNT_HIDING);
        pPed->m_fHealth = std::max(pPed->m_fHealth, pPed->m_fMaxHealth);
        pPed->m_fArmour = 100.0f;
        CModLog::Write("Se busca: te toco a vos");
    }
    else if (!IsOver())
    {
        if (!pPed)
        {
            Die();
        }
        else
        {
            Arm(pPed);
            WatchDamage(pPed);
            bInside = !IsOutside(pPed);
            if (nPhase == HUNT_ON && bInside)
            {
                nInsideMs += step;
                if (nInsideMs >= INSIDE_MS)
                {
                    SetPhase(HUNT_HID_TOO_LONG);
                }
            }
            else
            {
                nLeftMs -= std::min(step, nLeftMs);
                if (nLeftMs == 0 && nPhase == HUNT_HIDING)
                {
                    nLeftMs = HUNT_MS;
                    attacker = {};
                    bOthers = false;
                    SetPhase(HUNT_ON);
                }
                else if (nLeftMs == 0)
                {
                    SetPhase(HUNT_ESCAPED);
                }
            }
        }
        Protect(nPhase == HUNT_HIDING);
    }
    if (isNew || nPhase != before || GetTickCount() - nSentAt >= SEND_MS)
    {
        Send();
    }
}

// Everybody

void CChaosHunt::HandlePacket(const Packets::Chaos::ChaosHunt& packet)
{
    const playerid_t sender = packet.senderPlayerid.value;
    if (!bActive || packet.startedAt != current.startedAt || !sender.valid())
    {
        return;
    }
    if (!(sender == wanted))
    {
        // somebody came or left just when it was decided. All of them take the first one
        if (wanted.valid() && (wanted.value() < sender.value() || IsOver()))
        {
            return;
        }
        Protect(false);
        wanted = sender;
        bStarted = false;
    }
    nHeardAt = GetTickCount();
    nLeftMs = packet.leftMs;
    bInside = packet.isInside;
    if (packet.phase == HUNT_KILLED)
    {
        killer = packet.killerPlayerid;
    }
    const bool isNew = !bStarted;
    if ((isNew || packet.phase != nPhase) && !IsOver())
    {
        bStarted = true;
        SetPhase(packet.phase);
        nArmedAt = 0;
    }
}

static void BeginHunt(SChaosRun& run)
{
    // everything had stopped for a moment, for example because of a cutscene
    const bool isSame = run.startedAt == current.startedAt && wanted.valid();
    current = run;
    bActive = run.startedAt != nOverAt;
    nHeardAt = nLastFrame = GetTickCount();
    nSentAt = 0;
    if (!bActive || isSame)
    {
        return;
    }
    const std::vector<playerid_t> aPlayers = GetEverybody();
    // whoever has just joined doesn't know who it is
    wanted = run.elapsed < POSTER_MS ? aPlayers[Roll(run, 5) % aPlayers.size()] : playerid_t();
    killer = {};
    sName.clear();
    bStarted = false;
    nPhase = HUNT_HIDING;
    nPhaseAt = 0;
    nLeftMs = 0;
    nInsideMs = 0;
    bInside = false;
    bAlone = false;
    bArmed = false;
    nArmedAt = 0;
    nShownName = -1;
    nShownPrice = FIRST_PRICE;
}

static void ProcessHunt(SChaosRun& run)
{
    if (!bActive)
    {
        return;
    }
    const uint32_t step = std::min<uint32_t>(GetTickCount() - nLastFrame, 250);
    nLastFrame = GetTickCount();
    current.elapsed = run.elapsed;
    const bool isGone = wanted.valid() && !IsMine() && !CNetworkPlayerManager::GetPlayer(wanted);
    if (wanted.valid() && !isGone)
    {
        sName = GetName(wanted);
    }
    if (IsMine())
    {
        nHeardAt = GetTickCount();
        ProcessMine(step);
        const bool wasAlone = bAlone;
        bAlone = CNetworkPlayerManager::m_pPlayers.empty();
        if (bAlone && bStarted && nPhase == HUNT_ON)
        {
            if (!wasAlone || nArmedAt == 0)
            {
                nArmedAt = GetTickCount();
                CChaosHitmen::Begin();
            }
            CChaosHitmen::Process();
        }
    }
    else if (bStarted && !IsOver())
    {
        // until he says it again
        nLeftMs -= bInside && nPhase == HUNT_ON ? 0 : std::min(step, nLeftMs);
        CPlayerPed* pPed = GetPlayer();
        if (pPed && (nArmedAt == 0 || GetTickCount() - nArmedAt > 3000))
        {
            // also the ones who come back from the hospital without anything
            nArmedAt = GetTickCount();
            Arm(pPed);
        }
    }

    if (bStarted && nPhase == HUNT_ON && GetPrice() > nShownPrice)
    {
        nShownPrice = GetPrice();
        CSound::Play(SOUND_COIN, 0.45f, 0.8f + 0.5f * nShownPrice / LAST_PRICE);
    }

    const bool isShown = IsOver() && run.elapsed - nPhaseAt > RESULT_MS;
    const bool isSilent = run.elapsed > POSTER_MS && GetTickCount() - nHeardAt > (bStarted ? SILENCE_MS : LATE_MS);
    if (isGone && !IsOver())
    {
        CChaosHud::Announce(L"\u00A1" + sName + L" se raj\u00F3!");
        nOverAt = current.startedAt;
        bActive = false;
    }
    if (isGone || isShown || isSilent)
    {
        CChaosMode::FinishEarly(run.id, run.startedAt);
    }
}

static void EndHunt(SChaosRun&)
{
    Protect(false);
    CChaosHitmen::End();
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

// A sheet of paper hanging from a nail. The names pass slower and slower, and it stops at his one
static void DrawPoster()
{
    const std::vector<playerid_t> aPlayers = GetEverybody();
    const auto it = std::find(aPlayers.begin(), aPlayers.end(), wanted);
    const int last = static_cast<int>(it == aPlayers.end() ? 0 : it - aPlayers.begin());
    const float part = std::min(current.elapsed / (SPIN_MS - 500.0f), 1.0f);
    const float eased = 1.0f - (1.0f - part) * (1.0f - part) * (1.0f - part);
    const int count = static_cast<int>(aPlayers.size());
    const int steps = count * std::max(20 / count, 1) + last;
    const int name = std::min(static_cast<int>(eased * (steps + 0.999f)), steps);
    const bool isDecided = part >= 1.0f;
    if (name != nShownName)
    {
        nShownName = name;
        CSound::Play(SOUND_TICK, 0.8f, name == steps ? 1.5f : 1.0f);
        if (name == steps)
        {
            CSound::Play(SOUND_IMPACT, 0.6f);
        }
    }

    const float seconds = current.elapsed / 1000.0f;
    const float enter = 1.0f - std::min(seconds / 0.35f, 1.0f);
    const float leave = current.elapsed > POSTER_MS - 350 ? std::min((current.elapsed - (POSTER_MS - 350)) / 350.0f, 1.0f) : 0.0f;
    CPoster::SParams params;
    params.height = RsGlobal.maximumHeight * 0.55f;
    // it swings until it hangs still
    params.angle = 0.015f + 0.11f * expf(-seconds * 1.7f) * cosf(seconds * 6.5f);
    params.x = RsGlobal.maximumWidth * 0.5f - sinf(params.angle) * params.height * 0.46f;
    params.y = RsGlobal.maximumHeight * 0.03f + params.height * (0.5f - 1.25f * (enter * enter + leave * leave));
    // the name is stamped on it
    const float decided = std::max(current.elapsed - (SPIN_MS - 500.0f), 0.0f) / 1000.0f;
    params.nameScale = isDecided ? 1.0f + 0.55f * expf(-decided * 9.0f) : 0.86f;
    params.isRed = isDecided;
    const std::wstring shown = GetName(aPlayers[name % count]);
    if (!CPoster::Draw(shown, params) && CBigFont::Begin())
    {
        const float unit = RsGlobal.maximumHeight / 1080.0f;
        DrawFitted(BIG_FONT_MEDIUM, L"SE BUSCA", RsGlobal.maximumWidth * 0.5f, 90.0f * unit, {255.0f, 214.0f, 120.0f}, 700.0f * unit);
        DrawFitted(BIG_FONT_TITLE, shown, RsGlobal.maximumWidth * 0.5f, 170.0f * unit, {255.0f, 70.0f, 55.0f}, 900.0f * unit);
        CBigFont::End();
    }
}

static std::wstring GetNearest(CPlayerPed* pPed)
{
    std::wstring name;
    float nearest = 100000.0f;
    for (const auto& player : GetPlayers())
    {
        const float distance = GetDistance(player.second->GetPosition(), pPed->GetPosition());
        if (player.second != pPed && distance < nearest)
        {
            nearest = distance;
            name = GetName(playerid_t(player.first));
        }
    }
    return name.empty() ? L"" : name + L" a " + std::to_wstring(static_cast<int>(nearest)) + L" m";
}

static std::wstring GetTitle()
{
    if (nPhase == HUNT_HIDING)
    {
        return IsMine() ? L"\u00A1ESCAPATE! Todav\u00EDa no te pueden lastimar" : L"Se busca: " + sName;
    }
    if (bInside)
    {
        return IsMine() ? L"\u00A1Sal\u00ED de ac\u00E1, el reloj est\u00E1 parado!" : sName + L" se meti\u00F3 en un edificio";
    }
    return IsMine() ? (bAlone ? L"\u00A1Te mandaron sicarios!" : L"\u00A1Te buscan todos!") : L"Se busca: " + sName;
}

static std::wstring GetDetail()
{
    if (nPhase == HUNT_HIDING)
    {
        return IsMine() ? L"Salen a buscarte en " + std::to_wstring((nLeftMs + 999) / 1000) : L"Se est\u00E1 escapando...";
    }
    const std::wstring money = GetMoneyText(GetPrice());
    CPlayerPed* pPed = GetPlayer();
    if (!pPed || bInside)
    {
        return money;
    }
    if (IsMine())
    {
        const std::wstring nearest = GetNearest(pPed);
        return nearest.empty() ? money : money + L"  -  " + nearest;
    }
    CPlayerPed* pWanted = FindPed(wanted);
    return pWanted ? money + L"  -  a " + std::to_wstring(static_cast<int>(GetDistance(pWanted->GetPosition(), pPed->GetPosition()))) + L" m" : money;
}

void CChaosHunt::Draw()
{
    if (!bActive || !CBigFont::IsReady())
    {
        return;
    }
    if (current.elapsed < POSTER_MS)
    {
        DrawPoster();
        return;
    }
    if (!bStarted || (IsOver() && current.elapsed - nPhaseAt > RESULT_MS))
    {
        return;
    }
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float width = 760.0f * unit;
    const float height = (IsOver() ? 74.0f : 112.0f) * unit;
    const float lean = 18.0f * unit;
    const float x = RsGlobal.maximumWidth * 0.5f;
    const float left = x - width * 0.5f;
    const float top = RsGlobal.maximumHeight * 0.05f;
    const float inner = width - 90.0f * unit;

    const float limit = static_cast<float>(nPhase == HUNT_HIDING ? HIDING_MS : HUNT_MS);
    const bool isHurry = nPhase == HUNT_ON && nLeftMs < 10000;
    const bool isGood = (nPhase == HUNT_KILLED && IsMe(killer)) || (nPhase == HUNT_ESCAPED && IsMine());
    const SShapeColor red = {240.0f, 60.0f, 50.0f};
    const SShapeColor main = isGood ? SShapeColor{80.0f, 220.0f, 110.0f} : IsOver() || isHurry || IsMine() ? red : SShapeColor{255.0f, 170.0f, 50.0f};

    Shapes::Leaning(left + 6.0f * unit, top + 8.0f * unit, width, height, lean, {0.0f, 0.0f, 0.0f, 0.45f}, {0.0f, 0.0f, 0.0f, 0.45f});
    Shapes::Leaning(left, top, width, height, lean, {34.0f, 20.0f, 12.0f, 0.93f}, {62.0f, 26.0f, 16.0f, 0.93f});
    Shapes::Leaning(left, top, 12.0f * unit, height, lean, main, main);
    if (!IsOver())
    {
        Shapes::Box(left, top + height - 7.0f * unit, width * std::min(nLeftMs / limit, 1.0f), 7.0f * unit, main);
    }
    Shapes::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    if (IsOver())
    {
        DrawFitted(BIG_FONT_MEDIUM, GetResult(), x, top + height * 0.5f, main, inner);
    }
    else
    {
        const float middle = x - 48.0f * unit;
        const float space = inner - 120.0f * unit;
        DrawFitted(BIG_FONT_NORMAL, GetTitle(), middle, top + 30.0f * unit, {255.0f, 220.0f, 120.0f}, space);
        DrawFitted(BIG_FONT_MEDIUM, GetDetail(), middle, top + 72.0f * unit, {}, space);
        const int seconds = static_cast<int>((nLeftMs + 999) / 1000);
        wchar_t clock[16];
        swprintf(clock, std::size(clock), L"%d:%02d", seconds / 60, seconds % 60);
        const bool isStopped = bInside && nPhase == HUNT_ON;
        const float beat = isHurry ? 1.0f + 0.2f * std::max(0.5f - (999 - nLeftMs % 1000) / 1000.0f, 0.0f) : 1.0f;
        if (!isStopped || GetTickCount() % 800 < 450)
        {
            CBigFont::Draw(BIG_FONT_MEDIUM, clock, Text(left + width - 72.0f * unit, top + 52.0f * unit, main, beat));
        }
    }
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    {CChaosHunt::EFFECT, L"Se busca", DURATION_MS, CHAOS_GROUP_HUNT, true, BeginHunt, ProcessHunt, EndHunt},
};

const SChaosEffect* CChaosHunt::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
