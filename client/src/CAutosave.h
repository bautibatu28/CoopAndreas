#pragma once

// When a mission has been passed, the game of the host is saved by itself in the second slot
class CAutosave
{
public:
    static void AfterCommand(int opcode);  // of the scripts of this computer
    static void Process();
};
