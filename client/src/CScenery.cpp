#include "stdafx.h"
#include "CScenery.h"
#include "CChaosTools.h"
#include "CLocalPeds.h"
#include "CVenues.h"
#include <CCoronas.h>
#include <CPointLights.h>

using namespace ChaosTools;

static constexpr float SHOW_DISTANCE = 70.0f;
static constexpr float HIDE_DISTANCE = 90.0f;
static constexpr float WORDS_DISTANCE = 28.0f;

struct SStanding
{
    int model = 0;
    CVector place;
    float heading = 0.0f;
    std::string words;
    CPed* pPed = nullptr;
};

struct SLamp
{
    CVector light;
    float floor = 0.0f;
};

static std::vector<SStanding> aStanding;
static std::vector<SLamp> aLamps;
static bool bRead = false;

static void Read()
{
    bRead = true;
    for (int i = 1; i <= 16; i++)
    {
        std::istringstream text(CVenues::GetOption("parado" + std::to_string(i)));
        SStanding standing;
        float degrees = 0.0f;
        if (text >> standing.model >> standing.place.x >> standing.place.y >> standing.place.z >> degrees && standing.model > 6 && standing.model < 300)
        {
            standing.heading = degrees * 0.0174533f;
            std::getline(text >> std::ws, standing.words);
            aStanding.push_back(standing);
        }
        std::istringstream lampText(CVenues::GetOption("farol" + std::to_string(i)));
        SLamp lamp;
        if (lampText >> lamp.light.x >> lamp.light.y >> lamp.light.z >> lamp.floor)
        {
            aLamps.push_back(lamp);
        }
    }
}

void CScenery::Reset()
{
    for (SStanding& standing : aStanding)
    {
        standing.pPed = nullptr;
    }
}

static void ProcessLamps(const CVector& viewer)
{
    const float hour = CClock::ms_nGameClockHours + CClock::ms_nGameClockMinutes / 60.0f;
    if (hour >= 6.5f && hour < 19.5f)
    {
        return;
    }
    for (size_t i = 0; i < aLamps.size(); i++)
    {
        const SLamp& lamp = aLamps[i];
        if ((lamp.light - viewer).Magnitude() > 150.0f)
        {
            continue;
        }
        CCoronas::RegisterCorona(0x46415200 + static_cast<unsigned int>(i), nullptr, 255, 196, 110, 220, lamp.light, 1.6f, 150.0f, CORONATYPE_SHINYSTAR,
            FLARETYPE_NONE, false, false, 0, 0.0f, false, 1.5f, 0, 90.0f, false, false);
        CPointLights::AddLight(PLTYPE_POINTLIGHT, CVector(lamp.light.x, lamp.light.y, lamp.light.z - 0.6f), CVector(0.0f, 0.0f, 0.0f), 9.0f, 1.0f, 0.75f, 0.42f, 0, false,
            nullptr);
    }
}

// The customers of the food shops stand in the middle of the way, and there is no room to go round them. He walks through them
static void LetHimPass(CPlayerPed* pPlayer)
{
    const bool isInShop = CGame::currArea != 0 && CVenues::IsIn(CGame::currArea);
    static bool bWasInShop = false;
    if (!isInShop && !bWasInShop)
    {
        return;
    }
    bWasInShop = isInShop;
    // each one asks only about himself, so both of them have to know it
    static CPed* pInTheWay = nullptr;
    CPed* pNearest = nullptr;
    float nearest = 2.5f;
    auto pPool = CPools::ms_pPedPool;
    for (int i = 0; i < pPool->m_nSize; i++)
    {
        CPed* pPed = pPool->GetAt(i);
        if (!pPed || !pPed->m_matrix || pPed->IsPlayer() || CLocalPeds::IsOurs(pPed))
        {
            continue;
        }
        const float distance = GetDistance(pPed->GetPosition(), pPlayer->GetPosition());
        const bool isNear = isInShop && distance < 4.0f;
        if (isNear && distance < nearest)
        {
            nearest = distance;
            pNearest = pPed;
        }
        if (isNear && !pPed->m_pEntityIgnoredCollision)
        {
            pPed->m_pEntityIgnoredCollision = pPlayer;
        }
        else if (!isNear && pPed->m_pEntityIgnoredCollision == pPlayer)
        {
            pPed->m_pEntityIgnoredCollision = nullptr;
        }
    }
    if (!pPlayer->m_pEntityIgnoredCollision || pPlayer->m_pEntityIgnoredCollision == pInTheWay)
    {
        pPlayer->m_pEntityIgnoredCollision = pNearest;
        pInTheWay = pNearest;
    }
}

void CScenery::Process()
{
    if (!bRead)
    {
        Read();
    }
    CPlayerPed* pPlayer = GetPlayer();
    if (pPlayer)
    {
        LetHimPass(pPlayer);
    }
    if (!pPlayer || aStanding.empty())
    {
        return;
    }
    const CVector viewer = pPlayer->GetPosition();
    const bool isOutside = CGame::currArea == 0;
    if (isOutside)
    {
        ProcessLamps(viewer);
    }
    static uint32_t nLookedAt = 0;
    if (GetTickCount() - nLookedAt < 700)
    {
        return;
    }
    nLookedAt = GetTickCount();
    for (SStanding& standing : aStanding)
    {
        const float distance = (standing.place - viewer).Magnitude();
        if (standing.pPed && !CLocalPeds::IsOurs(standing.pPed))
        {
            standing.pPed = nullptr;
        }
        if (standing.pPed && (!isOutside || distance > HIDE_DISTANCE))
        {
            CLocalPeds::Destroy(standing.pPed);
        }
        else if (!standing.pPed && isOutside && distance < SHOW_DISTANCE)
        {
            bool isFound = false;
            const float ground = CWorld::FindGroundZFor3DCoord(standing.place.x, standing.place.y, standing.place.z + 1.5f, &isFound, nullptr);
            if (isFound && std::abs(ground - standing.place.z) < 2.0f)
            {
                standing.pPed = CLocalPeds::Create(standing.model, -1, CVector(standing.place.x, standing.place.y, ground + 1.0f), standing.heading, 0);
            }
            return;  // one each time
        }
    }
}

void CScenery::Draw()
{
    const CVector viewer = TheCamera.GetPosition();
    for (const SStanding& standing : aStanding)
    {
        if (!standing.pPed || standing.words.empty() || !CLocalPeds::IsOurs(standing.pPed) || CGame::currArea != 0)
        {
            continue;
        }
        const CVector head = standing.pPed->GetPosition() + CVector(0.0f, 0.0f, 1.12f);
        const float distance = (head - viewer).Magnitude();
        RwV3d screen{};
        float width = 0.0f;
        float height = 0.0f;
        const RwV3d place = {head.x, head.y, head.z};
        if (distance > WORDS_DISTANCE || !CSprite::CalcScreenCoors(place, &screen, &width, &height, true, true) ||
            !CWorld::GetIsLineOfSightClear(viewer, head, true, false, false, false, false, true, false))
        {
            continue;
        }
        const float size = std::clamp(9.0f / std::max(distance, 4.0f), 0.42f, 1.0f);
        const unsigned char alpha = static_cast<unsigned char>(255.0f * std::clamp((WORDS_DISTANCE - distance) / 6.0f, 0.0f, 1.0f));
        CFont::SetOrientation(ALIGN_CENTER);
        CFont::SetFontStyle(1);
        CFont::SetProportional(true);
        CFont::SetBackground(false, false);
        CFont::SetColor(CRGBA(255, 255, 255, alpha));
        CFont::SetDropColor(CRGBA(0, 0, 0, alpha));
        CFont::SetEdge(1);
        CFont::SetCentreSize(static_cast<float>(RsGlobal.maximumWidth));
        CFont::SetScale(RsGlobal.maximumWidth / 1920.0f * 0.95f * size, RsGlobal.maximumHeight / 1080.0f * 1.9f * size);
        CFont::PrintString(screen.x, screen.y, standing.words.c_str());
        CFont::SetEdge(0);
    }
}
