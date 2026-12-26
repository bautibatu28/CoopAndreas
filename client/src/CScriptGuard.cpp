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

unsigned char CScriptGuard::Run(CRunningScript* pScript, CommandHandler handler, int opcode, bool& isSkipped)
{
    isSkipped = false;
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
            CRunningScript::CommandHandlerTable[opcode / 100](pScript, static_cast<unsigned short>(opcode));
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
