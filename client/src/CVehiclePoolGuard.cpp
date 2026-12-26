#include "stdafx.h"
#include "CVehiclePoolGuard.h"
#include "CModLog.h"
#include <intrin.h>

static constexpr int MAX_REPORTS = 20;
static constexpr int STACK_DWORDS = 96;

static bool IsCodeAddress(uintptr_t address)
{
    if (address >= 0x401000 && address < 0x857000)
    {
        return true;
    }

    static uintptr_t moduleBase = 0;
    static uintptr_t moduleEnd = 0;
    if (moduleBase == 0)
    {
        moduleBase = reinterpret_cast<uintptr_t>(GetModuleHandleA("CoopAndreasSA.dll"));
        if (moduleBase != 0)
        {
            auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(moduleBase);
            auto nt = reinterpret_cast<IMAGE_NT_HEADERS*>(moduleBase + dos->e_lfanew);
            moduleEnd = moduleBase + nt->OptionalHeader.SizeOfImage;
        }
    }
    return moduleBase != 0 && address >= moduleBase && address < moduleEnd;
}

static void Report(const char* what, uintptr_t value, const uintptr_t* stack)
{
    static int reports = 0;
    if (reports >= MAX_REPORTS)
    {
        return;
    }
    reports++;

    FILE* file = fopen((CModLog::GetGameDir() + "CoopAndreas_vehicle_pool.log").c_str(), "a");
    if (!file)
    {
        return;
    }

    fprintf(file, "[%s] %s %08X, module %p, code addresses on the stack:", COOPANDREAS_VERSION, what,
        static_cast<unsigned int>(value), static_cast<void*>(GetModuleHandleA("CoopAndreasSA.dll")));
    for (int i = 0; i < STACK_DWORDS; i++)
    {
        if (IsCodeAddress(stack[i]))
        {
            fprintf(file, " %08X", static_cast<unsigned int>(stack[i]));
        }
    }
    fprintf(file, "\n");
    fclose(file);
}

static void* __cdecl CVehicle__operator_new_Hook(unsigned int size)
{
    auto pPool = CPools::ms_pVehiclePool;
    if (pPool->m_nFirstFree < -1 || pPool->m_nFirstFree >= pPool->m_nSize)
    {
        Report("invalid first free index", static_cast<uintptr_t>(pPool->m_nFirstFree),
            static_cast<const uintptr_t*>(_AddressOfReturnAddress()));
        pPool->m_nFirstFree = -1;
    }
    return plugin::CallMethodAndReturn<void*, 0x6E2A50>(pPool);
}

static void __cdecl CVehicle__operator_delete_Hook(void* data)
{
    auto pPool = CPools::ms_pVehiclePool;
    uintptr_t address = reinterpret_cast<uintptr_t>(data);
    uintptr_t begin = reinterpret_cast<uintptr_t>(pPool->m_pObjects);
    uintptr_t slotSize = sizeof(*pPool->m_pObjects);

    if (address < begin || address >= begin + slotSize * pPool->m_nSize || (address - begin) % slotSize != 0)
    {
        Report("invalid pointer freed", address, static_cast<const uintptr_t*>(_AddressOfReturnAddress()));
        return;
    }

    int index = static_cast<int>((address - begin) / slotSize);
    pPool->SetFreeAt(index, true);
    if (index < pPool->m_nFirstFree)
    {
        pPool->m_nFirstFree = index;
    }
}

void CVehiclePoolGuard::Init()
{
    static_assert(sizeof(CHeli) == 0xA18, "the size of a slot in the vehicle pool");

    patch::RedirectJump(0x6E2D50, CVehicle__operator_new_Hook);
    patch::RedirectJump(0x6E2D90, CVehicle__operator_delete_Hook);
    patch::RedirectJump(0x6E2DD0, CVehicle__operator_delete_Hook);  // the one for a failed new with a pool ref
}
