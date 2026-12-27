#include "stdafx.h"
#include "CShopGuard.h"
#include "CModLog.h"
#include "CTeamPlay.h"
#include "CTeamUtil.h"
#include <CAnimBlendHierarchy.h>

using namespace TeamUtil;

static constexpr const char* aShops[] = {"JFUD", "AMUNAT", "CLOTH", "BARB", "TATTO"};

static constexpr uint32_t STUCK_MS = 1200;       // the animation should have started much earlier
static constexpr uint32_t ASKING_GAP_MS = 400;   // it asks in each frame while it waits
static constexpr uint32_t SKIP_MS = 300;
static constexpr uint32_t BROKEN_MS = 900;       // the shop may still finish by itself
static constexpr uint32_t TWINS_MS = 300;
static constexpr float TWIN_DISTANCE = 0.9f;
static constexpr float SAME_CAMERA = 0.05f;

struct SAsked
{
    int ped;
    std::string animation;
    uint32_t since;
    uint32_t lastAt;
};
static std::vector<SAsked> aAsked;
static std::vector<pedid_t> aHidden;

static bool IsShop(const CRunningScript* pScript)
{
    for (const char* name : aShops)
    {
        if (_strnicmp(pScript->m_szName, name, 8) == 0)
        {
            return true;
        }
    }
    return false;
}

static bool HasNoControl()
{ return CPad::GetPad(0)->DisablePlayerControls != 0; }

void CShopGuard::Reset()
{
    ms_szScript[0] = '\0';
    ms_nKeeper = -1;
    ms_bBuying = false;
    ms_bHasCamera = false;
    ms_nBrokenSince = 0;
    ms_nSkippedPed = -1;
    aAsked.clear();
}

void CShopGuard::BeforeCommand(CRunningScript* pScript)
{
    ms_bCondition = pScript->m_bCondResult;
    ms_nLogicalOp = pScript->m_nLogicalOp;
}

bool CShopGuard::HandleCommand(CRunningScript* pScript, int opcode)
{
    if (opcode != COMMAND_GET_CHAR_ANIM_CURRENT_TIME || ms_nSkippedPed == -1 || GetTickCount() - ms_nSkippedAt > SKIP_MS ||
        !IsShop(pScript))
    {
        return false;
    }

    // {char} {animation} -> {time}
    char name[24]{};
    pScript->CollectParameters(1);
    int ped = ScriptParams[0];
    pScript->ReadTextLabelFromScript(name, sizeof(name));

    // The game would answer 0 for an animation which isn't there
    float time = 1.0f;
    if (ped == ms_nSkippedPed)
    {
        ms_nSkippedPed = -1;  // only once, the next animation is a different one
    }
    else
    {
        time = 0.0f;
        CPed* pPed = CPools::GetPed(ped);
        CAnimBlendAssociation* pAnim = pPed && pPed->m_pRwClump ? RpAnimBlendClumpGetAssociation(pPed->m_pRwClump, name) : nullptr;
        if (pAnim && pAnim->m_pHierarchy && pAnim->m_pHierarchy->m_fTotalTime > 0.0f)
        {
            time = pAnim->m_fCurrentTime / pAnim->m_pHierarchy->m_fTotalTime;
        }
    }
    memcpy(&ScriptParams[0], &time, sizeof(time));
    pScript->StoreParameters(1);
    return true;
}

void CShopGuard::AfterCommand(CRunningScript* pScript, int opcode, const char* pLastText)
{
    // it is asked for each command of the game, so first what costs nothing
    switch (opcode)
    {
        case COMMAND_CREATE_CHAR:
        case COMMAND_SET_PLAYER_CONTROL:
        case COMMAND_SET_FIXED_CAMERA_POSITION:
        case COMMAND_RESTORE_CAMERA_JUMPCUT:
        case COMMAND_IS_CHAR_PLAYING_ANIM:
        case COMMAND_IS_CHAR_DEAD:
            break;
        default:
            return;
    }
    if (!CNetwork::m_bAuthenticated || !IsShop(pScript))
    {
        return;
    }
    if (_strnicmp(ms_szScript, pScript->m_szName, 8) != 0)
    {
        Reset();
        memcpy(ms_szScript, pScript->m_szName, sizeof(ms_szScript));
    }

    int first = ScriptParams[0];
    switch (opcode)
    {
        case COMMAND_CREATE_CHAR:
            ms_nKeeper = first;
            break;

        case COMMAND_IS_CHAR_DEAD:
            // the shops ask it for the seller only, the ones which found him instead of creating him too
            if (CPools::GetPed(first))
            {
                ms_nKeeper = first;
            }
            break;

        case COMMAND_SET_PLAYER_CONTROL:
            ms_bBuying = ScriptParams[1] == 0;
            ms_bHasCamera = false;
            ms_nBrokenSince = 0;
            aAsked.clear();
            break;

        case COMMAND_SET_FIXED_CAMERA_POSITION:
            ms_vecCamera = *reinterpret_cast<CVector*>(&ScriptParams[0]);
            ms_bHasCamera = true;
            break;

        case COMMAND_RESTORE_CAMERA_JUMPCUT:
            ms_bHasCamera = false;
            break;

        case COMMAND_IS_CHAR_PLAYING_ANIM:
        {
            uint32_t now = GetTickCount();
            auto it = std::find_if(aAsked.begin(), aAsked.end(),
                [&](const SAsked& asked) { return asked.ped == first && asked.animation == pLastText; });
            bool isPlaying = pScript->m_bCondResult != pScript->m_bNotFlag;
            // inside of an IF with several conditions the answer isn't only of this one
            if (isPlaying || !ms_bBuying || !HasNoControl() || ms_nLogicalOp != 0)
            {
                if (it != aAsked.end())
                {
                    aAsked.erase(it);
                }
                break;
            }
            if (it == aAsked.end())
            {
                aAsked.push_back({first, pLastText, now, now});
                break;
            }
            if (now - it->lastAt > ASKING_GAP_MS)
            {
                it->since = now;
            }
            it->lastAt = now;
            if (now - it->since < STUCK_MS)
            {
                break;
            }
            CModLog::Write("Tienda %.8s: la animacion %s no termina nunca, sigo sin ella", pScript->m_szName, pLastText);
            aAsked.erase(it);
            ms_nSkippedPed = first;
            ms_nSkippedAt = now;
            CTeamPlay::ChangeAnswer(pScript, true, ms_bCondition, ms_nLogicalOp);
            break;
        }

        default:
            break;
    }
}

bool CShopGuard::IsAttending(CPed* pPed)
{ return pPed && ms_bBuying && ms_nKeeper != -1 && CPools::GetPed(ms_nKeeper) == pPed && HasNoControl(); }

void CShopGuard::Release(const char* reason)
{
    CModLog::Write("Tienda %.8s: %s, devuelvo la camara y el control", ms_szScript, reason);
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    Command<Commands::SET_MINIGAME_IN_PROGRESS>(false);
    Command<Commands::DISPLAY_RADAR>(true);
    Command<Commands::CLEAR_HELP>();
    if (!TheCamera.m_bLookingAtPlayer)
    {
        Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
        Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    }
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        Command<Commands::CLEAR_CHAR_TASKS_IMMEDIATELY>(CPools::GetPedRef(pPed));
    }
    ms_bBuying = false;
    ms_bHasCamera = false;
    ms_nBrokenSince = 0;
}

// Each player may have his own seller, all of them in the same place. Only the one of this player is needed while he buys
void CShopGuard::HideTwins()
{
    CPed* pKeeper = CPools::GetPed(ms_nKeeper);
    if (!pKeeper || !pKeeper->m_matrix)
    {
        return;
    }
    for (CNetworkPed* pNetworkPed : CNetworkPedManager::m_pPeds)
    {
        CPed* pPed = pNetworkPed->m_pPed;
        if (!pPed || pNetworkPed->m_bSyncing || pPed == pKeeper || !pPed->m_matrix || pPed->m_nPedFlags.bInVehicle ||
            (pPed->GetPosition() - pKeeper->GetPosition()).Magnitude() > TWIN_DISTANCE)
        {
            continue;
        }
        if (std::find(aHidden.begin(), aHidden.end(), pNetworkPed->m_pedId) == aHidden.end())
        {
            aHidden.push_back(pNetworkPed->m_pedId);
        }
        pPed->m_bIsVisible = 0;
        pPed->m_bUsesCollision = 0;
    }
}

void CShopGuard::ShowTwins()
{
    for (pedid_t id : aHidden)
    {
        CNetworkPed* pNetworkPed = CNetworkPedManager::GetPed(id);
        if (pNetworkPed && pNetworkPed->m_pPed)
        {
            pNetworkPed->m_pPed->m_bIsVisible = 1;
            pNetworkPed->m_pPed->m_bUsesCollision = 1;
        }
    }
    aHidden.clear();
}

void CShopGuard::Process()
{
    uint32_t now = GetTickCount();
    static uint32_t twinsAt = 0;
    if (now - twinsAt >= TWINS_MS)
    {
        twinsAt = now;
        if (ms_bBuying)
        {
            HideTwins();
        }
        else if (!aHidden.empty())
        {
            ShowTwins();
        }
    }

    if (!ms_bBuying)
    {
        return;
    }
    CPlayerPed* pPlayer = FindPlayerPed(0);
    if (!IsUsable(pPlayer) || !HasNoControl())
    {
        // he has died, or somebody else has already given the control back
        ms_bBuying = false;
        ms_nBrokenSince = 0;
        return;
    }

    char name[9]{};
    memcpy(name, ms_szScript, sizeof(ms_szScript));
    bool isClosed = FindScript(name, false) == nullptr;
    CPed* pKeeper = CPools::GetPed(ms_nKeeper);
    bool isKeeperGone = ms_nKeeper != -1 && (!pKeeper || !pKeeper->IsAlive());
    // a mission may be using the camera now
    bool isSomethingElse = CCutsceneMgr::ms_running || TheCamera.m_bWideScreenOn || TheCamera.m_bFading || CDraw::FadeValue != 0 ||
                           (!TheCamera.m_bLookingAtPlayer &&
                               (!ms_bHasCamera || (TheCamera.m_vecFixedModeSource - ms_vecCamera).Magnitude() > SAME_CAMERA));
    if ((!isClosed && !isKeeperGone) || isSomethingElse)
    {
        ms_nBrokenSince = 0;
        return;
    }
    if (ms_nBrokenSince == 0)
    {
        ms_nBrokenSince = std::max<uint32_t>(now, 1);
    }
    else if (now - ms_nBrokenSince > BROKEN_MS)
    {
        Release(isClosed ? "se cerro sola" : "el vendedor ya no esta");
    }
}
