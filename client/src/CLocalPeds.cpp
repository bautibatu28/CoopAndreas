#include "stdafx.h"
#include "CLocalPeds.h"
#include "CChaosSync.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CModLog.h"
#include <CCivilianPed.h>

static constexpr int PLACES_FOR_OTHERS = 24;  // the players and the pedestrians of the missions go first
static constexpr int BASE_MODEL = 7;          // MALE01

static std::vector<std::pair<CPed*, int>> aPeds;  // with their handles, the place of one may be used again for another one

static std::vector<std::pair<CPed*, int>>::iterator Find(const CPed* pPed)
{ return std::find_if(aPeds.begin(), aPeds.end(), [pPed](const auto& ped) { return ped.first == pPed; }); }

bool CLocalPeds::IsOurs(const CPed* pPed)
{
    const auto it = Find(pPed);
    return pPed && it != aPeds.end() && CPools::GetPed(it->second) == pPed;
}

CPed* CLocalPeds::Create(int model, int skin, const CVector& position, float heading, int area)
{
    const bool hasSkin = skin >= 0 && CCustomSkins::Load(skin);
    const int base = hasSkin ? BASE_MODEL : model;
    if (static_cast<int>(CPools::ms_pPedPool->GetNoOfFreeSpaces()) <= PLACES_FOR_OTHERS || !ChaosTools::LoadModel(base))
    {
        return nullptr;
    }

    CChaosSync::ms_bCreatingNetworkPed = true;  // so nobody chooses another model for him
    CPed* pPed = new CCivilianPed(PED_TYPE_CIVMALE, base);
    CChaosSync::ms_bCreatingNetworkPed = false;
    if (!pPed)
    {
        return nullptr;
    }
    pPed->m_nCreatedBy = 2;  // like the ones of the missions, the game doesn't throw them away
    pPed->m_pIntelligence->SetPedDecisionMakerType(-1);
    pPed->m_pIntelligence->m_fDmRadius = 0.0f;
    pPed->m_pIntelligence->m_nDmNumPedsToScan = 0;
    pPed->SetPosn(position);
    pPed->SetOrientation(0.0f, 0.0f, heading);
    pPed->m_fCurrentRotation = pPed->m_fAimingRotation = heading;
    pPed->m_nAreaCode = static_cast<unsigned char>(area);
    CWorld::Add(pPed);
    pPed->m_bStreamingDontDelete = true;
    if (hasSkin)
    {
        // in the same way as the players get theirs
        CChaosSync::ms_bCreatingNetworkPed = true;
        pPed->DeleteRwObject();
        pPed->m_nModelIndex = static_cast<unsigned short>(-1);
        pPed->SetModelIndex(CCustomSkins::GetModel(skin));
        CChaosSync::ms_bCreatingNetworkPed = false;
    }

    const int handle = CPools::GetPedRef(pPed);
    Command<Commands::SET_CHAR_PROOFS>(handle, true, true, true, true, true);
    Command<Commands::SET_CHAR_NEVER_TARGETTED>(handle, true);
    Command<Commands::SET_CHAR_CANT_BE_DRAGGED_OUT>(handle, true);
    Command<Commands::FREEZE_CHAR_POSITION>(handle, true);
    Command<Commands::TASK_STAND_STILL>(handle, -1);
    aPeds.emplace_back(pPed, handle);
    return pPed;
}

void CLocalPeds::Destroy(CPed*& pPed)
{
    if (IsOurs(pPed))
    {
        pPed->m_bStreamingDontDelete = false;
        CWorld::Remove(pPed);
        delete pPed;
    }
    const auto it = Find(pPed);
    if (it != aPeds.end())
    {
        aPeds.erase(it);
    }
    pPed = nullptr;
}

void CLocalPeds::Reset()
{ aPeds.clear(); }

bool CLocalPeds::PlayAnim(CPed* pPed, const char* name, const char* file, float blend, bool isLooped, bool isKept)
{
    if (!Command<Commands::HAS_ANIMATION_LOADED>(file))
    {
        Command<Commands::REQUEST_ANIMATION>(file);
        return false;
    }
    Command<Commands::TASK_PLAY_ANIM_NON_INTERRUPTABLE>(CPools::GetPedRef(pPed), name, file, blend, isLooped, false, false, isKept, -1);
    return true;
}

float CLocalPeds::GetAnimPart(CPed* pPed, const char* name)
{
    const int handle = CPools::GetPedRef(pPed);
    if (!Command<Commands::IS_CHAR_PLAYING_ANIM>(handle, name))
    {
        return 1.0f;
    }
    float part = 1.0f;
    Command<Commands::GET_CHAR_ANIM_CURRENT_TIME>(handle, name, &part);
    return part;
}
