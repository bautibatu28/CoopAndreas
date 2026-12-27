#pragma once

// The missions and the messages of the other players talk about pedestrians, vehicles and objects by their handles. In the
// original game they are always there, but here somebody else may have deleted them, or they may not have arrived yet, and the
// game doesn't check it: it reads from a null pointer and crashes. Skip only that command and go on
class CScriptGuard
{
public:
    using CommandHandler = unsigned char(__thiscall*)(CRunningScript* pScript, unsigned short command);

    static void Init();

    // returns the same as the handler. `isSkipped` if the command couldn't be done
    static unsigned char Run(CRunningScript* pScript, CommandHandler handler, int opcode, bool& isSkipped);
    static void RunFromNetwork(CRunningScript* pScript, int opcode);
    static void RunCustom(CRunningScript* pScript, int opcode);

    static void ProcessPacket(Packet* pPacket);
    static void Draw(const char* name, void (*pDraw)());

    // false - it has failed
    static bool Try(void (*pFunction)());

    // Gives back the places of the entities which were deleted only by half. The game takes them for real ones and crashes
    static void FreeDeadEntities();
};
