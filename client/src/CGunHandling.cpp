#include "stdafx.h"
#include "CGunHandling.h"
#include "CModLog.h"
#include <CAnimBlendAssocGroup.h>
#include <CAnimBlendStaticAssociation.h>
#include <CWeaponInfo.h>

static CWeaponInfo* GetInfo(int weapon, int skill)
{ return CWeaponInfo::GetWeaponInfo(static_cast<eWeaponType>(weapon), static_cast<unsigned char>(skill)); }

// In data\weapon.dat whoever hasn't got enough practice with the long ones can't walk while he aims, and not until he is a master
// while he shoots. It is the same for everybody here, the practice still makes him more accurate. The heavy ones didn't let him run
// or jump either
static int LetMove()
{
    int count = 0;
    for (int weapon = WEAPON_BRASSKNUCKLE; weapon <= WEAPON_MINIGUN; weapon++)
    {
        for (int skill = WEAPSKILL_POOR; skill <= WEAPSKILL_COP; skill++)
        {
            // only these have got more than one
            if (skill != WEAPSKILL_STD && (weapon < WEAPON_PISTOL || weapon > WEAPON_TEC9))
            {
                continue;
            }
            CWeaponInfo* pInfo = GetInfo(weapon, skill);
            if (!pInfo)
            {
                continue;
            }
            const unsigned int before = *reinterpret_cast<unsigned int*>(&pInfo->m_nFlags);
            pInfo->m_nFlags.bHeavy = 0;
            if (weapon >= WEAPON_PISTOL && pInfo->m_nFlags.bCanAim && !pInfo->m_nFlags.b1stPerson && !pInfo->m_nFlags.bThrow)
            {
                pInfo->m_nFlags.bMoveAim = 1;
                pInfo->m_nFlags.bMoveFire = 1;
            }
            count += *reinterpret_cast<unsigned int*>(&pInfo->m_nFlags) != before;
        }
    }
    return count;
}

// Running as fast as he can. With something big in his hands the game plays the usual run instead. The movements are the ones of
// Liberty City Stories, in a file of our own: the ones of the game aren't touched

static constexpr const char* BLOCK_NAME = "coopcorrer";
static constexpr int MOVEMENTS = 3;
static constexpr int MAX_BLOCKS = 180;
static constexpr int MAX_ANIMATIONS = 2500;
static constexpr int ANIM_SPRINT = 2;

struct SSprint
{
    const char* group;  // the thin one, and with an f or an m at the end the fat and the strong ones
    const char* name;
    bool isOfTheGame;
};

static constexpr SSprint aSprints[] = {
    {"player2armed", "corre_larga", false},
    {"playerrocket", "corre_cohete", false},
    {"playercsaw", "corre_sierra", false},
    {"playerBBBat", "SPRINT_civi", true},
};

static std::vector<uint8_t> ReadMovements()
{
    std::ifstream file(CModLog::GetGameDir() + "CoopAndreas\\armeria\\correr.ifp", std::ios::binary);
    std::vector<uint8_t> aData((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    // the game believes whatever the file says
    uint32_t size = 0;
    uint32_t count = 0;
    if (aData.size() < 36 || memcmp(aData.data(), "ANP3", 4) != 0 || strncmp(reinterpret_cast<const char*>(aData.data()) + 8, BLOCK_NAME, 24) != 0)
    {
        return {};
    }
    memcpy(&size, aData.data() + 4, 4);
    memcpy(&count, aData.data() + 32, 4);
    return size + 8 == aData.size() && count == MOVEMENTS ? aData : std::vector<uint8_t>();
}

// The last block is the one which is thrown away after a cutscene, so it can't be done while there is one
static bool CanLoad()
{ return !CCutsceneMgr::ms_running && CCutsceneMgr::ms_cutsceneLoadStatus == 0; }

static CAnimBlock* LoadMovements()
{
    std::vector<uint8_t> aData = ReadMovements();
    if (aData.empty() || CAnimManager::ms_numAnimBlocks >= MAX_BLOCKS || CAnimManager::ms_numAnimations + MOVEMENTS >= MAX_ANIMATIONS)
    {
        CModLog::Write("Correr con armas: no se pudo cargar correr.ifp");
        return nullptr;
    }
    RwMemory memory;
    memory.start = aData.data();
    memory.length = static_cast<RwUInt32>(aData.size());
    RwStream* pStream = RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memory);
    if (!pStream)
    {
        return nullptr;
    }
    CAnimManager::LoadAnimFile(pStream, true, nullptr);
    RwStreamClose(pStream, nullptr);
    const int index = CAnimManager::GetAnimationBlockIndex(BLOCK_NAME);
    if (index < 0)
    {
        return nullptr;
    }
    CAnimManager::AddAnimBlockRef(index);  // so nobody unloads it
    CModLog::Write("Correr con armas: listo");
    return &CAnimManager::ms_aAnimBlocks[index];
}

static void SetSprint(int group, CAnimBlendHierarchy* pMovement, RpClump* pClump)
{
    // plugin-sdk gives the place where the game keeps the pointer to the groups, not the groups
    const CAnimBlendAssocGroup* pGroups = *reinterpret_cast<CAnimBlendAssocGroup* const*>(0xB4EA34);
    if (!pGroups || !pGroups[group].m_pAssociations || pGroups[group].m_nIdOffset != 0 || pGroups[group].m_nNumAnimations <= ANIM_SPRINT)
    {
        return;  // the fat and the strong ones are only there when they are needed
    }
    CAnimBlendStaticAssociation* pSprint = CAnimManager::GetAnimAssociation(group, ANIM_SPRINT);
    if (!pSprint || pSprint->m_nAnimId != ANIM_SPRINT || pSprint->m_pHeirarchy == pMovement)
    {
        return;
    }
    // the bones have to be the same ones and in the same order as in the body of whom the game has used
    const auto* pBlend = *reinterpret_cast<const char* const*>(reinterpret_cast<const char*>(pClump) + *reinterpret_cast<const int*>(0xB5F878));
    if (!pBlend || *reinterpret_cast<const int*>(pBlend + 8) != pSprint->m_nNumBlendNodes)
    {
        return;
    }
    plugin::CallMethod<0x4CE9A0, CAnimBlendStaticAssociation*>(pSprint);  // FreeSequenceArray
    plugin::CallMethod<0x4CEC20, CAnimBlendStaticAssociation*, RpClump*, CAnimBlendHierarchy*>(pSprint, pClump, pMovement);
}

static void ProcessSprint(CPlayerPed* pPed)
{
    static bool bTried = false;
    static CAnimBlock* pBlock = nullptr;
    static std::vector<std::pair<int, CAnimBlendHierarchy*>> aGroups;
    if (!bTried)
    {
        if (!CanLoad())
        {
            return;
        }
        bTried = true;
        pBlock = LoadMovements();
        CAnimBlock* pGame = CAnimManager::GetAnimationBlock("ped");
        for (int group = 0; pBlock && pGame && group < CAnimManager::ms_numAnimAssocDefinitions; group++)
        {
            const std::string name = CAnimManager::GetAnimGroupName(group);
            for (const SSprint& sprint : aSprints)
            {
                const std::string thin = sprint.group;
                if (name == thin || name == thin + "f" || name == thin + "m")
                {
                    if (CAnimBlendHierarchy* pMovement = CAnimManager::GetAnimation(sprint.name, sprint.isOfTheGame ? pGame : pBlock))
                    {
                        aGroups.emplace_back(group, pMovement);
                    }
                }
            }
        }
    }
    for (const auto& group : aGroups)
    {
        SetSprint(group.first, group.second, pPed->m_pRwClump);
    }
}

// Whoever has got a lot of muscle jogs and walks like a gorilla in the game. Here he moves like everybody else, he is still as strong
static int __cdecl GetPlayerMotionGroupToLoad_Hook()
{
    static constexpr int GROUP_PLAYER = 54;
    static constexpr int GROUP_MUSCULAR = 56;
    const int group = plugin::CallAndReturn<int, 0x5A7FB0>();
    return group == GROUP_MUSCULAR ? GROUP_PLAYER : group;
}

void CGunHandling::Init()
{
    // CClothes::RequestMotionGroupAnims and CClothes::GetDefaultPlayerMotionGroup, the only ones who ask for it
    patch::RedirectCall(0x5A8123, GetPlayerMotionGroupToLoad_Hook);
    patch::RedirectCall(0x5A81B0, GetPlayerMotionGroupToLoad_Hook);
}

void CGunHandling::Process()
{
    static uint32_t nLookedAt = 0;
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->m_pRwClump || GetTickCount() - nLookedAt < 700)
    {
        return;
    }
    nLookedAt = GetTickCount();
    static bool bDone = false;
    if (!bDone)
    {
        bDone = true;
        CModLog::Write("Armas: %d cambiadas para moverse", LetMove());
    }
    ProcessSprint(pPed);
}
