#include "stdafx.h"
#include "CTeamPlay.h"
#include "CTeamBoxes.h"
#include "CTeamDance.h"
#include "CTeamRace.h"
#include "CTeamRide.h"
#include "CTeamUtil.h"
#include "CAreaSync.h"
#include "CAutoCoop.h"
#include "CEmoteSync.h"
#include "CIslands.h"
#include "CModLog.h"
#include <Commands/Commands/CCommandTeleportPlayersToHostSafely.h>

using namespace TeamShared;
using namespace TeamUtil;

static constexpr uint32_t SCENE_RESEND_MS = 1000;
static constexpr uint32_t SCENE_LOST_MS = 4000;
static constexpr uint32_t BLACK_MS = 1500;           // the doors make the screen black too, but only for a moment
static constexpr uint32_t BLACK_IN_CUTSCENE_MS = 9000;
static constexpr int BLACK_VALUE = 250;

static constexpr float FALLING_SPEED = -0.18f;       // about 9 m/s
static constexpr float MIN_JUMP_HEIGHT = 45.0f;
static constexpr float OPEN_HEIGHT = 110.0f;
static constexpr float TOGETHER_DISTANCE = 45.0f;
static constexpr uint32_t FALLING_MS = 500;
static constexpr uint32_t LANDED_MS = 2500;
static constexpr uint32_t MAX_JUMP_MS = 180000;
static constexpr int PARACHUTE_SLOT = 11;
static constexpr int PARACHUTE_FALLING = 1;

static bool HasParachute(CPlayerPed* pPed)
{ return pPed->m_aWeapons[PARACHUTE_SLOT].m_eWeaponType == WEAPON_PARACHUTE; }

static float GetHeight(CPlayerPed* pPed)
{
    CVector position = pPed->GetPosition();
    bool isFound = false;
    float ground = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z, &isFound, nullptr);
    float water = 0.0f;
    // over the sea there is no ground, or it is far below
    if (CWaterLevel::GetWaterLevelNoWaves(position.x, position.y, position.z, &water, nullptr, nullptr))
    {
        ground = isFound ? std::max(ground, water) : water;
        isFound = true;
    }
    return position.z - (isFound ? ground : 0.0f);
}

static bool IsInTheAir(CPlayerPed* pPed)
{
    return IsUsable(pPed) && !IsInVehicle(pPed) && !pPed->m_pAttachedTo && !pPed->m_nPedFlags.bIsStanding &&
           !CUtil::IsPedHasJetpack(pPed) && !pPed->m_pIntelligence->GetTaskSwim();
}

static bool IsScreenBlack()
{ return CDraw::FadeValue >= BLACK_VALUE && !(TheCamera.m_bFading && TheCamera.m_nFadeInOutFlag == 1); }

// The host

void CTeamPlay::BringEverybody(float minDistance)
{
    CPlayerPed* pHost = FindPlayerPed(0);
    if (!CLocalPlayer::m_bIsHost || !IsUsable(pHost) || IsFallingWithParachute(pHost))
    {
        return;
    }
    CVector position = pHost->GetPosition();
    std::vector<CNetworkPlayer*> aPlayers;
    for (CNetworkPlayer* pNetworkPlayer : GetUsablePlayers())
    {
        if ((pNetworkPlayer->m_pPed->GetPosition() - position).Magnitude() > minDistance ||
            pNetworkPlayer->m_pPed->m_nAreaCode != pHost->m_nAreaCode)
        {
            aPlayers.push_back(pNetworkPlayer);
        }
    }
    if (aPlayers.empty())
    {
        return;
    }
    CModLog::Note("llevo a %d jugadores con el anfitrion", static_cast<int>(aPlayers.size()));
    if (CAutoCoop::IsSafePlace(pHost))
    {
        CCommandTeleportPlayersToHostSafely::Teleport(aPlayers, true);
        return;
    }

    // in the water or in the air: next to him, there is no ground to look for
    int index = 0;
    for (CNetworkPlayer* pNetworkPlayer : aPlayers)
    {
        float angle = 1.2f * index++;
        Packets::Scripts::TeleportPlayerScripted packet{};
        packet.playerid = pNetworkPlayer->m_playerId;
        packet.pos = position + CVector(cosf(angle) * 2.0f, sinf(angle) * 2.0f, 0.3f);
        packet.heading = pHost->m_fCurrentRotation;
        packet.bSetArea = true;
        packet.areaId = pHost->m_nAreaCode;
        CAreaSync::WriteDoor(packet);
        GetPacketFactory().Send(packet);
    }
}

bool CTeamPlay::IsFallingWithParachute(CPlayerPed* pPed)
{ return IsInTheAir(pPed) && HasParachute(pPed) && pPed->m_vecMoveSpeed.z < FALLING_SPEED && GetHeight(pPed) > MIN_JUMP_HEIGHT; }

void CTeamPlay::ProcessHost()
{
    uint32_t now = GetTickCount();
    bool isBlack = IsScreenBlack() || (TheCamera.m_bFading && TheCamera.m_nFadeInOutFlag == 0);
    if (isBlack != ms_bSentBlack || now - ms_nSceneSentAt >= SCENE_RESEND_MS)
    {
        ms_bSentBlack = isBlack;
        ms_nSceneSentAt = now;
        Packets::Team::Scene packet{};
        packet.isBlack = isBlack;
        GetPacketFactory().Send(packet);
    }

    // the host jumps with a parachute, the others can't get there in another way
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!CAutoCoop::IsAutoMissionRunning() || !IsFallingWithParachute(pPed))
    {
        ms_nFallingSince = 0;
        if (pPed && pPed->m_nPedFlags.bIsStanding)
        {
            ms_bDropped = false;
        }
        return;
    }
    if (ms_nFallingSince == 0)
    {
        ms_nFallingSince = std::max<uint32_t>(now, 1);
    }
    if (ms_bDropped || now - ms_nFallingSince < FALLING_MS)
    {
        return;
    }
    ms_bDropped = true;

    CVector position = pPed->GetPosition();
    int index = 0;
    for (CNetworkPlayer* pNetworkPlayer : GetUsablePlayers())
    {
        if ((pNetworkPlayer->m_pPed->GetPosition() - position).Magnitude() < TOGETHER_DISTANCE)
        {
            continue;
        }
        float angle = 2.1f * index;
        Packets::Team::Action packet{};
        packet.action = ACTION_AIR_DROP;
        packet.target = pNetworkPlayer->m_playerId;
        packet.position = position + CVector(cosf(angle) * 5.0f, sinf(angle) * 5.0f, 4.0f + 2.0f * index);
        GetPacketFactory().Send(packet);
        index++;
    }
    if (index > 0)
    {
        CModLog::Write("El anfitrion salto en paracaidas, los %d que faltaban saltan con el", index);
    }
}

void CTeamPlay::BeforeCommand(CRunningScript* pScript)
{
    ms_bCondition = pScript->m_bCondResult;
    ms_nLogicalOp = pScript->m_nLogicalOp;
}

// The answer of a command goes together with the ones of the other commands of the same IF, so it is calculated again
void CTeamPlay::ChangeAnswer(CRunningScript* pScript, bool isTrue, bool condition, uint16_t logicalOp)
{
    bool answer = isTrue != pScript->m_bNotFlag;
    if (logicalOp >= 1 && logicalOp <= 8)
    {
        answer = condition && answer;
    }
    else if (logicalOp >= 21 && logicalOp <= 28)
    {
        answer = condition || answer;
    }
    pScript->m_bCondResult = answer;
}

void CTeamPlay::AfterCommand(CRunningScript* pScript, int opcode)
{
    if (!CLocalPlayer::m_bIsHost || !CNetwork::m_bAuthenticated || CNetworkPlayerManager::m_pPlayers.empty())
    {
        return;
    }

    switch (opcode)
    {
        case COMMAND_WAIT:
            if (CAutoCoop::IsAutoScript(pScript) && IsKnownMainScript())
            {
                CTeamBoxes::ProcessMission(pScript);
            }
            return;

        case COMMAND_LOCATE_CHAR_IN_CAR_3D:
        {
            // what the game has answered matters only if there is a race, and there the command is always alone in its IF
            bool answer = pScript->m_bCondResult != pScript->m_bNotFlag;
            if (ms_nLogicalOp == 0 && CTeamRace::IsCheckpointTaken(pScript, opcode, answer) != answer)
            {
                ChangeAnswer(pScript, !answer, ms_bCondition, ms_nLogicalOp);
            }
            return;
        }

        case COMMAND_SET_MINIGAME_IN_PROGRESS:
            CTeamDance::AfterCommand(pScript, opcode);
            return;

        case COMMAND_TASK_JETPACK:
            if (CAutoCoop::IsAutoScript(pScript) && CPools::GetPed(ScriptParams[0]) == FindPlayerPed(0))
            {
                Packets::Team::Action packet{};
                packet.action = ACTION_JETPACK;
                GetPacketFactory().Send(packet);
                CModLog::Write("Mision %.8s: mochila propulsora para todos", pScript->m_szName);
            }
            return;

        default:
            if (CAutoCoop::IsAutoScript(pScript))
            {
                CTeamRide::AfterCommand(pScript, opcode);
            }
            return;
    }
}

// The other players

bool CTeamPlay::ShouldIgnore(int opcode)
{
    if (!CTeamDance::IsPlaying())
    {
        return false;
    }
    switch (opcode)
    {
        case COMMAND_SET_FIXED_CAMERA_POSITION:
        case COMMAND_POINT_CAMERA_AT_POINT:
        case COMMAND_POINT_CAMERA_AT_CAR:
        case COMMAND_POINT_CAMERA_AT_CHAR:
        case COMMAND_RESTORE_CAMERA:
        case COMMAND_RESTORE_CAMERA_JUMPCUT:
        case COMMAND_SET_CAMERA_BEHIND_PLAYER:
        case COMMAND_SET_CAMERA_IN_FRONT_OF_PLAYER:
        case COMMAND_CAMERA_SET_VECTOR_TRACK:
        case COMMAND_CAMERA_SET_VECTOR_MOVE:
        case COMMAND_CAMERA_RESET_NEW_SCRIPTABLES:
        case COMMAND_CAMERA_PERSIST_TRACK:
        case COMMAND_CAMERA_PERSIST_POS:
        case COMMAND_CAMERA_PERSIST_FOV:
        case COMMAND_CAMERA_SET_LERP_FOV:
        case COMMAND_ATTACH_CAMERA_TO_CHAR:
        case COMMAND_ATTACH_CAMERA_TO_VEHICLE:
        case COMMAND_DO_FADE:
        case COMMAND_SWITCH_WIDESCREEN:
        case COMMAND_SET_PLAYER_CONTROL:
        case COMMAND_DISPLAY_HUD:
        case COMMAND_DISPLAY_RADAR:
        case COMMAND_CLEAR_HELP:
        case COMMAND_PRINT_HELP:
        case COMMAND_PRINT_HELP_FOREVER:
            return true;
        default:
            return false;
    }
}

// A mission may leave the screen black on purpose until something else that only the host has makes it visible again
void CTeamPlay::ProcessScreen()
{
    uint32_t now = GetTickCount();
    bool isHostSeeing = ms_nSceneHeardAt != 0 && now - ms_nSceneHeardAt < SCENE_LOST_MS && !ms_bHostIsBlack;
    if (!CTheScripts::IsPlayerOnAMission() || !isHostSeeing || !IsScreenBlack() || CTeamDance::IsPlaying())
    {
        ms_nBlackSince = 0;
        return;
    }
    if (ms_nBlackSince == 0)
    {
        ms_nBlackSince = std::max<uint32_t>(now, 1);
        return;
    }
    bool isInCutscene = CCutsceneMgr::ms_running || CCutsceneMgr::ms_cutsceneLoadStatus != 0;
    if (now - ms_nBlackSince < (isInCutscene ? BLACK_IN_CUTSCENE_MS : BLACK_MS))
    {
        return;
    }
    ms_nBlackSince = 0;
    CModLog::Write("La pantalla quedo en negro y el anfitrion ve normal, la aclaro");
    Command<Commands::DO_FADE>(500, 1);
}

void CTeamPlay::Jump(const CVector& position)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!IsUsable(pPed) || !LoadWeapon(WEAPON_PARACHUTE))
    {
        return;
    }
    LeaveVehicle(pPed);
    CEmoteSync::Stop();
    SetArea(pPed, 0);
    int handle = CPools::GetPedRef(pPed);
    Command<Commands::CLEAR_CHAR_TASKS_IMMEDIATELY>(handle);
    Command<Commands::GIVE_WEAPON_TO_CHAR>(handle, WEAPON_PARACHUTE, 1);
    Command<Commands::SET_CURRENT_CHAR_WEAPON>(handle, WEAPON_PARACHUTE);
    Command<Commands::REQUEST_COLLISION>(position.x, position.y);
    pPed->Teleport(position, false);
    pPed->UpdateRwMatrix();
    pPed->m_nPedFlags.bIsStanding = false;
    pPed->m_vecMoveSpeed = CVector(0.0f, 0.0f, FALLING_SPEED);

    ms_bJumping = true;
    ms_nJumpAt = GetTickCount();
    ms_nLandedAt = 0;
    Protect(PROTECTION_JUMP, true);  // the mission fails if anybody dies
    CModLog::Write("Este jugador salta en paracaidas con el anfitrion");
    CChat::AddMessage("{63c7e8}[Mision] {ffffff}Saltas con el anfitrion: el paracaidas se abre solo, o antes con el boton de disparar");
}

// It opens by itself, and somebody who falls from a plane of the mission without a parachute gets one
void CTeamPlay::ProcessParachute()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    uint32_t now = GetTickCount();
    bool isOnMission = CTheScripts::IsPlayerOnAMission();

    if (!ms_bJumping)
    {
        if (!isOnMission || CLocalPlayer::m_bIsHost || !IsInTheAir(pPed) || pPed->m_vecMoveSpeed.z > FALLING_SPEED ||
            HasParachute(pPed) || CCutsceneMgr::ms_running || GetHeight(pPed) < MIN_JUMP_HEIGHT || !LoadWeapon(WEAPON_PARACHUTE))
        {
            return;
        }
        Command<Commands::GIVE_WEAPON_TO_CHAR>(CPools::GetPedRef(pPed), WEAPON_PARACHUTE, 1);
        ms_bJumping = true;
        ms_nJumpAt = now;
        ms_nLandedAt = 0;
        Protect(PROTECTION_JUMP, true);
        CModLog::Write("Este jugador caia sin paracaidas en una mision, le doy uno");
    }

    if (!IsUsable(pPed) || now - ms_nJumpAt > MAX_JUMP_MS)
    {
        ms_bJumping = false;
        Global(GLOBAL_PARACHUTE_OPEN_NOW) = 0;
        Protect(PROTECTION_JUMP, false);
        return;
    }

    bool shouldOpen = Global(GLOBAL_PARACHUTE_STATE) == PARACHUTE_FALLING && GetHeight(pPed) < OPEN_HEIGHT;
    Global(GLOBAL_PARACHUTE_OPEN_NOW) = shouldOpen ? 1 : 0;

    if (IsInTheAir(pPed))
    {
        ms_nLandedAt = 0;
    }
    else if (ms_nLandedAt == 0)
    {
        ms_nLandedAt = std::max<uint32_t>(now, 1);
    }
    else if (now - ms_nLandedAt > LANDED_MS)
    {
        ms_bJumping = false;
        Protect(PROTECTION_JUMP, false);
    }
}

void CTeamPlay::TakeJetpack()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!ms_bWantsJetpack)
    {
        return;
    }
    if (!CTheScripts::IsPlayerOnAMission() || !IsUsable(pPed) || CUtil::IsPedHasJetpack(pPed))
    {
        ms_bWantsJetpack = false;
        return;
    }
    if (CCutsceneMgr::ms_running || pPed->m_pAttachedTo || !LoadModel(MODEL_JETPACK))
    {
        return;
    }
    LeaveVehicle(pPed);
    CEmoteSync::Stop();
    Command<Commands::TASK_JETPACK>(CPools::GetPedRef(pPed));
    ms_bWantsJetpack = false;
    CModLog::Write("Este jugador recibe una mochila propulsora");
}

void CTeamPlay::HandlePacket(const Packets::Team::Scene& packet)
{
    ms_bHostIsBlack = packet.isBlack;
    ms_nSceneHeardAt = std::max<uint32_t>(GetTickCount(), 1);
}

// The missions which open a city or a new place to save the game only run for the host. The others got four stars as soon as they
// left Los Santos, there were still barriers on their bridges, and they couldn't save in Badlands

static constexpr int FIRST_SAVE_PLACES = 13;
static constexpr int ALL_SAVE_PLACES = 18;
static constexpr int ALL_CITIES = 4;

static int GetSavePlaces()
{ return IsKnownMainScript() ? Global(GLOBAL_SAVE_PLACE_COUNT) : 0; }

static int GetCities()
{ return static_cast<int>(CStats::GetStatValue(STAT_CITY_UNLOCKED)); }

static void TellProgress()
{
    static constexpr uint32_t TELL_MS = 4000;
    static uint32_t nToldAt = 0;
    if (!CLocalPlayer::m_bIsHost || CNetworkPlayerManager::m_pPlayers.empty() || GetTickCount() - nToldAt < TELL_MS)
    {
        return;
    }
    nToldAt = GetTickCount();
    const int places = GetSavePlaces() >= FIRST_SAVE_PLACES && GetSavePlaces() <= ALL_SAVE_PLACES ? GetSavePlaces() : 0;
    Packets::Team::Action packet{};
    packet.action = ACTION_PROGRESS;
    packet.value = GetProgressValue(places, std::clamp(GetCities(), 0, ALL_CITIES));
    GetPacketFactory().Send(packet);
}

// whatever this player had already got in his own game stays
static void FollowProgress(int value)
{
    const int places = value & 31;
    const int cities = std::min(value >> 5, ALL_CITIES);
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    if (GetSavePlaces() >= FIRST_SAVE_PLACES && places > GetSavePlaces() && places <= ALL_SAVE_PLACES)
    {
        CModLog::Write("Lugares para guardar: tenias %d, ahora %d como el anfitrion", GetSavePlaces(), places);
        Global(GLOBAL_SAVE_PLACE_COUNT) = places;
        Global(GLOBAL_SAVE_PLACES_SHOWN) = 0;
    }
    if (cities > GetCities())
    {
        CModLog::Write("Ciudades abiertas: tenias %d, ahora %d como el anfitrion", GetCities(), cities);
        CStats::SetStatValue(STAT_CITY_UNLOCKED, static_cast<float>(cities));
        if (cities >= 1)
        {
            Command<Commands::REMOVE_IPL>("BARRIERS1");
        }
        if (cities >= 2)
        {
            Command<Commands::REMOVE_IPL>("BARRIERS2");
        }
        // the ones he had because of that
        Command<Commands::CLEAR_WANTED_LEVEL>(0);
    }
}

void CTeamPlay::HandlePacket(const Packets::Team::Action& packet)
{
    switch (packet.action)
    {
        case ACTION_JETPACK:
            ms_bWantsJetpack = !CLocalPlayer::m_bIsHost;
            break;
        case ACTION_AIR_DROP:
            if (!CLocalPlayer::m_bIsHost && IsMe(packet.target) && IsSane(packet.position, 10000.0f) &&
                CTheScripts::IsPlayerOnAMission())
            {
                Jump(packet.position);
            }
            break;
        case ACTION_PROGRESS:
            FollowProgress(packet.value);
            break;
        default:
            CTeamBoxes::HandlePacket(packet);
            break;
    }
}

void CTeamPlay::Process()
{
    ms_bOnline = true;
    CIslands::Process();
    TellProgress();
    if (CLocalPlayer::m_bIsHost)
    {
        if (CTheScripts::IsPlayerOnAMission() && !CNetworkPlayerManager::m_pPlayers.empty())
        {
            ProcessHost();
        }
    }
    else
    {
        ProcessScreen();
        TakeJetpack();
    }
    if (IsKnownMainScript())
    {
        ProcessParachute();
    }
    CTeamRide::Process();
    CTeamDance::Process();
    CTeamRace::Process();
    CTeamBoxes::Process();
}

void CTeamPlay::Draw()
{
    if (FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running)
    {
        return;
    }
    CTeamDance::Draw();
    CTeamRide::Draw();
    CTeamBoxes::Draw();
}

// The mission of the old host is over
void CTeamPlay::OnHostChanged()
{
    CTeamRide::Reset();
    CTeamDance::Reset();
    CTeamRace::Reset();
    CTeamBoxes::Reset();
    ms_nSceneHeardAt = 0;
    ms_bWantsJetpack = false;
    ms_nFallingSince = 0;
}

void CTeamPlay::Reset()
{
    OnHostChanged();
    if (ms_bJumping)
    {
        ms_bJumping = false;
        Global(GLOBAL_PARACHUTE_OPEN_NOW) = 0;
        Protect(PROTECTION_JUMP, false);
    }
}

void CTeamPlay::Stop()
{
    if (ms_bOnline)
    {
        ms_bOnline = false;
        Reset();
    }
}
