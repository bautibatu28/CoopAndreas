#include "stdafx.h"
#include "CWallet.h"
#include "CBakery.h"
#include "CBlackScreen.h"
#include "CRadarSync.h"
#include "CLocalPeds.h"
#include "CErrand.h"
#include "CGuard.h"
#include "CMountain.h"
#include "CScenery.h"
#include "CModLog.h"

static_assert(AccountShared::STAT_COUNT == 19, "the server writes all of them");

static constexpr uint32_t APPLY_DELAY_MS = 1500;  // the game sets its own money when it begins or when it has been loaded
static constexpr uint32_t SEND_INTERVAL_MS = 1000;

CWallet::Account CWallet::ms_account;

static uintptr_t InitialiseWhenRestarting_ptr;
static bool bRestarting = false;
static bool bHasRestarted = false;

// CGame::InitialiseWhenRestarting: a new game or a saved one
static void __cdecl InitialiseWhenRestarting_Hook()
{
    // whoever they have made is thrown away by the game
    CLocalPeds::Reset();
    CScenery::Reset();
    CBakery::Reset();
    CMountain::HandleRestart();
    CErrand::HandleRestart();
    CGuard::HandleRestart();
    CBlackScreen::HandleRestart();

    bRestarting = true;
    reinterpret_cast<void(__cdecl*)()>(InitialiseWhenRestarting_ptr)();
    bRestarting = false;
    bHasRestarted = true;
    CRadarSync::RemoveLostWaypoints(true);
}

void CWallet::Init()
{
    InitialiseWhenRestarting_ptr = injector::GetBranchDestination(0x748E09).as_int();
    patch::RedirectCall(0x748E09, InitialiseWhenRestarting_Hook);
    patch::RedirectCall(0x748E48, InitialiseWhenRestarting_Hook);
}

void CWallet::Reset()
{
    ms_bKnown = false;
    ms_bWaiting = false;
}

int CWallet::GetMoney()
{ return CWorld::Players[0].m_nMoney; }

void CWallet::Add(int money)
{
    const int64_t sum = static_cast<int64_t>(GetMoney()) + money;
    CWorld::Players[0].m_nMoney =
        static_cast<int>(std::clamp<int64_t>(sum, -AccountShared::MAX_MONEY, AccountShared::MAX_MONEY));
}

bool CWallet::Pay(int price)
{
    if (GetMoney() < price)
    {
        return false;
    }
    Add(-price);
    return true;
}

std::wstring CWallet::GetText(int money)
{
    std::wstring text = std::to_wstring(abs(money));
    for (int place = static_cast<int>(text.size()) - 3; place > 0; place -= 3)
    {
        text.insert(place, L".");
    }
    return (money < 0 ? L"-$" : L"$") + text;
}

void CWallet::HandlePacket(const Account& packet)
{
    ms_account = packet;
    ms_bKnown = true;
    ms_bWaiting = true;
    ms_nApplyAt = GetTickCount() + APPLY_DELAY_MS;
}

void CWallet::Apply()
{
    ms_bWaiting = false;
    CWorld::Players[0].m_nMoney = ms_account.money;
    CWorld::Players[0].m_nDisplayMoney = ms_account.money;
    if (ms_account.hasStats)
    {
        for (int i = 0; i < AccountShared::STAT_COUNT; i++)
        {
            const eStats stat = static_cast<eStats>(AccountShared::aStats[i]);
            // what he has learnt isn't lost with an older saved game
            if (CStats::GetStatValue(stat) < ms_account.stats[i])
            {
                CStats::SetStatValue(stat, ms_account.stats[i]);
            }
        }
        CStatsSync::NotifyChanged();
    }
    CModLog::Write("Tu plata: $%d", ms_account.money);
    Send(true);
}

void CWallet::Send(bool isForced)
{
    Account now{};
    now.money = std::clamp(GetMoney(), -AccountShared::MAX_MONEY, AccountShared::MAX_MONEY);
    now.hasStats = true;
    bool isChanged = isForced || now.money != ms_account.money || !ms_account.hasStats;
    for (int i = 0; i < AccountShared::STAT_COUNT; i++)
    {
        const float stat = CStats::GetStatValue(static_cast<eStats>(AccountShared::aStats[i]));
        now.stats[i] = std::isfinite(stat) ? std::clamp(stat, 0.0f, AccountShared::MAX_STAT) : 0.0f;
        isChanged = isChanged || fabsf(now.stats[i] - ms_account.stats[i]) > 0.5f;
    }
    ms_nLastSentAt = GetTickCount();
    if (isChanged)
    {
        ms_account = now;
        GetPacketFactory().Send(now);
    }
}

void CWallet::Process()
{
    if (bRestarting || !ms_bKnown)
    {
        return;
    }
    if (bHasRestarted)
    {
        // another game has been loaded, with the money of that moment
        bHasRestarted = false;
        ms_bWaiting = true;
        ms_nApplyAt = GetTickCount() + APPLY_DELAY_MS;
    }
    if (!FindPlayerPed(0))
    {
        return;
    }
    if (ms_bWaiting)
    {
        if (static_cast<int32_t>(GetTickCount() - ms_nApplyAt) >= 0)
        {
            Apply();
        }
        return;
    }
    if (GetTickCount() - ms_nLastSentAt >= SEND_INTERVAL_MS)
    {
        Send(false);
    }
}
