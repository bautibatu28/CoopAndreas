#include "stdafx.h"
#include "CTeamBoxes.h"
#include "CTeamRide.h"
#include "CTeamUtil.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CNetworkObject.h"
#include "CNetworkObjectManager.h"
#include <CTaskSimpleRunNamedAnim.h>

using namespace TeamShared;
using namespace TeamUtil;

// the variables of the mission of the house
static constexpr int HOUSE_BOX_COUNT = 7;
static constexpr int HOUSE_DELIVERED = 35;
static constexpr int HOUSE_LEFT = 47;     // the ones that aren't in the van yet
static constexpr int HOUSE_NEEDED = 48;
static constexpr int HOUSE_MONEY = 50;
static constexpr int HOUSE_STAGE = 51;
static constexpr int HOUSE_STAGE_STEALING = 6;
static constexpr int HOUSE_IS_TAKEN = 61;
static constexpr int HOUSE_HAS_BLIP = 81;
static constexpr int HOUSE_BLIPS = 110;
static constexpr int HOUSE_BOXES = 117;
static constexpr int HOUSE_VAN_X = 154;
static constexpr int HOUSE_VAN_Y = 155;
static constexpr float HOUSE_VAN_Z = 24.0f;
static constexpr int HOUSE_BOX_MONEY = 50;

// and of the one of the train
static constexpr int TRAIN_STAGE = 89;
static constexpr int TRAIN_STAGE_THROWING = 10;
static constexpr int TRAIN_NEXT = 109;
static constexpr int TRAIN_BOXES = 110;
static constexpr int TRAIN_MODELS = 166;
static constexpr int TRAIN_MODEL = 127;
static constexpr int TRAIN_SLOTS = 10;
static constexpr int TRAIN_ALL_BOXES = 10;

static constexpr float TAKE_DISTANCE = 1.9f;
static constexpr float VAN_DISTANCE = 2.6f;
static constexpr uint32_t CHANGE_COOLDOWN_MS = 600;
static constexpr size_t MAX_THROWS = 8;
static constexpr uint32_t HINT_MS = 6000;
static constexpr const char* CARRY_ANIM = "CRRY_PRTIAL";
static constexpr const char* CARRY_BLOCK = "CARRY";

std::map<uint32_t, CTeamBoxes::SCarrier> CTeamBoxes::ms_carriers;
std::deque<CTeamBoxes::SThrow> CTeamBoxes::ms_aThrows;
std::map<uint32_t, int> CTeamBoxes::ms_told;
std::vector<objectid_t> CTeamBoxes::ms_aCarried;

static CObject* GetBox(int local)
{
    int handle = MissionLocal(local).iParam;
    if (handle <= 0 || (handle >> 8) >= CPools::ms_pObjectPool->m_nSize)
    {
        return nullptr;
    }
    CObject* pObject = CPools::GetObject(handle);
    return pObject && pObject->m_matrix ? pObject : nullptr;
}

// The host

void CTeamBoxes::Tell(CNetworkPlayer* pNetworkPlayer, SCarrier& carrier, int value)
{
    if (carrier.sent == value)
    {
        return;
    }
    carrier.sent = value;
    Packets::Team::Action packet{};
    packet.action = ACTION_CARRY;
    packet.target = pNetworkPlayer->m_playerId;
    packet.value = value;
    GetPacketFactory().Send(packet);
    HandlePacket(packet);  // he is seen here too
}

void CTeamBoxes::Drop(CNetworkPlayer* pNetworkPlayer, SCarrier& carrier)
{
    int box = carrier.box;
    carrier.box = -1;
    carrier.changedAt = GetTickCount();
    if (pNetworkPlayer)
    {
        Tell(pNetworkPlayer, carrier, CARRY_NOTHING);
    }
    if (box < 0)
    {
        return;
    }
    MissionLocal(HOUSE_IS_TAKEN + box).iParam = 0;
    if (CObject* pObject = GetBox(HOUSE_BOXES + box))
    {
        int handle = CPools::GetObjectRef(pObject);
        CVector position = pObject->GetPosition();
        Command<Commands::DETACH_OBJECT>(handle, 0.0f, 0.0f, 0.0f, false);
        Command<Commands::SET_OBJECT_COLLISION>(handle, true);
        Command<Commands::SET_OBJECT_COORDINATES>(handle, position.x, position.y, position.z + 0.1f);
        Command<Commands::SET_OBJECT_DYNAMIC>(handle, true);
    }
}

// Only the host could carry them. The script counts the boxes by itself, here they are only added
void CTeamBoxes::ProcessHouse()
{
    bool isStealing = MissionLocal(HOUSE_STAGE).iParam == HOUSE_STAGE_STEALING;
    uint32_t now = GetTickCount();
    CVector van(MissionLocal(HOUSE_VAN_X).fParam, MissionLocal(HOUSE_VAN_Y).fParam, HOUSE_VAN_Z);

    // somebody has left with a box
    for (auto it = ms_carriers.begin(); it != ms_carriers.end();)
    {
        if (!CNetworkPlayerManager::GetPlayer(playerid_t(it->first)))
        {
            Drop(nullptr, it->second);
            it = ms_carriers.erase(it);
            continue;
        }
        ++it;
    }

    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        SCarrier& carrier = ms_carriers[pNetworkPlayer->m_playerId.value()];
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        bool isPressed = pNetworkPlayer->m_newControllerState.ButtonTriangle != 0;
        bool isJustPressed = isPressed && !carrier.wasPressed && now - carrier.changedAt >= CHANGE_COOLDOWN_MS;
        carrier.wasPressed = isPressed;

        bool canCarry = isStealing && IsUsable(pPed) && !IsInVehicle(pPed);
        if (carrier.box >= 0)
        {
            CObject* pObject = GetBox(HOUSE_BOXES + carrier.box);
            if (!canCarry || !pObject)
            {
                Drop(pNetworkPlayer, carrier);
                continue;
            }
            bool isAtVan = (pPed->GetPosition() - van).Magnitude() < VAN_DISTANCE;
            if (isJustPressed && isAtVan)
            {
                int box = carrier.box;
                carrier.box = -1;
                carrier.changedAt = now;
                Tell(pNetworkPlayer, carrier, CARRY_NOTHING);
                if (MissionLocal(HOUSE_HAS_BLIP + box).iParam == 1)
                {
                    MissionLocal(HOUSE_HAS_BLIP + box).iParam = 0;
                    Command<Commands::REMOVE_BLIP>(MissionLocal(HOUSE_BLIPS + box).iParam);
                }
                Command<Commands::DELETE_OBJECT>(CPools::GetObjectRef(pObject));
                MissionLocal(HOUSE_BOXES + box).iParam = 0;
                MissionLocal(HOUSE_IS_TAKEN + box).iParam = 1;
                MissionLocal(HOUSE_DELIVERED).iParam++;
                MissionLocal(HOUSE_MONEY).iParam += HOUSE_BOX_MONEY;
                MissionLocal(HOUSE_NEEDED).iParam--;
                MissionLocal(HOUSE_LEFT).iParam--;
                CChat::AddMessage("{63c7e8}[Mision] {ffffff}%s subio una caja. Van %d", pNetworkPlayer->GetName().c_str(),
                    MissionLocal(HOUSE_DELIVERED).iParam);
                CModLog::Write("%s subio una caja a la camioneta, quedan %d", pNetworkPlayer->GetName().c_str(),
                    MissionLocal(HOUSE_LEFT).iParam);
            }
            else if (isJustPressed)
            {
                Drop(pNetworkPlayer, carrier);
            }
            continue;
        }

        if (!canCarry)
        {
            Tell(pNetworkPlayer, carrier, CARRY_NOTHING);
            continue;
        }

        int nearest = -1;
        float nearestDistance = TAKE_DISTANCE;
        for (int i = 0; i < HOUSE_BOX_COUNT; i++)
        {
            CObject* pObject = MissionLocal(HOUSE_IS_TAKEN + i).iParam == 0 ? GetBox(HOUSE_BOXES + i) : nullptr;
            if (!pObject || pObject->m_pAttachedTo)
            {
                continue;
            }
            float distance = (pObject->GetPosition() - pPed->GetPosition()).Magnitude();
            if (distance < nearestDistance)
            {
                nearest = i;
                nearestDistance = distance;
            }
        }
        if (nearest < 0 || !isJustPressed)
        {
            Tell(pNetworkPlayer, carrier, nearest >= 0 ? CARRY_CAN_TAKE : CARRY_NOTHING);
            continue;
        }

        int handle = CPools::GetObjectRef(GetBox(HOUSE_BOXES + nearest));
        Command<Commands::SET_OBJECT_COLLISION>(handle, false);
        Command<Commands::ATTACH_OBJECT_TO_CHAR>(handle, CPools::GetPedRef(pPed), 0.0f, 0.55f, 0.2f, 0.0f, 0.0f, 0.0f);
        MissionLocal(HOUSE_IS_TAKEN + nearest).iParam = 1;  // the script leaves it alone now
        carrier.box = nearest;
        carrier.changedAt = now;
        Tell(pNetworkPlayer, carrier, CARRY_BOX);
        CModLog::Note("%s agarro la caja %d", pNetworkPlayer->GetName().c_str(), nearest);
    }
}

void CTeamBoxes::ProcessTrain()
{
    CEntity* pTrain = CTeamRide::GetEntity();
    if (MissionLocal(TRAIN_STAGE).iParam != TRAIN_STAGE_THROWING || !pTrain || Global(GLOBAL_CAUGHT_BOXES) >= TRAIN_ALL_BOXES)
    {
        ms_aThrows.clear();
        return;
    }

    // the same that the script does with the ones of the host
    while (!ms_aThrows.empty())
    {
        SThrow box = ms_aThrows.front();
        ms_aThrows.pop_front();
        int slot = MissionLocal(TRAIN_NEXT).iParam;
        if (slot < 0 || slot >= TRAIN_SLOTS)
        {
            return;
        }
        if (CObject* pOld = GetBox(TRAIN_BOXES + slot))
        {
            Command<Commands::DELETE_OBJECT>(CPools::GetObjectRef(pOld));
        }

        CVector position = pTrain->GetPosition() + box.position + box.direction;
        int handle = 0;
        Command<Commands::CREATE_OBJECT_NO_OFFSET>(MissionLocal(TRAIN_MODEL).iParam, position.x, position.y, position.z, &handle);
        MissionLocal(TRAIN_BOXES + slot).iParam = handle;
        if (!GetBox(TRAIN_BOXES + slot))
        {
            MissionLocal(TRAIN_BOXES + slot).iParam = 0;
            return;
        }
        MissionLocal(TRAIN_MODELS + slot).iParam = MissionLocal(TRAIN_MODEL).iParam;
        MissionLocal(TRAIN_NEXT).iParam = (slot + 1) % TRAIN_SLOTS;

        // metres per second here, metres per 1/50 s in the game
        CVector velocity = static_cast<CPhysical*>(pTrain)->m_vecMoveSpeed * 50.0f + box.direction * (box.power / 2.0f);
        Command<Commands::SET_OBJECT_RECORDS_COLLISIONS>(handle, true);
        Command<Commands::SET_OBJECT_DYNAMIC>(handle, true);
        Command<Commands::SET_OBJECT_COLLISION>(handle, true);
        Command<Commands::SET_OBJECT_VELOCITY>(handle, velocity.x, velocity.y, velocity.z);
    }
}

void CTeamBoxes::ProcessMission(CRunningScript* pScript)
{
    if (IsNamed(pScript, "GUNS1"))
    {
        ProcessHouse();
    }
    else if (IsNamed(pScript, "RYDER3"))
    {
        ProcessTrain();
    }
}

// Everybody

static bool IsCarryTask(CTask* pTask)
{
    return pTask && pTask->GetTaskType() == TASK_SIMPLE_NAMED_ANIM &&
           _stricmp(static_cast<CTaskSimpleRunNamedAnim*>(pTask)->m_animName, CARRY_ANIM) == 0;
}

void CTeamBoxes::ProcessArms(playerid_t playerid, CPlayerPed* pPed, bool isCarrying)
{
    if (!IsUsable(pPed))
    {
        return;
    }
    CTaskManager& taskManager = pPed->m_pIntelligence->m_TaskMgr;
    CTask* pTask = taskManager.m_aSecondaryTasks[TASK_SECONDARY_PARTIAL_ANIM];
    if (!isCarrying)
    {
        if (IsCarryTask(pTask))
        {
            pTask->MakeAbortable(pPed, ABORT_PRIORITY_URGENT, nullptr);
            taskManager.SetTaskSecondary(nullptr, TASK_SECONDARY_PARTIAL_ANIM);
        }
        return;
    }
    if (!pTask && !IsInVehicle(pPed) && LoadAnimBlock(CARRY_BLOCK))
    {
        // partial and looped
        taskManager.SetTaskSecondary(
            new CTaskSimpleRunNamedAnim(CARRY_ANIM, CARRY_BLOCK, 0x10 | 0x2, 4.0f, -1, false, false, false, false),
            TASK_SECONDARY_PARTIAL_ANIM);
    }
}

void CTeamBoxes::Process()
{
    if (CLocalPlayer::m_bIsHost && (!ms_carriers.empty() || !ms_aThrows.empty()) && !CTheScripts::IsPlayerOnAMission())
    {
        for (auto& [playerid, carrier] : ms_carriers)
        {
            if (CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid_t(playerid)))
            {
                Tell(pNetworkPlayer, carrier, CARRY_NOTHING);
            }
        }
        ms_carriers.clear();
        ms_aThrows.clear();
    }
    if (ms_told.empty() && ms_aCarried.empty())
    {
        return;
    }

    bool isOnMission = CTheScripts::IsPlayerOnAMission();
    std::vector<objectid_t> aCarried;
    bool isMeCarrying = false;
    for (auto it = ms_told.begin(); it != ms_told.end();)
    {
        playerid_t playerid(it->first);
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid);
        CPlayerPed* pPed = IsMe(playerid) ? FindPlayerPed(0) : (pNetworkPlayer ? pNetworkPlayer->m_pPed : nullptr);
        bool isCarrying = isOnMission && it->second == CARRY_BOX && pPed;
        ProcessArms(playerid, pPed, isCarrying);
        if (isCarrying)
        {
            isMeCarrying |= IsMe(playerid);
            for (CNetworkObject* pNetworkObject : CNetworkObjectManager::m_pObjects)
            {
                CObject* pObject = pNetworkObject->m_pObject;
                if (pObject && pObject->m_pAttachedTo == pPed)
                {
                    pObject->m_bUsesCollision = 0;
                    pObject->m_nAreaCode = pPed->m_nAreaCode;  // it goes out of the house with him
                    aCarried.push_back(pNetworkObject->m_objectId);
                }
            }
        }
        if (!isOnMission || !pPed || it->second == CARRY_NOTHING)
        {
            it = ms_told.erase(it);
            continue;
        }
        ++it;
    }

    for (objectid_t objectid : ms_aCarried)
    {
        CNetworkObject* pNetworkObject = CNetworkObjectManager::GetObject(objectid);
        if (pNetworkObject && pNetworkObject->m_pObject && std::find(aCarried.begin(), aCarried.end(), objectid) == aCarried.end())
        {
            pNetworkObject->m_pObject->m_bUsesCollision = 1;
        }
    }
    ms_aCarried = aCarried;

    // the same key gets into the van
    if (isMeCarrying != ms_bNoCars)
    {
        ms_bNoCars = isMeCarrying;
        CPad::GetPad(0)->bDisablePlayerEnterCar = isMeCarrying ? 1 : 0;
    }
}

void CTeamBoxes::HandlePacket(const Packets::Team::Action& packet)
{
    if (packet.action == ACTION_THROW_BOX)
    {
        CVector direction = packet.direction;
        float length = direction.Magnitude();
        if (CLocalPlayer::m_bIsHost && CTeamRide::HasSeat(packet.senderPlayerid.value) && IsSane(packet.position, 40.0f) &&
            IsSane(direction, 1.1f) && length > 0.5f && ms_aThrows.size() < MAX_THROWS)
        {
            ms_aThrows.push_back({std::clamp<int>(packet.value, 0, 100), packet.position, direction * (1.0f / length)});
        }
        return;
    }
    if (packet.action != ACTION_CARRY || !packet.target.valid())
    {
        return;
    }

    ms_told[packet.target.value()] = packet.value;
    if (IsMe(packet.target))
    {
        ms_nToldAt = GetTickCount();
        CPlayerPed* pPed = FindPlayerPed(0);
        if (packet.value == CARRY_BOX && IsUsable(pPed))
        {
            CEmoteSync::Stop();
            Command<Commands::SET_CURRENT_CHAR_WEAPON>(CPools::GetPedRef(pPed), WEAPON_UNARMED);
        }
    }
}

void CTeamBoxes::Reset()
{
    ms_carriers.clear();
    ms_aThrows.clear();
    for (auto& [playerid, told] : ms_told)
    {
        told = CARRY_NOTHING;
    }
    Process();
}

void CTeamBoxes::Draw()
{
    if (ms_told.empty() || CLocalPlayer::m_bIsHost || GetTickCount() - ms_nToldAt > HINT_MS)
    {
        return;
    }
    auto it = ms_told.find(CNetworkPlayerManager::m_localPlayerId.value());
    if (it == ms_told.end())
    {
        return;
    }
    if (it->second == CARRY_CAN_TAKE)
    {
        DrawPanel({L"{ffffff}Apret\u00E1 {63c7e8}la tecla de subir a los autos {ffffff}para agarrar la caja"}, 0.0f);
    }
    else if (it->second == CARRY_BOX)
    {
        DrawPanel({L"{ffffff}Llevala atr\u00E1s de {63c7e8}la camioneta {ffffff}y apret\u00E1 la misma tecla"}, 0.0f);
    }
}
