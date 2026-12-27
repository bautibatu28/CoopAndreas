#include "stdafx.h"
#include "CNextbot.h"
#include "CChaosActions.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CServerTime.h"
#include "CSound.h"
#include <deque>
#include <map>

using namespace ChaosTools;

static constexpr float PICTURE_SIZE = 3.0f;  // m, it is a square
static constexpr float HALF = PICTURE_SIZE * 0.5f;
static constexpr float UNITS_PER_SECOND = 50.0f;  // of m_vecMoveSpeed
static constexpr uint32_t GRACE_MS = 2500;
static constexpr uint32_t TOUCH_PAUSE_MS = 2500;
static constexpr uint32_t SEND_MS = 90;
static constexpr uint32_t STUCK_MS = 1200;
static constexpr uint32_t GHOST_MS = 1500;  // it goes through the walls after that

struct SBot
{
    bool isActive = false;
    uint32_t startedAt = 0;  // server time
    CVector position;        // of its centre, what is shown
    CVector goal;            // what the host has said
    bool isPlaced = false;

    // only the host
    uint32_t target = 0;
    CVector aim;
    bool isBlind = false;  // there isn't any way, so it goes through everything
    uint32_t nextLookAt = 0;
    CVector checked;  // where it was, to know if it is stuck behind something
    uint32_t checkedAt = 0;
    uint32_t ghostAt = 0;
    uint32_t sentAt = 0;

    uint32_t touchedAt = 0;
    int clip = 0;
    uint32_t clipAt = 0;
    float alpha = 0.0f;
    float moved = 0.0f;  // m
};

static SBot aBots[ChaosShared::NEXTBOT_COUNT];
static std::map<uint32_t, std::deque<CVector>> aTrails;  // where the players have walked, there is always a way there
static uint32_t nLastTrailAt = 0;
static uintptr_t CCoronas__Render_ptr;

static eChaosFile GetFile(int index)
{ return static_cast<eChaosFile>(FILE_NEXTBOT_RACCA + index); }

static CVector Add(const CVector& a, const CVector& b, float scale)
{ return CVector(a.x + b.x * scale, a.y + b.y * scale, a.z + b.z * scale); }

static float GetFlatDistance(const CVector& a, const CVector& b)
{ return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

static bool CanSee(const CVector& from, const CVector& to)
{ return CWorld::GetIsLineOfSightClear(from, to, true, false, false, false, false, true, false); }

// where its centre would be
static float GetHeight(float x, float y, float z, float otherwise)
{
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(x, y, z + 0.8f, &isFound, nullptr);
    float height = isFound ? ground + HALF : otherwise;
    float water = 0.0f;
    float bigWaves = 0.0f;
    float smallWaves = 0.0f;
    if (CWaterLevel::GetWaterLevelNoWaves(x, y, z, &water, &bigWaves, &smallWaves))
    {
        height = std::max(height, water + HALF);
    }
    return height;
}

// The host

static std::vector<std::pair<uint32_t, CPlayerPed*>> GetTargets()
{
    std::vector<std::pair<uint32_t, CPlayerPed*>> aTargets = GetPlayers();
    aTargets.erase(std::remove_if(aTargets.begin(), aTargets.end(),
                       [](const auto& player) { return !IsOutside(player.second); }),
        aTargets.end());
    return aTargets;
}

static void UpdateTrails(const std::vector<std::pair<uint32_t, CPlayerPed*>>& aTargets)
{
    if (GetTickCount() - nLastTrailAt < 250)
    {
        return;
    }
    nLastTrailAt = GetTickCount();
    for (const auto& player : aTargets)
    {
        std::deque<CVector>& trail = aTrails[player.first];
        const CVector position = player.second->GetPosition();
        if (trail.empty() || GetDistance(trail.back(), position) > 1.2f)
        {
            trail.push_back(position);
        }
        if (trail.size() > 90)
        {
            trail.pop_front();
        }
    }
}

static void Place(SBot& bot, const CVector& around, float distance)
{
    const float angle = GetRandom(0.0f, 6.28f);
    for (int i = 0; i < 8; i++)
    {
        // where there is something to stand on, not too high and not below
        const float x = around.x + cosf(angle + i * 0.785f) * distance;
        const float y = around.y + sinf(angle + i * 0.785f) * distance;
        const float z = GetHeight(x, y, around.z + 8.0f, -1000.0f);
        if (i == 7 || fabsf(z - around.z) < 10.0f)
        {
            bot.position = CVector(x, y, z > -900.0f ? z : around.z + 1.0f);
            break;
        }
    }
    bot.goal = bot.position;
    bot.isPlaced = true;
    bot.nextLookAt = 0;
}

static CPlayerPed* ChooseTarget(SBot& bot, const std::vector<std::pair<uint32_t, CPlayerPed*>>& aTargets)
{
    CPlayerPed* pBest = nullptr;
    float best = 0.0f;
    uint32_t bestId = 0;
    for (const auto& player : aTargets)
    {
        float distance = GetDistance(player.second->GetPosition(), bot.position);
        if (player.first == bot.target)
        {
            distance *= 0.6f;  // it doesn't change its mind all the time
        }
        if (!pBest || distance < best)
        {
            pBest = player.second;
            best = distance;
            bestId = player.first;
        }
    }
    bot.target = bestId;
    return pBest;
}

// straight to the player if it sees him, otherwise the same way that he has taken
static void Look(SBot& bot, const CVector& target)
{
    bot.isBlind = false;
    bot.aim = target;
    if (CanSee(bot.position, target))
    {
        return;
    }
    const std::deque<CVector>& trail = aTrails[bot.target];
    int checks = 0;
    for (size_t i = trail.size(); i > 0 && checks < 14; i -= std::min<size_t>(i, 3), checks++)
    {
        const CVector& step = trail[i - 1];
        if (GetFlatDistance(step, bot.position) > 1.5f && CanSee(bot.position, step))
        {
            bot.aim = step;
            return;
        }
    }
    bot.isBlind = true;
}

static bool IsBlocked(const SBot& bot, float x, float y)
{
    const CVector from(bot.position.x, bot.position.y, bot.position.z - 0.3f);
    return !CanSee(from, CVector(from.x + x * 1.4f, from.y + y * 1.4f, from.z));
}

static void Move(SBot& bot, CPlayerPed* pTarget, float step)
{
    const CVector target = pTarget->GetPosition();
    const float away = GetDistance(target, bot.position);
    if (!bot.isPlaced || away > 130.0f)
    {
        Place(bot, target, bot.isPlaced ? 55.0f : 40.0f);
        return;
    }
    if (GetTickCount() - bot.touchedAt < 1200 && bot.touchedAt != 0)
    {
        return;
    }
    if (GetTickCount() - bot.checkedAt > STUCK_MS)
    {
        if (bot.checkedAt != 0 && GetFlatDistance(bot.checked, bot.position) < 2.5f)
        {
            bot.ghostAt = GetTickCount();
        }
        bot.checked = bot.position;
        bot.checkedAt = GetTickCount();
    }
    if (static_cast<int32_t>(GetTickCount() - bot.nextLookAt) >= 0)
    {
        bot.nextLookAt = GetTickCount() + 200;
        Look(bot, target);
        if (bot.ghostAt != 0 && GetTickCount() - bot.ghostAt < GHOST_MS)
        {
            bot.aim = target;
            bot.isBlind = true;
        }
    }

    // a bit slower than a player who runs with all his strength, but it doesn't get tired
    const float age = static_cast<int32_t>(g_serverTime - bot.startedAt) / 1000.0f;
    float speed = 6.6f + std::clamp(age, 0.0f, 50.0f) * 0.05f;
    if (IsInVehicle(pTarget))
    {
        CVector vehicleSpeed = pTarget->m_pVehicle->m_vecMoveSpeed;
        speed = std::clamp(vehicleSpeed.Magnitude() * UNITS_PER_SECOND * 0.92f + 2.5f, 9.0f, 34.0f);
    }

    float x = bot.aim.x - bot.position.x;
    float y = bot.aim.y - bot.position.y;
    const float distance = sqrtf(x * x + y * y);
    if (distance < 0.3f)
    {
        bot.nextLookAt = 0;
    }
    else
    {
        x /= distance;
        y /= distance;
        if (!bot.isBlind)
        {
            static constexpr float aTurns[] = {0.0f, 0.6f, -0.6f, 1.2f, -1.2f, 1.75f, -1.75f};
            for (float turn : aTurns)
            {
                const float turnedX = x * cosf(turn) - y * sinf(turn);
                const float turnedY = x * sinf(turn) + y * cosf(turn);
                if (!IsBlocked(bot, turnedX, turnedY))
                {
                    x = turnedX;
                    y = turnedY;
                    break;
                }
            }
        }
        const float length = std::min(speed * step, distance);
        bot.position.x += x * length;
        bot.position.y += y * length;
        bot.moved += length;
    }

    float height = GetHeight(bot.position.x, bot.position.y, bot.position.z, bot.aim.z);
    if (target.z > height + 2.0f && GetFlatDistance(target, bot.position) < 14.0f)
    {
        height = target.z;  // no roof is safe
    }
    const float rise = height - bot.position.z;
    bot.position.z += std::clamp(rise, -14.0f * step, 9.0f * step);
}

static void ProcessHost(SBot& bot, int index, float step)
{
    const auto aTargets = GetTargets();
    UpdateTrails(aTargets);
    CPlayerPed* pTarget = ChooseTarget(bot, aTargets);
    if (pTarget)
    {
        Move(bot, pTarget, step);
    }
    if (bot.isPlaced && GetTickCount() - bot.sentAt >= SEND_MS)
    {
        bot.sentAt = GetTickCount();
        Packets::Chaos::ChaosNextbot packet{};
        packet.index = index;
        packet.startedAt = bot.startedAt;
        packet.position = bot.position;
        GetPacketFactory().Send(packet);
    }
}

void CNextbot::HandlePacket(const Packets::Chaos::ChaosNextbot& packet)
{
    SBot& bot = aBots[packet.index];
    if (CLocalPlayer::m_bIsHost || !bot.isActive || packet.startedAt != bot.startedAt)
    {
        return;
    }
    if (!bot.isPlaced || GetDistance(bot.position, packet.position) > 25.0f)
    {
        bot.position = packet.position;
    }
    bot.goal = packet.position;
    bot.isPlaced = true;
}

// Everybody

static void Touch(SBot& bot, int index, CPlayerPed* pPed)
{
    const CVector position = pPed->GetPosition();
    if (GetFlatDistance(position, bot.position) > (IsInVehicle(pPed) ? 2.9f : 1.7f) || fabsf(position.z - bot.position.z) > 2.6f)
    {
        return;
    }
    bot.touchedAt = GetTickCount();
    CChaosActions::Explode(position);
    CSound::Play(SOUND_BOOM, 0.9f);
    CChaosHud::Announce(index == 0 ? L"\u00A1Te agarr\u00F3 Racca!" : L"\u00A1Te agarr\u00F3 Pu\u00F1al!");
}

static void UpdateSound(SBot& bot, int index)
{
    static constexpr float MAX_DISTANCE = 75.0f;
    if (CSound::GetClipTime(bot.clip) < 0.0f && (bot.clipAt == 0 || GetTickCount() - bot.clipAt > 3000))
    {
        // it never ends by itself, but the headphones may have been unplugged
        if (const ClipPtr pClip = CChaosFiles::GetClip(GetFile(index)))
        {
            bot.clipAt = GetTickCount();
            const int32_t age = static_cast<int32_t>(g_serverTime - bot.startedAt);
            bot.clip = CSound::PlayClip(pClip, 0.0f, true, std::max(age, 0) / 1000.0f);
        }
    }
    const CVector camera = TheCamera.GetPosition();
    const CVector front = TheCamera.m_mCameraMatrix.up;
    const float x = bot.position.x - camera.x;
    const float y = bot.position.y - camera.y;
    const float flat = std::max(sqrtf(x * x + y * y), 0.1f);
    const float level = std::clamp(1.0f - GetDistance(bot.position, camera) / MAX_DISTANCE, 0.0f, 1.0f);
    const float volume = level * sqrtf(level) * bot.alpha;
    const float frontLength = std::max(sqrtf(front.x * front.x + front.y * front.y), 0.01f);
    const float side = (x * front.y - y * front.x) / (flat * frontLength);  // -1 - on the left, 1 - on the right
    CSound::SetClipVolume(bot.clip, volume * (1.0f - std::max(side, 0.0f) * 0.75f), volume * (1.0f + std::min(side, 0.0f) * 0.75f));
}

static void BeginNextbot(SChaosRun& run)
{
    SBot& bot = aBots[GetParam(run)];
    CSound::StopClip(bot.clip);
    bot = SBot();
    bot.isActive = true;
    bot.startedAt = run.startedAt;
    aTrails.clear();
}

static void ProcessNextbot(SChaosRun& run)
{
    static constexpr uint32_t FADE_MS = 700;
    const int index = GetParam(run);
    SBot& bot = aBots[index];
    const float step = std::min(CTimer::ms_fTimeStep / 50.0f, 0.1f);

    const CVector before = bot.position;
    if (CLocalPlayer::m_bIsHost)
    {
        ProcessHost(bot, index, step);
    }
    else if (bot.isPlaced)
    {
        const float part = 1.0f - expf(-step * 9.0f);
        bot.position.x += (bot.goal.x - bot.position.x) * part;
        bot.position.y += (bot.goal.y - bot.position.y) * part;
        bot.position.z += (bot.goal.z - bot.position.z) * part;
        bot.moved += GetFlatDistance(before, bot.position);
    }
    if (!bot.isPlaced)
    {
        return;
    }

    const float left = static_cast<float>(CChaosEffects::Find(run.id)->durationMs) - static_cast<float>(run.elapsed);
    bot.alpha = std::clamp(std::min(static_cast<float>(run.elapsed), left) / FADE_MS, 0.0f, 1.0f);

    CPlayerPed* pPed = GetPlayer();
    const bool isResting = bot.touchedAt != 0 && GetTickCount() - bot.touchedAt < TOUCH_PAUSE_MS;
    if (pPed && IsOutside(pPed) && run.elapsed > GRACE_MS && !isResting)
    {
        Touch(bot, index, pPed);
    }
    UpdateSound(bot, index);
}

static void EndNextbot(SChaosRun& run)
{
    SBot& bot = aBots[GetParam(run)];
    CSound::StopClip(bot.clip);
    bot = SBot();
}

// The picture. It always looks at the camera, like in the other games

static void DrawBot(const SBot& bot, int index)
{
    const CVector camera = TheCamera.GetPosition();
    const float x = bot.position.x - camera.x;
    const float y = bot.position.y - camera.y;
    const float distance = std::max(sqrtf(x * x + y * y), 0.1f);
    RwRaster* pPicture = CChaosFiles::GetPicture(GetFile(index), distance);

    // it hops from one side to the other when it moves
    const float swing = sinf(bot.moved * 1.5f) * 0.07f;
    const CVector side(y / distance * cosf(swing), -x / distance * cosf(swing), sinf(swing));
    const CVector up(-y / distance * sinf(swing), x / distance * sinf(swing), cosf(swing));
    const CVector center = Add(bot.position, CVector(0.0f, 0.0f, 1.0f), fabsf(sinf(bot.moved * 1.5f)) * 0.14f);

    static constexpr float aX[4] = {-1.0f, 1.0f, 1.0f, -1.0f};
    static constexpr float aY[4] = {1.0f, 1.0f, -1.0f, -1.0f};
    RwIm3DVertex aVertices[4]{};
    for (int i = 0; i < 4; i++)
    {
        const CVector corner = Add(Add(center, side, aX[i] * HALF), up, aY[i] * HALF);
        aVertices[i].objVertex.x = corner.x;
        aVertices[i].objVertex.y = corner.y;
        aVertices[i].objVertex.z = corner.z;
        aVertices[i].color = D3DCOLOR_ARGB(static_cast<int>(bot.alpha * 255.0f), pPicture ? 255 : 200, pPicture ? 255 : 30, pPicture ? 255 : 30);
        aVertices[i].u = aX[i] * 0.5f + 0.5f;
        aVertices[i].v = 0.5f - aY[i] * 0.5f;
    }
    static RwImVertexIndex aIndices[6] = {0, 1, 2, 0, 2, 3};

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pPicture);
    if (RwIm3DTransform(aVertices, 4, nullptr, rwIM3D_VERTEXUV | rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA))
    {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, aIndices, 6);
        RwIm3DEnd();
    }
}

static void DrawBots()
{
    if (std::none_of(std::begin(aBots), std::end(aBots),
            [](const SBot& bot) { return bot.isActive && bot.isPlaced && bot.alpha > 0.0f; }))
    {
        return;
    }

    struct SState
    {
        RwRenderState state;
        void* pWanted;
        void* pBefore;
    };
    SState aStates[] = {{rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA), reinterpret_cast<void*>(rwBLENDSRCALPHA)},
        {rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA), reinterpret_cast<void*>(rwBLENDINVSRCALPHA)},
        {rwRENDERSTATECULLMODE, reinterpret_cast<void*>(rwCULLMODECULLNONE), reinterpret_cast<void*>(rwCULLMODECULLBACK)},
        {rwRENDERSTATETEXTUREFILTER, reinterpret_cast<void*>(rwFILTERLINEAR), reinterpret_cast<void*>(rwFILTERLINEAR)},
        {rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSCLAMP), reinterpret_cast<void*>(rwTEXTUREADDRESSWRAP)}};
    for (SState& state : aStates)
    {
        RwRenderStateGet(state.state, &state.pBefore);
        RwRenderStateSet(state.state, state.pWanted);
    }
    for (int i = 0; i < ChaosShared::NEXTBOT_COUNT; i++)
    {
        if (aBots[i].isActive && aBots[i].isPlaced && aBots[i].alpha > 0.0f)
        {
            DrawBot(aBots[i], i);
        }
    }
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    for (const SState& state : aStates)
    {
        RwRenderStateSet(state.state, state.pBefore);
    }
}

static void CCoronas__Render_Hook()
{
    plugin::CallDyn(CCoronas__Render_ptr);
    DrawBots();
}

void CNextbot::Init()
{
    // RenderEffects -> CCoronas::Render, when the world has been drawn
    CCoronas__Render_ptr = injector::GetBranchDestination(0x53E18E).as_int();
    patch::RedirectCall(0x53E18E, CCoronas__Render_Hook);
}

static constexpr uint32_t DURATION_MS = 50000;

static const SChaosEffect aEffects[] = {
    {148, L"Racca", DURATION_MS, CHAOS_GROUP_NONE, true, BeginNextbot, ProcessNextbot, EndNextbot, 0},
    {149, L"Pu\u00F1al", DURATION_MS, CHAOS_GROUP_NONE, true, BeginNextbot, ProcessNextbot, EndNextbot, 1},
};

const SChaosEffect* CNextbot::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
