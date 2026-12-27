#include "eScriptCommands.h"
#include "network/packets/blips.h"
#include "network/packets/scripts.h"
#include "stdafx.h"
#include "CAutoCoop.h"
#include "CModLog.h"
#include <CEntryExitManager.h>
#include <CNetworkCheckpoint.h>
#include <Commands/Commands/CCommandTeleportPlayersToHostSafely.h>
#include <algorithm>

// CPRACE, DSKOOL and DESERT5 aren't here, they are races and schools which can be started at any time
static constexpr const char* aAutoScripts[] = {"SWEET6", "SWEET7", "CRASH4", "CRASH1", "DRUGS3", "GUNS1", "RYDER3", "RYDER2",
    "SMOKE3", "DRUGS1", "MUSIC1", "MUSIC2", "MUSIC3", "MUSIC5", "CESAR1", "DRUGS4", "LA1FIN2", "BCRASH1", "CATALIN", "CAT1",
    "CAT2", "CAT3", "CAT4", "CATCUT", "TRUTH1", "TRUTH2", "BCESAR4", "GARAG1", "DECON", "SCRASH3", "SCRASH2", "WUZI1", "FARLIE4",
    "DRIV6", "WUZI2", "WUZI5", "SYN1", "SYN2", "SYN3", "SYND4", "SYN6", "SYN7", "SYN5", "DRIV2", "DRIV3", "STEAL1", "STEAL2",
    "STEAL4", "STEAL5", "ZERO1", "ZERO2", "ZERO4", "TORENO1", "TORENO2", "DES3", "DESERT4", "DESERT6", "DESERT9", "MAF4", "DES10",
    "CASINO1", "CASINO2", "CASINO3", "CASINO7", "CASINO4", "CASINO5", "CASINO6", "CASINO9", "CASIN10", "VCRASH1", "VCR2", "DOC2",
    "HEIST1", "HEIST3", "HEIST2", "HEIST4", "HEIST5", "HEIST9", "MANSIO1", "MANSIO2", "MANSIO3", "MANSON5", "GROVE1", "GROVE2",
    "RIOT1", "RIOT2", "FINALEA", "FINALEB", "FINALEC"};

// they ask whether a mission can be started before the player is in the marker
static constexpr const char* aEarlyAskingScripts[] = {"CAT", "TRU", "CASINO", "VCRASH", "MANSION", "GROVE"};

static constexpr float TELEPORT_MIN_DISTANCE = 30.0f;
static constexpr uint32_t TELEPORT_DELAY_MS = 500;  // the script may move the player several times
static constexpr uint32_t TELEPORT_TIMEOUT_MS = 60000;
static constexpr uint32_t CHECKPOINT_LOST_MS = 1000;
static constexpr uint32_t CHECKPOINT_CHANGE_MS = 300;
static constexpr uint32_t CHECKPOINT_RESEND_MS = 3000;
static constexpr uint32_t REPEAT_MS = 400;
static constexpr uint32_t WRONG_AREA_MS = 3000;
static constexpr int VISIBLE_EVERYWHERE = 13;

static constexpr float SAME_ROOM_DISTANCE = 12.0f;
static constexpr uint32_t STRAY_MS = 5000;

static CVector positionBefore;
static int nAreaBefore = 0;
static bool bPositionKnown = false;
static uint32_t nTeleportAskedAt = 0;  // 0 if there is nothing to do
static bool bInteriorChanged = false;  // through a door of the mission, the place may be the same one

static struct
{
    CVector position;
    CVector radius;
    uint32_t seenAt = 0;
    uint32_t sentAt = 0;
    bool isShown = false;
} checkpoint;

static std::vector<int> aRequestedModels;

template <size_t N>
static bool IsNameInList(const char (&name)[8], const char* const (&list)[N])
{ return std::any_of(std::begin(list), std::end(list), [&](const char* item) { return _strnicmp(name, item, 8) == 0; }); }

static CVector GetHostPosition(CPlayerPed* pPed)
{ return pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle ? pPed->m_pVehicle->GetPosition() : pPed->GetPosition(); }

void CAutoCoop::Toggle()
{
    if (!CLocalPlayer::m_bIsHost)
    {
        CChat::AddMessage("{63c7e8}[Mision] {ffffff}Eso lo cambia el anfitrion");
        return;
    }
    ms_bEnabled = !ms_bEnabled;
    CChat::AddMessage("{63c7e8}[Mision] {ffffff}Modo automatico %s, vale desde la proxima mision",
        ms_bEnabled ? "prendido" : "apagado");
    CModLog::Write("Modo automatico de misiones: %s", ms_bEnabled ? "prendido" : "apagado");
}

bool CAutoCoop::IsAutoScript(const CRunningScript* pScript)
{
    if (!pScript || !pScript->m_bIsMission)
    {
        return false;
    }

    // It is asked for each command of each script. A mission has another name until it sets its own one, so the result is always
    // calculated again for a new mission
    static uint64_t lastName = 0;
    static bool lastResult = false;
    uint64_t name;
    static_assert(sizeof(name) == sizeof(pScript->m_szName));
    memcpy(&name, pScript->m_szName, sizeof(name));
    if (name != lastName)
    {
        lastName = name;
        lastResult = ms_bEnabled && IsNameInList(pScript->m_szName, aAutoScripts);
        if (lastResult && CLocalPlayer::m_bIsHost)
        {
            CModLog::Write("Mision %.8s: sin adaptar, uso el modo automatico", pScript->m_szName);
        }
    }
    return lastResult;
}

bool CAutoCoop::IsAutoMissionRunning()
{
    for (CRunningScript* pScript = CTheScripts::pActiveScripts; pScript; pScript = pScript->m_pNext)
    {
        if (pScript->m_bIsMission)
        {
            return IsAutoScript(pScript);
        }
    }
    return false;
}

bool CAutoCoop::IsAutoOnlyCommand(int opcode)
{
    switch (opcode)
    {
        case COMMAND_PRINT:
        case COMMAND_PRINT_NOW:
        case COMMAND_PRINT_WITH_NUMBER:
        case COMMAND_PRINT_WITH_NUMBER_NOW:
        case COMMAND_PRINT_WITH_2_NUMBERS_NOW:
        case COMMAND_PRINT_HELP_FOREVER:
        case COMMAND_CLEAR_HELP:
        case COMMAND_CLEAR_THIS_PRINT:
        case COMMAND_CLEAR_THIS_BIG_PRINT:
        case COMMAND_CLEAR_SMALL_PRINTS:
        case COMMAND_SET_FADING_COLOUR:
        case COMMAND_POINT_CAMERA_AT_CAR:
        case COMMAND_POINT_CAMERA_AT_CHAR:
        case COMMAND_RESTORE_CAMERA:
        case COMMAND_ATTACH_CAMERA_TO_VEHICLE:
        case COMMAND_ATTACH_CAMERA_TO_CHAR:
        case COMMAND_SET_CAMERA_IN_FRONT_OF_PLAYER:
        case COMMAND_CAMERA_SET_LERP_FOV:
        case COMMAND_CAMERA_PERSIST_FOV:
        case COMMAND_DISPLAY_RADAR:
        case COMMAND_DISPLAY_HUD:
        case COMMAND_PLAY_MISSION_PASSED_TUNE:
        case COMMAND_MARK_MODEL_AS_NO_LONGER_NEEDED:
        case COMMAND_SET_VEHICLE_AREA_VISIBLE:
            return true;
        default:
            return false;
    }
}

bool CAutoCoop::IsRepeated(int opcode, const std::vector<uint8_t>& data)
{
    switch (opcode)
    {
        case COMMAND_PRINT:
        case COMMAND_PRINT_NOW:
        case COMMAND_PRINT_WITH_NUMBER:
        case COMMAND_PRINT_WITH_NUMBER_NOW:
        case COMMAND_PRINT_WITH_2_NUMBERS_NOW:
        case COMMAND_PRINT_HELP:
        case COMMAND_PRINT_HELP_FOREVER:
        case COMMAND_CLEAR_HELP:
        case COMMAND_CLEAR_PRINTS:
        case COMMAND_CLEAR_THIS_PRINT:
        case COMMAND_CLEAR_SMALL_PRINTS:
        case COMMAND_SET_PLAYER_CONTROL:
        case COMMAND_SWITCH_WIDESCREEN:
        case COMMAND_SET_CAR_DENSITY_MULTIPLIER:
        case COMMAND_SET_PED_DENSITY_MULTIPLIER:
            break;
        default:
            return false;
    }

    struct SLast
    {
        std::vector<uint8_t> data;
        uint32_t sentAt = 0;
    };
    static std::unordered_map<int, SLast> aLast;

    SLast& last = aLast[opcode];
    uint32_t now = GetTickCount();
    if (last.sentAt != 0 && now - last.sentAt < REPEAT_MS && last.data == data)
    {
        return true;
    }
    last.data = data;
    last.sentAt = now;
    return false;
}

void CAutoCoop::BeforeCommand(const CRunningScript* pScript)
{
    bPositionKnown = false;
    if (!CLocalPlayer::m_bIsHost || CNetworkPlayerManager::m_pPlayers.empty() || !IsAutoScript(pScript))
    {
        return;
    }
    if (CPlayerPed* pPlayerPed = FindPlayerPed(0))
    {
        positionBefore = GetHostPosition(pPlayerPed);
        nAreaBefore = pPlayerPed->m_nAreaCode;
        bPositionKnown = true;
    }
}

// LOCATE_... with a marker on the ground, the other players don't see it
static void ShowCheckpoint(const CVector& position, const CVector& radius)
{
    uint32_t now = GetTickCount();
    bool isSame = checkpoint.isShown && (checkpoint.position - position).Magnitude() < 0.1f;
    if (!isSame && checkpoint.isShown && now - checkpoint.seenAt < CHECKPOINT_CHANGE_MS)
    {
        return;  // there are several at once, stay with the first one
    }

    checkpoint.seenAt = now;
    if (isSame && now - checkpoint.sentAt < CHECKPOINT_RESEND_MS)
    {
        return;
    }
    checkpoint.position = position;
    checkpoint.radius = radius;
    checkpoint.isShown = true;
    checkpoint.sentAt = now;

    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        Packets::Blips::UpdateCheckpoint packet{};
        packet.forWhoPlayerId = pNetworkPlayer->m_playerId;
        packet.position = position;
        packet.radius = radius;
        GetPacketFactory().Send(packet);
    }
}

static void HideCheckpoint()
{
    checkpoint.isShown = false;
    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        Packets::Blips::RemoveCheckpoint packet{};
        packet.forWhoPlayerId = pNetworkPlayer->m_playerId;
        GetPacketFactory().Send(packet);
    }
}

static void CheckLocate(int opcode)
{
    // {char or car} {x} {y} {z} {xRadius} {yRadius} {zRadius} {drawSphere}
    bool isChar = opcode >= COMMAND_LOCATE_CHAR_ANY_MEANS_3D && opcode <= COMMAND_LOCATE_STOPPED_CHAR_IN_CAR_3D;
    bool isCar = opcode == COMMAND_LOCATE_CAR_3D || opcode == COMMAND_LOCATE_STOPPED_CAR_3D;
    if ((!isChar && !isCar) || !ScriptParams[7])
    {
        return;
    }
    if (isChar && CPools::GetPed(ScriptParams[0]) != FindPlayerPed(0))
    {
        return;
    }
    ShowCheckpoint(*reinterpret_cast<CVector*>(&ScriptParams[1]), *reinterpret_cast<CVector*>(&ScriptParams[4]));
}

void CAutoCoop::AfterCommand(CRunningScript* pScript, int opcode)
{
    if (opcode == COMMAND_LOCATE_CHAR_ON_FOOT_3D && !pScript->m_bIsMission && CNetwork::m_bAuthenticated &&
        pScript->m_bCondResult && !pScript->m_bNotFlag && pScript->m_nLogicalOp == 0 &&
        IsNameInList(pScript->m_szName, aEarlyAskingScripts))
    {
        CPlayerPed* pPlayerPed = FindPlayerPed(0);
        if (pPlayerPed && !CanStartMission(pPlayerPed))
        {
            pScript->m_bCondResult = false;
        }
        return;
    }

    if (!bPositionKnown || !IsAutoScript(pScript))
    {
        return;
    }
    CheckLocate(opcode);

    CPlayerPed* pPlayerPed = FindPlayerPed(0);
    if (!pPlayerPed)
    {
        return;
    }
    if (pPlayerPed->m_nAreaCode != nAreaBefore)
    {
        // some of them are only a step away: the building of the russians is in its real place, in the middle of the city
        nTeleportAskedAt = std::max<uint32_t>(GetTickCount(), 1);
        bInteriorChanged = true;
        CModLog::Write("Mision %.8s: el anfitrion paso del interior %d al %d", pScript->m_szName, nAreaBefore, pPlayerPed->m_nAreaCode);
    }
    else if ((GetHostPosition(pPlayerPed) - positionBefore).Magnitude() > TELEPORT_MIN_DISTANCE)
    {
        nTeleportAskedAt = std::max<uint32_t>(GetTickCount(), 1);
        CModLog::Note("la mision %.8s llevo al anfitrion a otro lugar", pScript->m_szName);
    }
}

bool CAutoCoop::CanStartMission(CPlayerPed* pPlayerPed)
{
    static constexpr float MAX_DISTANCE = 15.0f;
    static constexpr uint32_t TIMEOUT_MS = 20000;  // somebody may be away from the keyboard
    static constexpr uint32_t MESSAGE_DELAY_MS = 7000;
    static constexpr uint32_t LEFT_MARKER_MS = 2000;
    static uint32_t startedWaitingAt = 0;
    static uint32_t lastAskedAt = 0;
    static uint32_t lastMessageAt = 0;

    uint32_t now = GetTickCount();
    if (now - lastAskedAt > LEFT_MARKER_MS)
    {
        startedWaitingAt = now;
        lastMessageAt = now - MESSAGE_DELAY_MS;
    }
    lastAskedAt = now;
    bool canWriteMessage = now - lastMessageAt >= MESSAGE_DELAY_MS;

    if (!CLocalPlayer::m_bIsHost)
    {
        if (canWriteMessage)
        {
            lastMessageAt = now;
            CChat::AddMessage("{63c7e8}[Mision] {ffffff}Las misiones de la historia las arranca el anfitrion");
        }
        return false;
    }

    std::string missing;
    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (!pPed || !pPed->IsAlive() || pPed->m_ePedState == PEDSTATE_ARRESTED ||
            (pPed->GetPosition() - pPlayerPed->GetPosition()).Magnitude() > MAX_DISTANCE)
        {
            missing += (missing.empty() ? "" : ", ") + pNetworkPlayer->GetName();
        }
    }

    uint32_t waited = now - startedWaitingAt;
    if (missing.empty() || waited >= TIMEOUT_MS)
    {
        return true;
    }
    if (canWriteMessage)
    {
        lastMessageAt = now;
        CChat::AddMessage("{63c7e8}[Mision] {ffffff}Falta que se acerque: %s. Si no, arranca igual en %u s", missing.c_str(),
            (TIMEOUT_MS - waited) / 1000);
    }
    return false;
}

// not while falling with a parachute, flying or swimming: the other ones would die there, and the mission would fail
bool CAutoCoop::IsSafePlace(CPlayerPed* pPlayerPed)
{
    static constexpr float MAX_HEIGHT = 4.0f;

    if (pPlayerPed->m_nPedFlags.bInVehicle && pPlayerPed->m_pVehicle)
    {
        CVehicle* pVehicle = pPlayerPed->m_pVehicle;
        eVehicleType type = CUtil::GetVehicleType(pVehicle);
        if (type == VEHICLE_BOAT || pVehicle->m_nPhysicalFlags.bTouchingWater)
        {
            return false;
        }
    }
    else if (pPlayerPed->m_nPhysicalFlags.bTouchingWater)
    {
        return false;
    }

    CVector position = GetHostPosition(pPlayerPed);
    bool isFound = false;
    float groundZ = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 1.0f, &isFound, nullptr);
    return isFound && position.z - groundZ < MAX_HEIGHT;
}

static void ProcessTeleport()
{
    if (nTeleportAskedAt == 0)
    {
        return;
    }

    uint32_t passed = GetTickCount() - nTeleportAskedAt;
    CPlayerPed* pPlayerPed = FindPlayerPed(0);
    if (passed > TELEPORT_TIMEOUT_MS || !CTheScripts::IsPlayerOnAMission() || !pPlayerPed || !pPlayerPed->IsAlive())
    {
        nTeleportAskedAt = 0;
        bInteriorChanged = false;
        return;
    }
    if (passed < TELEPORT_DELAY_MS || CCutsceneMgr::ms_running || !CAutoCoop::IsSafePlace(pPlayerPed))
    {
        return;
    }
    nTeleportAskedAt = 0;
    float minDistance = bInteriorChanged ? SAME_ROOM_DISTANCE : TELEPORT_MIN_DISTANCE;
    bInteriorChanged = false;

    CVector position = GetHostPosition(pPlayerPed);
    CVehicle* pHostVehicle = pPlayerPed->m_nPedFlags.bInVehicle ? pPlayerPed->m_pVehicle : nullptr;
    std::vector<CNetworkPlayer*> aPlayers;
    for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (!pPed || !pPed->IsAlive() || (pHostVehicle && pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle == pHostVehicle) ||
            (pPed->m_nAreaCode == pPlayerPed->m_nAreaCode && (pPed->GetPosition() - position).Magnitude() < minDistance))
        {
            continue;
        }
        aPlayers.push_back(pNetworkPlayer);
    }

    if (!aPlayers.empty())
    {
        CModLog::Write("Mision: llevo a %d jugadores con el anfitrion", static_cast<int>(aPlayers.size()));
        CCommandTeleportPlayersToHostSafely::Teleport(aPlayers, true);
    }
}

// The missions close the doors while they are inside, so somebody who has died or who came later can't get in by himself
static void ProcessStrays()
{
    static uint32_t strayedSince = 0;

    CPlayerPed* pPlayerPed = FindPlayerPed(0);
    bool isAnyoneOutside = false;
    if (pPlayerPed && pPlayerPed->IsAlive() && pPlayerPed->m_nAreaCode != 0 && pPlayerPed->m_nAreaCode != VISIBLE_EVERYWHERE &&
        CEntryExitManager::ms_bDisabled && !CCutsceneMgr::ms_running && !TheCamera.m_bWideScreenOn && nTeleportAskedAt == 0 &&
        CAutoCoop::IsAutoMissionRunning())
    {
        for (auto pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
        {
            CPlayerPed* pPed = pNetworkPlayer->m_pPed;
            isAnyoneOutside |= pPed && pPed->IsAlive() && pPed->m_nAreaCode != pPlayerPed->m_nAreaCode;
        }
    }

    uint32_t now = GetTickCount();
    if (!isAnyoneOutside)
    {
        strayedSince = 0;
    }
    else if (strayedSince == 0)
    {
        strayedSince = std::max<uint32_t>(now, 1);
    }
    else if (now - strayedSince > STRAY_MS)
    {
        strayedSince = 0;
        nTeleportAskedAt = std::max<uint32_t>(now, 1);
        bInteriorChanged = true;
    }
}

// The scripts change the visible interior for everybody, but the player may be in another one. The world around is empty then
static void FixVisibleArea()
{
    static uint32_t wrongSince = 0;

    CPlayerPed* pPlayerPed = FindPlayerPed(0);
    if (!pPlayerPed || CCutsceneMgr::ms_running || TheCamera.m_bWideScreenOn || CPad::GetPad(0)->DisablePlayerControls ||
        CGame::currArea == pPlayerPed->m_nAreaCode || CGame::currArea == VISIBLE_EVERYWHERE ||
        pPlayerPed->m_nAreaCode == VISIBLE_EVERYWHERE)
    {
        wrongSince = 0;
        return;
    }

    uint32_t now = GetTickCount();
    if (wrongSince == 0)
    {
        wrongSince = std::max<uint32_t>(now, 1);
    }
    else if (now - wrongSince > WRONG_AREA_MS)
    {
        wrongSince = 0;
        CModLog::Note("interior equivocado: se veia el %d y el jugador esta en el %d", CGame::currArea, pPlayerPed->m_nAreaCode);
        Command<Commands::SET_AREA_VISIBLE>(static_cast<int>(pPlayerPed->m_nAreaCode));
    }
}

void CAutoCoop::Process()
{
    if (!CLocalPlayer::m_bIsHost)
    {
        nTeleportAskedAt = 0;
        checkpoint.isShown = false;
        if (CTheScripts::IsPlayerOnAMission())
        {
            FixVisibleArea();
        }
        return;
    }

    if (checkpoint.isShown && GetTickCount() - checkpoint.seenAt > CHECKPOINT_LOST_MS)
    {
        HideCheckpoint();
    }
    ProcessStrays();
    ProcessTeleport();
}

void CAutoCoop::OnModelRequested(int model)
{
    if (model < 0)
    {
        model = CTheScripts::UsedObjectArray[-model].dwModelIndex;  // by the name
    }
    if (model >= 0 && model < 20000 && std::find(aRequestedModels.begin(), aRequestedModels.end(), model) == aRequestedModels.end())
    {
        aRequestedModels.push_back(model);
    }
}

// The script of the mission is only in the game of the host, and here it may have been cut in the middle of anything
void CAutoCoop::OnMissionFinished()
{
    // nobody released them, so they stayed in the memory until the game was closed
    for (int model : aRequestedModels)
    {
        CStreaming::SetMissionDoesntRequireModel(model);
    }
    aRequestedModels.clear();

    // it also makes the player vulnerable again, the scenes protect him
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    if (!TheCamera.m_bLookingAtPlayer)
    {
        Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    }
    Command<Commands::DISPLAY_RADAR>(true);
    Command<Commands::DISPLAY_HUD>(true);
    Command<Commands::CLEAR_HELP>();

    CPlayerPed* pPlayerPed = FindPlayerPed(0);
    if (pPlayerPed && CGame::currArea != pPlayerPed->m_nAreaCode && pPlayerPed->m_nAreaCode != VISIBLE_EVERYWHERE)
    {
        Command<Commands::SET_AREA_VISIBLE>(static_cast<int>(pPlayerPed->m_nAreaCode));
    }
}

// The mission is gone with the old host
void CAutoCoop::OnHostChanged()
{
    if (!CTheScripts::OnAMissionFlag || !CTheScripts::IsPlayerOnAMission())
    {
        return;
    }
    for (CRunningScript* pScript = CTheScripts::pActiveScripts; pScript; pScript = pScript->m_pNext)
    {
        if (pScript->m_bIsMission)
        {
            return;  // a mission of this player
        }
    }

    CModLog::Write("El anfitrion se fue en plena mision, la doy por terminada");
    memset(&CTheScripts::ScriptSpace[CTheScripts::OnAMissionFlag], 0, sizeof(uint32_t));
    CNetworkCheckpoint::Remove();
    TheCamera.SetWideScreenOff();
    CPad::GetPad(0)->DisablePlayerControls = 0;
    CDraw::FadeValue = 0;
    OnMissionFinished();
}
