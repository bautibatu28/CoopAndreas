#include "stdafx.h"
#include "CTeamDance.h"
#include "CTeamUtil.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include <CTaskSimpleRunNamedAnim.h>
#include <CUserDisplay.h>

using namespace TeamShared;
using namespace TeamUtil;

static constexpr int DANCE_SCRIPT = 35;
static constexpr uint32_t RESEND_MS = 1000;
static constexpr uint32_t LOST_MS = 6000;
static constexpr uint32_t LOAD_TIMEOUT_MS = 10000;
static constexpr uint32_t MUSIC_TIMEOUT_MS = 15000;
static constexpr uint32_t STOP_TIMEOUT_MS = 6000;
static constexpr uint32_t SCORE_INTERVAL_MS = 400;
static constexpr float SPACING = 1.7f;
static constexpr int LOWRIDER_TRACK = 4;  // the one of the lowriders has other arrows, this script doesn't understand them
static constexpr int BEAT_TRACK_PLAYING = 3;
static constexpr int DANCE_STAGE_LOCAL = 6;  // 0 - it is being prepared, 1 - playing, 2 - finishing, 3 - paused

static constexpr const char* aStyles[DANCE_STYLES] = {"GFUNK", "RUNNINGMAN", "WOP"};

std::map<uint32_t, CTeamDance::SScore> CTeamDance::ms_scores;
static bool isAnybodyMoving = false;  // some of the other players, on this screen

static CRunningScript* FindDanceScript()
{ return FindScript("DANCE", false); }

// "DANCE_G5" - good, "DANCE_B5" - bad, "DANCE_LOOP"
static int GetMoveIndex(const std::string& name)
{
    if (name == "DANCE_LOOP")
    {
        return 0;
    }
    if (name.size() < 8 || name.compare(0, 6, "DANCE_") != 0 || (name[6] != 'G' && name[6] != 'B'))
    {
        return -1;
    }
    int number = atoi(name.c_str() + 7);
    return number >= 1 && number <= 16 ? number + (name[6] == 'B' ? 16 : 0) : -1;
}

static std::string GetMoveName(int move)
{
    if (move == 0)
    {
        return "DANCE_LOOP";
    }
    return std::string("DANCE_") + (move > 16 ? 'B' : 'G') + std::to_string((move - 1) % 16 + 1);
}

static int GetStyleIndex(const std::string& name)
{
    for (int i = 0; i < DANCE_STYLES; i++)
    {
        if (name == aStyles[i])
        {
            return i;
        }
    }
    return -1;
}

static bool IsDanceTask(CTask* pTask)
{
    if (!pTask || pTask->GetTaskType() != TASK_SIMPLE_NAMED_ANIM)
    {
        return false;
    }
    std::string block = static_cast<CTaskSimpleRunNamedAnim*>(pTask)->m_animGroupName;
    return GetStyleIndex(block) >= 0;
}

int CTeamDance::GetOwnScore()
{ return std::clamp(Global(GLOBAL_DANCE_SCORE), 0, MAX_SCORE); }

const Packets::Team::Dance::SDancer* CTeamDance::FindMe()
{
    if (ms_state.id == 0)
    {
        return nullptr;
    }
    for (int i = 0; i < ms_state.dancerCount; i++)
    {
        if (IsMe(ms_state.dancers[i].playerid))
        {
            return &ms_state.dancers[i];
        }
    }
    return nullptr;
}

// The host

void CTeamDance::Send()
{
    ms_state.hostScore = ms_state.kind == DANCE_PARTY ? GetOwnScore() : std::clamp(Global(GLOBAL_LOWRIDER_SCORE), 0, MAX_SCORE);
    GetPacketFactory().Send(ms_state);
    ms_nSentAt = GetTickCount();
}

// `side` - 0: on both sides of the host, otherwise all of them on that side
void CTeamDance::Begin(int kind, int track, const CVector& position, float heading, float side)
{
    ms_nLastId = ms_nLastId % 0xFFFF + 1;
    ms_state = Packets::Team::Dance();
    ms_state.id = ms_nLastId;
    ms_state.kind = kind;
    ms_state.track = track;
    ms_state.heading = heading;
    ms_scores.clear();

    float radians = heading * 0.0174533f;
    int index = 0;
    for (CNetworkPlayer* pNetworkPlayer : GetUsablePlayers())
    {
        CVector offset(0.0f, 0.0f, 0.0f);
        if (side == 0.0f)
        {
            offset.x = (index % 2 == 0 ? 1.0f : -1.0f) * SPACING * (index / 2 + 1);
            offset.y = -0.4f * (index / 2 + 1);
        }
        else
        {
            offset.x = side * (3.6f + 1.5f * (index / 4));
            offset.y = 2.0f - SPACING * (index % 4);
        }
        auto& dancer = ms_state.dancers[ms_state.dancerCount++];
        dancer.playerid = pNetworkPlayer->m_playerId;
        dancer.position = position + Rotate(offset, radians);
        index++;
    }
    CModLog::Write("Empezo el minijuego %s, invito a %d jugadores", kind == DANCE_PARTY ? "del baile" : "del lowrider", index);
    if (index > 0)
    {
        CChat::AddMessage(kind == DANCE_PARTY
                              ? "{63c7e8}[Mision] {ffffff}Bailan todos: vale el mejor puntaje del grupo"
                              : "{63c7e8}[Mision] {ffffff}Los demas bailan al lado y te suman puntos");
    }
    Send();
}

void CTeamDance::Finish()
{
    if (ms_state.id != 0)
    {
        ms_state = Packets::Team::Dance();
        GetPacketFactory().Send(ms_state);
    }
}

// The mission looks at the score right after the dance
void CTeamDance::CountParty()
{
    int best = GetOwnScore();
    std::string text = std::string(CLocalPlayer::m_Name) + " " + std::to_string(best);
    for (const auto& [playerid, score] : ms_scores)
    {
        if (score.id == ms_state.id)
        {
            best = std::max(best, score.score);
            text += ", " + GetName(playerid_t(playerid)) + " " + std::to_string(score.score);
        }
    }
    Global(GLOBAL_DANCE_SCORE) = best;
    if (ms_state.dancerCount > 0)
    {
        CChat::AddMessage("{63c7e8}[Mision] {ffffff}Baile: %s", text.c_str());
    }
    CModLog::Write("Baile terminado: %s", text.c_str());
}

void CTeamDance::AddLowriderPoints()
{
    if (Global(GLOBAL_LOWRIDER_IS_ACTIVE) != 1)
    {
        return;
    }
    for (auto& [playerid, score] : ms_scores)
    {
        int points = (score.score - score.counted) / 2;
        if (score.id != ms_state.id || points <= 0)
        {
            continue;
        }
        score.counted += points * 2;
        int& total = Global(GLOBAL_LOWRIDER_SCORE);
        total = std::clamp(total + points, 0, MAX_SCORE);
    }
}

void CTeamDance::AfterCommand(CRunningScript* pScript, int opcode)
{
    // the last thing that the script of the dance does, the mission reads the score after it in the same frame
    if (opcode == COMMAND_SET_MINIGAME_IN_PROGRESS && !pScript->m_bIsMission && ms_state.id != 0 && ms_state.kind == DANCE_PARTY &&
        ScriptParams[0] == 0 && IsNamed(pScript, "DANCE"))
    {
        CountParty();
        Finish();
    }
}

void CTeamDance::ProcessHost()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    bool isOnMission = CTheScripts::IsPlayerOnAMission();

    if (ms_state.id != 0)
    {
        bool isRunning = isOnMission &&
                         (ms_state.kind == DANCE_PARTY ? FindDanceScript() != nullptr : FindScript("LOWGAME", false) != nullptr);
        if (!isRunning)
        {
            Finish();
            return;
        }
        if (ms_state.kind == DANCE_LOWRIDER)
        {
            AddLowriderPoints();
        }
        if (GetTickCount() - ms_nSentAt >= RESEND_MS)
        {
            Send();
        }
        return;
    }

    if (!isOnMission || !IsUsable(pPed))
    {
        return;
    }
    // only once for each run of the script
    static CRunningScript* pLastScript = nullptr;
    CRunningScript* pDance = FindScript("MUSIC1", true) ? FindDanceScript() : nullptr;
    CRunningScript* pLowrider = pDance ? nullptr : (FindScript("SWEET6", true) ? FindScript("LOWGAME", false) : nullptr);
    CRunningScript* pScript = pDance ? pDance : pLowrider;
    if (pScript == pLastScript)
    {
        return;
    }
    pLastScript = pScript;
    if (pDance)
    {
        // {x} {y} {z} {heading} {track}
        Begin(DANCE_PARTY, std::clamp(pDance->m_aLocalVars[4].iParam, 1, 4), pPed->GetPosition(), pDance->m_aLocalVars[3].fParam, 0.0f);
    }
    else if (pLowrider)
    {
        // {car of the player} {car of the other one}
        CVehicle* pCar = CPools::GetVehicle(pLowrider->m_aLocalVars[0].iParam);
        CVehicle* pOther = CPools::GetVehicle(pLowrider->m_aLocalVars[1].iParam);
        if (pCar && pCar->m_matrix && Global(GLOBAL_LOWRIDER_IS_ACTIVE) == 1)
        {
            CVector right = pCar->m_matrix->right;
            CVector toOther = pOther ? pOther->GetPosition() - pCar->GetPosition() : CVector(0.0f, 0.0f, 0.0f);
            float side = right.x * toOther.x + right.y * toOther.y > 0.0f ? -1.0f : 1.0f;
            Begin(DANCE_LOWRIDER, LOWRIDER_TRACK, pCar->GetPosition(), pCar->GetHeading() * 57.29578f, side);
        }
        else
        {
            pLastScript = nullptr;  // not yet
        }
    }
}

// The other players

bool CTeamDance::StartScript()
{
    const auto* pMe = FindMe();
    short index = CTheScripts::StreamedScripts.GetProperIndexFromIndexUsedByScript(DANCE_SCRIPT);
    if (!pMe || index < 0 || !CTheScripts::StreamedScripts.m_aScripts[index].data)
    {
        return false;
    }
    Global(GLOBAL_DANCE_STOP) = 0;
    Global(GLOBAL_DANCE_SCORE) = 0;
    CRunningScript* pScript = CTheScripts::StreamedScripts.StartNewStreamedScript(index);
    if (!pScript)
    {
        return false;
    }
    // the script gives itself this name too, but only when it runs for the first time, and it is looked for before that
    strncpy(pScript->m_szName, "DANCE", sizeof(pScript->m_szName));
    pScript->m_aLocalVars[0].fParam = pMe->position.x;
    pScript->m_aLocalVars[1].fParam = pMe->position.y;
    pScript->m_aLocalVars[2].fParam = -100.0f;  // on the ground
    pScript->m_aLocalVars[3].fParam = ms_state.heading;
    pScript->m_aLocalVars[4].iParam = ms_state.track;
    pScript->m_aLocalVars[5].iParam = -1;  // no girlfriend
    return true;
}

// what the script does in the end, but at once
void CTeamDance::KillScript()
{
    if (!FindDanceScript())
    {
        return;
    }
    CModLog::Write("Corto el minijuego del baile de este jugador");
    Command<Commands::TERMINATE_ALL_SCRIPTS_WITH_THIS_NAME>("DANCE");
    Global(GLOBAL_ARROWS_STOP) = 1;  // the arrows are another script, it frees its pictures
    Command<Commands::STOP_BEAT_TRACK>();
    CUserDisplay::OnscnTimer.ClearCounter(GLOBAL_DANCE_SCORE);
    Command<Commands::USE_TEXT_COMMANDS>(false);
    Command<Commands::FORCE_BIG_MESSAGE_AND_COUNTER>(false);
    Command<Commands::SET_ALL_CARS_CAN_BE_DAMAGED>(true);
    Command<Commands::SET_EVERYONE_IGNORE_PLAYER>(0, false);
    Command<Commands::DISPLAY_HUD>(true);
    Command<Commands::DISPLAY_RADAR>(true);
    Command<Commands::SET_MINIGAME_IN_PROGRESS>(false);
    Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
    Command<Commands::DO_FADE>(500, 1);
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    if (CPlayerPed* pPed = FindPlayerPed(0))
    {
        Command<Commands::HIDE_CHAR_WEAPON_FOR_SCRIPTED_CUTSCENE>(CPools::GetPedRef(pPed), false);
        if (pPed->m_pIntelligence && IsDanceTask(pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks[TASK_PRIMARY_PRIMARY]))
        {
            pPed->m_pIntelligence->m_TaskMgr.SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);
        }
    }
    Global(GLOBAL_DANCE_FLAGS) &= 0x7FFFFFFF;
    Global(GLOBAL_DANCE_STOP) = 0;
}

void CTeamDance::ProcessLocal()
{
    uint32_t now = GetTickCount();
    CPlayerPed* pPed = FindPlayerPed(0);
    CRunningScript* pScript = ms_eStep == STEP_RUNNING || ms_eStep == STEP_STOPPING ? FindDanceScript() : nullptr;
    bool isWanted = ms_state.id != 0 && FindMe();
    auto setStep = [&](eStep step)
    {
        ms_eStep = step;
        ms_nStepAt = now;
    };

    switch (ms_eStep)
    {
        case STEP_NONE:
        case STEP_DONE:
            if (!isWanted)
            {
                ms_eStep = STEP_NONE;
                return;
            }
            if ((ms_eStep == STEP_DONE && ms_nStepId == ms_state.id) || !IsUsable(pPed) || CCutsceneMgr::ms_running ||
                !IsKnownMainScript())
            {
                return;
            }
            if (FindDanceScript())
            {
                return;  // he is dancing in a club
            }
            ms_nStepId = ms_state.id;
            ms_nSentScore = 0;
            ms_nLastMove = -1;
            CEmoteSync::Stop();
            LeaveVehicle(pPed);
            Command<Commands::STREAM_SCRIPT>(DANCE_SCRIPT);
            setStep(STEP_LOADING);
            return;

        case STEP_LOADING:
            if (!isWanted || !IsUsable(pPed) || now - ms_nStepAt > LOAD_TIMEOUT_MS)
            {
                CModLog::Write("El minijuego del baile no llego a empezar aca");
                Command<Commands::MARK_STREAMED_SCRIPT_AS_NO_LONGER_NEEDED>(DANCE_SCRIPT);
                setStep(STEP_DONE);
                return;
            }
            if (Command<Commands::HAS_STREAMED_SCRIPT_LOADED>(DANCE_SCRIPT) && StartScript())
            {
                CModLog::Write("Empezo el minijuego del baile de este jugador");
                setStep(STEP_RUNNING);
            }
            return;

        case STEP_RUNNING:
        {
            int score = GetOwnScore();
            if (score != ms_nSentScore && (now - ms_nScoreSentAt >= SCORE_INTERVAL_MS || !pScript))
            {
                Packets::Team::DanceScore packet{};
                packet.id = ms_nStepId;
                packet.score = score;
                GetPacketFactory().Send(packet);
                ms_nSentScore = score;
                ms_nScoreSentAt = now;
            }
            if (!pScript)
            {
                Command<Commands::MARK_STREAMED_SCRIPT_AS_NO_LONGER_NEEDED>(DANCE_SCRIPT);
                setStep(STEP_DONE);
                return;
            }

            int stage = pScript->m_aLocalVars[DANCE_STAGE_LOCAL].iParam;
            if (!IsUsable(pPed) || (stage == 0 && now - ms_nStepAt > MUSIC_TIMEOUT_MS && GetBeatStatus() != BEAT_TRACK_PLAYING))
            {
                KillScript();
                setStep(STEP_DONE);
            }
            else if (!isWanted || ms_state.id != ms_nStepId)
            {
                setStep(STEP_STOPPING);
            }
            return;
        }

        case STEP_STOPPING:
            if (pScript && now - ms_nStepAt < STOP_TIMEOUT_MS && IsUsable(pPed))
            {
                // it looks at this only while it is playing
                Global(GLOBAL_DANCE_STOP) = 1;
                return;
            }
            KillScript();
            Command<Commands::MARK_STREAMED_SCRIPT_AS_NO_LONGER_NEEDED>(DANCE_SCRIPT);
            setStep(STEP_DONE);
            return;
    }
}

int CTeamDance::GetBeatStatus()
{
    int status = 0;
    Command<Commands::GET_BEAT_TRACK_STATUS>(&status);
    return status;
}

// the steps of this player, both the host and the others
void CTeamDance::ProcessMoves()
{
    CRunningScript* pScript = ms_state.id != 0 || IsPlaying() ? FindDanceScript() : nullptr;
    if (!pScript || pScript->m_aLocalVars[DANCE_STAGE_LOCAL].iParam != 1)
    {
        ms_nLastMove = -1;
        return;
    }
    int style = GetStyleIndex(GetGlobalText(GLOBAL_DANCE_STYLE));
    int move = ms_nLastMove < 0 ? 0 : GetMoveIndex(GetGlobalText(GLOBAL_DANCE_MOVE));
    if (style < 0 || move < 0 || move == ms_nLastMove)
    {
        return;
    }
    ms_nLastMove = move;

    Packets::Team::DanceMove packet{};
    packet.style = style;
    packet.move = move;
    GetPacketFactory().Send(packet);
}

void CTeamDance::PlayMove(CPlayerPed* pPed, int style, int move)
{
    if (!IsUsable(pPed) || IsInVehicle(pPed) || !LoadAnimBlock(aStyles[style]))
    {
        return;
    }
    CTaskManager& taskManager = pPed->m_pIntelligence->m_TaskMgr;
    CTask* pTask = taskManager.m_aPrimaryTasks[TASK_PRIMARY_PRIMARY];
    if (pTask && !IsDanceTask(pTask))
    {
        return;  // busy with something else
    }
    isAnybodyMoving = true;
    // partial, removed when it is finished, and looped for the first one
    int flags = 0x10 | 0x8 | (move == 0 ? 0x2 : 0);
    pPed->m_pPlayerData->m_fMoveBlendRatio = 0.0f;
    pPed->SetMoveState(PEDMOVE_STILL);
    taskManager.SetTask(new CTaskSimpleRunNamedAnim(GetMoveName(move).c_str(), aStyles[style], flags, 4.0f, -1, false, false, false, false),
        TASK_PRIMARY_PRIMARY, false);
}

// the other players keep dancing on this screen otherwise
void CTeamDance::ClearMoves()
{
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (pPed && pPed->m_pIntelligence && IsDanceTask(pPed->m_pIntelligence->m_TaskMgr.m_aPrimaryTasks[TASK_PRIMARY_PRIMARY]))
        {
            pPed->m_pIntelligence->m_TaskMgr.SetTask(nullptr, TASK_PRIMARY_PRIMARY, false);
        }
    }
}

void CTeamDance::Process()
{
    if (!IsKnownMainScript())
    {
        return;
    }
    if (CLocalPlayer::m_bIsHost)
    {
        if (IsPlaying())
        {
            KillScript();  // the mission of the old host is gone
            ms_eStep = STEP_NONE;
        }
        ProcessHost();
    }
    else
    {
        if (ms_state.id != 0 && (GetTickCount() - ms_nHeardAt > LOST_MS || !CTheScripts::IsPlayerOnAMission()))
        {
            ms_state = Packets::Team::Dance();
        }
        ProcessLocal();
    }
    ProcessMoves();

    if (ms_state.id == 0 && isAnybodyMoving)
    {
        isAnybodyMoving = false;
        ClearMoves();
    }
}

void CTeamDance::HandlePacket(const Packets::Team::Dance& packet)
{
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    if (packet.id != 0)
    {
        for (int i = 0; i < packet.dancerCount; i++)
        {
            if (!IsSane(packet.dancers[i].position, 10000.0f))
            {
                return;
            }
        }
        if (!IsSane(packet.heading, 1000.0f))
        {
            return;
        }
    }
    if (packet.id != ms_state.id)
    {
        ms_scores.clear();
    }
    ms_state = packet;
    ms_nHeardAt = GetTickCount();
}

void CTeamDance::HandlePacket(const Packets::Team::DanceScore& packet)
{
    if (!packet.senderPlayerid.value.valid())
    {
        return;
    }
    SScore& score = ms_scores[packet.senderPlayerid.value.value()];
    if (score.id != packet.id)
    {
        score = SScore();
        score.id = packet.id;
    }
    score.score = packet.score;
}

void CTeamDance::HandlePacket(const Packets::Team::DanceMove& packet)
{
    if (ms_state.id == 0)
    {
        return;  // late, he would keep dancing here with nobody to stop him
    }
    if (CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(packet.senderPlayerid.value))
    {
        PlayMove(pNetworkPlayer->m_pPed, packet.style, packet.move);
    }
}

void CTeamDance::Reset()
{
    if (IsPlaying())
    {
        KillScript();
    }
    if (ms_state.id != 0)
    {
        ClearMoves();
    }
    ms_eStep = STEP_NONE;
    ms_state = Packets::Team::Dance();
    ms_scores.clear();
}

void CTeamDance::Draw()
{
    if (ms_state.id == 0 || (ms_scores.empty() && CLocalPlayer::m_bIsHost && ms_state.dancerCount == 0))
    {
        return;
    }

    std::vector<std::pair<int, std::string>> aRows;
    bool isParty = ms_state.kind == DANCE_PARTY;
    if (CLocalPlayer::m_bIsHost)
    {
        aRows.push_back({isParty ? GetOwnScore() : std::clamp(Global(GLOBAL_LOWRIDER_SCORE), 0, MAX_SCORE), CLocalPlayer::m_Name});
    }
    else
    {
        std::string hostName = "?";
        for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
        {
            if (pNetworkPlayer->m_bIsHost)
            {
                hostName = pNetworkPlayer->GetName();
            }
        }
        aRows.push_back({ms_state.hostScore, hostName});
        if (ms_nStepId == ms_state.id)
        {
            aRows.push_back({GetOwnScore(), CLocalPlayer::m_Name});
        }
    }
    for (const auto& [playerid, score] : ms_scores)
    {
        if (score.id == ms_state.id && CNetworkPlayerManager::GetPlayer(playerid_t(playerid)))
        {
            aRows.push_back({score.score, GetName(playerid_t(playerid))});
        }
    }
    std::stable_sort(aRows.begin(), aRows.end(), [](const auto& a, const auto& b) { return a.first > b.first; });

    std::vector<std::wstring> lines{isParty ? L"{63c7e8}Baile{ffffff}: vale el mejor" : L"{63c7e8}Lowrider{ffffff}: entre todos"};
    for (const auto& [score, name] : aRows)
    {
        lines.push_back(L"{ffc850}" + std::to_wstring(score) + L" {ffffff}" + Widen(name));
    }
    DrawPanel(lines, 0.0f);
}
