#include "stdafx.h"
#include "CChaosPranks.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CSound.h"
#include "CWallet.h"
#include "UI/CMenuIcons.h"

using namespace ChaosShared;
using namespace ChaosTools;

static constexpr uint32_t PAUSE_MS = 8000;
static std::wstring sLastSender;

const CChaosPranks::SPrank& CChaosPranks::Get(int prank)
{
    static const SPrank aPranks[PRANK_COUNT] = {
        {L"Las chicas", 3000, ICON_CHAOS_CALL, 0.92f},
        {L"Misiles", 3000, ICON_CHAOS_DEADLY, 0.02f},
        {L"Controles al rev\u00E9s", 1500, ICON_CHAOS_CONTROLS, 0.12f},
        {L"Borrachera", 1500, ICON_BEER, 0.15f},
        {L"Al cielo", 2000, ICON_CHAOS_SKY, 0.55f},
        {L"5 estrellas", 2500, ICON_CHAOS_VEHICLES, 0.62f},
        {L"Que se duerma", 1000, ICON_CHAOS_SCREEN, 0.75f},
        {L"Al azar", 1000, ICON_CHAOS_RANDOM, 0.38f},
    };
    return aPranks[prank];
}

static void Say(const std::string& text)
{ CChat::AddMessage("{ff7ac8}[Maldades] {ffffff}" + text); }

bool CChaosPranks::Buy(int prank, const playerid_t& target)
{
    static uint32_t nBoughtAt = 0;
    const SPrank& wanted = Get(prank);
    const std::string name = CUnicode::ConvertUtf16ToUtf8(GetName(target));
    if (CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running)
    {
        Say("En las misiones no");
    }
    else if (!CNetworkPlayerManager::GetPlayer(target))
    {
        Say("Ya no est\xC3\xA1");
    }
    else if (nBoughtAt != 0 && GetTickCount() - nBoughtAt < PAUSE_MS)
    {
        Say("Esper\xC3\xA1 unos segundos antes de la pr\xC3\xB3xima");
    }
    else if (!CWallet::Pay(wanted.price))
    {
        Say("No te alcanza");
    }
    else
    {
        nBoughtAt = std::max<uint32_t>(GetTickCount(), 1);
        Packets::Chaos::ChaosPrank packet{};
        packet.targetPlayerid = target;
        packet.prank = prank;
        GetPacketFactory().Send(packet);
        Say("Le mandaste \"" + CUnicode::ConvertUtf16ToUtf8(wanted.name) + "\" a " + name);
        CSound::Play(SOUND_COIN);
        return true;
    }
    CSound::Play(SOUND_WRONG, 0.7f);
    return false;
}

std::wstring CChaosPranks::GetDedication()
{ return sLastSender.empty() ? L"" : L"{ff7ac8}De parte de {ffffff}" + sLastSender; }

void CChaosPranks::HandlePacket(const Packets::Chaos::ChaosPrank& packet)
{
    static constexpr int aRandom[] = {22, 24, 26, 30, 63, 64, 66, 76, 81, 83, 109, 112, 113};
    struct SEffect
    {
        int id;
        uint32_t durationMs;
    };
    static constexpr SEffect aEffects[PRANK_COUNT] = {
        {163, 60000}, {160, 16000}, {22, 20000}, {31, 25000}, {38, 0}, {41, 40000}, {82, 20000}, {0, 20000}};

    sLastSender = GetName(packet.senderPlayerid.value);
    SEffect effect = aEffects[packet.prank];
    if (effect.id == 0)
    {
        effect.id = aRandom[rand() % std::size(aRandom)];
    }
    CModLog::Write("Maldad %d de parte de %s", packet.prank, CUnicode::ConvertUtf16ToUtf8(sLastSender).c_str());
    CChaosMode::StartPrivate(effect.id, effect.durationMs);
    if (packet.prank != PRANK_GIRLS)  // that one is a surprise until he answers
    {
        CChaosHud::Announce(L"\u00A1Regalito de " + sLastSender + L"!");
        CSound::Play(SOUND_BAD);
    }
}
