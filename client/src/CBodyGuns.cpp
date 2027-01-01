#include "stdafx.h"
#include "CBodyGuns.h"
#include "CFirstPerson.h"
#include "CHalfLife.h"
#include "CModLog.h"
#include <array>
#include <map>

using Weapons = std::array<int, Packets::Emotes::PlayerWeapons::SLOTS>;

static constexpr uint32_t LOOK_EVERY_MS = 300;
static constexpr uint32_t TELL_EVERY_MS = 9000;  // for the ones who have just come
static constexpr float SEEN_FROM = 55.0f;        // m

struct SCarried
{
    playerid_t playerid;
    Weapons aWeapons{};
};

static Weapons aMine{};
static std::vector<SCarried> aOthers;

// Whoever doesn't like them doesn't see them, neither his own ones nor the ones of the others. The others go on seeing them

enum eSeen
{
    SEEN_NONE,
    SEEN_WAIST,  // all but the ones on the back
    SEEN_ALL,
    SEEN_UNREAD = -1,
};

static constexpr const char* SEEN_FILE = "CoopAndreas_armas.txt";
static int nSeen = SEEN_UNREAD;

static int GetSeen()
{
    if (nSeen == SEEN_UNREAD)
    {
        std::ifstream file(CModLog::GetGameDir() + SEEN_FILE);
        int seen = SEEN_ALL;
        nSeen = file >> seen && seen >= SEEN_NONE && seen <= SEEN_ALL ? seen : SEEN_ALL;
    }
    return nSeen;
}

// Where each thing hangs. The offset and the turns, in degrees, are the ones of the bone

struct SHanger
{
    int bone = 0;
    float place[3]{};
    float turn[3]{};
    float size = 1.0f;
};

static constexpr int BONE_WAIST = 1;
static constexpr int BONE_LOIN = 2;
static constexpr int BONE_BACK = 3;
static constexpr int BONE_LEFT_THIGH = 41;
static constexpr int BONE_RIGHT_THIGH = 51;

static constexpr int BACK_PLACES = 3;
static constexpr SHanger aBack[BACK_PLACES] = {
    {BONE_BACK, {0.24f, -0.12f, -0.12f}, {180.0f, 162.0f, 2.0f}},
    {BONE_BACK, {0.20f, -0.17f, 0.08f}, {180.0f, 198.0f, 2.0f}},
    {BONE_BACK, {0.28f, -0.22f, 0.0f}, {180.0f, 180.0f, 2.0f}},
};
static constexpr SHanger PISTOL = {BONE_RIGHT_THIGH, {0.05f, -0.08f, 0.08f}, {295.0f, 25.0f, 351.0f}};
static constexpr SHanger SMALL_GUN = {BONE_LEFT_THIGH, {0.1f, 0.0f, -0.065f}, {290.0f, 30.0f, 0.0f}};
static constexpr SHanger SAWNOFF = {BONE_LOIN, {-0.02f, -0.15f, 0.2f}, {0.0f, 78.0f, 0.0f}};
static constexpr SHanger GRENADE = {BONE_WAIST, {0.06f, 0.13f, 0.09f}, {0.0f, 90.0f, 0.0f}, 0.85f};
static constexpr SHanger SWORD = {BONE_BACK, {0.32f, -0.142f, 0.03f}, {10.0f, 249.0f, 0.0f}};
static constexpr SHanger BLADE = {BONE_LEFT_THIGH, {0.28f, 0.1f, -0.02f}, {295.0f, 135.0f, 351.0f}, 0.87f};
static constexpr SHanger TRUNCHEON = {BONE_LEFT_THIGH, {0.02f, 0.0f, -0.13f}, {0.0f, 90.0f, 0.0f}};
static constexpr SHanger PRESENT = {BONE_WAIST, {0.12f, -0.15f, -0.09f}, {0.0f, -80.0f, 0.0f}};

enum eCarriedSlot
{
    SLOT_CLUBS = 1,
    SLOT_PISTOLS = 2,
    SLOT_SHOTGUNS = 3,
    SLOT_SMALL_GUNS = 4,
    SLOT_RIFLES = 5,
    SLOT_SNIPERS = 6,
    SLOT_HEAVY = 7,
    SLOT_THROWN = 8,
    SLOT_PRESENTS = 10,
};

// The models. One of each is enough, it is drawn as many times as it is needed

struct SGunModel
{
    RpClump* pClump = nullptr;
    uint32_t askedAt = 0;
};

static std::map<int, SGunModel> aModels;

static RwObject* HideAtomic(RwObject* pObject, void*)
{
    reinterpret_cast<RpAtomic*>(pObject)->object.object.flags = 0;
    return pObject;
}

static RpClump* GetClump(int weapon)
{
    const int model = CUtil::GetWeaponModelById(static_cast<unsigned char>(weapon));
    if (model <= 0)
    {
        return nullptr;
    }
    SGunModel& gun = aModels[model];
    if (gun.pClump)
    {
        return gun.pClump;
    }
    CBaseModelInfo* pInfo = CModelInfo::GetModelInfo(model);
    if (!pInfo || CStreaming::ms_aInfoForModel[model].m_nLoadState != LOADSTATE_LOADED || !pInfo->m_pRwObject)
    {
        if (gun.askedAt == 0 || GetTickCount() - gun.askedAt > 1500)
        {
            gun.askedAt = std::max<uint32_t>(GetTickCount(), 1);
            CStreaming::RequestModel(model, eStreamingFlags::GAME_REQUIRED);
        }
        return nullptr;
    }
    RwObject* pObject = pInfo->CreateInstance();
    if (!pObject || pObject->type != rpCLUMP)
    {
        return nullptr;
    }
    pInfo->AddRef();  // it stays in the memory as long as it is used here
    gun.pClump = reinterpret_cast<RpClump*>(pObject);
    if (RwFrame* pFlash = CClumpModelInfo::GetFrameFromName(gun.pClump, "gunflash"))
    {
        RwFrameForAllObjects(pFlash, HideAtomic, nullptr);
    }
    return gun.pClump;
}

// first around z, then around y and x, and then it is moved: like the scripts which put things on a bone
static RwMatrix GetHanging(const SHanger& hanger, const RwMatrix& bone)
{
    static constexpr float TO_RADIANS = static_cast<float>(M_PI) / 180.0f;
    const float cx = std::cos(hanger.turn[0] * TO_RADIANS);
    const float sx = std::sin(hanger.turn[0] * TO_RADIANS);
    const float cy = std::cos(hanger.turn[1] * TO_RADIANS);
    const float sy = std::sin(hanger.turn[1] * TO_RADIANS);
    const float cz = std::cos(hanger.turn[2] * TO_RADIANS);
    const float sz = std::sin(hanger.turn[2] * TO_RADIANS);
    const float aX[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, cx, sx}, {0.0f, -sx, cx}};
    const float aY[3][3] = {{cy, 0.0f, -sy}, {0.0f, 1.0f, 0.0f}, {sy, 0.0f, cy}};
    const float aZ[3][3] = {{cz, sz, 0.0f}, {-sz, cz, 0.0f}, {0.0f, 0.0f, 1.0f}};
    float aTurn[3][3]{};
    for (int row = 0; row < 3; row++)
    {
        for (int column = 0; column < 3; column++)
        {
            for (int i = 0; i < 3; i++)
            {
                for (int j = 0; j < 3; j++)
                {
                    aTurn[row][column] += aZ[row][i] * aY[i][j] * aX[j][column];
                }
            }
        }
    }
    const auto along = [&bone](const float* way, float size)
    {
        return RwV3d{(bone.right.x * way[0] + bone.up.x * way[1] + bone.at.x * way[2]) * size,
            (bone.right.y * way[0] + bone.up.y * way[1] + bone.at.y * way[2]) * size,
            (bone.right.z * way[0] + bone.up.z * way[1] + bone.at.z * way[2]) * size};
    };
    RwMatrix matrix{};
    matrix.right = along(aTurn[0], hanger.size);
    matrix.up = along(aTurn[1], hanger.size);
    matrix.at = along(aTurn[2], hanger.size);
    const RwV3d moved = along(hanger.place, 1.0f);
    matrix.pos = {bone.pos.x + moved.x, bone.pos.y + moved.y, bone.pos.z + moved.z};
    RwMatrixUpdate(&matrix);
    return matrix;
}

static void Hang(int weapon, const SHanger& hanger, RpHAnimHierarchy* pHierarchy, const RwMatrix* pBones)
{
    const int index = RpHAnimIDGetIndex(pHierarchy, hanger.bone);
    RpClump* pClump = index >= 0 && index < pHierarchy->numNodes ? GetClump(weapon) : nullptr;
    if (!pClump)
    {
        return;
    }
    const RwMatrix matrix = GetHanging(hanger, pBones[index]);
    RwFrame* pFrame = static_cast<RwFrame*>(pClump->object.parent);
    RwFrameTransform(pFrame, &matrix, rwCOMBINEREPLACE);
    RwFrameUpdateObjects(pFrame);
    RpClumpRender(pClump);
}

static bool IsLongClub(int weapon)
{ return weapon != WEAPON_KNIFE && weapon != WEAPON_NIGHTSTICK && weapon != WEAPON_BRASSKNUCKLE; }

static void DrawOn(CPlayerPed* pPed, const Weapons& aWeapons)
{
    RpHAnimHierarchy* pHierarchy = GetAnimHierarchyFromSkinClump(pPed->m_pRwClump);
    const RwMatrix* pBones = pHierarchy ? RpHAnimHierarchyGetMatrixArray(pHierarchy) : nullptr;
    if (!pBones)
    {
        return;
    }
    const int inHand = pPed->m_aWeapons[pPed->m_nActiveWeaponSlot].m_eWeaponType;
    const auto get = [&](int slot) { return aWeapons[slot] != inHand ? aWeapons[slot] : 0; };
    plugin::CallVirtualMethodAndReturn<bool, 19, CEntity*>(pPed);  // SetupLighting

    // there is a bag on his back
    const bool isBackFree = GetSeen() == SEEN_ALL && inHand != WEAPON_PARACHUTE && !(pPed->m_pIntelligence && pPed->m_pIntelligence->GetTaskJetPack());
    int used = 0;
    for (int slot : {SLOT_RIFLES, SLOT_HEAVY, SLOT_SHOTGUNS, SLOT_SNIPERS})
    {
        const int weapon = get(slot);
        if (weapon == 0)
        {
            continue;
        }
        if (weapon == WEAPON_SAWNOFF)
        {
            Hang(weapon, SAWNOFF, pHierarchy, pBones);
        }
        else if (isBackFree && used < BACK_PLACES)
        {
            SHanger hanger = aBack[used++];
            if (weapon == WEAPON_RLAUNCHER || weapon == WEAPON_RLAUNCHER_HS)
            {
                hanger.place[0] = 0.08f;  // it is as long behind the hand as before it
            }
            Hang(weapon, hanger, pHierarchy, pBones);
        }
    }
    if (const int club = get(SLOT_CLUBS))
    {
        if (!IsLongClub(club))
        {
            Hang(club, club == WEAPON_KNIFE ? BLADE : TRUNCHEON, pHierarchy, pBones);
        }
        else if (isBackFree)
        {
            SHanger hanger = SWORD;
            hanger.place[1] -= 0.045f * std::max(used - 1, 0);  // over the others
            Hang(club, hanger, pHierarchy, pBones);
        }
    }
    static constexpr std::pair<int, const SHanger*> aWaist[] = {
        {SLOT_PISTOLS, &PISTOL}, {SLOT_SMALL_GUNS, &SMALL_GUN}, {SLOT_THROWN, &GRENADE}, {SLOT_PRESENTS, &PRESENT}};
    for (const auto& [slot, pHanger] : aWaist)
    {
        if (const int weapon = get(slot))
        {
            Hang(weapon, *pHanger, pHierarchy, pBones);
        }
    }
}

static bool CanBeSeen(CPlayerPed* pPed)
{
    if (!pPed || !pPed->m_pRwClump || !pPed->m_matrix || !pPed->m_bIsVisible || !pPed->GetIsOnScreen())
    {
        return false;
    }
    if (pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle)
    {
        const eVehicleType type = CUtil::GetVehicleType(pPed->m_pVehicle);
        if (type != VEHICLE_BIKE && type != VEHICLE_BMX && type != VEHICLE_QUAD)
        {
            return false;  // they would come out through the seat
        }
    }
    const CVector way = pPed->GetPosition() - TheCamera.GetPosition();
    return way.x * way.x + way.y * way.y + way.z * way.z < SEEN_FROM * SEEN_FROM;
}

static void DrawEverybody()
{
    if (CCutsceneMgr::ms_running || GetSeen() == SEEN_NONE)
    {
        return;
    }
    RwRenderStateSet(rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATEFOGENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA));
    CPlayerPed* pMe = FindPlayerPed(0);
    if (!CFirstPerson::IsActive() && CanBeSeen(pMe))
    {
        DrawOn(pMe, aMine);
    }
    for (const SCarried& carried : aOthers)
    {
        CNetworkPlayer* pNetworkPlayer = CNetworkPlayerManager::GetPlayer(carried.playerid);
        if (pNetworkPlayer && CanBeSeen(pNetworkPlayer->m_pPed))
        {
            DrawOn(pNetworkPlayer->m_pPed, carried.aWeapons);
        }
    }
}

static uintptr_t RenderWeaponPedsForPC_ptr;

static void __cdecl RenderWeaponPedsForPC_Hook()
{
    // with the physics of Half-Life he has got another one in front of his eyes
    CPlayerPed* pPed = FindPlayerPed(0);
    const bool isHidden = pPed && CHalfLife::IsHidden(pPed);
    RwObject* pWeapon = isHidden ? pPed->m_pWeaponObject : nullptr;
    if (isHidden)
    {
        pPed->m_pWeaponObject = nullptr;
    }
    plugin::CallDyn(RenderWeaponPedsForPC_ptr);
    if (isHidden)
    {
        pPed->m_pWeaponObject = pWeapon;
    }
    DrawEverybody();
}

void CBodyGuns::Init()
{
    // RenderScene -> CVisibilityPlugins::RenderWeaponPedsForPC, what they have got in their hands
    RenderWeaponPedsForPC_ptr = injector::GetBranchDestination(0x53EAC4).as_int();
    patch::RedirectCall(0x53EAC4, RenderWeaponPedsForPC_Hook);
}

void CBodyGuns::Process()
{
    static uint32_t nLookedAt = 0;
    static uint32_t nToldAt = 0;
    const uint32_t now = GetTickCount();
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || now - nLookedAt < LOOK_EVERY_MS)
    {
        return;
    }
    nLookedAt = now;
    Weapons aNow{};
    for (int slot = 0; slot < static_cast<int>(aNow.size()); slot++)
    {
        const CWeapon& weapon = pPed->m_aWeapons[slot];
        const int type = static_cast<int>(weapon.m_eWeaponType);
        const bool isThere = type > 0 && type <= Packets::Emotes::PlayerWeapons::MAX_WEAPON &&
                             (slot < SLOT_PISTOLS || slot > SLOT_THROWN || weapon.m_nTotalAmmo > 0);
        aNow[slot] = isThere ? type : 0;
    }
    const bool hasChanged = aNow != aMine;
    aMine = aNow;
    if (!CNetwork::m_bAuthenticated)
    {
        aOthers.clear();
        return;
    }
    aOthers.erase(std::remove_if(aOthers.begin(), aOthers.end(),
                      [](const SCarried& carried) { return !CNetworkPlayerManager::GetPlayer(carried.playerid); }),
        aOthers.end());
    if (hasChanged || now - nToldAt > TELL_EVERY_MS)
    {
        nToldAt = now;
        Packets::Emotes::PlayerWeapons packet{};
        std::copy(aMine.begin(), aMine.end(), packet.weapons);
        GetPacketFactory().Send(packet);
    }
}

void CBodyGuns::HandlePacket(const Packets::Emotes::PlayerWeapons& packet)
{
    const playerid_t playerid = packet.senderPlayerid.value;
    auto it = std::find_if(aOthers.begin(), aOthers.end(), [&](const SCarried& carried) { return carried.playerid == playerid; });
    if (it == aOthers.end())
    {
        aOthers.push_back({playerid});
        it = aOthers.end() - 1;
    }
    std::copy(std::begin(packet.weapons), std::end(packet.weapons), it->aWeapons.begin());
}

bool CBodyGuns::HandleChatMessage(const std::wstring& text)
{
    const bool isOnlyBack = _wcsicmp(text.c_str(), L"/armas espalda") == 0;
    if (!isOnlyBack && _wcsicmp(text.c_str(), L"/armas") != 0)
    {
        return false;
    }
    if (isOnlyBack)
    {
        nSeen = GetSeen() == SEEN_WAIST ? SEEN_ALL : SEEN_WAIST;
    }
    else
    {
        nSeen = GetSeen() == SEEN_NONE ? SEEN_ALL : SEEN_NONE;
    }
    std::ofstream(CModLog::GetGameDir() + SEEN_FILE, std::ios::trunc) << nSeen << '\n';
    static constexpr const char* aAnswers[] = {
        "{63c7e8}[Armas] {ffffff}No se ven en el cuerpo. /armas para volver a verlas",
        "{63c7e8}[Armas] {ffffff}Se ven solo las de la cintura. /armas espalda para verlas todas",
        "{63c7e8}[Armas] {ffffff}Se ven todas. /armas las saca, /armas espalda saca solo las de la espalda",
    };
    CChat::AddMessage(aAnswers[nSeen]);
    return true;
}
