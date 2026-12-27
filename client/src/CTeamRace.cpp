#include "stdafx.h"
#include "CTeamRace.h"
#include "CTeamUtil.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CNetworkCheckpoint.h"
#include "CNetworkVehicle.h"
#include "network/packets/blips.h"

using namespace TeamShared;
using namespace TeamUtil;

// the variables of the mission of the races
static constexpr int LOCAL_STAGE = 49;  // 7 - on the grid, 8-10 - 3, 2, 1, 11 - go, 12 - racing, 13 - over
static constexpr int LOCAL_IS_OUT = 207;  // the host has left his vehicle, he has 25 seconds to come back
static constexpr int LOCAL_INTERIOR = 221;
static constexpr int LOCAL_AHEAD = 229;   // how many are in front of the host
static constexpr int LOCAL_NEXT = 257;    // the number of the next point, 0 - the place on the grid
static constexpr int LOCAL_LAP = 273;
static constexpr int LOCAL_HOST = 442;  // the place of the host in the arrays
static constexpr int LOCAL_POINT_X = 331;
static constexpr int LOCAL_POINT_Y = 347;
static constexpr int LOCAL_POINT_Z = 363;
static constexpr int LOCAL_VEHICLES = 379;
static constexpr int MAX_RACERS = 16;
static constexpr float NO_POINT_Z = 90000.0f;

static constexpr float INVITE_DISTANCE = 250.0f;
static constexpr float MIN_POINT_RADIUS = 9.0f;
static constexpr float MARKER_RADIUS = 7.0f;
static constexpr uint32_t RESEND_MS = 1000;
static constexpr uint32_t POINT_RESEND_MS = 2500;
static constexpr uint32_t LOST_MS = 6000;
static constexpr uint32_t MAX_FROZEN_MS = 9000;
static constexpr uint32_t MIN_FREE_VEHICLES = 6;

static int& HostLocal(int array)
{ return MissionLocal(array + MissionLocal(LOCAL_HOST).iParam).iParam; }

static CVector GetHostPoint()
{
    int host = MissionLocal(LOCAL_HOST).iParam;
    return CVector(MissionLocal(LOCAL_POINT_X + host).fParam, MissionLocal(LOCAL_POINT_Y + host).fParam,
        MissionLocal(LOCAL_POINT_Z + host).fParam);
}

static CRunningScript* FindRace()
{
    CRunningScript* pScript = FindScript("CPRACE", true);
    return pScript && MissionLocal(LOCAL_HOST).iParam >= 0 && MissionLocal(LOCAL_HOST).iParam < MAX_RACERS ? pScript : nullptr;
}

static bool HasWheels(CVehicle* pVehicle)
{
    eVehicleType type = CUtil::GetVehicleType(pVehicle);
    return type == VEHICLE_AUTOMOBILE || type == VEHICLE_MTRUCK || type == VEHICLE_QUAD || type == VEHICLE_BIKE;
}

bool CTeamRace::IsRacing(playerid_t playerid)
{
    for (int i = 0; i < ms_state.racerCount && ms_state.id != 0; i++)
    {
        if (ms_state.racers[i].playerid == playerid)
        {
            return true;
        }
    }
    return false;
}

void CTeamRace::Send()
{
    GetPacketFactory().Send(ms_state);
    ms_nSentAt = GetTickCount();
}

void CTeamRace::Begin(CRunningScript* pScript, int stage)
{
    CVehicle* pVehicle = CPools::GetVehicle(HostLocal(LOCAL_VEHICLES));
    if (!pVehicle || !pVehicle->m_matrix || !HasWheels(pVehicle) || MissionLocal(LOCAL_INTERIOR).iParam != 0)
    {
        return;  // boats, planes and stadiums
    }

    ms_nLastId = ms_nLastId % 0xFFFF + 1;
    ms_state = Packets::Team::Race();
    ms_state.id = ms_nLastId;
    ms_state.phase = RACE_GRID;
    ms_state.model = pVehicle->m_nModelIndex;
    ms_state.heading = pVehicle->GetHeading();
    ms_nCheckpointAt = 0;
    ms_nPoint = 0;
    ms_nPlacedAt = 0;

    CVector position = GetHostPoint();  // his place on the grid, the vehicle may not be there yet
    position.z += 0.8f;
    for (CNetworkPlayer* pNetworkPlayer : GetUsablePlayers())
    {
        if ((pNetworkPlayer->m_pPed->GetPosition() - position).Magnitude() > INVITE_DISTANCE)
        {
            continue;
        }
        // the host is the last one of the grid, so there is nobody behind him
        int index = ms_state.racerCount;
        CVector offset(index % 2 == 0 ? -1.9f : 1.9f, -8.0f - 7.0f * (index / 2), 0.0f);
        auto& racer = ms_state.racers[ms_state.racerCount++];
        racer.playerid = pNetworkPlayer->m_playerId;
        racer.position = position + Rotate(offset, ms_state.heading);
    }
    if (ms_state.racerCount == 0)
    {
        ms_state = Packets::Team::Race();
        return;
    }
    CModLog::Write("Carrera: corren %d jugadores con el anfitrion", ms_state.racerCount);
    CChat::AddMessage("{63c7e8}[Carrera] {ffffff}Corren todos: cualquiera del equipo puede pasar los puntos");
    Send();
}

void CTeamRace::Finish()
{
    if (ms_state.id == 0)
    {
        return;
    }
    CModLog::Write("Carrera terminada: etapa %d, punto %d, %d adelante", MissionLocal(LOCAL_STAGE).iParam, ms_nPoint,
        MissionLocal(LOCAL_AHEAD).iParam);
    for (int i = 0; i < ms_state.racerCount; i++)
    {
        Packets::Blips::RemoveCheckpoint packet{};
        packet.forWhoPlayerId = ms_state.racers[i].playerid;
        GetPacketFactory().Send(packet);
    }
    ms_state = Packets::Team::Race();
    Send();
}

// Until the race begins nobody can drive, but the vehicle may be somewhere else anyway: if another player was driving it, or if
// somebody has pushed it. Then the first point wouldn't count, and there would be no points for the whole race
void CTeamRace::KeepOnGrid()
{
    static constexpr float MAX_DISTANCE = 5.0f;
    static constexpr uint32_t INTERVAL_MS = 700;

    CPlayerPed* pPed = FindPlayerPed(0);
    CVehicle* pVehicle = CPools::GetVehicle(HostLocal(LOCAL_VEHICLES));
    CVector place = GetHostPoint();
    uint32_t now = GetTickCount();
    if (!IsUsable(pPed) || !pVehicle || !pVehicle->m_matrix || !IsSane(place, 10000.0f) || now - ms_nPlacedAt < INTERVAL_MS)
    {
        return;
    }

    if (pVehicle->m_pDriver != pPed)
    {
        ms_nPlacedAt = now;
        CModLog::Write("Carrera: el anfitrion no manejaba su vehiculo, lo pongo al volante");
        if (pVehicle->m_pDriver)
        {
            Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(
                CPools::GetPedRef(pVehicle->m_pDriver), place.x, place.y, place.z + 4.0f);
        }
        LeaveVehicle(pPed);
        if (!pVehicle->m_pDriver)
        {
            Command<Commands::WARP_CHAR_INTO_CAR>(CPools::GetPedRef(pPed), CPools::GetVehicleRef(pVehicle));
        }
    }

    CVector distance = pVehicle->GetPosition() - place;
    if (fabsf(distance.x) > MAX_DISTANCE || fabsf(distance.y) > MAX_DISTANCE || fabsf(distance.z) > MAX_DISTANCE)
    {
        ms_nPlacedAt = now;
        CModLog::Write("Carrera: el vehiculo del anfitrion estaba a %d m de la largada, lo llevo", static_cast<int>(distance.Magnitude()));
        pVehicle->Teleport(CVector(place.x, place.y, place.z + 1.0f), false);
        pVehicle->SetOrientation(0.0f, 0.0f, ms_state.heading);
        pVehicle->UpdateRwMatrix();
        pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
        pVehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
    }
}

// The race goes on in another vehicle, there are too many ways to lose the first one with other players around
void CTeamRace::KeepVehicle()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!IsUsable(pPed) || !IsInVehicle(pPed) || pPed->m_pVehicle->m_pDriver != pPed || !HasWheels(pPed->m_pVehicle))
    {
        return;
    }
    int handle = CPools::GetVehicleRef(pPed->m_pVehicle);
    if (HostLocal(LOCAL_VEHICLES) != handle)
    {
        HostLocal(LOCAL_VEHICLES) = handle;
        CModLog::Write("Carrera: el anfitrion sigue en otro vehiculo (%d)", pPed->m_pVehicle->m_nModelIndex);
    }
}

// the first point is the place on the grid, and all of them take it at once when the race begins
bool CTeamRace::IsAtStart()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    return HostLocal(LOCAL_NEXT) == 0 && HostLocal(LOCAL_LAP) == 0 && MissionLocal(LOCAL_IS_OUT).iParam == 0 && IsUsable(pPed) &&
           IsInVehicle(pPed);
}

void CTeamRace::ProcessHost()
{
    uint32_t now = GetTickCount();
    CRunningScript* pScript = CNetworkPlayerManager::m_pPlayers.empty() ? nullptr : FindRace();
    int stage = pScript ? MissionLocal(LOCAL_STAGE).iParam : 0;

    static bool isHandled = false;  // it is tried only once in each race
    if (ms_state.id == 0)
    {
        if (stage < 7 || stage > 10)
        {
            isHandled = false;
        }
        else if (!isHandled)
        {
            isHandled = true;
            Begin(pScript, stage);
        }
        return;
    }

    if (stage < 7 || stage > 12)
    {
        Finish();
        return;
    }

    if (stage < 11)
    {
        KeepOnGrid();
    }
    else
    {
        KeepVehicle();
        if (ms_nPoint != HostLocal(LOCAL_NEXT))
        {
            ms_nPoint = HostLocal(LOCAL_NEXT);
            CModLog::Write("Carrera: ahora va el punto %d", ms_nPoint);
        }
    }

    int phase = stage <= 7 ? RACE_GRID : (stage >= 11 ? RACE_GO : RACE_THREE + stage - 8);
    if (phase != ms_state.phase || now - ms_nSentAt >= RESEND_MS)
    {
        ms_state.phase = phase;
        Send();
    }

    CVector point = GetHostPoint();
    if (stage < 11 || !IsSane(point, NO_POINT_Z) || point.z < -500.0f)
    {
        return;  // it is over, or the host has left his vehicle and the script moves the point away
    }
    if ((point - ms_checkpoint).Magnitude() > 0.5f || now - ms_nCheckpointAt >= POINT_RESEND_MS || ms_nCheckpointAt == 0)
    {
        ms_checkpoint = point;
        ms_nCheckpointAt = std::max<uint32_t>(now, 1);
        for (int i = 0; i < ms_state.racerCount; i++)
        {
            Packets::Blips::UpdateCheckpoint packet{};
            packet.forWhoPlayerId = ms_state.racers[i].playerid;
            packet.position = point;
            packet.radius = CVector(MARKER_RADIUS, MARKER_RADIUS, MARKER_RADIUS);
            GetPacketFactory().Send(packet);
        }
    }
}

bool CTeamRace::IsCheckpointTaken(CRunningScript* pScript, int opcode, bool isTrue)
{
    // {char} {x} {y} {z} {x radius} {y radius} {z radius} {sphere}
    if (isTrue || opcode != COMMAND_LOCATE_CHAR_IN_CAR_3D || ms_state.id == 0 || !pScript->m_bIsMission ||
        !IsNamed(pScript, "CPRACE") || CPools::GetPed(ScriptParams[0]) != FindPlayerPed(0) ||
        MissionLocal(LOCAL_STAGE).iParam < 11)
    {
        return isTrue;
    }

    if (IsAtStart())
    {
        CModLog::Write("Carrera: el anfitrion no estaba en la largada, le cuento el primer punto igual");
        return true;
    }

    CVector point = *reinterpret_cast<CVector*>(&ScriptParams[1]);
    CVector radius = *reinterpret_cast<CVector*>(&ScriptParams[4]);
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (!IsRacing(pNetworkPlayer->m_playerId) || !IsUsable(pPed) || !IsInVehicle(pPed))
        {
            continue;
        }
        CVector distance = pPed->m_pVehicle->GetPosition() - point;
        if (fabsf(distance.x) <= std::max(radius.x, MIN_POINT_RADIUS) && fabsf(distance.y) <= std::max(radius.y, MIN_POINT_RADIUS) &&
            fabsf(distance.z) <= std::max(radius.z, MIN_POINT_RADIUS))
        {
            CModLog::Write("Carrera: %s paso el punto", pNetworkPlayer->GetName().c_str());
            return true;
        }
    }
    return false;
}

// The other players

bool CTeamRace::TakePlace(const CVector& position)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!IsUsable(pPed) || CGame::currArea != 0 || pPed->m_nAreaCode != 0 || CCutsceneMgr::ms_running)
    {
        return false;
    }

    CVehicle* pVehicle = IsInVehicle(pPed) && pPed->m_pVehicle->m_pDriver == pPed ? pPed->m_pVehicle : nullptr;
    if (pVehicle && !HasWheels(pVehicle))
    {
        pVehicle = nullptr;
    }
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        // the one of the host is for him
        if (pVehicle && pNetworkPlayer->m_bIsHost && pNetworkPlayer->m_pPed && pNetworkPlayer->m_pPed->m_pVehicle == pVehicle)
        {
            pVehicle = nullptr;
        }
    }

    bool isFound = false;
    float ground = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 3.0f, &isFound, nullptr);
    CVector place(position.x, position.y, isFound && fabsf(ground - position.z) < 4.0f ? ground + 1.2f : position.z + 0.6f);

    if (!pVehicle)
    {
        if (CPools::ms_pVehiclePool->GetNoOfFreeSpaces() < MIN_FREE_VEHICLES || !LoadModel(ms_state.model))
        {
            return false;
        }
        LeaveVehicle(pPed);
        CEmoteSync::Stop();
        pVehicle = CCarCtrl::GetNewVehicleDependingOnCarModel(ms_state.model, RANDOM_VEHICLE);
        if (!pVehicle)
        {
            return false;
        }
        pVehicle->SetPosn(place);
        pVehicle->SetOrientation(0.0f, 0.0f, ms_state.heading);
        pVehicle->m_nStatus = STATUS_ABANDONED;
        pVehicle->m_eDoorLock = DOORLOCK_UNLOCKED;
        CNetworkVehicle::CreateHosted(pVehicle);
        CWorld::Add(pVehicle);
        Command<Commands::WARP_CHAR_INTO_CAR>(CPools::GetPedRef(pPed), CPools::GetVehicleRef(pVehicle));
        CModLog::Write("Carrera: le doy un vehiculo %d a este jugador", ms_state.model);
    }
    else
    {
        pVehicle->Teleport(place, false);
        pVehicle->SetOrientation(0.0f, 0.0f, ms_state.heading);
        pVehicle->UpdateRwMatrix();
        CModLog::Write("Carrera: llevo el vehiculo de este jugador a la largada");
    }
    pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, 0.0f);
    pVehicle->m_vecTurnSpeed = CVector(0.0f, 0.0f, 0.0f);
    return true;
}

void CTeamRace::ShowPhase(int phase)
{
    static constexpr const char* aTexts[RACE_PHASE_COUNT] = {nullptr, nullptr, "RACES_4", "RACES_5", "RACES_6", "RACES_7"};
    if (phase >= 0 && phase < RACE_PHASE_COUNT && aTexts[phase])
    {
        Command<Commands::PRINT_BIG>(aTexts[phase], phase == RACE_GO ? 800 : 1100, 4);
    }
}

void CTeamRace::ProcessLocal()
{
    uint32_t now = GetTickCount();
    if (ms_state.id != 0 && now - ms_nHeardAt > LOST_MS)
    {
        ms_state = Packets::Team::Race();
        CNetworkCheckpoint::Remove();
    }

    const Packets::Team::Race::SRacer* pMe = nullptr;
    for (int i = 0; i < ms_state.racerCount && ms_state.id != 0; i++)
    {
        if (IsMe(ms_state.racers[i].playerid))
        {
            pMe = &ms_state.racers[i];
        }
    }

    bool isWaiting = pMe && ms_state.phase < RACE_GO;
    if (ms_bFrozen && (!isWaiting || now - ms_nFrozenAt > MAX_FROZEN_MS))
    {
        ms_bFrozen = false;
        Command<Commands::SET_PLAYER_CONTROL>(0, true);
    }
    if (!pMe)
    {
        return;
    }

    if (ms_nPlacedId != ms_state.id && isWaiting)
    {
        if (!TakePlace(pMe->position))
        {
            return;  // again in the next frame
        }
        Command<Commands::LOAD_MISSION_TEXT>("RACETOR");
        ms_nPlacedId = ms_state.id;
        ms_nShownPhase = RACE_GRID;
        ms_bFrozen = true;
        ms_nFrozenAt = now;
        Command<Commands::SET_PLAYER_CONTROL>(0, false);
        Command<Commands::RESTORE_CAMERA_JUMPCUT>();
        Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
        CChat::AddMessage("{63c7e8}[Carrera] {ffffff}Corres vos tambien: segui los puntos, cualquiera del equipo los puede pasar");
    }
    if (ms_nPlacedId == ms_state.id && ms_state.phase != ms_nShownPhase)
    {
        ms_nShownPhase = ms_state.phase;
        ShowPhase(ms_state.phase);
    }
}

void CTeamRace::Process()
{
    if (CLocalPlayer::m_bIsHost)
    {
        if (ms_bFrozen)
        {
            ms_bFrozen = false;
            Command<Commands::SET_PLAYER_CONTROL>(0, true);
        }
        ProcessHost();
    }
    else
    {
        ProcessLocal();
    }
}

void CTeamRace::HandlePacket(const Packets::Team::Race& packet)
{
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    if (packet.id != 0)
    {
        for (int i = 0; i < packet.racerCount; i++)
        {
            if (!IsSane(packet.racers[i].position, 10000.0f))
            {
                return;
            }
        }
        if (!IsSane(packet.heading, 100.0f))
        {
            return;
        }
    }
    ms_state = packet;
    ms_nHeardAt = GetTickCount();
}

void CTeamRace::Reset()
{
    if (ms_state.id != 0 && !CLocalPlayer::m_bIsHost)
    {
        CNetworkCheckpoint::Remove();
    }
    ms_state = Packets::Team::Race();
    if (ms_bFrozen)
    {
        ms_bFrozen = false;
        Command<Commands::SET_PLAYER_CONTROL>(0, true);
    }
}
