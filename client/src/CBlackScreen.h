#pragma once

#include <string>

// The screen may stay black because nobody makes it visible again: a saved game which has been loaded in the middle of something, or
// a script which was waiting for somebody else. This waits, writes down how everything was, and makes it visible
class CBlackScreen
{
public:
    static void HandleRestart();  // another game has been loaded
    static void Process();
    static bool HandleChatMessage(const std::wstring& text);  // /negro
};
