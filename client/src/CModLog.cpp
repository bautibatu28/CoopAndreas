#include "stdafx.h"
#include "CModLog.h"
#include "CChaosSync.h"

static constexpr const char* FILE_NAME = "CoopAndreas_log.txt";
static constexpr const char* CLOSED_TEXT = "Juego cerrado normalmente";
static constexpr long MAX_SIZE = 512 * 1024;

struct SNote
{
    uint32_t at;
    char text[96];
};
static constexpr int MAX_NOTES = 24;
static SNote aNotes[MAX_NOTES];
static unsigned int nNotes = 0;  // all of them, the old ones are overwritten

void CModLog::Note(const char* format, ...)
{
    SNote& note = aNotes[nNotes++ % MAX_NOTES];
    note.at = GetTickCount();
    va_list args;
    va_start(args, format);
    std::vsnprintf(note.text, sizeof(note.text), format, args);
    va_end(args);
}

int CModLog::GetNotes(char* buffer, size_t size)
{
    size_t length = 0;
    buffer[0] = '\0';
    unsigned int first = nNotes > MAX_NOTES ? nNotes - MAX_NOTES : 0;
    for (unsigned int i = first; i < nNotes; i++)
    {
        const SNote& note = aNotes[i % MAX_NOTES];
        uint32_t ago = GetTickCount() - note.at;
        int written = std::snprintf(buffer + length, size - length, "   hace %u.%u s: %s\r\n", ago / 1000, ago % 1000 / 100, note.text);
        if (written < 0 || length + written >= size)
        {
            break;
        }
        length += written;
    }
    return static_cast<int>(nNotes - first);
}

const std::string& CModLog::GetGameDir()
{
    static const std::string directory = []() -> std::string
    {
        char path[MAX_PATH]{};
        GetModuleFileNameA(nullptr, path, MAX_PATH - 1);
        char* slash = strrchr(path, '\\');
        if (!slash)
        {
            return "";
        }
        slash[1] = '\0';
        return path;
    }();
    return directory;
}

// An error which repeats in each frame would fill the disk and make the game slow
static bool IsTooMuch()
{
    static constexpr uint32_t PERIOD_MS = 60000;
    static constexpr int MAX_LINES = 240;
    static uint32_t startedAt = 0;
    static int count = 0;

    uint32_t now = GetTickCount();
    if (now - startedAt > PERIOD_MS)
    {
        startedAt = now;
        count = 0;
    }
    return ++count > MAX_LINES;
}

void CModLog::Write(const char* format, ...)
{
    if (IsTooMuch())
    {
        return;
    }
    char text[1024];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    FILE* file = fopen((GetGameDir() + FILE_NAME).c_str(), "a");
    if (!file)
    {
        return;
    }
    SYSTEMTIME time;
    GetLocalTime(&time);
    fprintf(file, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n", time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute,
        time.wSecond, text);
    fclose(file);
}

void CModLog::Init()
{
    std::string path = GetGameDir() + FILE_NAME;
    long size = 0;
    char end[256]{};
    if (FILE* file = fopen(path.c_str(), "rb"))
    {
        fseek(file, 0, SEEK_END);
        size = ftell(file);
        fseek(file, -std::min<long>(size, sizeof(end) - 1), SEEK_END);
        fread(end, 1, sizeof(end) - 1, file);
        fclose(file);
    }

    if (size > MAX_SIZE)
    {
        remove(path.c_str());
    }

    ms_bWasClosedBadly = size > 0 && strstr(end, CLOSED_TEXT) == nullptr;
    if (ms_bWasClosedBadly)
    {
        Write("OJO: la vez anterior el juego no se cerro bien (se cerro por un error, se trabo o lo cerraron a la fuerza)");
    }

    Write("---- Juego abierto. Mod %s, compilado %s %s. Randomizer: %s", COOPANDREAS_VERSION, __DATE__, __TIME__,
        CChaosSync::IsRainbomizerLoaded() ? "si" : "no");
}

void CModLog::HandleShutdown()
{
    ms_bIsClosing = true;
    Write(CLOSED_TEXT);
}

template <typename Pool>
static bool IsFull(Pool* pPool, const char* name, char* buffer, size_t size)
{
    if (!pPool || pPool->m_nSize <= 0 || pPool->GetNoOfUsedSpaces() < pPool->m_nSize)
    {
        return false;
    }
    std::snprintf(buffer, size, "se lleno el cupo de %s (%d de %d)", name, pPool->GetNoOfUsedSpaces(), pPool->m_nSize);
    return true;
}

void CModLog::ExplainCrash(char* buffer, size_t size, const char* moduleName)
{
    if (IsFull(CPools::ms_pColModelPool, "modelos con colision", buffer, size) ||
        IsFull(CVehicleModelInfo::CVehicleStructure::m_pInfoPool, "tipos de vehiculos", buffer, size) ||
        IsFull(CPools::ms_pVehiclePool, "vehiculos", buffer, size) ||
        IsFull(CPools::ms_pPedPool, "peatones", buffer, size) ||
        IsFull(CPools::ms_pObjectPool, "objetos", buffer, size) ||
        IsFull(CPools::ms_pBuildingPool, "edificios", buffer, size) ||
        IsFull(CPools::ms_pTaskPool, "tareas", buffer, size) ||
        IsFull(CPools::ms_pPtrNodeSingleLinkPool, "nodos simples", buffer, size) ||
        IsFull(CPools::ms_pPtrNodeDoubleLinkPool, "nodos dobles", buffer, size))
    {
        return;
    }

    // while it is still starting
    if (!CTheScripts::pActiveScripts)
    {
        char path[MAX_PATH + 32];
        std::snprintf(path, sizeof(path), "%stext\\american.gxt", GetGameDir().c_str());
        if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES)
        {
            std::snprintf(buffer, size,
                "puede ser que falte text\\american.gxt: copia spanish.gxt y ponele american.gxt a la copia");
            return;
        }
    }

    const char* place = "Windows o el driver de video";
    if (_stricmp(moduleName, "CoopAndreasSA.dll") == 0)
    {
        place = "el mod";
    }
    else if (_stricmp(moduleName, "SA.Rainbomizer.asi") == 0)
    {
        place = "el randomizer";
    }
    else if (_stricmp(moduleName, "skygfx.asi") == 0)
    {
        place = "SkyGfx (los graficos)";
    }
    else if (_stricmp(moduleName, "gta_sa.exe") == 0)
    {
        place = "el juego";
    }
    std::snprintf(buffer, size, "el error salto en %s (%s)", place, moduleName);
}
