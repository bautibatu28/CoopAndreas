#include "stdafx.h"
#include "CPickupGuard.h"
#include "CModLog.h"
#include <CPickups.h>

static constexpr uintptr_t UPDATE = 0x458DE0;       // CPickups::Update
static constexpr uintptr_t UPDATE_CALL = 0x53C0AD;  // CGame::Process

static_assert(sizeof(CPickup) == 0x20 && offsetof(CPickup, m_pObject) == 4, "the pickups of the game");

static bool IsObjectReal(CObject* pObject)
{
    CPool<CObject, CCutsceneObject>* pPool = CPools::ms_pObjectPool;
    const uintptr_t begin = reinterpret_cast<uintptr_t>(pPool->m_pObjects);
    const uintptr_t offset = reinterpret_cast<uintptr_t>(pObject) - begin;
    const uintptr_t index = offset / sizeof(CCutsceneObject);
    return reinterpret_cast<uintptr_t>(pObject) >= begin && index < static_cast<uintptr_t>(pPool->m_nSize) &&
           offset % sizeof(CCutsceneObject) == 0 && !pPool->IsFreeSlotAtIndex(static_cast<int>(index));
}

static void __cdecl CPickups__Update_Hook()
{
    static int nNotes = 0;
    if (CPools::ms_pObjectPool)
    {
        for (unsigned int i = 0; i < MAX_NUM_PICKUPS; i++)
        {
            CPickup& pickup = CPickups::aPickUps[i];
            if (!pickup.m_pObject || IsObjectReal(pickup.m_pObject))
            {
                continue;
            }
            if (nNotes < 20)
            {
                nNotes++;
                const uint32_t* pData = reinterpret_cast<const uint32_t*>(&pickup);
                CModLog::Write("Arregle un objeto roto del piso (lugar %u): %08X %08X %08X %08X %08X %08X %08X %08X", i, pData[0], pData[1],
                    pData[2], pData[3], pData[4], pData[5], pData[6], pData[7]);
            }
            pickup.m_pObject = nullptr;  // the game makes it again if it is still there
        }
    }
    plugin::Call<UPDATE>();
}

void CPickupGuard::Init()
{ patch::RedirectCall(UPDATE_CALL, CPickups__Update_Hook); }
