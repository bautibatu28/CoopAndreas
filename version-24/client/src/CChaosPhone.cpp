#include "stdafx.h"
#include "CChaosPhone.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include <CTaskComplexUseMobilePhone.h>

using namespace ChaosShared;
using ChaosTools::LoadModel;

static constexpr int MODEL_PHONE = 330;
static constexpr unsigned int ANIM_PHONE_IN = 145;
static constexpr int NO_SAVED_WEAPON = 55;
static constexpr float LOOKING_AT = 1.52f;  // s of the animation: the phone is in front of him
static constexpr uint32_t REPEAT_MS = 2000;
static constexpr uint32_t TIMEOUT_MS = 6000;
static constexpr uint32_t RETRY_MS = 700;

struct SPhoneUser
{
    playerid_t playerid{};
    int wanted = PHONE_AWAY;
    uint32_t heardAt = 0;
    CTask* pTask = nullptr;  // ours. The missions use the same one for their own calls
    uint32_t triedAt = 0;
};

static SPhoneUser me;
static std::vector<SPhoneUser> aOthers;
static int nAsked = PHONE_AWAY;
static int nLastAsked = PHONE_AWAY;
static bool bPutAway = false;  // he needs his hands
static int nSent = PHONE_AWAY;
static uint32_t nSentAt = 0;

static CTaskManager& GetTasks(CPlayerPed* pPed)
{ return pPed->m_pIntelligence->m_TaskMgr; }

// null if it isn't ours, or if it is over
static CTaskComplexUseMobilePhone* GetPhoneTask(CPlayerPed* pPed, const SPhoneUser& user)
{
    CTask* pTask = GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_PRIMARY];
    return pTask && pTask == user.pTask && pTask->GetTaskType() == TASK_COMPLEX_USE_MOBILE_PHONE
               ? static_cast<CTaskComplexUseMobilePhone*>(pTask)
               : nullptr;
}

// the weapon comes back to the hand
static void RemovePhone(CPlayerPed* pPed)
{
    CTask* pTask = GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_PRIMARY];
    const bool isUsing = pTask && pTask->GetTaskType() == TASK_COMPLEX_USE_MOBILE_PHONE;
    if (!isUsing && pPed->m_nWeaponModelId == MODEL_PHONE && static_cast<int>(pPed->m_nSavedWeapon) != NO_SAVED_WEAPON)
    {
        plugin::CallMethod<0x6348F0, void*, CPed*>(nullptr, pPed);  // CTaskComplexUseMobilePhone::RemovePhoneModel
    }
}

// at once, without the animation
static void Drop(CPlayerPed* pPed, SPhoneUser& user)
{
    if (CTaskComplexUseMobilePhone* pTask = GetPhoneTask(pPed, user))
    {
        if (pTask->m_pSubTask)
        {
            pTask->MakeAbortable(pPed, ABORT_PRIORITY_IMMEDIATE, nullptr);
        }
        GetTasks(pPed).SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);
    }
    user.pTask = nullptr;
    RemovePhone(pPed);
}

static bool CanTake(CPlayerPed* pPed)
{
    return pPed->IsAlive() && pPed->m_pRwClump && !pPed->m_nPedFlags.bInVehicle && pPed->m_nPedFlags.bIsStanding &&
           !pPed->m_pAttachedTo && !CUtil::IsDucked(pPed) && !CUtil::IsPedHasJetpack(pPed) &&
           !pPed->m_pIntelligence->GetTaskSwim() && !GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_PRIMARY] &&
           !GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_PHYSICAL_RESPONSE] &&
           !GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_EVENT_RESPONSE_TEMP] &&
           !GetTasks(pPed).m_aPrimaryTasks[TASK_PRIMARY_EVENT_RESPONSE_NONTEMP];
}

// while it rings he looks at it, and he doesn't take it to the ear
static void LookAtPhone(CPlayerPed* pPed)
{
    CAnimBlendAssociation* pAnim = RpAnimBlendClumpGetAssociation(pPed->m_pRwClump, ANIM_PHONE_IN);
    if (pAnim && pAnim->m_pHierarchy && pAnim->m_fCurrentTime >= LOOKING_AT)
    {
        // not like a statue, the thumb goes over the buttons
        pAnim->SetCurrentTime(LOOKING_AT + 0.09f + 0.07f * sinf(GetTickCount() % 100000 / 1000.0f * 2.4f));
    }
}

static void Update(CPlayerPed* pPed, SPhoneUser& user)
{
    CTaskComplexUseMobilePhone* pTask = GetPhoneTask(pPed, user);
    if (!pTask)
    {
        user.pTask = nullptr;
        RemovePhone(pPed);
        if (user.wanted == PHONE_AWAY || !CanTake(pPed) || GetTickCount() - user.triedAt < RETRY_MS || !LoadModel(MODEL_PHONE))
        {
            return;
        }
        user.triedAt = GetTickCount();
        user.pTask = new CTaskComplexUseMobilePhone(-1);
        GetTasks(pPed).SetTask(user.pTask, TASK_PRIMARY_PRIMARY, false);
        return;
    }
    if (user.wanted == PHONE_AWAY)
    {
        if (!pTask->m_bQuit && pTask->m_pSubTask)
        {
            plugin::CallMethod<0x634A40, CTaskComplexUseMobilePhone*, CPed*>(pTask, pPed);  // Stop
        }
        return;
    }
    if (pTask->m_bQuit)
    {
        return;  // he is putting it away, then he takes it again
    }
    LoadModel(MODEL_PHONE);  // it appears in the hand later than the animation begins
    if (user.wanted == PHONE_LOOKING)
    {
        LookAtPhone(pPed);
    }
}

void CChaosPhone::Use(int phone)
{ nAsked = phone; }

static void Send(int phone)
{
    nSent = phone;
    nSentAt = GetTickCount();
    Packets::Chaos::ChaosAction packet{};
    packet.action = ACTION_PHONE;
    packet.phone = phone;
    GetPacketFactory().Send(packet);
}

static void ProcessMe()
{
    const int asked = nAsked;
    nAsked = PHONE_AWAY;
    if (asked != nLastAsked)
    {
        nLastAsked = asked;
        bPutAway = false;
        if (asked != PHONE_AWAY)
        {
            CEmoteSync::Stop();
        }
    }
    CPlayerPed* pPed = ChaosTools::GetPlayer();
    if (asked != PHONE_AWAY && !bPutAway && pPed)
    {
        const CControllerState& state = CPad::GetPad(0)->NewState;
        const bool needsHands = state.ButtonCircle || state.ButtonTriangle || state.RightShoulder1;
        const bool wantsToRun = state.ButtonCross || state.ButtonSquare || state.ShockButtonL;
        bPutAway = needsHands || (wantsToRun && asked == PHONE_LOOKING);
    }
    me.wanted = pPed && !bPutAway && !CCutsceneMgr::ms_running ? asked : PHONE_AWAY;
    if (pPed)
    {
        if (bPutAway)
        {
            Drop(pPed, me);
        }
        Update(pPed, me);
    }
    if (CNetwork::m_bAuthenticated && (me.wanted != nSent || (nSent != PHONE_AWAY && GetTickCount() - nSentAt > REPEAT_MS)))
    {
        Send(me.wanted);
    }
}

void CChaosPhone::HandlePacket(const Packets::Chaos::ChaosAction& packet)
{
    const playerid_t playerid = packet.senderPlayerid.value;
    auto it = std::find_if(aOthers.begin(), aOthers.end(), [&](const SPhoneUser& user) { return user.playerid == playerid; });
    if (it == aOthers.end())
    {
        if (packet.phone == PHONE_AWAY)
        {
            return;
        }
        SPhoneUser user;
        user.playerid = playerid;
        aOthers.push_back(user);
        it = aOthers.end() - 1;
    }
    it->wanted = packet.phone;
    it->heardAt = GetTickCount();
}

void CChaosPhone::Process()
{
    ProcessMe();
    for (size_t i = 0; i < aOthers.size();)
    {
        SPhoneUser& user = aOthers[i];
        if (GetTickCount() - user.heardAt > TIMEOUT_MS)
        {
            user.wanted = PHONE_AWAY;
        }
        CPlayerPed* pPed = ChaosTools::FindPed(user.playerid);
        if (pPed)
        {
            Update(pPed, user);
        }
        if (user.wanted == PHONE_AWAY && (!pPed || !user.pTask))
        {
            aOthers.erase(aOthers.begin() + i);
            continue;
        }
        i++;
    }
}

void CChaosPhone::Reset()
{
    if (CPlayerPed* pPed = ChaosTools::GetPlayer())
    {
        Drop(pPed, me);
    }
    for (SPhoneUser& user : aOthers)
    {
        if (CPlayerPed* pPed = ChaosTools::FindPed(user.playerid))
        {
            Drop(pPed, user);
        }
    }
    aOthers.clear();
    me = SPhoneUser();
    nAsked = nLastAsked = nSent = PHONE_AWAY;
    bPutAway = false;
}
