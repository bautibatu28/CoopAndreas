#pragma once

#include <string>

// The game has got room for 300 sounds at the same time. If something fills it, almost nothing new is heard until the game is
// opened again. This looks at it, writes down what has happened and takes away the ones which are repeated
class CSoundWatch
{
public:
    static void InjectHooks();
    static void Process();
    static bool HandleChatMessage(const std::wstring& text);  // /sonido
};
