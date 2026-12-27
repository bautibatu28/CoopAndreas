#include "eScriptCommands.h"
#include "network/packet.h"
#include "network/packet_types.h"
#include "stdafx.h"
#include "CScriptGuard.h"
#include "CModLog.h"
#include "ScriptCommandTable.h"
#include <Commands/CCustomCommandMgr.h>
#include "FxManager_c.h"
#include <algorithm>
#include <cstdio>
#include <iterator>

static constexpr uintptr_t MAX_NULL_POINTER_OFFSET = 0x10000;  // nothing can be there in Windows
static constexpr int MAX_REPORTS = 40;
static constexpr int LAST_COMMAND = 0x0A4E;

static int nReports = 0;

// Only the fields of null. Any other error means that the memory is broken, it is better to crash and to have the log
static int FilterNullPointer(const EXCEPTION_RECORD* pRecord)
{
    static constexpr ULONG_PTR READ = 0;
    static constexpr ULONG_PTR WRITE = 1;

    if (pRecord->ExceptionCode != EXCEPTION_ACCESS_VIOLATION || pRecord->NumberParameters < 2 ||
        (pRecord->ExceptionInformation[0] != READ && pRecord->ExceptionInformation[0] != WRITE) ||
        pRecord->ExceptionInformation[1] >= MAX_NULL_POINTER_OFFSET)
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    return EXCEPTION_EXECUTE_HANDLER;
}

static const SScriptCommand* FindCommand(int opcode)
{
    const SScriptCommand* pEnd = std::end(aScriptCommands);
    const SScriptCommand* pCommand = std::lower_bound(std::begin(aScriptCommands), pEnd, opcode,
        [](const SScriptCommand& command, int value) { return command.opcode < value; });
    return pCommand != pEnd && pCommand->opcode == opcode ? pCommand : nullptr;
}

// goes over a parameter in the code of a script
static bool SkipParameter(unsigned char*& pCode)
{
    switch (*pCode++)
    {
        case 0:  // the end of a variable list
            return true;
        case 1:  // int32
        case 6:  // float
            pCode += 4;
            return true;
        case 2:  // global variable
        case 3:  // local variable
        case 5:  // int16
        case 10:
        case 11:
        case 16:
        case 17:  // string variables
            pCode += 2;
            return true;
        case 4:  // int8
            pCode += 1;
            return true;
        case 7:
        case 8:
        case 12:
        case 13:
        case 18:
        case 19:  // arrays
            pCode += 6;
            return true;
        case 9:  // string of 8
            pCode += 8;
            return true;
        case 14:  // string with its length
            pCode += 1 + *pCode;
            return true;
        case 15:  // string of 16
            pCode += 16;
            return true;
        default:
            return false;
    }
}

static bool IsNumberVariable(unsigned char type)
{ return type == 2 || type == 3 || type == 7 || type == 8; }

// what the command had to give back: nothing, or "no such handle"
static void StoreNothing(CRunningScript* pScript, const SScriptCommand& command, unsigned char* pCode)
{
    for (int i = 0; i < command.inputs; i++)
    {
        if (!SkipParameter(pCode))
        {
            return;
        }
    }

    unsigned char* pOutputs = pCode;
    bool areNumbers = true;
    for (int i = 0; i < command.outputs; i++)
    {
        areNumbers = areNumbers && IsNumberVariable(*pCode);
        if (!SkipParameter(pCode))
        {
            return;
        }
    }

    if (command.outputs == 0 || !areNumbers)
    {
        pScript->m_pCurrentIP = pCode;  // a text is left as it was
    }
    else
    {
        pScript->m_pCurrentIP = pOutputs;
        for (int i = 0; i < command.outputs; i++)
        {
            ScriptParams[i] = command.handleOutputs & (1 << i) ? -1 : 0;
        }
        pScript->StoreParameters(command.outputs);
    }
    if (command.isCondition)
    {
        pScript->UpdateCompareFlag(false);
    }
}

template <typename Pool>
static void FreeDeadSlots(Pool* pPool, const char* what)
{
    static constexpr uintptr_t VTABLE_CPLACEABLE = 0x863C40;  // the last destructor leaves it, no real entity has it

    if (!pPool || !pPool->m_pObjects)
    {
        return;
    }
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        if (pPool->IsFreeSlotAtIndex(i) || *reinterpret_cast<uintptr_t*>(&pPool->m_pObjects[i]) != VTABLE_CPLACEABLE)
        {
            continue;
        }
        pPool->SetFreeAt(i, true);
        if (i < pPool->m_nFirstFree)
        {
            pPool->m_nFirstFree = i;
        }
        CModLog::Write("Habia un %s borrado a medias, lo termine de borrar para que no se cierre el juego", what);
    }
}

void CScriptGuard::FreeDeadEntities()
{
    static_assert(sizeof(*CPools::ms_pPedPool->m_pObjects) == 0x7C4, "the size of a slot in the ped pool");
    static_assert(sizeof(*CPools::ms_pObjectPool->m_pObjects) == 0x19C, "the size of a slot in the object pool");

    FreeDeadSlots(CPools::ms_pPedPool, "personaje");
    FreeDeadSlots(CPools::ms_pVehiclePool, "vehiculo");
    FreeDeadSlots(CPools::ms_pObjectPool, "objeto");
}

static void Report(const char* who, int id)
{
    CModLog::Note("%s le hablo a algo que ya no existe (%04X), salteado", who, id);
    if (nReports < MAX_REPORTS)
    {
        nReports++;
        CModLog::Write("%s le hablo a un personaje, auto u objeto que ya no existe (%04X). Lo salteo para que no se cierre el juego",
            who, id);
    }
}

static unsigned char RunCommand(CRunningScript* pScript, int opcode)
{ return CRunningScript::CommandHandlerTable[opcode / 100](pScript, static_cast<unsigned short>(opcode)); }

// It isn't in its code anymore, there is no way back
static unsigned char TerminateLostScript(CRunningScript* pScript, int opcode)
{
    CModLog::Write("La mision %.8s se perdio (%04X en %p, empieza en %p). La corto para que no se cierre el juego", pScript->m_szName,
        opcode, pScript->m_pCurrentIP, pScript->m_pBaseIP);

    if (pScript->m_bIsMission)
    {
        memset(&CTheScripts::ScriptSpace[CTheScripts::OnAMissionFlag], 0, sizeof(uint32_t));
        RunCommand(pScript, COMMAND_MISSION_HAS_FINISHED);
    }
    return RunCommand(pScript, COMMAND_TERMINATE_THIS_SCRIPT);
}

unsigned char CScriptGuard::Run(CRunningScript* pScript, CommandHandler handler, int opcode, bool& isSkipped)
{
    isSkipped = false;
    if (opcode > LAST_COMMAND)
    {
        isSkipped = true;
        return TerminateLostScript(pScript, opcode);
    }

    const SScriptCommand* pCommand = FindCommand(opcode);
    if (!pCommand)
    {
        return handler(pScript, static_cast<unsigned short>(opcode));
    }

    unsigned char* pCode = pScript->m_pCurrentIP;
    __try
    {
        return handler(pScript, static_cast<unsigned short>(opcode));
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        isSkipped = true;
    }

    char name[32];
    std::snprintf(name, sizeof(name), "La mision %.8s", pScript->m_szName);
    Report(name, opcode);
    StoreNothing(pScript, *pCommand, pCode);
    return 0;
}

void CScriptGuard::RunFromNetwork(CRunningScript* pScript, int opcode)
{
    __try
    {
        if (opcode < CCustomCommandMgr::MIN_CUSTOM_COMMAND)
        {
            RunCommand(pScript, opcode);
        }
        else
        {
            CCustomCommandMgr::ProcessCommand(opcode, pScript);
        }
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        Report("La mision del anfitrion", opcode);
    }
}

// They read all their parameters first, so the script can go on. Most of them are for another player, who may have just left
void CScriptGuard::RunCustom(CRunningScript* pScript, int opcode)
{
    __try
    {
        CCustomCommandMgr::ProcessCommand(opcode, pScript);
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        char name[32];
        std::snprintf(name, sizeof(name), "La mision %.8s", pScript->m_szName);
        Report(name, opcode);
    }
}

void CScriptGuard::ProcessPacket(Packet* pPacket)
{
    int type = static_cast<int>(pPacket->GetType());
    auto playerInFocus = CWorld::PlayerInFocus;
    __try
    {
        GetPacketHandler().ProcessPacket(pPacket);
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        CWorld::PlayerInFocus = playerInFocus;
        Report("Un mensaje de otro jugador", type);
        FreeDeadEntities();  // it may have been in the constructor of an entity
    }
}

bool CScriptGuard::Try(void (*pFunction)())
{
    __try
    {
        pFunction();
        return true;
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        CWorld::PlayerInFocus = 0;
        return false;
    }
}

void CScriptGuard::Draw(const char* name, void (*pDraw)())
{
    __try
    {
        pDraw();
    }
    __except (FilterNullPointer(GetExceptionInformation()->ExceptionRecord))
    {
        CWorld::PlayerInFocus = 0;
        if (nReports < MAX_REPORTS)
        {
            nReports++;
            CModLog::Write("No se pudo dibujar: %s. Lo salteo para que no se cierre el juego", name);
        }
    }
}

// CPool::GetRef of the peds and the vehicles, they don't expect a null pointer. The game asks for the passenger of an empty seat
static int GetPoolRef(const uintptr_t* pPool, uintptr_t entity, uintptr_t slotSize)
{
    if (!entity)
    {
        return -1;
    }
    int index = static_cast<int>((entity - pPool[0]) / slotSize);
    return (index << 8) + reinterpret_cast<const uint8_t*>(pPool[1])[index];
}

static int __fastcall CPedPool__GetRef_Hook(const uintptr_t* pPool, SKIP_EDX, uintptr_t ped)
{ return GetPoolRef(pPool, ped, 0x7C4); }

static int __fastcall CVehiclePool__GetRef_Hook(const uintptr_t* pPool, SKIP_EDX, uintptr_t vehicle)
{ return GetPoolRef(pPool, vehicle, 0xA18); }

// Fx_c::DestroyEntityFx. When another game is loaded all the effects are deleted, but the list of the ones which belong to an
// entity is left with the old pointers (it is an error of the original game)
static void __fastcall FxSystem__Kill_Hook(FxSystem_c* This, SKIP_EDX)
{
    for (FxSystem_c* pSystem = g_fxMan.m_fxSystemList.GetHead(); pSystem; pSystem = g_fxMan.m_fxSystemList.GetNext(pSystem))
    {
        if (pSystem == This)
        {
            This->Kill();
            return;
        }
    }
}

void CScriptGuard::Init()
{
    patch::RedirectJump(0x4442D0, CPedPool__GetRef_Hook);
    patch::RedirectJump(0x424160, CVehiclePool__GetRef_Hook);
    patch::RedirectCall(0x4A12A4, FxSystem__Kill_Hook);
}
