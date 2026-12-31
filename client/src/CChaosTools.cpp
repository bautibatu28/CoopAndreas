#include "stdafx.h"
#include "CChaosTools.h"
#include "CTeamUtil.h"
#include "CChaosShield.h"
#include "CChaosSync.h"
#include "CModLog.h"
#include "CUnicode.h"
#include "network/packets/chaos.h"

using namespace ChaosTools;

static constexpr int PED_CREATED_BY_GAME = 1;

static constexpr int MIN_FREE_VEHICLES = 35;  // out of 110
static constexpr uint32_t FALL_PROOF_MAX_MS = 25000;

static int nPower = ChaosShared::POWER_CALM;

float ChaosTools::GetPower()
{
    static constexpr float aPowers[ChaosShared::POWER_COUNT] = {1.0f, 1.6f, 2.2f};
    return aPowers[nPower];
}

void ChaosTools::SetPower(int power)
{ nPower = std::clamp(power, 0, ChaosShared::POWER_COUNT - 1); }

uint32_t ChaosTools::GetDuration(const SChaosEffect& effect)
{
    static constexpr uint32_t MIN_MS = 12000;
    static constexpr uint32_t MAX_MS = 75000;
    static constexpr float aLonger[ChaosShared::POWER_COUNT] = {1.0f, 1.6f, 2.0f};
    static constexpr int aExact[] = {129, 142, 143, 148, 149};  // they count the time by themselves

    // not the ones which cover the screen or take the controls away, they would be only annoying
    const bool canBeLonger = effect.group == CHAOS_GROUP_NONE || effect.group == CHAOS_GROUP_GRAVITY ||
                             effect.group == CHAOS_GROUP_VEHICLES || effect.group == CHAOS_GROUP_VEHICLE_LOOK ||
                             effect.group == CHAOS_GROUP_SIZE || effect.group == CHAOS_GROUP_PEDS ||
                             effect.group == CHAOS_GROUP_PLACE || effect.group == CHAOS_GROUP_SKIN;
    if (!canBeLonger || effect.durationMs < MIN_MS || effect.durationMs >= MAX_MS ||
        std::find(std::begin(aExact), std::end(aExact), effect.id) != std::end(aExact))
    {
        return effect.durationMs;
    }
    return std::min(static_cast<uint32_t>(effect.durationMs * aLonger[nPower]), MAX_MS);
}

// The player

CPlayerPed* ChaosTools::GetPlayer()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    return pPed && pPed->m_matrix && pPed->m_pIntelligence && pPed->m_pPlayerData && pPed->IsAlive() ? pPed : nullptr;
}

bool ChaosTools::IsInVehicle(CPed* pPed)
{ return pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle; }

CVehicle* ChaosTools::GetDrivenVehicle(CPed* pPed)
{ return IsInVehicle(pPed) && pPed->m_pVehicle->m_pDriver == pPed ? pPed->m_pVehicle : nullptr; }

bool ChaosTools::IsSwimming(CPed* pPed)
{ return pPed->m_pIntelligence->GetTaskSwim() != nullptr; }

float ChaosTools::GetDistance(const CVector& a, const CVector& b)
{ return (a - b).Magnitude(); }

// the other players and this one, only the ones who are alive
std::vector<std::pair<uint32_t, CPlayerPed*>> ChaosTools::GetPlayers()
{
    std::vector<std::pair<uint32_t, CPlayerPed*>> aPlayers;
    if (CPlayerPed* pPed = GetPlayer())
    {
        aPlayers.emplace_back(CNetworkPlayerManager::m_localPlayerId.value(), pPed);
    }
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (pPed && pPed->m_matrix && pPed->m_pIntelligence && pPed->IsAlive())
        {
            aPlayers.emplace_back(pNetworkPlayer->m_playerId.value(), pPed);
        }
    }
    std::sort(aPlayers.begin(), aPlayers.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    return aPlayers;
}

std::vector<playerid_t> ChaosTools::GetEverybody()
{
    std::vector<playerid_t> aIds = {CNetworkPlayerManager::m_localPlayerId};
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        aIds.push_back(pNetworkPlayer->m_playerId);
    }
    std::sort(aIds.begin(), aIds.end(), [](const playerid_t& a, const playerid_t& b) { return a.value() < b.value(); });
    return aIds;
}

bool ChaosTools::IsMe(const playerid_t& playerid)
{ return playerid.valid() && playerid == CNetworkPlayerManager::m_localPlayerId; }

CPlayerPed* ChaosTools::FindPed(const playerid_t& playerid)
{
    if (IsMe(playerid))
    {
        return GetPlayer();
    }
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid);
    CPlayerPed* pPed = pNetworkPlayer ? pNetworkPlayer->m_pPed : nullptr;
    return pPed && pPed->m_matrix && pPed->m_pIntelligence && pPed->m_pPlayerData ? pPed : nullptr;
}

std::wstring ChaosTools::GetName(const playerid_t& playerid)
{
    if (IsMe(playerid))
    {
        return CUnicode::ConvertUtf8ToUtf16(CLocalPlayer::m_Name);
    }
    CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(playerid);
    return pNetworkPlayer ? CUnicode::ConvertUtf8ToUtf16(pNetworkPlayer->GetName()) : L"?";
}

CPlayerPed* ChaosTools::FindNearestPlayer(const CVector& position, float maxDistance, CVehicle* pNotInVehicle)
{
    CPlayerPed* pNearest = nullptr;
    for (const auto& player : GetPlayers())
    {
        if (pNotInVehicle && IsInVehicle(player.second) && player.second->m_pVehicle == pNotInVehicle)
        {
            continue;
        }
        float distance = GetDistance(player.second->GetPosition(), position);
        if (distance < maxDistance)
        {
            maxDistance = distance;
            pNearest = player.second;
        }
    }
    return pNearest;
}

// Nobody would survive most of the effects otherwise. It is kept until the player is on the ground again

static uint32_t nFallProofUntil = 0;
static bool bBlastProof = false;
static uint32_t nBlastProofUntil = 0;
static bool bFallProof = false;
static bool bInvincible = false;
static bool bProofsChanged = false;
static bool aSavedProofs[5];

void ChaosTools::SetInvincible(bool isInvincible)
{ bInvincible = isInvincible; }

void ChaosTools::ProtectFromFall(uint32_t durationMs)
{
    uint32_t until = GetTickCount() + durationMs;
    if (!bFallProof || static_cast<int32_t>(until - nFallProofUntil) > 0)
    {
        nFallProofUntil = until;
    }
    bFallProof = true;
}

void ChaosTools::ProtectFromBlasts(uint32_t durationMs)
{
    nBlastProofUntil = GetTickCount() + durationMs;
    bBlastProof = true;
    ProcessProofs();
}

// CPlayerInfo::MakePlayerSafe sets them too, as long as the player can't move, and puts them back to 0 when he can. If those were
// taken for his own ones, he would be invincible for ever after a scene
static bool AreProofsOfTheGame()
{
    static constexpr int MADE_SAFE = 0x20;
    return (CPad::GetPad(0)->DisablePlayerControls & MADE_SAFE) != 0 || TeamUtil::IsProtected();
}

void ChaosTools::ProcessProofs()
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->m_pIntelligence)
    {
        return;
    }
    auto& flags = pPed->m_nPhysicalFlags;

    if (bFallProof)
    {
        int32_t passed = static_cast<int32_t>(GetTickCount() - nFallProofUntil);
        bool isDown = pPed->m_nPedFlags.bIsStanding || pPed->m_nPedFlags.bInVehicle || IsSwimming(pPed) || !pPed->IsAlive();
        if (passed > static_cast<int32_t>(FALL_PROOF_MAX_MS) || (passed > 0 && isDown))
        {
            bFallProof = false;
        }
    }

    if (bBlastProof && static_cast<int32_t>(GetTickCount() - nBlastProofUntil) > 0)
    {
        bBlastProof = false;
    }

    const bool isNeeded = bFallProof || bInvincible || bBlastProof;
    const bool isSafe = AreProofsOfTheGame();
    if (isNeeded && !bProofsChanged)
    {
        aSavedProofs[0] = !isSafe && flags.bCollisionProof;
        aSavedProofs[1] = !isSafe && flags.bBulletProof;
        aSavedProofs[2] = !isSafe && flags.bFireProof;
        aSavedProofs[3] = !isSafe && flags.bMeleeProof;
        aSavedProofs[4] = !isSafe && flags.bExplosionProof;
    }
    if (isNeeded || bProofsChanged)
    {
        const bool isWhole = bInvincible || isSafe;
        flags.bCollisionProof = isNeeded || isSafe || aSavedProofs[0] ? 1 : 0;
        flags.bBulletProof = isWhole || aSavedProofs[1] ? 1 : 0;
        flags.bFireProof = isWhole || bBlastProof || aSavedProofs[2] ? 1 : 0;
        flags.bMeleeProof = isWhole || aSavedProofs[3] ? 1 : 0;
        flags.bExplosionProof = isWhole || bBlastProof || aSavedProofs[4] ? 1 : 0;
    }
    bProofsChanged = isNeeded;
}

// Vehicles and pedestrians

bool ChaosTools::IsTrain(CVehicle* pVehicle)
{ return pVehicle->m_nVehicleType == VEHICLE_TRAIN; }

// The ones which this player moves, the others would put them back
std::vector<CVehicle*> ChaosTools::GetOwnVehicles(float maxDistance)
{
    std::vector<CVehicle*> aVehicles;
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return aVehicles;
    }
    CVector center = pPlayer->GetPosition();
    for (CNetworkVehicle* pNetworkVehicle : CNetworkVehicleManager::m_pVehicles)
    {
        CVehicle* pVehicle = pNetworkVehicle->m_pVehicle;
        if (!pVehicle || !pVehicle->m_matrix || IsTrain(pVehicle) || pVehicle->m_nStatus == STATUS_WRECKED ||
            pVehicle->m_bIsStaticWaitingForCollision || GetDistance(pVehicle->GetPosition(), center) > maxDistance)
        {
            continue;
        }
        bool isOwn = pNetworkVehicle->m_bSyncing;
        if (pVehicle->m_pDriver && pVehicle->m_pDriver->IsPlayer())
        {
            isOwn = pVehicle->m_pDriver == pPlayer;
        }
        if (isOwn)
        {
            aVehicles.push_back(pVehicle);
        }
    }
    return aVehicles;
}

std::vector<CPed*> ChaosTools::GetOwnPeds(float maxDistance, bool isInVehicle)
{
    std::vector<CPed*> aPeds;
    CPlayerPed* pPlayer = GetPlayer();
    if (!pPlayer)
    {
        return aPeds;
    }
    CVector center = pPlayer->GetPosition();
    for (CNetworkPed* pNetworkPed : CNetworkPedManager::m_pPeds)
    {
        CPed* pPed = pNetworkPed->m_pPed;
        if (pNetworkPed->m_bSyncing && IsRandomPed(pPed) && IsInVehicle(pPed) == isInVehicle &&
            GetDistance(pPed->GetPosition(), center) <= maxDistance)
        {
            aPeds.push_back(pPed);
        }
    }
    return aPeds;
}

// the parked ones don't move at all, and the traffic far away moves along its path without any physics
void ChaosTools::WakeUp(CVehicle* pVehicle)
{
    if (pVehicle->m_nStatus == STATUS_SIMPLE)
    {
        CCarCtrl::SwitchVehicleToRealPhysics(pVehicle);
    }
    if (pVehicle->m_bIsStatic)
    {
        pVehicle->SetIsStatic(false);
        pVehicle->AddToMovingList();
    }
}

bool ChaosTools::IsRandomPed(CPed* pPed)
{
    return pPed && pPed->m_matrix && pPed->m_pIntelligence && pPed->IsAlive() && !pPed->IsPlayer() &&
           pPed->m_nCreatedBy == PED_CREATED_BY_GAME;
}

void ChaosTools::Launch(CPed* pPed, float speed)
{
    if (IsInVehicle(pPed) || IsSwimming(pPed) || pPed->m_nPhysicalFlags.bAttachedToEntity)
    {
        return;
    }
    // while it is on the ground, the game doesn't let it go up
    pPed->m_nPedFlags.bIsStanding = false;
    pPed->m_nPedFlags.bWasStanding = false;
    pPed->m_vecMoveSpeed.z = std::max(pPed->m_vecMoveSpeed.z, speed);
}

void ChaosTools::Launch(CVehicle* pVehicle, float speed)
{
    WakeUp(pVehicle);
    pVehicle->m_vecMoveSpeed.z = std::max(pVehicle->m_vecMoveSpeed.z, speed);
}

float ChaosTools::GetRandom(float from, float to)
{ return from + (to - from) * static_cast<float>(rand()) / static_cast<float>(RAND_MAX); }

// the same for everybody
uint32_t ChaosTools::Roll(const SChaosRun& run, uint32_t salt)
{ return CChaosSync::Mix(CChaosSync::Mix(run.seed, 0x51A7), salt); }

float ChaosTools::Roll(const SChaosRun& run, uint32_t salt, float from, float to)
{ return from + (to - from) * static_cast<float>(Roll(run, salt) % 10000) / 9999.0f; }

// true - it is time to do it once more
bool ChaosTools::IsStep(SChaosRun& run, uint32_t intervalMs)
{
    if (run.elapsed < run.nextStepAt)
    {
        return false;
    }
    // the player who has just joined doesn't do all the previous ones at once
    run.stepCount = static_cast<int>(run.elapsed / intervalMs);
    run.nextStepAt = (run.stepCount + 1) * intervalMs;
    return true;
}

bool ChaosTools::LoadModel(int model)
{
    if (!CModelInfo::ms_modelInfoPtrs[model])
    {
        return false;
    }
    if (CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED)
    {
        return true;
    }
    unsigned char oldFlags = CStreaming::ms_aInfoForModel[model].m_nFlags;
    CStreaming::RequestModel(model, GAME_REQUIRED);
    CStreaming::LoadAllRequestedModels(false);
    if (!(oldFlags & GAME_REQUIRED))
    {
        CStreaming::SetModelIsDeletable(model);
        CStreaming::SetModelTxdIsDeletable(model);
    }
    return CStreaming::ms_aInfoForModel[model].m_nLoadState == LOADSTATE_LOADED;
}

bool ChaosTools::GiveWeapon(CPed* pPed, int weapon, int ammo)
{
    int model = CUtil::GetWeaponModelById(static_cast<unsigned char>(weapon));
    if (model <= 0 || !LoadModel(model))
    {
        return false;
    }
    if (!pPed->IsPlayer())
    {
        // not with the commands of the scripts: Rainbomizer gives another weapon there
        pPed->GiveWeapon(static_cast<eWeaponType>(weapon), ammo, true);
        pPed->SetCurrentWeapon(static_cast<eWeaponType>(weapon));
        return true;
    }
    int handle = CPools::GetPedRef(pPed);
    Command<Commands::GIVE_WEAPON_TO_CHAR>(handle, weapon, ammo);
    Command<Commands::SET_CURRENT_CHAR_WEAPON>(handle, weapon);
    return true;
}

void ChaosTools::MakeFearless(CPed* pPed)
{
    // the game loads it for its missions, but these ones aren't part of any of them. It is forgotten when a game is loaded
    static constexpr int EMPTY = 0;  // m_empty.ped
    static constexpr char THING_DECISION_MAKER = 7;
    static constexpr int PLACES = 15;  // the rest are for the missions
    static int nMaker = -1;
    if (!pPed || !pPed->m_pIntelligence)
    {
        return;
    }
    // CTheScripts::GetActualScriptThingIndex
    if (nMaker == -1 || plugin::CallAndReturn<int, 0x4839A0, int, char>(nMaker, THING_DECISION_MAKER) == -1)
    {
        const bool* pUsed = reinterpret_cast<const bool*>(0xC0B01C);  // CDecisionMakerTypes::m_bIsActive
        nMaker = -1;
        if (std::find(pUsed, pUsed + PLACES, false) != pUsed + PLACES)
        {
            Command<Commands::LOAD_CHAR_DECISION_MAKER>(EMPTY, &nMaker);
        }
        CModLog::Write("Sin miedo: caracter %d", nMaker);
    }
    Command<Commands::SET_CHAR_DECISION_MAKER>(CPools::GetPedRef(pPed), nMaker);
}

bool ChaosTools::CanCreateVehicle()
{ return static_cast<int>(CPools::ms_pVehiclePool->GetNoOfFreeSpaces()) >= MIN_FREE_VEHICLES; }

// The same as what the traffic consists of, so the game deletes it when everybody is far away
CVehicle* ChaosTools::CreateVehicle(int model, const CVector& position, float heading)
{
    if (!CanCreateVehicle() || !LoadModel(model))
    {
        return nullptr;
    }
    CVehicle* pVehicle = CCarCtrl::GetNewVehicleDependingOnCarModel(model, RANDOM_VEHICLE);
    if (!pVehicle)
    {
        return nullptr;
    }
    pVehicle->SetPosn(position);
    pVehicle->SetOrientation(0.0f, 0.0f, heading);
    pVehicle->m_nStatus = STATUS_ABANDONED;
    pVehicle->m_eDoorLock = DOORLOCK_UNLOCKED;
    CNetworkVehicle::CreateHosted(pVehicle);
    CWorld::Add(pVehicle);
    return pVehicle;
}

void ChaosTools::Explode(const CVector& position)
{
    CChaosShield::Explode(EXPLOSION_GRENADE, position, 0.6f);
}

void ChaosTools::ExplodeRocket(const CVector& position)
{
    CChaosShield::Explode(EXPLOSION_ROCKET, position, 1.1f);
}

CVector ChaosTools::GetGround(CVector position)
{
    bool isFound = false;
    const float z = CWorld::FindGroundZFor3DCoord(position.x, position.y, position.z + 25.0f, &isFound, nullptr);
    if (isFound)
    {
        position.z = z;
    }
    return position;
}

bool ChaosTools::IsOutside(CPed* pPed)
{ return pPed->m_nAreaCode == 0; }

void ChaosTools::Teleport(CPlayerPed* pPed, const CVector& position)
{
    if (IsInVehicle(pPed))
    {
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(pPed), position.x, position.y, position.z);
    }
    Command<Commands::REQUEST_COLLISION>(position.x, position.y);
    pPed->Teleport(position, false);
    pPed->UpdateRwMatrix();
}

int ChaosTools::GetParam(const SChaosRun& run)
{ return CChaosEffects::Find(run.id)->param; }

bool ChaosTools::HasWheels(CVehicle* pVehicle)
{
    eVehicleType type = CUtil::GetVehicleType(pVehicle);
    return type == VEHICLE_AUTOMOBILE || type == VEHICLE_MTRUCK || type == VEHICLE_QUAD || type == VEHICLE_BIKE;
}

// Makes what is drawn bigger or smaller along the axes of the entity, `center` stays where it is
void ChaosTools::Deform(RwMatrix* pMatrix, const CMatrix& axes, const CVector& center, const CVector& scale)
{
    auto stretch = [&](RwV3d& vector, const CVector& origin)
    {
        float x = vector.x - origin.x;
        float y = vector.y - origin.y;
        float z = vector.z - origin.z;
        float a = (x * axes.right.x + y * axes.right.y + z * axes.right.z) * scale.x;
        float b = (x * axes.up.x + y * axes.up.y + z * axes.up.z) * scale.y;
        float c = (x * axes.at.x + y * axes.at.y + z * axes.at.z) * scale.z;
        vector.x = origin.x + axes.right.x * a + axes.up.x * b + axes.at.x * c;
        vector.y = origin.y + axes.right.y * a + axes.up.y * b + axes.at.y * c;
        vector.z = origin.z + axes.right.z * a + axes.up.z * b + axes.at.z * c;
    };
    const CVector none(0.0f, 0.0f, 0.0f);
    stretch(pMatrix->right, none);
    stretch(pMatrix->up, none);
    stretch(pMatrix->at, none);
    stretch(pMatrix->pos, center);
    pMatrix->flags &= ~static_cast<RwUInt32>(rwMATRIXTYPEORTHONORMAL | rwMATRIXINTERNALIDENTITY);
}

void ChaosTools::DrawBox(float left, float top, float width, float height, const CRGBA& color)
{ CSprite2d::DrawRect(CRect(left, top, left + width, top + height), color); }
