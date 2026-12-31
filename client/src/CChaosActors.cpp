#include "stdafx.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosTools.h"
#include "CCustomSkins.h"
#include "CServerTime.h"
#include "CSound.h"

using namespace ChaosTools;
using namespace ChaosShared;

static constexpr uint32_t REPEAT_MS = 1200;
static constexpr uint32_t FORGET_MS = 6000;
static constexpr uint32_t MISSING_MS = 4000;
static constexpr uint32_t PAUSE_MS = 1500;  // before he says it again
static constexpr float VOICE_DISTANCE = 48.0f;
static constexpr float WORDS_DISTANCE = 22.0f;

struct SActor
{
    pedid_t pedid{};
    int actor = ACTOR_FAN;
    int variant = 0;
    uint32_t startedAt = 0;  // server time
    bool isMine = false;
    uint32_t heardAt = 0;  // GetTickCount, or when it was sent
    uint32_t seenAt = 0;
    int clip = 0;
    int round = -1;  // how many times he has said it
    float said = -1.0f;  // s, < 0 - he is quiet
    float distance = 0.0f;
};

static std::vector<SActor> aActors;

static void Silence(SActor& actor)
{
    CSound::StopClip(actor.clip);
    actor.clip = 0;
    actor.said = -1.0f;
}

static void Send(SActor& actor)
{
    actor.heardAt = GetTickCount();
    Packets::Chaos::ChaosActor packet{};
    packet.pedid = actor.pedid;
    packet.actor = actor.actor;
    packet.variant = actor.variant;
    packet.startedAt = actor.startedAt;
    GetPacketFactory().Send(packet);
}

void CChaosActors::Cast(CPed* pPed, int role, int variant)
{
    CNetworkPed* pNetworkPed = CNetworkPedManager::GetPed(pPed);
    if (!pNetworkPed)
    {
        return;
    }
    for (SActor& actor : aActors)
    {
        if (actor.pedid == pNetworkPed->m_pedId)
        {
            actor.actor = role;
            actor.variant = std::clamp(variant, 0, MAX_ACTOR_VARIANT);
            Send(actor);
            return;
        }
    }
    SActor actor;
    actor.pedid = pNetworkPed->m_pedId;
    actor.actor = role;
    actor.variant = std::clamp(variant, 0, MAX_ACTOR_VARIANT);
    actor.startedAt = g_serverTime;
    actor.isMine = true;
    actor.seenAt = GetTickCount();
    Send(actor);
    aActors.push_back(actor);
}

void CChaosActors::HandlePacket(const Packets::Chaos::ChaosActor& packet)
{
    for (SActor& actor : aActors)
    {
        if (actor.pedid == packet.pedid)
        {
            actor.heardAt = GetTickCount();
            actor.actor = packet.actor;  // he may be somebody else now
            actor.variant = packet.variant;
            return;
        }
    }
    if (aActors.size() >= 60)
    {
        return;
    }
    SActor actor;
    actor.pedid = packet.pedid;
    actor.actor = packet.actor;
    actor.variant = packet.variant;
    actor.startedAt = packet.startedAt;
    actor.heardAt = actor.seenAt = GetTickCount();
    aActors.push_back(actor);
}

void CChaosActors::PlaceSound(int clip, const CVector& position, float maxDistance, float volume)
{
    const CVector camera = TheCamera.GetPosition();
    const CVector front = TheCamera.m_mCameraMatrix.up;
    const float x = position.x - camera.x;
    const float y = position.y - camera.y;
    const float flat = std::max(sqrtf(x * x + y * y), 0.1f);
    const float level = std::clamp(1.0f - GetDistance(position, camera) / maxDistance, 0.0f, 1.0f);
    const float loudness = level * sqrtf(level) * volume;
    const float frontLength = std::max(sqrtf(front.x * front.x + front.y * front.y), 0.01f);
    const float side = (x * front.y - y * front.x) / (flat * frontLength);  // -1 - on the left, 1 - on the right
    CSound::SetClipVolume(clip, loudness * (1.0f - std::max(side, 0.0f) * 0.7f), loudness * (1.0f + std::min(side, 0.0f) * 0.7f));
}

// He says it from the beginning to the end, and again. Everybody hears the same word at the same time
static void Speak(SActor& actor, CPed* pPed)
{
    const ClipPtr pClip = CChaosFiles::GetClip(FILE_FAN);
    if (!pClip)
    {
        return;
    }
    const uint32_t length = static_cast<uint32_t>(pClip->GetLength() * 1000.0f);
    const uint32_t age = static_cast<uint32_t>(std::max(static_cast<int32_t>(g_serverTime - actor.startedAt), 0));
    const int round = static_cast<int>(age / (length + PAUSE_MS));
    const uint32_t place = age % (length + PAUSE_MS);
    if (place >= length)
    {
        Silence(actor);
        return;
    }
    actor.said = place / 1000.0f;
    if (actor.round != round)
    {
        actor.round = round;
        CSound::StopClip(actor.clip);
        actor.clip = CSound::PlayClip(pClip, 0.0f, false, actor.said);
    }
    CChaosActors::PlaceSound(actor.clip, pPed->GetPosition(), VOICE_DISTANCE, 1.0f);
}

static void DressActor(const SActor& actor, CPed* pPed)
{
    static constexpr const wchar_t* aDead[] = {L"muerto1", L"muerto2", L"muerto3", L"muerto4"};
    static constexpr const wchar_t* aCult[] = {L"secta1", L"secta2", L"secta3", L"secta4"};
    const int skin = actor.actor == ACTOR_BEAST   ? CCustomSkins::FindHidden(L"bigfoot")
                     : actor.actor == ACTOR_DEAD  ? CCustomSkins::FindHidden(aDead[actor.variant % std::size(aDead)])
                     : actor.actor == ACTOR_CULT  ? CCustomSkins::FindHidden(aCult[actor.variant % std::size(aCult)])
                     : actor.actor == ACTOR_ALIEN ? CCustomSkins::GetAlien(actor.variant)
                                                  : -1;
    CChaosActors::Dress(pPed, skin);
}

void CChaosActors::Dress(CPed* pPed, int skin)
{
    if (skin < 0 || CCustomSkins::HasFailed(skin) || pPed->m_nModelIndex == CCustomSkins::GetModel(skin) || !pPed->m_pRwObject ||
        IsInVehicle(pPed) || !CCustomSkins::Load(skin))
    {
        return;
    }
    // the same as with the players
    if (CTask* pTask = pPed->m_pIntelligence->m_TaskMgr.m_aSecondaryTasks[TASK_SECONDARY_IK])
    {
        pTask->MakeAbortable(pPed, ABORT_PRIORITY_IMMEDIATE, nullptr);
    }
    const unsigned int animGroup = pPed->m_nAnimGroup;
    pPed->DeleteRwObject();
    pPed->m_nModelIndex = static_cast<unsigned short>(-1);
    pPed->SetModelIndex(CCustomSkins::GetModel(skin));
    pPed->m_nAnimGroup = animGroup;
}

CPed* CChaosActors::Find(int actorType)
{
    for (const SActor& actor : aActors)
    {
        CNetworkPed* pNetworkPed = actor.actor == actorType ? CNetworkPedManager::GetPed(actor.pedid) : nullptr;
        if (pNetworkPed && pNetworkPed->m_pPed && pNetworkPed->m_pPed->m_matrix)
        {
            return pNetworkPed->m_pPed;
        }
    }
    return nullptr;
}

std::vector<CPed*> CChaosActors::FindAll(int actorType)
{
    std::vector<CPed*> aFound;
    for (const SActor& actor : aActors)
    {
        CNetworkPed* pNetworkPed = actor.actor == actorType ? CNetworkPedManager::GetPed(actor.pedid) : nullptr;
        CPed* pPed = pNetworkPed ? pNetworkPed->m_pPed : nullptr;
        if (pPed && pPed->m_matrix && pPed->m_pIntelligence && pPed->IsAlive())
        {
            aFound.push_back(pPed);
        }
    }
    return aFound;
}

void CChaosActors::Process()
{
    const uint32_t now = GetTickCount();
    for (size_t i = 0; i < aActors.size();)
    {
        SActor& actor = aActors[i];
        CNetworkPed* pNetworkPed = CNetworkPedManager::GetPed(actor.pedid);
        CPed* pPed = pNetworkPed ? pNetworkPed->m_pPed : nullptr;
        const bool isHere = pPed && pPed->m_matrix && pPed->m_pIntelligence;
        actor.seenAt = isHere ? now : actor.seenAt;
        const bool isAlive = isHere && pPed->IsAlive();

        if ((isHere && !isAlive) || now - actor.seenAt > MISSING_MS || (!actor.isMine && now - actor.heardAt > FORGET_MS))
        {
            Silence(actor);  // dead men don't talk
            aActors.erase(aActors.begin() + i);
            continue;
        }
        if (isAlive)
        {
            if (actor.isMine && now - actor.heardAt > REPEAT_MS)
            {
                Send(actor);
            }
            actor.distance = GetDistance(pPed->GetPosition(), TheCamera.GetPosition());
            if (actor.actor == ACTOR_FAN)
            {
                Speak(actor, pPed);
            }
            else
            {
                DressActor(actor, pPed);
            }
        }
        i++;
    }
}

void CChaosActors::Reset()
{
    for (SActor& actor : aActors)
    {
        Silence(actor);
    }
    aActors.clear();
}

void CChaosActors::Draw()
{
    const SActor* pClosest = nullptr;
    for (const SActor& actor : aActors)
    {
        if (actor.actor == ACTOR_FAN && actor.said >= 0.0f && actor.distance < WORDS_DISTANCE && (!pClosest || actor.distance < pClosest->distance))
        {
            pClosest = &actor;
        }
    }
    if (!pClosest)
    {
        return;
    }
    for (const SSubtitle& subtitle : CChaosFiles::GetSubtitles(FILE_FAN))
    {
        if (pClosest->said >= subtitle.begin && pClosest->said < subtitle.end)
        {
            CChaosHud::DrawMessage(L"{fff4c8}" + subtitle.text, 0.86f);
            return;
        }
    }
}
