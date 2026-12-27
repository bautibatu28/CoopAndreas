#include "stdafx.h"
#include "CFxGuard.h"
#include "CModLog.h"
#include <Fx_c.h>
#include <FxManager_c.h>
#include <FxSystem_c.h>
#include <algorithm>
#include <iterator>

static constexpr uintptr_t KILL = 0x4AA3F0;               // FxSystem_c::Kill
static constexpr uintptr_t DESTROY_FX_SYSTEM = 0x4A9810;  // FxManager_c::DestroyFxSystem

static constexpr uintptr_t aKillCalls[] = {0x468B90, 0x494435, 0x4A12A4, 0x53936A, 0x53940C, 0x539751, 0x539E00, 0x539EB9,
    0x67BA1A, 0x67BA2D, 0x67E68E, 0x67E69D, 0x67E774, 0x67E787, 0x67FA18, 0x67FA27, 0x680223, 0x680232, 0x689A73, 0x68AA5A,
    0x68ABAA, 0x68B16D, 0x68B56A, 0x6A3E6D, 0x6A3E86, 0x6A3EF5, 0x6A3F0E, 0x6A6214, 0x6A6229, 0x6A623E, 0x6A75F4, 0x6B0A5F,
    0x6B2049, 0x6B205E, 0x6BBD6D, 0x6C438E, 0x6C7074, 0x6C91AE, 0x6C91FE, 0x6C921A, 0x6C947C, 0x6C9FC8, 0x6CA2B6, 0x6CA2D1,
    0x6CC957, 0x6D2BD3, 0x6F0127, 0x6F0147, 0x6F1EEE, 0x737BA8, 0x7388C9, 0x738AC1, 0x738B73, 0x73995D, 0x739A83, 0x73B36F,
    0x73DB8E, 0x73DEC9, 0x73E7DF};

// without the ones which delete all of them, they know what they do. The first one is FxManager_c::Update
static constexpr uintptr_t aDestroyCalls[] = {0x4A9ACE, 0x4786A6, 0x539D32, 0x5AFE10, 0x5E39C4, 0x5E8DDA, 0x6C43A2, 0x6C91C2,
    0x6E2C79, 0x6E2C94, 0x6E2CAF, 0x737B98, 0x737BD2, 0x7399D9};

// Fx_c::InitStaticSystems, in the order of the fields of Fx_c
static constexpr const char* aStaticNames[] = {"prt_blood", "prt_boatsplash", "prt_bubble", "prt_cardebris",
    "prt_collisionsmoke", "prt_gunshell", "prt_sand", "prt_sand2", "prt_smoke_huge", "prt_smokeII_3_expand", "prt_spark",
    "prt_spark_2", "prt_splash", "prt_wake", "prt_watersplash", "prt_wheeldirt", "prt_glass"};
static constexpr int STATIC_COUNT = static_cast<int>(std::size(aStaticNames));

static FxSystem_c** GetStaticSystems()
{ return reinterpret_cast<FxSystem_c**>(&g_fx); }

static bool IsStatic(const FxSystem_c* pSystem)
{ return std::find(GetStaticSystems(), GetStaticSystems() + STATIC_COUNT, pSystem) != GetStaticSystems() + STATIC_COUNT; }

static bool IsAlive(const FxSystem_c* pSystem)
{
    // The SDK has the names the wrong way round. List_c::AddItem puts the new one into `last`, and m_pNext goes from there to the
    // older ones, so GetHead and GetNext see only the oldest one. FxManager_c::Update goes through the list in this way too
    for (const ListItem_c* pItem = g_fxMan.m_fxSystemList.last; pItem; pItem = pItem->m_pNext)
    {
        if (pItem == pSystem)
        {
            return true;
        }
    }
    return false;
}

// false - it is an old pointer
static bool CanBeDeleted(const FxSystem_c* pSystem)
{
    if (IsStatic(pSystem))
    {
        CModLog::Note("un puntero viejo quiso borrar un efecto fijo, no lo dejo");
        return false;
    }
    return IsAlive(pSystem);
}

static void __fastcall FxSystem__Kill_Hook(FxSystem_c* This, SKIP_EDX)
{
    if (CanBeDeleted(This))
    {
        This->Kill();
    }
}

static void __fastcall FxManager__DestroyFxSystem_Hook(FxManager_c* This, SKIP_EDX, FxSystem_c* pSystem)
{
    if (CanBeDeleted(pSystem))
    {
        plugin::CallMethod<DESTROY_FX_SYSTEM, FxManager_c*, FxSystem_c*>(This, pSystem);
    }
    else if (IsStatic(pSystem))
    {
        pSystem->m_nKillStatus = FX_NOT_KILLED;
    }
}

// Fx_c::Reset, when another game is loaded. It deletes the effects, but it forgets the list of the ones which belong to an entity
static void __fastcall Fx__Reset_Hook(Fx_c* This, SKIP_EDX)
{
    while (ListItem_c* pItem = This->m_entityFxList.RemoveHead())
    {
        plugin::Call<0x8214BD, void*>(pItem);  // operator delete
    }
    plugin::CallMethod<0x49EAE0, Fx_c*>(This);
}

static void RedirectIfOriginal(uintptr_t address, uintptr_t original, void* pHook)
{
    // another mod may have changed it
    const uint8_t opcode = *reinterpret_cast<uint8_t*>(address);
    const uintptr_t target = address + 5 + *reinterpret_cast<int32_t*>(address + 1);
    if (opcode == 0xE8 && target == original)
    {
        patch::RedirectCall(address, pHook);
    }
}

void CFxGuard::Init()
{
    for (uintptr_t address : aKillCalls)
    {
        RedirectIfOriginal(address, KILL, (void*)FxSystem__Kill_Hook);
    }
    for (uintptr_t address : aDestroyCalls)
    {
        RedirectIfOriginal(address, DESTROY_FX_SYSTEM, (void*)FxManager__DestroyFxSystem_Hook);
    }
    RedirectIfOriginal(0x53C61B, 0x49EAE0, (void*)Fx__Reset_Hook);
}

// It shouldn't happen anymore, but if one of them is gone anyway, make it again
void CFxGuard::Process()
{
    static constexpr uint32_t CHECK_DELAY_MS = 250;
    static constexpr int MAX_TIMES = 5;  // if it doesn't help, it is better to leave it alone than to do it forever
    static uint32_t lastCheckAt = 0;
    static int aTimes[STATIC_COUNT]{};

    uint32_t now = GetTickCount();
    if (now - lastCheckAt < CHECK_DELAY_MS)
    {
        return;
    }
    lastCheckAt = now;

    for (int i = 0; i < STATIC_COUNT; i++)
    {
        FxSystem_c*& pSystem = GetStaticSystems()[i];
        char* name = const_cast<char*>(aStaticNames[i]);
        void* pBlueprint = aTimes[i] < MAX_TIMES ? g_fxMan.FindFxSystemBP(name) : nullptr;
        if (!pBlueprint || (IsAlive(pSystem) && pSystem->m_pBlueprint == pBlueprint))
        {
            continue;
        }

        RwV3d position{};
        RwMatrix* pNoParent = nullptr;
        pSystem = g_fxMan.CreateFxSystem(name, &position, pNoParent, true);
        aTimes[i]++;
        CModLog::Write("Se habia borrado el efecto %s, lo hago de nuevo", name);
    }
}
