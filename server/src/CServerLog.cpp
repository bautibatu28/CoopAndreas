#include "stdafx.h"
#include "CServerLog.h"
#include <cstdarg>
#include <cstdio>
#include <ctime>

void CServerLog::Write(const char* format, ...)
{
    char text[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof(text), format, args);
    va_end(args);

    std::time_t now = std::time(nullptr);
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char time[32];
    std::strftime(time, sizeof(time), "%Y-%m-%d %H:%M:%S", &local);

    printf("[%s] %s\n", time + 11, text);
    fflush(stdout);

    if (FILE* file = fopen("server_log.txt", "a"))
    {
        fprintf(file, "[%s] %s\n", time, text);
        fclose(file);
    }
}
