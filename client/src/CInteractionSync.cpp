#include "stdafx.h"
#include "CInteractionSync.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CMenuIcons.h"
#include "UI/CShapes.h"
#include "CEmoteSync.h"
#include "CServerTime.h"

using Packets::Emotes::PlayerInteraction;

struct SInteraction
{
    int id;  // it is sent over the network, never reuse it
    const wchar_t* question;
    int emote;         // of the one who has asked
    int partnerEmote;  // of the other one
    float distance;    // calculated from the skeletons, so the hands and the heads really meet
};

static const SInteraction aInteractions[] = {
    {1, L"quiere darte un beso corto", 60, 61, 0.9f},
    {2, L"quiere darte un beso", 62, 63, 0.9f},
    {3, L"quiere darte un beso largo", 64, 65, 0.9f},
    {10, L"quiere saludarte", 70, 70, 0.85f},
    {11, L"quiere saludarte", 72, 72, 0.85f},
    {12, L"quiere saludarte", 74, 75, 0.85f},
    {13, L"quiere darte un abrazo", 76, 77, 0.85f},
};

static constexpr uint32_t QUESTION_LIFETIME_MS = 10000;
static constexpr uint32_t NOTICE_LIFETIME_MS = 3500;
static constexpr uint32_t PREPARATION_MS = 700;
static constexpr float MAX_ASK_DISTANCE = 3.0f;
static constexpr float MAX_MEET_DISTANCE = 4.0f;
static constexpr float MAX_HEIGHT_DIFFERENCE = 0.7f;

CInteractionSync::SQuestion CInteractionSync::ms_incoming;
CInteractionSync::SQuestion CInteractionSync::ms_outgoing;
CInteractionSync::SMeeting CInteractionSync::ms_meeting;
std::wstring CInteractionSync::ms_sNotice;

static const SInteraction* FindInteraction(int id)
{
    for (const SInteraction& interaction : aInteractions)
    {
        if (interaction.id == id)
        {
            return &interaction;
        }
    }
    return nullptr;
}

static std::wstring GetPlayerName(playerid_t playerid)
{
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid);
    return pNetworkPlayer ? CUnicode::ConvertUtf8ToUtf16(pNetworkPlayer->GetName()) : L"?";
}

// a negative value - too far away, or it is impossible
static float GetDistanceTo(CPlayerPed* pPed, CNetworkPlayer* pNetworkPlayer, float maxDistance)
{
    CPlayerPed* pOther = pNetworkPlayer ? pNetworkPlayer->m_pPed : nullptr;
    if (!pPed || !pOther || !pOther->IsAlive() || pOther->m_nPedFlags.bInVehicle)
    {
        return -1.0f;
    }

    CVector a = pPed->GetPosition();
    CVector b = pOther->GetPosition();
    float distance = sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y));
    return distance <= maxDistance && fabsf(a.z - b.z) <= MAX_HEIGHT_DIFFERENCE ? distance : -1.0f;
}

void CInteractionSync::Reset()
{
    ms_incoming = SQuestion();
    ms_outgoing = SQuestion();
    ms_meeting = SMeeting();
    ms_sNotice.clear();
}

void CInteractionSync::ShowNotice(const std::wstring& text)
{
    ms_sNotice = text;
    ms_nNoticeAt = GetTickCount();
}

void CInteractionSync::Ask(int interaction)
{
    if (!FindInteraction(interaction) || !CEmoteSync::IsAllowed() || ms_meeting.active)
    {
        return;
    }

    CNetworkPlayer* pNearest = nullptr;
    float nearestDistance = 0.0f;
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        float distance = GetDistanceTo(FindPlayerPed(0), pNetworkPlayer, MAX_ASK_DISTANCE);
        if (distance >= 0.0f && (!pNearest || distance < nearestDistance))
        {
            pNearest = pNetworkPlayer;
            nearestDistance = distance;
        }
    }

    if (!pNearest)
    {
        ShowNotice(L"{ff9a9a}No hay nadie cerca");
        return;
    }

    CEmoteSync::Preload(FindInteraction(interaction)->emote);

    ms_outgoing.active = true;
    ms_outgoing.playerid = pNearest->m_playerId;
    ms_outgoing.interaction = interaction;
    ms_outgoing.askedAt = GetTickCount();

    PlayerInteraction packet{};
    packet.targetPlayerid = pNearest->m_playerId;
    packet.stage = PlayerInteraction::STAGE_REQUEST;
    packet.interaction = interaction;
    GetPacketFactory().Send(packet);
}

void CInteractionSync::Answer(bool accept)
{
    SQuestion question = ms_incoming;
    ms_incoming.active = false;

    PlayerInteraction packet{};
    packet.targetPlayerid = question.playerid;
    packet.interaction = question.interaction;
    packet.stage = PlayerInteraction::STAGE_REFUSE;

    if (accept)
    {
        CPlayerPed* pPed = FindPlayerPed(0);
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(question.playerid);
        float distance = GetDistanceTo(pPed, pNetworkPlayer, MAX_MEET_DISTANCE);
        if (distance >= 0.0f && CEmoteSync::IsAllowed() && !ms_meeting.active)
        {
            CVector mine = pPed->GetPosition();
            CVector other = pNetworkPlayer->m_pPed->GetPosition();

            packet.stage = PlayerInteraction::STAGE_ACCEPT;
            packet.startsAt = g_serverTime + PREPARATION_MS;
            packet.centerX = (mine.x + other.x) / 2.0f;
            packet.centerY = (mine.y + other.y) / 2.0f;
            // from the one who has asked to me
            packet.heading = distance > 0.1f ? atan2f(-(mine.x - other.x), mine.y - other.y)
                                             : pNetworkPlayer->m_pPed->m_fCurrentRotation;

            Meet(question.interaction, false, packet.startsAt, packet.centerX, packet.centerY, packet.heading);
        }
        else
        {
            ShowNotice(L"{ff9a9a}Est\u00E1 muy lejos");
        }
    }
    GetPacketFactory().Send(packet);
}

void CInteractionSync::HandlePacket(const PlayerInteraction& packet)
{
    if (!(packet.targetPlayerid == CNetworkPlayerManager::m_localPlayerId) || !FindInteraction(packet.interaction))
    {
        return;
    }

    playerid_t sender = packet.senderPlayerid.value;

    if (packet.stage == PlayerInteraction::STAGE_REQUEST)
    {
        ms_incoming.active = true;
        ms_incoming.playerid = sender;
        ms_incoming.interaction = packet.interaction;
        ms_incoming.askedAt = GetTickCount();
        CEmoteSync::Preload(FindInteraction(packet.interaction)->partnerEmote);
        return;
    }

    if (!ms_outgoing.active || !(ms_outgoing.playerid == sender) || ms_outgoing.interaction != packet.interaction)
    {
        return;
    }
    ms_outgoing.active = false;

    if (packet.stage == PlayerInteraction::STAGE_REFUSE)
    {
        ShowNotice(L"{ff9a9a}" + GetPlayerName(sender) + L" no quiso");
        return;
    }

    // the other player could have sent anything, so don't go far away
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !CEmoteSync::IsAllowed())
    {
        return;
    }
    CVector position = pPed->GetPosition();
    float dx = packet.centerX - position.x;
    float dy = packet.centerY - position.y;
    if (!(dx * dx + dy * dy < MAX_MEET_DISTANCE * MAX_MEET_DISTANCE) || !std::isfinite(packet.heading))
    {
        return;
    }
    Meet(packet.interaction, true, packet.startsAt, packet.centerX, packet.centerY, packet.heading);
}

void CInteractionSync::Meet(
    int interaction, bool hasAsked, uint32_t startsAt, float centerX, float centerY, float heading)
{
    const SInteraction& info = *FindInteraction(interaction);

    // the one who has asked stands behind the center and looks forward, the other one is in front of him
    float side = (hasAsked ? -0.5f : 0.5f) * info.distance;
    ms_meeting.active = true;
    ms_meeting.emote = hasAsked ? info.emote : info.partnerEmote;
    ms_meeting.startsAt = startsAt;
    ms_meeting.lastProcessedAt = g_serverTime;
    ms_meeting.position.x = centerX - sinf(heading) * side;
    ms_meeting.position.y = centerY + cosf(heading) * side;
    ms_meeting.heading =
        hasAsked ? heading : remainderf(heading + static_cast<float>(M_PI), 2.0f * static_cast<float>(M_PI));
}

void CInteractionSync::Process()
{
    uint32_t now = GetTickCount();

    if (ms_incoming.active && now - ms_incoming.askedAt > QUESTION_LIFETIME_MS)
    {
        ms_incoming.active = false;
    }
    if (ms_outgoing.active && now - ms_outgoing.askedAt > QUESTION_LIFETIME_MS + 1000)
    {
        ms_outgoing.active = false;
        ShowNotice(L"{ff9a9a}" + GetPlayerName(ms_outgoing.playerid) + L" no contest\u00F3");
    }

    if (!ms_meeting.active)
    {
        return;
    }

    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !CEmoteSync::IsAllowed())
    {
        ms_meeting.active = false;
        return;
    }

    // come closer smoothly
    int32_t left = static_cast<int32_t>(ms_meeting.startsAt - g_serverTime);
    int32_t elapsed = static_cast<int32_t>(g_serverTime - ms_meeting.lastProcessedAt);
    ms_meeting.lastProcessedAt = g_serverTime;
    float t = left > 0 ? std::clamp(static_cast<float>(elapsed) / (left + elapsed), 0.0f, 1.0f) : 1.0f;

    CVector position = pPed->GetPosition();
    position.x += (ms_meeting.position.x - position.x) * t;
    position.y += (ms_meeting.position.y - position.y) * t;
    float turn = remainderf(ms_meeting.heading - pPed->m_fCurrentRotation, 2.0f * static_cast<float>(M_PI));

    pPed->SetPosn(position);
    pPed->m_fCurrentRotation += turn * t;
    pPed->m_fAimingRotation = pPed->m_fCurrentRotation;
    pPed->m_vecMoveSpeed.x = 0.0f;
    pPed->m_vecMoveSpeed.y = 0.0f;

    if (left <= 0)
    {
        ms_meeting.active = false;
        CEmoteSync::StartPaired(ms_meeting.emote, ms_meeting.startsAt);
    }
}

bool CInteractionSync::WndProc(UINT message, WPARAM wParam, LPARAM lParam)
{
    if (!ms_incoming.active || message != WM_KEYDOWN || (wParam != 'Y' && wParam != 'N') || CChat::m_bInputActive ||
        FrontEndMenuManager.m_bMenuActive || !CNetwork::m_bAuthenticated)
    {
        return false;
    }
    if ((lParam & (1 << 30)) == 0)
    {
        Answer(wParam == 'Y');
    }
    return true;
}

static int GetInteractionIcon(int interaction)
{
    switch (interaction)
    {
        case 1:
            return ICON_KISS_1;
        case 2:
            return ICON_KISS_2;
        case 3:
            return ICON_KISS_3;
        case 10:
            return ICON_SHAKE;
        case 11:
            return ICON_FIST;
        case 12:
            return ICON_HIGH_FIVE;
        case 13:
            return ICON_HUG;
        default:
            return ICON_TOGETHER;
    }
}

void CInteractionSync::Draw()
{
    std::wstring text;
    int icon = ICON_NONE;
    uint32_t age = 100000;  // ms
    if (ms_incoming.active)
    {
        text = L"{ffc850}" + GetPlayerName(ms_incoming.playerid) + L" {ffffff}" + FindInteraction(ms_incoming.interaction)->question;
        icon = GetInteractionIcon(ms_incoming.interaction);
    }
    else if (ms_outgoing.active)
    {
        text = L"{ffffff}Esperando a {ffc850}" + GetPlayerName(ms_outgoing.playerid) + L"{ffffff}...";
        icon = GetInteractionIcon(ms_outgoing.interaction);
    }
    else if (!ms_sNotice.empty() && GetTickCount() - ms_nNoticeAt < NOTICE_LIFETIME_MS)
    {
        text = ms_sNotice;
    }

    // it jumps in when there is something else to say
    static std::wstring lastText;
    static uint32_t nShownAt = 0;
    if (text != lastText)
    {
        lastText = text;
        nShownAt = GetTickCount();
        if (ms_incoming.active)
        {
            CSound::Play(SOUND_MENU_CHOOSE, 0.8f);
        }
    }
    if (text.empty() || CCutsceneMgr::ms_running)
    {
        return;
    }
    age = GetTickCount() - nShownAt;

    using Shapes::FromHue;
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const float time = GetTickCount() % 600000 / 1000.0f;
    const float enter = std::min(age / 220.0f, 1.0f);
    const float hue = 0.93f + 0.02f * sinf(time * 2.0f);
    const float lean = 14.0f * unit;
    const float iconSpace = icon != ICON_NONE ? 84.0f * unit : 26.0f * unit;
    const float textWidth = CBigFont::GetSegmentsWidth(BIG_FONT_NORMAL, text);
    const float width = std::max(textWidth + iconSpace + 34.0f * unit, ms_incoming.active ? 470.0f * unit : 0.0f);
    const float height = (ms_incoming.active ? 122.0f : 64.0f) * unit;
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = RsGlobal.maximumHeight * 0.2f - (1.0f - enter) * (1.0f - enter) * 70.0f * unit;

    Shapes::Leaning(left + 5.0f * unit, top + 6.0f * unit, width, height, lean, {0.0f, 0.0f, 0.0f, 0.4f * enter}, {0.0f, 0.0f, 0.0f, 0.4f * enter});
    Shapes::Leaning(left, top, width, height, lean, FromHue(hue, 0.75f, 0.30f, 0.94f * enter), FromHue(hue - 0.2f, 0.7f, 0.18f, 0.94f * enter));
    Shapes::Leaning(left, top, 8.0f * unit, height, lean, FromHue(hue, 0.7f, 1.0f, enter), FromHue(hue, 0.7f, 1.0f, enter));
    if (ms_incoming.active)
    {
        const float buttonTop = top + 68.0f * unit;
        const float buttonHeight = 42.0f * unit;
        Shapes::Leaning(left + width * 0.05f, buttonTop, width * 0.44f, buttonHeight, lean * 0.6f, {32.0f, 110.0f, 58.0f, enter}, {44.0f, 145.0f, 74.0f, enter});
        Shapes::Leaning(left + width * 0.52f, buttonTop, width * 0.44f, buttonHeight, lean * 0.6f, {120.0f, 36.0f, 40.0f, enter}, {150.0f, 48.0f, 52.0f, enter});
    }
    Shapes::Flush();

    const float textY = top + (ms_incoming.active ? 35.0f : 32.0f) * unit;
    CMenuIcons::SParams params;
    params.x = left + 48.0f * unit;
    params.y = textY;
    const float beat = fmodf(time * 1.15f, 1.0f);
    params.size = 58.0f * unit * (0.6f + 0.4f * enter) * (1.0f + 0.14f * expf(-beat * 7.0f));
    params.alpha = enter;
    CMenuIcons::Draw(icon, params);
    CMenuIcons::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    CBigFont::DrawSegments(BIG_FONT_NORMAL, text, left + iconSpace, textY, enter);
    if (ms_incoming.active)
    {
        SBigText button;
        button.y = top + 89.0f * unit;
        button.alpha = enter;
        button.x = left + width * 0.27f + lean * 0.3f;
        CBigFont::Draw(BIG_FONT_NORMAL, L"Y  Aceptar", button);
        button.x = left + width * 0.74f + lean * 0.3f;
        CBigFont::Draw(BIG_FONT_NORMAL, L"N  Rechazar", button);
    }
    CBigFont::End();
}
