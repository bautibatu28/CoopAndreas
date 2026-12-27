#include "stdafx.h"
#include "CTeamRide.h"
#include "CTeamDance.h"
#include "CTeamPlay.h"
#include "CTeamUtil.h"
#include "CEmoteSync.h"
#include "CModLog.h"

using namespace TeamShared;
using namespace TeamUtil;

static constexpr uint32_t RESEND_MS = 1000;
static constexpr uint32_t LOST_MS = 6000;           // the host is gone
static constexpr uint32_t GATHER_DELAY_MS = 350;    // the script moves the player right after the ride
static constexpr uint32_t PROTECTION_MS = 4000;     // the vehicle may still be moving when they get off
static constexpr uint32_t RETRY_MS = 500;
static constexpr uint32_t HINT_MS = 9000;
static constexpr uint32_t POWER_PERIOD_MS = 1500;
static constexpr uint32_t THROW_COOLDOWN_MS = 600;
static constexpr int MIN_POWER = 20;
static constexpr float VEHICLE_SPACING = 0.6f;
static constexpr float TRAIN_SPACING = 0.9f;
static constexpr float OBJECT_SPACING = 1.1f;
static constexpr float FULL_CIRCLE = 6.28f;

struct SRideRule
{
    const char* mission;
    bool isDriveBy;        // the host is a passenger, in the other ones he is attached to something
    bool canThrowBoxes;
    float maxDistance;     // 0 - everybody, wherever he is
};

static constexpr SRideRule aRules[] = {
    {"DRUGS1", true, false, 0.0f},   // on the motorbike of Big Smoke
    {"DRUGS4", false, false, 0.0f},  // on the car after the meeting of the families
    {"FINALEC", true, false, 0.0f},  // the last chase, Sweet drives
    {"RYDER3", false, true, 0.0f},   // the train
    {"WUZI5", false, false, 0.0f},   // the helicopter
    {"ZERO1", false, false, 0.0f},   // the roof of the shop
    {"HEIST5", false, false, 70.0f}, // the turret of the base
    {"MANSIO1", false, false, 0.0f}  // the plane, before the jump
};

std::vector<playerid_t> CTeamRide::ms_aAttached;

static const SRideRule* FindRule(const CRunningScript* pScript)
{
    for (const SRideRule& rule : aRules)
    {
        if (IsNamed(pScript, rule.mission))
        {
            return &rule;
        }
    }
    return nullptr;
}

static bool IsBike(CEntity* pEntity)
{ return pEntity->m_nType == ENTITY_TYPE_VEHICLE && CUtil::GetVehicleType(static_cast<CVehicle*>(pEntity)) == VEHICLE_BIKE; }

static bool IsTrain(CEntity* pEntity)
{ return pEntity->m_nType == ENTITY_TYPE_VEHICLE && static_cast<CVehicle*>(pEntity)->m_nVehicleType == VEHICLE_TRAIN; }

static bool IsDestroyed(CEntity* pEntity)
{ return pEntity->m_nType == ENTITY_TYPE_VEHICLE && pEntity->m_nStatus == STATUS_WRECKED; }

static uint16_t& GetSide(CPed* pPed)
{ return *reinterpret_cast<uint16_t*>(reinterpret_cast<uint8_t*>(pPed) + 0x778); }  // it isn't a float, as the SDK says

const Packets::Team::Ride::SSeat* CTeamRide::FindSeat(playerid_t playerid)
{
    if (ms_state.id == 0)
    {
        return nullptr;
    }
    for (int i = 0; i < ms_state.seatCount; i++)
    {
        if (ms_state.seats[i].playerid == playerid)
        {
            return &ms_state.seats[i];
        }
    }
    return nullptr;
}

bool CTeamRide::HasSeat(playerid_t playerid)
{ return FindSeat(playerid) != nullptr; }

// `index` - which one of the others it is
static CVector GetSeatOffset(CEntity* pEntity, int index, bool isDriveBy, const CVector& hostOffset, int hostSide, float limit,
    int& side)
{
    const int row = index / 3;
    const int column = index % 3;
    side = hostSide;

    if (isDriveBy && IsBike(pEntity))
    {
        // on both sides, as if it had a sidecar
        static constexpr float aX[] = {-0.8f, 0.8f, 0.0f};
        static constexpr float aY[] = {-0.3f, -0.3f, -1.3f};
        return CVector(aX[column], aY[column] - row * 0.9f, 0.45f);
    }
    if (isDriveBy)
    {
        // on the boot, there is no other free place
        CColModel* pColModel = pEntity->GetColModel();
        float back = pColModel ? pColModel->m_boundBox.m_vecMin.y : -2.4f;
        float top = pColModel ? pColModel->m_boundBox.m_vecMax.z : 0.7f;
        static constexpr float aX[] = {-0.55f, 0.55f, 0.0f};
        return CVector(aX[column], back + 0.6f + (row != 0 ? 0.8f * row : 0.0f) + (column == 2 ? 0.6f : 0.0f), top + 0.55f);
    }

    CVector offset = hostOffset;
    if (limit < FULL_CIRCLE / 2.0f && (hostSide == 1 || hostSide == 3))
    {
        // a door: one on the other side, one next to the host, and so on
        int step = (index + 1) / 2;
        if (index % 2 == 0)
        {
            offset.x = -offset.x;
            side = hostSide == 1 ? 3 : 1;
        }
        offset.y -= 0.8f * step;
        return offset;
    }

    float spacing = pEntity->m_nType == ENTITY_TYPE_OBJECT ? OBJECT_SPACING : (IsTrain(pEntity) ? TRAIN_SPACING : VEHICLE_SPACING);
    static constexpr float aColumns[] = {-1.0f, 1.0f, 0.0f};
    offset.x += aColumns[column] * spacing;
    offset.y -= spacing * 1.4f * (column == 2 ? row + 1 : row);
    return offset;
}

void CTeamRide::Start(CRunningScript* pScript, CEntity* pEntity, bool isHostAttached)
{
    const SRideRule& rule = *FindRule(pScript);
    std::vector<CNetworkPlayer*> aPlayers = GetUsablePlayers();
    CPlayerPed* pHost = FindPlayerPed(0);

    Packets::Team::Ride state{};
    state.entity.SetEntity(pEntity);
    if (state.entity.GetEntity() != pEntity)
    {
        CModLog::Write("Mision %.8s: los demas no ven donde va el anfitrion, no los puedo subir", pScript->m_szName);
        return;
    }

    ms_nLastId = ms_nLastId % 0xFFFF + 1;
    state.id = ms_nLastId;
    state.canThrowBoxes = rule.canThrowBoxes;

    CVector hostOffset(0.0f, 0.0f, 0.0f);
    int hostSide = 0;
    if (isHostAttached)
    {
        // {char} {entity} {x} {y} {z} {side} {limit in degrees} {weapon}
        hostOffset = *reinterpret_cast<CVector*>(&ScriptParams[2]);
        hostSide = std::clamp(ScriptParams[5], 0, 3);
        state.limit = *reinterpret_cast<float*>(&ScriptParams[6]) * 0.0174533f;
        state.weapon = std::clamp(ScriptParams[7], 0, 46);
        state.seats[state.seatCount].playerid = CNetworkPlayerManager::m_localPlayerId;
        state.seats[state.seatCount].offset = hostOffset;
        state.seats[state.seatCount].side = hostSide;
        state.seatCount++;
    }
    else
    {
        state.limit = FULL_CIRCLE;
        state.weapon = WEAPON_MICRO_UZI;
    }

    int index = 0;
    for (CNetworkPlayer* pNetworkPlayer : aPlayers)
    {
        if (rule.maxDistance > 0.0f &&
            (pNetworkPlayer->m_pPed->GetPosition() - pHost->GetPosition()).Magnitude() > rule.maxDistance)
        {
            continue;
        }
        if (state.seatCount >= MAX_TEAM)
        {
            break;
        }
        auto& seat = state.seats[state.seatCount++];
        seat.playerid = pNetworkPlayer->m_playerId;
        seat.offset = GetSeatOffset(pEntity, index++, !isHostAttached, hostOffset, hostSide, state.limit, seat.side);
    }

    ms_state = state;
    ms_bHostAttached = isHostAttached;
    ms_nGatherAt = 0;
    Send();
    CModLog::Write("Mision %.8s: %d jugadores van con el anfitrion", pScript->m_szName, index);
}

void CTeamRide::Send()
{
    GetPacketFactory().Send(ms_state);
    ms_nSentAt = GetTickCount();
}

void CTeamRide::Finish()
{
    if (ms_state.id == 0)
    {
        return;
    }
    ms_state = Packets::Team::Ride();
    Send();
    ms_nGatherAt = std::max<uint32_t>(GetTickCount() + GATHER_DELAY_MS, 1);
}

void CTeamRide::AfterCommand(CRunningScript* pScript, int opcode)
{
    switch (opcode)
    {
        case COMMAND_ATTACH_CHAR_TO_CAR:
        case COMMAND_ATTACH_CHAR_TO_OBJECT:
        case COMMAND_TASK_DRIVE_BY:
        case COMMAND_DETACH_CHAR_FROM_CAR:
        case COMMAND_SET_HEADING_FOR_ATTACHED_PLAYER:
            break;
        default:
            return;
    }
    const SRideRule* pRule = FindRule(pScript);
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pRule || !IsUsable(pPed))
    {
        return;
    }

    if (opcode == COMMAND_SET_HEADING_FOR_ATTACHED_PLAYER)
    {
        if (ms_state.id != 0 && !ms_state.hasView)
        {
            ms_state.hasView = true;
            ms_state.viewHeading = *reinterpret_cast<float*>(&ScriptParams[1]);
            ms_state.viewLimit = *reinterpret_cast<float*>(&ScriptParams[2]);
            Send();
        }
        return;
    }

    if (CPools::GetPed(ScriptParams[0]) != pPed)
    {
        return;
    }
    switch (opcode)
    {
        case COMMAND_ATTACH_CHAR_TO_CAR:
        case COMMAND_ATTACH_CHAR_TO_OBJECT:
            if (!pRule->isDriveBy && pPed->m_pAttachedTo)
            {
                Start(pScript, pPed->m_pAttachedTo, true);
            }
            break;
        case COMMAND_TASK_DRIVE_BY:
            if (pRule->isDriveBy && IsInVehicle(pPed) && pPed->m_pVehicle->m_pDriver != pPed &&
                (ms_state.id == 0 || GetEntity() != pPed->m_pVehicle))
            {
                Start(pScript, pPed->m_pVehicle, false);
            }
            break;
        case COMMAND_DETACH_CHAR_FROM_CAR:
            Finish();
            break;
    }
}

void CTeamRide::ProcessHost()
{
    uint32_t now = GetTickCount();
    CPlayerPed* pPed = FindPlayerPed(0);
    if (ms_state.id != 0)
    {
        CEntity* pEntity = GetEntity();
        bool isThere = pEntity && IsUsable(pPed) && !IsDestroyed(pEntity) && CTheScripts::IsPlayerOnAMission();
        if (isThere)
        {
            isThere = ms_bHostAttached ? pPed->m_pAttachedTo == pEntity : IsInVehicle(pPed) && pPed->m_pVehicle == pEntity;
        }
        if (!isThere)
        {
            Finish();
        }
        else if (now - ms_nSentAt >= RESEND_MS)
        {
            Send();
        }
        return;
    }

    if (ms_nGatherAt != 0 && static_cast<int32_t>(now - ms_nGatherAt) >= 0)
    {
        ms_nGatherAt = 0;
        if (IsUsable(pPed) && CTheScripts::IsPlayerOnAMission())
        {
            CTeamPlay::BringEverybody(6.0f);
        }
    }
}

void CTeamRide::Attach(CPlayerPed* pPed, CEntity* pEntity, const Packets::Team::Ride::SSeat& seat)
{
    CEmoteSync::Stop();
    SetArea(pPed, pEntity->m_nAreaCode);
    pPed->AttachPedToEntity(pEntity, seat.offset, static_cast<unsigned short>(seat.side), ms_state.limit,
        static_cast<eWeaponType>(ms_state.weapon));
    if (pPed->m_pAttachedTo != pEntity)
    {
        return;
    }

    int handle = CPools::GetPedRef(pPed);
    Command<Commands::SET_CURRENT_CHAR_WEAPON>(handle, ms_state.weapon);
    if (ms_state.hasView)
    {
        Command<Commands::SET_HEADING_FOR_ATTACHED_PLAYER>(0, ms_state.viewHeading, ms_state.viewLimit);
    }
    Protect(PROTECTION_RIDE, true);  // only the host can lose the mission here, he is the one the mission takes care of
    ms_nProtectedUntil = 0;

    if (!ms_bRiding)
    {
        ms_nAttachedAt = GetTickCount();
        ms_nPowerSince = 0;
        CModLog::Write("Este jugador va con el anfitrion en %s %d", pEntity->m_nType == ENTITY_TYPE_VEHICLE ? "el vehiculo" : "el objeto",
            pEntity->m_nModelIndex);
    }
    ms_bRiding = true;
}

void CTeamRide::Detach(CPlayerPed* pPed)
{
    ms_bRiding = false;
    ms_nPowerSince = 0;
    if (!pPed)
    {
        return;
    }
    if (pPed->m_pAttachedTo)
    {
        Command<Commands::DETACH_CHAR_FROM_CAR>(CPools::GetPedRef(pPed));
    }
    pPed->m_bUsesCollision = 1;
    TheCamera.ClearPlayerWeaponMode();
    ms_nProtectedUntil = std::max<uint32_t>(GetTickCount() + PROTECTION_MS, 1);
}

void CTeamRide::ProcessLocal()
{
    uint32_t now = GetTickCount();
    CPlayerPed* pPed = FindPlayerPed(0);

    if (ms_nProtectedUntil != 0 && static_cast<int32_t>(now - ms_nProtectedUntil) >= 0)
    {
        ms_nProtectedUntil = 0;
        Protect(PROTECTION_RIDE, false);
    }

    const auto* pSeat = CLocalPlayer::m_bIsHost ? nullptr : FindSeat(CNetworkPlayerManager::m_localPlayerId);
    if (!pSeat)
    {
        if (ms_bRiding)
        {
            Detach(pPed);
        }
        return;
    }
    if (!IsUsable(pPed) || CCutsceneMgr::ms_running || CTeamDance::IsPlaying())
    {
        return;
    }

    CEntity* pEntity = GetEntity();
    if (!pEntity || IsDestroyed(pEntity))
    {
        if (ms_bRiding)
        {
            Detach(pPed);
        }
        return;
    }
    if (pPed->m_pAttachedTo == pEntity)
    {
        return;
    }

    static uint32_t triedAt = 0;
    if (now - triedAt < RETRY_MS)
    {
        return;
    }
    triedAt = now;
    if (!LoadWeapon(ms_state.weapon))
    {
        return;
    }
    LeaveVehicle(pPed);
    Attach(pPed, pEntity, *pSeat);
}

// The game puts the attached ones in their place in each frame, so the other players are attached here too: their positions come
// only 20 times per second, and at this speed they would be left behind. Not with the function of the game, it changes the camera
void CTeamRide::ProcessOthers()
{
    CEntity* pEntity = GetEntity();
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (!pPed)
        {
            continue;
        }
        const auto* pSeat = FindSeat(pNetworkPlayer->m_playerId);
        auto it = std::find(ms_aAttached.begin(), ms_aAttached.end(), pNetworkPlayer->m_playerId);

        if (pSeat && pEntity && !IsDestroyed(pEntity) && IsUsable(pPed) && !IsInVehicle(pPed))
        {
            if (pPed->m_pAttachedTo != pEntity)
            {
                if (pPed->m_pAttachedTo)
                {
                    pPed->m_pAttachedTo->CleanUpOldReference(reinterpret_cast<CEntity**>(&pPed->m_pAttachedTo));
                }
                pPed->m_pAttachedTo = static_cast<CPhysical*>(pEntity);
                pEntity->RegisterReference(reinterpret_cast<CEntity**>(&pPed->m_pAttachedTo));
            }
            pPed->m_vecTurretOffset = pSeat->offset;
            GetSide(pPed) = static_cast<uint16_t>(pSeat->side);
            pPed->m_fTurretAngleB = FULL_CIRCLE;  // where he looks comes from his game
            pPed->m_nTurretPosnMode = 0;
            pPed->m_bUsesCollision = 0;
            pPed->m_nAreaCode = pEntity->m_nAreaCode;
            if (it == ms_aAttached.end())
            {
                ms_aAttached.push_back(pNetworkPlayer->m_playerId);
            }
        }
        else if (it != ms_aAttached.end())
        {
            if (pPed->m_pAttachedTo)
            {
                pPed->m_pAttachedTo->CleanUpOldReference(reinterpret_cast<CEntity**>(&pPed->m_pAttachedTo));
                pPed->m_pAttachedTo = nullptr;
            }
            pPed->m_bUsesCollision = 1;
            ms_aAttached.erase(it);
        }
    }

    // the ones who have left
    ms_aAttached.erase(std::remove_if(ms_aAttached.begin(), ms_aAttached.end(),
                           [](playerid_t playerid) { return !CNetworkPlayerManager::GetPlayer(playerid); }),
        ms_aAttached.end());
}

static int GetPower(uint32_t since)
{
    uint32_t phase = (GetTickCount() - since) % (POWER_PERIOD_MS * 2);
    if (phase > POWER_PERIOD_MS)
    {
        phase = POWER_PERIOD_MS * 2 - phase;
    }
    return static_cast<int>(phase * 100 / POWER_PERIOD_MS);
}

void CTeamRide::ProcessThrow()
{
    CEntity* pEntity = GetEntity();
    if (!ms_bRiding || !ms_state.canThrowBoxes || !pEntity)
    {
        ms_nPowerSince = 0;
        return;
    }

    uint32_t now = GetTickCount();
    CPad* pPad = CPad::GetPad(0);
    bool isPressed = pPad->DisablePlayerControls == 0 && pPad->NewState.ButtonCircle != 0;
    if (isPressed)
    {
        if (ms_nPowerSince == 0 && now - ms_nThrownAt >= THROW_COOLDOWN_MS)
        {
            ms_nPowerSince = std::max<uint32_t>(now, 1);
        }
        return;
    }
    if (ms_nPowerSince == 0)
    {
        return;
    }

    int power = GetPower(ms_nPowerSince);
    ms_nPowerSince = 0;
    if (power <= MIN_POWER)
    {
        return;
    }
    ms_nThrownAt = now;

    const CCam& camera = TheCamera.m_aCams[TheCamera.m_nActiveCam];
    Packets::Team::Action packet{};
    packet.action = ACTION_THROW_BOX;
    packet.value = power;
    packet.position = camera.m_vecSource - pEntity->GetPosition();  // the train isn't in the same place in all the games
    packet.direction = camera.m_vecFront;
    GetPacketFactory().Send(packet);
}

void CTeamRide::Process()
{
    if (CLocalPlayer::m_bIsHost)
    {
        ProcessHost();
    }
    else if (ms_state.id != 0 && GetTickCount() - ms_nHeardAt > LOST_MS)
    {
        ms_state = Packets::Team::Ride();
    }
    ProcessLocal();
    ProcessOthers();
    ProcessThrow();
}

void CTeamRide::HandlePacket(const Packets::Team::Ride& packet)
{
    if (CLocalPlayer::m_bIsHost)
    {
        return;
    }
    if (packet.id != 0)
    {
        for (int i = 0; i < packet.seatCount; i++)
        {
            if (!IsSane(packet.seats[i].offset, 60.0f))
            {
                return;
            }
        }
        if (!IsSane(packet.limit, 10.0f) || !IsSane(packet.viewHeading, 1000.0f) || !IsSane(packet.viewLimit, 1000.0f))
        {
            return;
        }
    }
    bool isViewNew = packet.id != 0 && packet.id == ms_state.id && packet.hasView && !ms_state.hasView;
    ms_state = packet;
    ms_nHeardAt = GetTickCount();
    if (isViewNew && ms_bRiding)
    {
        Command<Commands::SET_HEADING_FOR_ATTACHED_PLAYER>(0, ms_state.viewHeading, ms_state.viewLimit);
    }
}

// Not the host any more, or the connection is lost: everybody is on his own
void CTeamRide::Reset()
{
    ms_state = Packets::Team::Ride();
    ms_nGatherAt = 0;
    ProcessOthers();
    if (ms_bRiding)
    {
        Detach(FindPlayerPed(0));
    }
}

void CTeamRide::Draw()
{
    if (!ms_bRiding)
    {
        return;
    }
    if (ms_state.canThrowBoxes)
    {
        DrawPanel({L"{63c7e8}Manten\u00E9 disparar {ffffff}y solt\u00E1 para tirarle una caja a Ryder"},
            ms_nPowerSince != 0 ? std::max(GetPower(ms_nPowerSince) / 100.0f, 0.02f) : 0.0f);
    }
    else if (ms_state.weapon != WEAPON_UNARMED && GetTickCount() - ms_nAttachedAt < HINT_MS)
    {
        DrawPanel({L"{63c7e8}Todos arriba{ffffff}: apunt\u00E1 con el mouse y dispar\u00E1"}, 0.0f);
    }
}
