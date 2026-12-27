#include "stdafx.h"
#include "CTaskGuard.h"
#include "CModLog.h"
#include <CTaskSimplePlayerOnFoot.h>
#include <CTaskSimpleStandStill.h>

static constexpr uintptr_t GET_ACTIVE_TASK = 0x681720;

// They use the result of CTaskManager::GetActiveTask at once, only to know its type
static constexpr uintptr_t aUncheckedCalls[] = {
    0x4ACC7A, 0x4B37A2, 0x4B3921, 0x4B4F12, 0x4B8DC0, 0x4BE9E7, 0x4C036E,  // CEventHandler
    0x523E66, 0x52559B, 0x525774,                                          // CCam::Process_FollowPed_SA, Process_FollowCar_SA
    0x598FB3, 0x5F1D40, 0x5FE3B6, 0x61CBD4, 0x65296A, 0x66B39A, 0x66FED1, 0x68878E, 0x6B5AF7, 0x73A872, 0x74258B};

static CTask* __fastcall CTaskManager__GetActiveTask_Hook(CTaskManager* This, SKIP_EDX)
{
    CTask* pTask = plugin::CallMethodAndReturn<CTask*, GET_ACTIVE_TASK, CTaskManager*>(This);
    if (pTask)
    {
        return pTask;
    }

    // nobody owns it and nobody does it, it only says "I'm standing". It isn't in the pool of the tasks, because the pool is
    // created again with each new game
    static uint32_t aStandStill[sizeof(CTaskSimpleStandStill) / sizeof(uint32_t)];
    if (aStandStill[0] == 0)
    {
        plugin::CallMethod<0x62F310, void*, int, bool, bool, float>(aStandStill, 0, false, false, 8.0f);
    }
    return reinterpret_cast<CTask*>(aStandStill);
}

void CTaskGuard::Init()
{
    for (uintptr_t address : aUncheckedCalls)
    {
        const uint8_t opcode = *reinterpret_cast<uint8_t*>(address);
        const uintptr_t target = address + 5 + *reinterpret_cast<int32_t*>(address + 1);
        if (opcode == 0xE8 && target == GET_ACTIVE_TASK)  // another mod may have changed it
        {
            patch::RedirectCall(address, CTaskManager__GetActiveTask_Hook);
        }
    }
}

static CTask* CreateNormalTask(CPlayerPed* pPed)
{
    if (pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle)
    {
        // CTaskSimpleCarDrive
        void* pTask = CTask::operator new(0x60);
        return plugin::CallMethodAndReturn<CTask*, 0x63C340, void*, CVehicle*, void*, bool>(
            pTask, pPed->m_pVehicle, nullptr, false);
    }
    return new CTaskSimplePlayerOnFoot();
}

static void Check(CPlayerPed* pPed, const char* who)
{
    static constexpr uint32_t MESSAGE_DELAY_MS = 10000;
    static uint32_t lastMessageAt = 0;

    if (!pPed || !pPed->IsVTableValid() || !pPed->m_pIntelligence || !pPed->IsAlive())
    {
        return;
    }
    CTaskManager& tasks = pPed->m_pIntelligence->m_TaskMgr;
    if (tasks.GetActiveTask())
    {
        return;
    }

    uint32_t now = GetTickCount();
    if (lastMessageAt == 0 || now - lastMessageAt > MESSAGE_DELAY_MS)
    {
        lastMessageAt = now;
        CModLog::Write("%s se quedo sin tarea (en auto %d, estado %d, skin %d), le doy la normal", who,
            static_cast<int>(pPed->m_nPedFlags.bInVehicle), static_cast<int>(pPed->m_ePedState), pPed->m_nModelIndex);
    }
    tasks.SetTask(CreateNormalTask(pPed), TASK_PRIMARY_DEFAULT, false);
}

void CTaskGuard::Process()
{
    Check(FindPlayerPed(0), "Este jugador");
    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        Check(pNetworkPlayer->m_pPed, "Otro jugador");
    }
}
