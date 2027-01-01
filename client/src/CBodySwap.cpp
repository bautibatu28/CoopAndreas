#include "stdafx.h"
#include "CBodySwap.h"
#include <AnimBlendFrameData.h>
#include <CAnimBlendAssociation.h>
#include <CAnimBlendClumpData.h>

// plugin-sdk has got its own idea of where this is, the game has it here
static const char* GetClumpData(RpClump* pClump)
{ return pClump ? *reinterpret_cast<const char* const*>(reinterpret_cast<const char*>(pClump) + *reinterpret_cast<const int*>(0xB5F878)) : nullptr; }

// the number of each bone, in the order that the movements have
static std::vector<unsigned int> GetBones(RpClump* pClump)
{
    std::vector<unsigned int> aBones;
    if (const char* pData = GetClumpData(pClump))
    {
        const int count = *reinterpret_cast<const int*>(pData + 8);
        const auto* pFrames = *reinterpret_cast<const AnimBlendFrameData* const*>(pData + 16);
        for (int i = 0; pFrames && i < count; i++)
        {
            aBones.push_back(pFrames[i].m_nNodeId);
        }
    }
    return aBones;
}

static CAnimBlendAssociation* GetFromLink(void* pLink)
{ return pLink ? reinterpret_cast<CAnimBlendAssociation*>(static_cast<char*>(pLink) - 4) : nullptr; }

static CAnimBlendAssociation* TakeMovements(RpClump* pClump)
{
    const char* pData = GetClumpData(pClump);
    if (!pData || !*reinterpret_cast<void* const*>(pData))
    {
        return nullptr;  // the one of the game doesn't look at it
    }
    return plugin::CallAndReturn<CAnimBlendAssociation*, 0x4D6BE0, RpClump*>(pClump);  // RpAnimBlendClumpExtractAssociations
}

// like the game when one of them ends: whoever has started it finds out
static void EndMovements(CAnimBlendAssociation* pFirst)
{
    while (pFirst)
    {
        CAnimBlendAssociation* pNext = GetFromLink(*reinterpret_cast<void**>(reinterpret_cast<char*>(pFirst) + 4));
        const int type = static_cast<int>(pFirst->m_nCallbackType);
        if ((type == 1 || type == 2) && pFirst->m_pCallbackFunc)
        {
            pFirst->m_pCallbackFunc(pFirst, pFirst->m_pCallbackData);
        }
        using Destroy = void*(__thiscall*)(CAnimBlendAssociation*, int);
        (*static_cast<Destroy*>(pFirst->vtable))(pFirst, 1);
        pFirst = pNext;
    }
}

void CBodySwap::SetModel(CPed* pPed, int model)
{
    if (CTask* pTask = pPed->m_pIntelligence ? pPed->m_pIntelligence->m_TaskMgr.m_aSecondaryTasks[TASK_SECONDARY_IK] : nullptr)
    {
        pTask->MakeAbortable(pPed, ABORT_PRIORITY_IMMEDIATE, nullptr);
    }
    const unsigned int animGroup = pPed->m_nAnimGroup;
    const std::vector<unsigned int> aBefore = GetBones(pPed->m_pRwClump);
    CAnimBlendAssociation* pMovements = TakeMovements(pPed->m_pRwClump);

    pPed->DeleteRwObject();
    pPed->m_nModelIndex = static_cast<unsigned short>(-1);
    pPed->SetModelIndex(model);
    pPed->m_nAnimGroup = animGroup;

    if (!pMovements)
    {
        return;
    }
    if (pPed->m_pRwClump && GetClumpData(pPed->m_pRwClump) && GetBones(pPed->m_pRwClump) == aBefore)
    {
        plugin::Call<0x4D6C30, RpClump*, CAnimBlendAssociation*>(pPed->m_pRwClump, pMovements);  // RpAnimBlendClumpGiveAssociations
    }
    else
    {
        EndMovements(pMovements);
    }
}
