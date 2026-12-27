#pragma once

#include <string>

// CoopAndreas_log.txt in the folder of the game: what has happened, in plain words. The technical details of the crashes and
// freezes are in CoopAndreas_crashes
class CModLog
{
public:
    static void Init();
    static void Write(const char* format, ...);
    static void HandleShutdown();

    // Only kept in the memory, the last ones are written if the game crashes. It is to know what the players were doing
    static void Note(const char* format, ...);
    static int GetNotes(char* buffer, size_t size);

    // the current directory isn't always the one of the game
    static const std::string& GetGameDir();

    // the last time the game was closed by a crash, a freeze or by force
    static bool WasClosedBadly() { return ms_bWasClosedBadly; }

    static bool IsClosing() { return ms_bIsClosing; }

    // in the crash handler, so it allocates as little as possible
    static void ExplainCrash(char* buffer, size_t size, const char* moduleName);

private:
    static inline bool ms_bWasClosedBadly = false;
    static inline bool ms_bIsClosing = false;
};
