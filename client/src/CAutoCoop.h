#pragma once

// The missions of the story which nobody has adapted for several players yet. The scripts of the adapted ones send everything to
// the other players by themselves, here the same is done from the outside: the scenes, the camera, the goals, the markers and the
// places where the mission takes the players
class CAutoCoop
{
public:
    static inline bool ms_bEnabled = true;  // the host can turn it off with /auto

    static void Toggle();

    static bool IsAutoScript(const CRunningScript* pScript);
    static bool IsAutoMissionRunning();

    // the ones which the adapted missions send in their own way
    static bool IsAutoOnlyCommand(int opcode);

    // the scripts repeat some commands in each frame, it is enough to send them from time to time
    static bool IsRepeated(int opcode, const std::vector<uint8_t>& data);

    static void BeforeCommand(const CRunningScript* pScript);
    static void AfterCommand(CRunningScript* pScript, int opcode);

    // whether the host may launch a mission of the story now: everybody has to be near
    static bool CanStartMission(CPlayerPed* pPlayerPed);

    // the other players can be brought here without killing them
    static bool IsSafePlace(CPlayerPed* pPlayerPed);

    static void Process();

    // the other players
    static void OnModelRequested(int model);
    static void OnMissionFinished();
    static void OnHostChanged();
};
