#include "stdafx.h"
#include "CTeamUtil.h"
#include "network/packets/team.h"
#include "CModLog.h"

static constexpr int FIRST_ANIM_BLOCK_MODEL = 25575;

int& TeamUtil::Global(eGlobal global)
{ return *reinterpret_cast<int*>(&CTheScripts::ScriptSpace[global]); }

std::string TeamUtil::GetGlobalText(eGlobal global)
{
    const char* text = &CTheScripts::ScriptSpace[global];
    return std::string(text, strnlen(text, 16));
}

tScriptParam& TeamUtil::MissionLocal(int index)
{ return CTheScripts::LocalVariablesForCurrentMission[index]; }

bool TeamUtil::IsKnownMainScript()
{
    // the beginning of a script in the middle of the file, it is asked for often but the file never changes
    static constexpr int DISPLAY_SCRIPT = 118288;
    static constexpr uint8_t aExpected[] = {0xA4, 0x03, 0x09, 'B', 'D', 'I', 'S', 'P', 'L', 'Y', 0};

    bool isKnown = memcmp(&CTheScripts::ScriptSpace[DISPLAY_SCRIPT], aExpected, sizeof(aExpected)) == 0;
    static bool isReported = false;
    if (!isKnown && !isReported && CTheScripts::pActiveScripts)
    {
        isReported = true;
        CModLog::Write("El main.scm no es el del mod: los minijuegos de las misiones los juega solo el anfitrion");
    }
    return isKnown;
}

bool TeamUtil::IsNamed(const CRunningScript* pScript, const char* name)
{ return pScript && _strnicmp(pScript->m_szName, name, sizeof(pScript->m_szName)) == 0; }

CRunningScript* TeamUtil::FindScript(const char* name, bool isMission)
{
    for (CRunningScript* pScript = CTheScripts::pActiveScripts; pScript; pScript = pScript->m_pNext)
    {
        if (pScript->m_bIsMission == isMission && IsNamed(pScript, name))
        {
            return pScript;
        }
    }
    return nullptr;
}

bool TeamUtil::LoadModel(int model)
{
    if (model <= 0 || model > TeamShared::MAX_MODEL || !CModelInfo::ms_modelInfoPtrs[model])
    {
        return false;
    }
    if (CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED)
    {
        return true;
    }
    unsigned char oldFlags = CStreaming::ms_aInfoForModel[model].m_nFlags;
    CStreaming::RequestModel(model, GAME_REQUIRED);
    CStreaming::LoadAllRequestedModels(false);
    if (!(oldFlags & GAME_REQUIRED))
    {
        CStreaming::SetModelIsDeletable(model);
        CStreaming::SetModelTxdIsDeletable(model);
    }
    return CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED;
}

bool TeamUtil::LoadWeapon(int weapon)
{
    if (weapon == WEAPON_UNARMED)
    {
        return true;
    }
    int model = CUtil::GetWeaponModelById(static_cast<unsigned char>(weapon));
    return model <= 0 || LoadModel(model);
}

bool TeamUtil::LoadAnimBlock(const char* name)
{
    int index = CAnimManager::GetAnimationBlockIndex(name);
    if (index < 0)
    {
        return false;
    }
    if (CAnimManager::ms_aAnimBlocks[index].bLoaded)
    {
        return true;
    }
    CStreaming::RequestModel(FIRST_ANIM_BLOCK_MODEL + index, GAME_REQUIRED);
    return false;
}

bool TeamUtil::IsUsable(CPlayerPed* pPed)
{
    return pPed && pPed->m_pIntelligence && pPed->m_pPlayerData && pPed->m_matrix && pPed->m_pRwObject && pPed->IsAlive() &&
           pPed->m_ePedState != PEDSTATE_ARRESTED;
}

bool TeamUtil::IsInVehicle(CPlayerPed* pPed)
{ return pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle; }

void TeamUtil::LeaveVehicle(CPlayerPed* pPed)
{
    if (IsInVehicle(pPed))
    {
        CVector position = pPed->m_pVehicle->GetPosition();
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(pPed), position.x, position.y, position.z + 1.0f);
    }
}

void TeamUtil::SetArea(CPlayerPed* pPed, int area)
{
    if (pPed->m_nAreaCode != area || CGame::currArea != area)
    {
        pPed->m_nAreaCode = static_cast<unsigned char>(area);
        pPed->m_pEnex = nullptr;
        Command<Commands::SET_AREA_VISIBLE>(area);
    }
}

static int reasons = 0;

bool TeamUtil::IsProtected()
{ return reasons != 0; }

void TeamUtil::Protect(eProtection reason, bool isProtected)
{
    int old = reasons;
    reasons = isProtected ? reasons | reason : reasons & ~reason;
    CPlayerPed* pPed = FindPlayerPed(0);
    if (pPed && (reasons != 0 || old != 0))
    {
        int value = reasons != 0 ? 1 : 0;
        Command<Commands::SET_CHAR_PROOFS>(CPools::GetPedRef(pPed), value, value, value, value, value);
    }
}

bool TeamUtil::IsMe(playerid_t playerid)
{ return playerid.valid() && playerid == CNetworkPlayerManager::m_localPlayerId; }

std::string TeamUtil::GetName(playerid_t playerid)
{
    if (IsMe(playerid))
    {
        return CLocalPlayer::m_Name;
    }
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid);
    return pNetworkPlayer ? pNetworkPlayer->GetName() : "?";
}

std::vector<CNetworkPlayer*> TeamUtil::GetUsablePlayers()
{
    std::vector<CNetworkPlayer*> aPlayers;
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        if (IsUsable(pNetworkPlayer->m_pPed) && aPlayers.size() + 1 < TeamShared::MAX_TEAM)
        {
            aPlayers.push_back(pNetworkPlayer);
        }
    }
    return aPlayers;
}

CVector TeamUtil::Rotate(const CVector& offset, float heading)
{
    float c = cosf(heading);
    float s = sinf(heading);
    return CVector(offset.x * c - offset.y * s, offset.x * s + offset.y * c, offset.z);
}

std::wstring TeamUtil::Widen(const std::string& text)
{ return CUnicode::ConvertUtf8ToUtf16(text); }

void TeamUtil::DrawPanel(const std::vector<std::wstring>& lines, float progress)
{
    if (lines.empty() || FrontEndMenuManager.m_bMenuActive || !CDXFont::m_pD3DXFont)
    {
        return;
    }

    const int lineHeight = CDXFont::m_fFontSize + 7;
    const int padding = CDXFont::m_fFontSize / 2;
    int width = 0;
    for (const std::wstring& line : lines)
    {
        int lineWidth = 0;
        for (const CTextSegment& segment : CDXFont::ParseColorSegments(line, 0))
        {
            lineWidth += CDXFont::GetTextWidth(segment.text);
        }
        width = std::max(width, lineWidth);
    }
    width += padding * 2;
    const int height = lineHeight * static_cast<int>(lines.size()) + padding * 2;
    const int x = (RsGlobal.maximumWidth - width) / 2;
    const int y = RsGlobal.maximumHeight / 50;

    auto drawRect = [](int left, int top, int rectWidth, int rectHeight, CRGBA color)
    {
        CSprite2d::DrawRect(CRect(static_cast<float>(left), static_cast<float>(top), static_cast<float>(left + rectWidth),
                                static_cast<float>(top + rectHeight)),
            color);
    };

    drawRect(x, y, width, height, CRGBA(0, 0, 0, 165));
    if (progress > 0.0f)
    {
        drawRect(x + padding, y + height - 6, static_cast<int>((width - padding * 2) * std::min(progress, 1.0f)), 3,
            CRGBA(99, 199, 232, 255));
    }
    for (size_t i = 0; i < lines.size(); i++)
    {
        CDXFont::Draw(x + padding, y + padding + lineHeight * static_cast<int>(i), lines[i], D3DCOLOR_ARGB(255, 255, 255, 255));
    }
}
