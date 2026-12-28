#include "stdafx.h"
#include "CChaosStrike.h"
#include "C3dStates.h"
#include "CChaosActions.h"
#include "CChaosTools.h"
#include "CSound.h"
#include <CCoronas.h>

using namespace ChaosTools;

static constexpr float UNITS_PER_SECOND = 50.0f;  // of m_vecMoveSpeed
static constexpr float FAR_AWAY = 220.0f;
static constexpr size_t MAX_ROCKETS = 14;
static constexpr size_t MAX_BOMBS = 10;

struct SRocket
{
    CVector from;
    CVector target;
    uint32_t startedAt = 0;  // GetTickCount
};

struct SVehicleBomb
{
    int vehicle = 0;  // handle
    uint32_t createdAt = 0;
};

static std::vector<SRocket> aRockets;
static std::vector<SVehicleBomb> aVehicleBombs;

bool CChaosStrike::CanHit(CPlayerPed* pPed)
{ return pPed && IsOutside(pPed); }

CVector CChaosStrike::Aim(CPlayerPed* pPed, float minDistance, float maxDistance)
{
    const float angle = GetRandom(0.0f, 6.28f);
    const float distance = GetRandom(minDistance, maxDistance);
    const float ahead = ROCKET_FALL_MS / 1000.0f * UNITS_PER_SECOND * 0.8f;
    const CVector speed = IsInVehicle(pPed) ? pPed->m_pVehicle->m_vecMoveSpeed : pPed->m_vecMoveSpeed;
    CVector place = pPed->GetPosition();
    place.x += speed.x * ahead + cosf(angle) * distance;
    place.y += speed.y * ahead + sinf(angle) * distance;
    return GetGround(place);
}

void CChaosStrike::AddRocket(const CVector& target)
{
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->m_matrix || aRockets.size() >= MAX_ROCKETS || GetDistance(pPed->GetPosition(), target) > FAR_AWAY)
    {
        return;
    }
    const float angle = GetRandom(0.0f, 6.28f);
    SRocket rocket;
    rocket.target = target;
    rocket.from = CVector(target.x + cosf(angle) * 26.0f, target.y + sinf(angle) * 26.0f, target.z + 85.0f);
    rocket.startedAt = GetTickCount();
    aRockets.push_back(rocket);

    const float volume = std::clamp(1.0f - GetDistance(TheCamera.GetPosition(), target) / 130.0f, 0.0f, 1.0f);
    if (volume > 0.03f)
    {
        CSound::Play(SOUND_WHISTLE, volume * 0.55f, GetRandom(0.88f, 1.15f));
    }
}

void CChaosStrike::DropRocket(const CVector& target)
{
    AddRocket(target);
    Packets::Chaos::ChaosAction packet{};
    packet.action = ChaosShared::ACTION_ROCKET;
    packet.position = target;
    GetPacketFactory().Send(packet);
}

bool CChaosStrike::DropVehicle(int model, const CVector& target, bool isBomb)
{
    if (isBomb && aVehicleBombs.size() >= MAX_BOMBS)
    {
        return false;
    }
    CVehicle* pVehicle = CreateVehicle(model, CVector(target.x, target.y, target.z + 48.0f), GetRandom(0.0f, 6.28f));
    if (!pVehicle)
    {
        return false;
    }
    WakeUp(pVehicle);
    pVehicle->m_vecMoveSpeed = CVector(0.0f, 0.0f, -0.55f);
    pVehicle->m_vecTurnSpeed = CVector(GetRandom(-0.05f, 0.05f), GetRandom(-0.05f, 0.05f), 0.0f);
    if (isBomb)
    {
        SVehicleBomb bomb;
        bomb.vehicle = CPools::GetVehicleRef(pVehicle);
        bomb.createdAt = GetTickCount();
        aVehicleBombs.push_back(bomb);
    }
    return true;
}

static void ProcessVehicleBombs()
{
    for (size_t i = 0; i < aVehicleBombs.size();)
    {
        const SVehicleBomb bomb = aVehicleBombs[i];
        CVehicle* pVehicle = CPools::GetVehicle(bomb.vehicle);
        const uint32_t age = GetTickCount() - bomb.createdAt;
        bool isGone = !pVehicle || !pVehicle->m_matrix || pVehicle->m_nStatus == STATUS_WRECKED;
        if (!isGone)
        {
            const CVector position = pVehicle->GetPosition();
            const bool hasHit = age > 400 && pVehicle->m_fDamageIntensity > 0.0f;
            if (hasHit || age > 5000 || (age > 400 && position.z < GetGround(position).z + 1.6f))
            {
                CChaosActions::ExplodeVehicle(pVehicle);
                isGone = true;
            }
        }
        if (isGone)
        {
            aVehicleBombs.erase(aVehicleBombs.begin() + i);
            continue;
        }
        i++;
    }
}

void CChaosStrike::Process()
{
    static constexpr float SHAKE_DISTANCE = 45.0f;

    for (size_t i = 0; i < aRockets.size();)
    {
        const SRocket rocket = aRockets[i];
        if (GetTickCount() - rocket.startedAt < ROCKET_FALL_MS)
        {
            i++;
            continue;
        }
        aRockets.erase(aRockets.begin() + i);
        if (!CCutsceneMgr::ms_running && CGame::currArea == 0)
        {
            ExplodeRocket(rocket.target);
            const float away = GetDistance(TheCamera.GetPosition(), rocket.target);
            if (away < SHAKE_DISTANCE)
            {
                TheCamera.CamShake(0.9f * (1.0f - away / SHAKE_DISTANCE), rocket.target.x, rocket.target.y, rocket.target.z);
            }
        }
    }
    ProcessVehicleBombs();
}

void CChaosStrike::Reset()
{
    aRockets.clear();
    aVehicleBombs.clear();
}

// Drawing

static std::vector<RwIm3DVertex> aVertices;
static std::vector<RwImVertexIndex> aIndices;

static RwImVertexIndex AddVertex(const CVector& place, uint32_t color)
{
    RwIm3DVertex vertex{};
    vertex.objVertex.x = place.x;
    vertex.objVertex.y = place.y;
    vertex.objVertex.z = place.z;
    vertex.color = color;
    aVertices.push_back(vertex);
    return static_cast<RwImVertexIndex>(aVertices.size() - 1);
}

static void AddQuad(const CVector& a, const CVector& b, const CVector& c, const CVector& d, uint32_t from, uint32_t to)
{
    const RwImVertexIndex aCorners[4] = {AddVertex(a, from), AddVertex(b, from), AddVertex(c, to), AddVertex(d, to)};
    for (int corner : {0, 1, 2, 0, 2, 3})
    {
        aIndices.push_back(aCorners[corner]);
    }
}

static CVector Cross(const CVector& a, const CVector& b)
{ return CVector(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x); }

// where it is going to fall: a ring on the ground which closes
static void AddMark(const CVector& target, float part)
{
    static constexpr int PIECES = 18;
    const float outer = 5.2f - 3.4f * part;
    const float inner = outer - 0.45f;
    const uint32_t color = D3DCOLOR_ARGB(static_cast<int>(70 + 150 * part), 255, 40, 20);
    const float z = target.z + 0.12f;
    for (int i = 0; i < PIECES; i++)
    {
        const float a = 6.2832f * i / PIECES;
        const float b = 6.2832f * (i + 1) / PIECES;
        AddQuad(CVector(target.x + cosf(a) * outer, target.y + sinf(a) * outer, z),
            CVector(target.x + cosf(b) * outer, target.y + sinf(b) * outer, z),
            CVector(target.x + cosf(b) * inner, target.y + sinf(b) * inner, z),
            CVector(target.x + cosf(a) * inner, target.y + sinf(a) * inner, z), color, color);
    }
}

static void AddBody(const CVector& nose, const CVector& direction)
{
    static constexpr int SIDES = 6;
    static constexpr float LENGTH = 2.6f;
    static constexpr float RADIUS = 0.26f;
    static constexpr float TIP = 0.7f;

    CVector side = Cross(direction, CVector(1.0f, 0.0f, 0.0f));
    side.Normalise();
    const CVector other = Cross(direction, side);
    const CVector neck = nose - direction * TIP;
    const CVector tail = nose - direction * LENGTH;
    for (int i = 0; i < SIDES; i++)
    {
        const float a = 6.2832f * i / SIDES;
        const float b = 6.2832f * (i + 1) / SIDES;
        const CVector from = side * (cosf(a) * RADIUS) + other * (sinf(a) * RADIUS);
        const CVector to = side * (cosf(b) * RADIUS) + other * (sinf(b) * RADIUS);
        const int shade = i % 2 == 0 ? 90 : 62;
        const uint32_t body = D3DCOLOR_ARGB(255, shade, shade + 6, shade);
        AddQuad(neck + from, neck + to, tail + to, tail + from, body, body);
        AddQuad(nose, nose, neck + to, neck + from, D3DCOLOR_ARGB(255, 200, 30, 20), D3DCOLOR_ARGB(255, 150, 24, 16));
        if (i % 2 == 0)
        {
            // the fins
            const uint32_t fin = D3DCOLOR_ARGB(255, 130, 24, 20);
            AddQuad(tail + from * 1.0f + direction * 0.8f, tail + from, tail + from * 3.0f, tail + from * 2.6f + direction * 0.35f, fin, fin);
        }
    }
}

// it always looks at the camera
static void AddTrail(const CVector& tail, const CVector& direction, const CVector& camera, float length)
{
    static constexpr int PIECES = 5;
    CVector side = Cross(direction, tail - camera);
    if (side.Magnitude() < 0.01f)
    {
        return;
    }
    side.Normalise();
    for (int i = 0; i < PIECES; i++)
    {
        auto get = [&](int index, float& width, uint32_t& color)
        {
            const float part = static_cast<float>(index) / PIECES;
            width = 0.3f + 1.5f * part;
            const float alpha = (1.0f - part) * (1.0f - part);
            // from the fire to the smoke
            color = D3DCOLOR_ARGB(static_cast<int>(alpha * 230.0f), static_cast<int>(255.0f - 115.0f * part),
                static_cast<int>(190.0f - 60.0f * part), static_cast<int>(70.0f + 60.0f * part));
            return tail - direction * (length * part);
        };
        float widthA = 0.0f;
        float widthB = 0.0f;
        uint32_t colorA = 0;
        uint32_t colorB = 0;
        const CVector a = get(i, widthA, colorA);
        const CVector b = get(i + 1, widthB, colorB);
        AddQuad(a - side * widthA, a + side * widthA, b + side * widthB, b - side * widthB, colorA, colorB);
    }
}

void CChaosStrike::DrawInWorld()
{
    static constexpr unsigned int CORONA_ID = 0xCA0700;

    if (aRockets.empty() || CGame::currArea != 0)
    {
        return;
    }
    aVertices.clear();
    aIndices.clear();
    const CVector camera = TheCamera.GetPosition();
    const uint32_t now = GetTickCount();
    for (size_t i = 0; i < aRockets.size(); i++)
    {
        const SRocket& rocket = aRockets[i];
        const float part = std::clamp(static_cast<float>(now - rocket.startedAt) / ROCKET_FALL_MS, 0.0f, 1.0f);
        CVector direction = rocket.target - rocket.from;
        const float whole = direction.Magnitude();
        direction = direction * (1.0f / whole);
        const float passed = whole * part * (0.7f + 0.3f * part);  // it gets faster
        const CVector nose = rocket.from + direction * passed;
        AddMark(rocket.target, part);
        AddBody(nose, direction);
        AddTrail(nose - direction * 2.6f, direction, camera, std::min(passed, 24.0f));
        CCoronas::RegisterCorona(CORONA_ID + static_cast<unsigned int>(i), nullptr, 255, 150, 50, 255, nose - direction * 2.7f, 2.4f, 400.0f,
            CORONATYPE_SHINYSTAR, FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 255.0f, false, false);
    }

    C3dStates states;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    if (RwIm3DTransform(aVertices.data(), static_cast<RwUInt32>(aVertices.size()), nullptr, rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA))
    {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, aIndices.data(), static_cast<RwInt32>(aIndices.size()));
        RwIm3DEnd();
    }
}

// The effects

static const int aCarBombs[] = {404, 405, 410, 418, 420, 426, 436, 439, 458, 466, 474, 492, 516, 549, 575};

static void ProcessRocketRain(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    if (IsStep(run, static_cast<uint32_t>(1100.0f / GetPower())) && CChaosStrike::CanHit(pPed))
    {
        CChaosStrike::DropRocket(CChaosStrike::Aim(pPed, 3.0f, 22.0f));
    }
}

static void ProcessCarBombs(SChaosRun& run)
{
    CPlayerPed* pPed = GetPlayer();
    if (IsStep(run, static_cast<uint32_t>(2000.0f / GetPower())) && CChaosStrike::CanHit(pPed) && CGame::currArea == 0)
    {
        CChaosStrike::DropVehicle(aCarBombs[rand() % std::size(aCarBombs)], CChaosStrike::Aim(pPed, 2.0f, 16.0f), true);
    }
}

static constexpr uint32_t S = 1000;

static const SChaosEffect aEffects[] = {
    {160, L"Llueven misiles", 16 * S, CHAOS_GROUP_PEDS, true, nullptr, ProcessRocketRain, nullptr},
    {161, L"Llueven autos bomba", 16 * S, CHAOS_GROUP_VEHICLES, true, nullptr, ProcessCarBombs, nullptr},
};

const SChaosEffect* CChaosStrike::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
