#include "stdafx.h"
#include "CFreezeWatch.h"
#include "CModLog.h"
#include <Psapi.h>

static constexpr DWORD FROZEN_AFTER_MS = 12000;  // loading a save takes a few seconds too
static constexpr int SAMPLE_COUNT = 12;
static constexpr DWORD SAMPLE_INTERVAL_MS = 60;
static constexpr int STACK_DWORDS = 1024;
static constexpr int MAX_ADDRESSES = 70;

struct SSample
{
    CONTEXT context;
    uint32_t stack[STACK_DWORDS];
    SIZE_T stackBytes;
};

static SSample aSamples[SAMPLE_COUNT];

// Prints "module+offset" if it is an address of some code. Doesn't use the loader, the main thread may be holding it
static bool WriteCodeAddress(FILE* file, uint32_t address)
{
    MEMORY_BASIC_INFORMATION info{};
    if (address < 0x10000 || !VirtualQuery(reinterpret_cast<void*>(address), &info, sizeof(info)) ||
        info.State != MEM_COMMIT || info.Type != MEM_IMAGE)
    {
        return false;
    }
    constexpr DWORD EXECUTABLE =
        PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
    if ((info.Protect & EXECUTABLE) == 0)
    {
        return false;
    }

    uint32_t base = reinterpret_cast<uint32_t>(info.AllocationBase);
    if (base == 0x400000)
    {
        fprintf(file, " %08X", address);
        return true;
    }

    char path[MAX_PATH] = "?";
    GetMappedFileNameA(GetCurrentProcess(), info.AllocationBase, path, sizeof(path));
    const char* name = strrchr(path, '\\');
    fprintf(file, " %s+%X", name ? name + 1 : path, address - base);
    return true;
}

void CFreezeWatch::Report(DWORD frozenFor)
{
    // nothing here may allocate memory or lock anything while the main thread is suspended
    for (SSample& sample : aSamples)
    {
        sample.stackBytes = 0;
        sample.context = {};
        sample.context.ContextFlags = CONTEXT_FULL;
        if (SuspendThread(ms_hMainThread) != static_cast<DWORD>(-1))
        {
            if (GetThreadContext(ms_hMainThread, &sample.context))
            {
                SIZE_T size = sizeof(sample.stack);
                // it fails as a whole if the end of the stack is nearer
                while (size >= 64 && !ReadProcessMemory(GetCurrentProcess(),
                                         reinterpret_cast<void*>(sample.context.Esp), sample.stack, size,
                                         &sample.stackBytes))
                {
                    sample.stackBytes = 0;
                    size /= 2;
                }
            }
            ResumeThread(ms_hMainThread);
        }
        Sleep(SAMPLE_INTERVAL_MS);
    }

    CreateDirectoryA((CModLog::GetGameDir() + "CoopAndreas_crashes").c_str(), nullptr);
    SYSTEMTIME time;
    GetLocalTime(&time);
    char fileName[MAX_PATH + 64];
    sprintf_s(fileName, "%sCoopAndreas_crashes\\freeze_%04d-%02d-%02d_%02d-%02d-%02d.log",
        CModLog::GetGameDir().c_str(), time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    CModLog::Write("SE TRABO EL JUEGO: no responde hace %u segundos. El detalle queda en %s",
        static_cast<unsigned int>(frozenFor / 1000), fileName);
    FILE* file = fopen(fileName, "w");
    if (!file)
    {
        return;
    }

    fprintf(file, "CoopAndreas v%s %s %s, the game hasn't answered for %u ms\n", COOPANDREAS_VERSION, __DATE__, __TIME__,
        static_cast<unsigned int>(frozenFor));
    fprintf(file, "host %d, streaming memory %u of %u, requested models %d\n", CLocalPlayer::m_bIsHost,
        *reinterpret_cast<uint32_t*>(0x8E4CB4), *reinterpret_cast<uint32_t*>(0x8A5A80),
        *reinterpret_cast<int*>(0x8E4CB8));

    int pedModels = 0;
    for (int model = 0; model < 300; model++)
    {
        pedModels += CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED;
    }
    int vehicleModels = 0;
    for (int model = 400; model < 612; model++)
    {
        vehicleModels += CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED;
    }
    fprintf(file, "loaded models: %d peds, %d vehicles\n", pedModels, vehicleModels);

    for (int i = 0; i < SAMPLE_COUNT; i++)
    {
        const SSample& sample = aSamples[i];
        const CONTEXT& context = sample.context;
        fprintf(file, "\n#%d EIP", i);
        if (!WriteCodeAddress(file, context.Eip))
        {
            fprintf(file, " %08X", static_cast<unsigned int>(context.Eip));
        }
        fprintf(file, "\n  EAX %08X EBX %08X ECX %08X EDX %08X ESI %08X EDI %08X EBP %08X ESP %08X\n  stack:",
            static_cast<unsigned int>(context.Eax), static_cast<unsigned int>(context.Ebx),
            static_cast<unsigned int>(context.Ecx), static_cast<unsigned int>(context.Edx),
            static_cast<unsigned int>(context.Esi), static_cast<unsigned int>(context.Edi),
            static_cast<unsigned int>(context.Ebp), static_cast<unsigned int>(context.Esp));
        int written = 0;
        for (size_t j = 0; j < sample.stackBytes / sizeof(uint32_t) && written < MAX_ADDRESSES; j++)
        {
            written += WriteCodeAddress(file, sample.stack[j]);
        }
        fprintf(file, "\n");
        fflush(file);
    }
    fclose(file);
}

DWORD WINAPI CFreezeWatch::Watch(LPVOID)
{
    DWORD aliveAt = GetTickCount();
    bool isReported = false;

    while (IsWindow(ms_hWindow))
    {
        Sleep(1000);

        // answered only by the main thread, when it handles the messages of the window
        DWORD_PTR result = 0;
        if (SendMessageTimeoutW(ms_hWindow, WM_NULL, 0, 0, SMTO_NORMAL, 1000, &result))
        {
            aliveAt = GetTickCount();
            if (isReported)
            {
                CModLog::Write("El juego volvio a responder");
            }
            isReported = false;
        }
        else if (!isReported && GetTickCount() - aliveAt >= FROZEN_AFTER_MS)
        {
            isReported = true;
            Report(GetTickCount() - aliveAt);
        }
    }
    return 0;
}

void CFreezeWatch::Init(HWND window)
{
    if (ms_hMainThread)
    {
        return;
    }
    ms_hWindow = window;
    ms_hMainThread = OpenThread(
        THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
    if (!ms_hMainThread)
    {
        return;
    }
    if (HANDLE thread = CreateThread(nullptr, 0, Watch, nullptr, 0, nullptr))
    {
        CloseHandle(thread);
    }
}
