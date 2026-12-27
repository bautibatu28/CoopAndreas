#include "stdafx.h"
#include "CRadioSync.h"
#include "COwnRadio.h"
#include "CServerTime.h"

using namespace RadioEngine;
using RadioShared::Timeline;

static_assert(RadioShared::QUEUE_SIZE == RadioEngine::QUEUE_SIZE, "the queue is sent as it is");

// the station is out of date if its leader hasn't said anything for so long
static constexpr uint32_t STATION_LIFETIME_MS = 8000;

// The engine decodes 2 buffers ahead, so it goes on to the next track up to 6-9 seconds before it is heard, and until
// then the reported position is wrong
static constexpr int32_t MIN_RELIABLE_POSITION_MS = 5000;
static constexpr uint32_t MIN_RELIABLE_PLAY_TIME_MS = 5000;
static constexpr uint32_t TRACK_CHANGE_GRACE_MS = 10000;
static constexpr uint32_t WRONG_TRACK_GRACE_MS = 1500;

// Seeking makes a pause of about a second, so it isn't worth doing for a smaller difference
static constexpr int32_t MAX_DRIFT_MS = 400;
static constexpr int32_t MAX_DRIFT_AFTER_RETRIES_MS = 1500;
static constexpr int MAX_PRECISE_RESYNCS = 2;
static constexpr uint32_t RESYNC_COOLDOWN_MS = 8000;

// the leader's own game was frozen (alt-tab, pause), don't try to catch up
static constexpr int32_t MAX_LEADER_CATCH_UP_MS = 20000;
static constexpr uint32_t NO_PROGRESS_TIMEOUT_MS = 3000;

static constexpr int MAX_START_LATENCY_MS = 1500;

CRadioSync::SStation CRadioSync::ms_aStations[RadioShared::LAST_STATION + 1];
CRadioSync::SSegment CRadioSync::ms_segment;

static int32_t TimeDiff(uint32_t a, uint32_t b)
{ return static_cast<int32_t>(a - b); }

static bool Chance(int percent)
{ return rand() % 100 < percent; }

static int GetQueueCount(const SSettings& settings)
{
    int count = 0;
    while (count < RadioEngine::QUEUE_SIZE && settings.trackQueue[count] >= 0)
    {
        count++;
    }
    return count;
}

void CRadioSync::Reset()
{
    for (SStation& station : ms_aStations)
    {
        station = SStation();
    }
    ms_segment = SSegment();
    ms_nListeningTo = 0;
    ms_nPendingStation = 0;
    ms_bMismatch = false;
    ms_bCalibrate = false;
    CRadioVehicleSync::Reset();
}

bool CRadioSync::IsFollowing(const SStation& station)
{
    return station.valid && station.leader.valid() && station.leader != CNetworkPlayerManager::m_localPlayerId &&
           g_serverTime - station.receivedAt < STATION_LIFETIME_MS;
}

// another version of the game or an audio mod may have less tracks
bool CRadioSync::IsPlayable(const Timeline& timeline)
{
    const int trackCount = GetTrackCount();
    for (int i = 0; i < timeline.count; i++)
    {
        if (timeline.trackIds[i] < 0 || timeline.trackIds[i] >= trackCount)
        {
            return false;
        }
    }
    return timeline.count > 0;
}

void CRadioSync::HandlePacket(const Packets::Radio::RadioStationState& packet)
{
    if (!RadioShared::IsSyncedStation(packet.station) || !packet.listening)
    {
        return;
    }

    SStation& station = ms_aStations[packet.station];
    const bool wasLeader = station.leader == CNetworkPlayerManager::m_localPlayerId;
    const bool isLeader = packet.leaderPlayerid == CNetworkPlayerManager::m_localPlayerId;

    station.leader = packet.leaderPlayerid;
    station.receivedAt = g_serverTime;

    if (!isLeader)
    {
        if (!IsPlayable(packet.timeline))
        {
            station.valid = false;
            return;
        }
        station.valid = true;
        station.timeline = packet.timeline;
        return;
    }

    if (!wasLeader)
    {
        // took the station over, keep the timeline that everyone is already following
        if (station.valid && ms_nListeningTo == packet.station &&
            station.timeline.trackIds[0] == ms_segment.trackId && station.timeline.exact)
        {
            ms_segment.startedAt = station.timeline.startedAt;
            ms_segment.exact = true;
        }
        ms_bMismatch = false;
        ms_bSendNow = true;
    }
}

void CRadioSync::FillFromTimeline(SSettings& settings, const Timeline& timeline)
{
    for (int i = 0; i < RadioEngine::QUEUE_SIZE; i++)
    {
        const bool used = i < timeline.count;
        settings.trackQueue[i] = used ? timeline.trackIds[i] : -1;
        settings.trackTypes[i] = used ? static_cast<int8_t>(timeline.trackTypes[i]) : TRACK_NONE;
        settings.trackIndices[i] = used ? static_cast<int8_t>(timeline.trackIndices[i]) : -1;
    }
    settings.playTime = std::max(TimeDiff(g_serverTime, timeline.startedAt) + ms_nStartLatency, 0);
}

void CRadioSync::StartRadio(SManager& manager, int station, int8_t bassSetting, float bassGain, bool skipTrack)
{
    station = std::min(station, RadioShared::STATION_OFF);

    if (IsPaused())
    {
        manager.enabledInPauseMode = true;

        if (IsRadioOn() && station == manager.active.station && station >= 0)
        {
            manager.states[station].timeInPauseMode = GetPauseModeTime();
            return;
        }
    }

    if (station != RadioShared::STATION_OFF && IsAmbienceTrackActive())
    {
        if (!IsPaused() && DoesAmbienceTrackOverrideRadio())
        {
            ReportRetuneStop();
            return;
        }
        StopAmbienceTrack();
    }

    SSettings& requested = manager.requested;
    requested.station = static_cast<int8_t>(station);
    requested.bassSetting = bassSetting;
    requested.bassGain = bassGain;
    ms_nPendingStation = 0;

    if (station == RadioShared::STATION_OFF || station < 0)
    {
        for (int i = 0; i < RadioEngine::QUEUE_SIZE; i++)
        {
            requested.trackQueue[i] = -1;
            requested.trackTypes[i] = TRACK_NONE;
            requested.trackIndices[i] = -1;
        }
    }
    else if (station == RadioShared::STATION_USER_TRACKS && COwnRadio::IsAvailable())
    {
        // one endless track, it finds by itself where it has to be
        for (int i = 0; i < RadioEngine::QUEUE_SIZE; i++)
        {
            requested.trackQueue[i] = i == 0 ? COwnRadio::TRACK_ID : -1;
            requested.trackTypes[i] = i == 0 ? TRACK_USER : TRACK_NONE;
            requested.trackIndices[i] = i == 0 ? 0 : -1;
        }
        requested.playTime = 0;
    }
    else if (CNetwork::m_bAuthenticated && RadioShared::IsSyncedStation(station) && IsFollowing(ms_aStations[station]))
    {
        // somebody is already listening to it, join them
        FillFromTimeline(requested, ms_aStations[station].timeline);
        ms_nPendingStation = station;
    }
    else if (manager.states[station].timeInMs < 0 || !ContinueStation(station, skipTrack))
    {
        ChooseTracks(station);
        requested.playTime = ((rand() << 15) | rand()) % 300000;
    }

    if (manager.mode == MODE_STARTING || manager.mode == MODE_WAITING_TO_PLAY || manager.mode == MODE_PLAYING)
    {
        manager.mode = MODE_STOPPING;
    }

    if (station >= 0)
    {
        manager.states[station].timeInPauseMode = -1;
    }
    manager.startRequested = true;
}

void CRadioSync::Resync(SManager& manager)
{
    const SStation& station = ms_aStations[manager.active.station];

    manager.requested.station = manager.active.station;
    manager.requested.bassSetting = manager.active.bassSetting;
    manager.requested.bassGain = manager.active.bassGain;
    FillFromTimeline(manager.requested, station.timeline);
    ms_nPendingStation = manager.active.station;

    manager.mode = MODE_STOPPING;
    manager.startRequested = true;

    ms_nLastResyncAt = g_serverTime;
    ms_segment.resyncs++;
    ms_bMismatch = false;
}

void CRadioSync::BeginSegment(const SSettings& active, bool justStarted)
{
    // a resync seeks within the same track, the attempts have to be counted
    const int resyncs = active.trackQueue[0] == ms_segment.trackId ? ms_segment.resyncs : 0;

    ms_segment = SSegment();
    ms_segment.trackId = active.trackQueue[0];
    ms_segment.resyncs = resyncs;

    // Both halves of the buffer were just filled, or the engine has just started to decode the next track to one of
    // them. In both cases what is heard is 2 buffers behind of what is decoded
    int32_t position = justStarted ? active.playTime : -MIN_RELIABLE_POSITION_MS;
    SPlayback playback;
    if (GetPlayback(playback))
    {
        const int32_t estimated = playback.decodedMs - 2 * playback.bufferMs;
        if (justStarted ? estimated >= 0 : (estimated <= 0 && playback.decodedMs >= 0))
        {
            position = estimated;
        }
    }
    ms_segment.startedAt = g_serverTime - position;
}

void CRadioSync::Measure()
{
    SPlayback playback;
    if (!GetPlayback(playback) || playback.stamp == ms_nLastStamp)
    {
        return;
    }

    static constexpr int32_t STATE_STARTED = -1;
    static constexpr int32_t STATE_PLAYING = -3;
    if (playback.state != STATE_STARTED && playback.state != STATE_PLAYING)
    {
        return;
    }

    ms_nLastStamp = playback.stamp;
    ms_nLastProgressAt = g_serverTime;

    if (playback.positionMs < std::max(MIN_RELIABLE_POSITION_MS, playback.bufferMs) || playback.ageMs > 1000 ||
        g_serverTime - ms_nPlayingSince < MIN_RELIABLE_PLAY_TIME_MS || GetPlayingTrackId() != ms_segment.trackId)
    {
        return;
    }

    const uint32_t startedAt = g_serverTime - (playback.positionMs + playback.ageMs);
    if (ms_segment.sampleCount == 0)
    {
        ms_segment.sampleBase = startedAt;
    }
    ms_segment.samples[ms_segment.sampleCount % 3] = TimeDiff(startedAt, ms_segment.sampleBase);
    ms_segment.sampleCount++;
}

bool CRadioSync::GetMeasuredStart(uint32_t& startedAt)
{
    if (ms_segment.sampleCount < 3)
    {
        return false;
    }

    const int32_t a = ms_segment.samples[0], b = ms_segment.samples[1], c = ms_segment.samples[2];
    const int32_t median = std::max(std::min(a, b), std::min(std::max(a, b), c));
    startedAt = ms_segment.sampleBase + median;
    return true;
}

// The game adds tracks only when the last one starts, and that's too late to send them to the others. So the leader
// does it one track earlier
void CRadioSync::ExtendQueue(SManager& manager)
{
    SSettings& active = manager.active;
    int8_t count = static_cast<int8_t>(GetQueueCount(active));
    if (count == 0 || count > 2)
    {
        return;
    }

    const int station = active.station;
    const bool hadNext = count > 1;
    const int8_t lastType = active.trackTypes[count - 1];
    const bool isLastMusic = lastType == TRACK_INTRO || lastType == TRACK_MUSIC || lastType == TRACK_OUTRO;

    if (isLastMusic && Chance(50))
    {
        QueueUp(station, &count, TRACK_INDENT, active);
    }

    if (isLastMusic && (manager.tracksInARow[station] >= 2 || Chance(50)))
    {
        if (!QueueUp(station, &count, TRACK_DJ_BANTER, active))
        {
            QueueUp(station, &count, TRACK_ADVERT, active);
        }
    }
    else if (count <= RadioEngine::QUEUE_SIZE - 3)
    {
        QueueUp(station, &count, TRACK_INTRO, active);
    }

    if (!hadNext && active.trackQueue[1] >= 0 && GetPlayingTrackId() == active.trackQueue[0])
    {
        SetTracks(active.trackQueue[0], active.trackQueue[1], active.trackFlags);
    }
}

void CRadioSync::Publish(const SSettings& active, SStation* pStation)
{
    Packets::Radio::RadioStationState packet{};
    packet.station = active.station;
    packet.listening = true;

    Timeline& timeline = packet.timeline;
    const int count = GetQueueCount(active);
    for (int i = 0; i < count; i++)
    {
        if (active.trackTypes[i] < 0 || active.trackTypes[i] > RadioShared::MAX_TRACK_TYPE ||
            active.trackQueue[i] > RadioShared::MAX_TRACK_ID)
        {
            break;
        }
        timeline.trackIds[i] = active.trackQueue[i];
        timeline.trackTypes[i] = active.trackTypes[i];
        timeline.trackIndices[i] = std::clamp<int>(active.trackIndices[i], -1, RadioShared::MAX_TRACK_INDEX);
        timeline.count = i + 1;
    }
    if (timeline.count == 0)
    {
        return;
    }
    timeline.startedAt = ms_segment.startedAt;
    timeline.exact = ms_segment.exact;

    if (pStation)
    {
        pStation->valid = true;
        pStation->timeline = timeline;
    }

    GetPacketFactory().Send(packet);
    ms_nLastSentAt = g_serverTime;
    ms_bSendNow = false;
}

void CRadioSync::StopListening()
{
    if (ms_nListeningTo == 0)
    {
        return;
    }

    Packets::Radio::RadioStationState packet{};
    packet.station = ms_nListeningTo;
    packet.listening = false;
    GetPacketFactory().Send(packet);
    ms_nListeningTo = 0;
}

void CRadioSync::Lead(SManager& manager, SStation& station)
{
    SSettings& active = manager.active;

    ExtendQueue(manager);

    uint32_t measured;
    if (GetMeasuredStart(measured))
    {
        const int32_t drift = TimeDiff(measured, ms_segment.startedAt);
        if (!ms_segment.exact)
        {
            ms_segment.startedAt = measured;
            ms_segment.exact = true;
            ms_bSendNow = true;
        }
        else if (std::abs(drift) > MAX_LEADER_CATCH_UP_MS)
        {
            ms_segment.startedAt = measured;
            ms_bSendNow = true;
        }
        else if (std::abs(drift) > MAX_DRIFT_MS && ms_segment.resyncs < MAX_PRECISE_RESYNCS &&
                 g_serverTime - ms_nLastResyncAt > RESYNC_COOLDOWN_MS)
        {
            // it was frozen for a moment, but the others have kept listening
            Publish(active, &station);
            Resync(manager);
            return;
        }
    }

    bool changed = ms_bSendNow || !station.valid;
    for (int i = 0; i < RadioEngine::QUEUE_SIZE && !changed; i++)
    {
        const int sent = i < station.timeline.count ? station.timeline.trackIds[i] : -1;
        changed = sent != active.trackQueue[i];
    }

    if (changed || g_serverTime - ms_nLastSentAt >= RadioShared::HEARTBEAT_INTERVAL_MS)
    {
        Publish(active, &station);
    }
}

// replaces the tracks that are queued up after active.trackQueue[to] by the ones after timeline.trackIds[from]
void CRadioSync::ApplyQueue(SSettings& active, const Timeline& timeline, int from, int to)
{
    // the leader hasn't chosen the next ones yet
    if (from + 1 >= timeline.count)
    {
        return;
    }

    const int oldNext = active.trackQueue[1];
    for (int i = to + 1, j = from + 1; i < RadioEngine::QUEUE_SIZE; i++, j++)
    {
        const bool used = j < timeline.count;
        active.trackQueue[i] = used ? timeline.trackIds[j] : -1;
        active.trackTypes[i] = used ? static_cast<int8_t>(timeline.trackTypes[j]) : TRACK_NONE;
        active.trackIndices[i] = used ? static_cast<int8_t>(timeline.trackIndices[j]) : -1;
    }

    if (active.trackQueue[1] != oldNext && GetPlayingTrackId() == active.trackQueue[0])
    {
        SetTracks(active.trackQueue[0], active.trackQueue[1], active.trackFlags);
    }
}

void CRadioSync::Follow(SManager& manager, SStation& station)
{
    SSettings& active = manager.active;
    const Timeline& timeline = station.timeline;

    // the server ignores it while the leader is alive, otherwise it makes us the new one
    if (ms_bSendNow || g_serverTime - ms_nLastSentAt >= RadioShared::HEARTBEAT_INTERVAL_MS)
    {
        Publish(active, nullptr);
    }

    bool sameTrack = false;
    uint32_t grace = WRONG_TRACK_GRACE_MS;

    if (active.trackQueue[0] == timeline.trackIds[0])
    {
        sameTrack = true;
        ApplyQueue(active, timeline, 0, 0);
    }
    else if (active.trackQueue[1] == timeline.trackIds[0])
    {
        // the leader has just gone on to the next track, we are about to do it too
        grace = TRACK_CHANGE_GRACE_MS;
        ApplyQueue(active, timeline, 0, 1);
    }
    else if (timeline.count > 1 && active.trackQueue[0] == timeline.trackIds[1])
    {
        // we've done it earlier than the leader
        grace = TRACK_CHANGE_GRACE_MS;
        ApplyQueue(active, timeline, 1, 0);
    }

    if (!sameTrack)
    {
        if (!ms_bMismatch)
        {
            ms_bMismatch = true;
            ms_nMismatchSince = g_serverTime;
        }
        else if (g_serverTime - ms_nMismatchSince > grace && !IsPaused())
        {
            Resync(manager);
        }
        return;
    }
    ms_bMismatch = false;

    uint32_t measured;
    if (!timeline.exact || !GetMeasuredStart(measured))
    {
        return;
    }

    // > 0 - we are late
    const int32_t drift = TimeDiff(measured, timeline.startedAt);

    if (ms_bCalibrate)
    {
        ms_bCalibrate = false;
        if (std::abs(drift) < MAX_START_LATENCY_MS)
        {
            ms_nStartLatency = std::clamp(ms_nStartLatency + drift, 0, MAX_START_LATENCY_MS);
        }
    }

    const int32_t maxDrift =
        ms_segment.resyncs < MAX_PRECISE_RESYNCS ? MAX_DRIFT_MS : MAX_DRIFT_AFTER_RETRIES_MS;
    if (std::abs(drift) > maxDrift && g_serverTime - ms_nLastResyncAt > RESYNC_COOLDOWN_MS && !IsPaused())
    {
        Resync(manager);
    }
}

void CRadioSync::Process()
{
    SManager& manager = GetManager();
    SSettings& active = manager.active;

    // the station is being tuned, it takes a while, so keep the position up to date
    if (ms_nPendingStation != 0 && manager.startRequested && manager.requested.station == ms_nPendingStation)
    {
        FillFromTimeline(manager.requested, ms_aStations[ms_nPendingStation].timeline);
    }

    if (manager.mode != MODE_PLAYING || manager.startRequested || !RadioShared::IsSyncedStation(active.station) ||
        active.trackQueue[0] < 0)
    {
        ms_nPlayingSince = 0;

        const bool isOff = manager.mode == MODE_STOPPED && !manager.startRequested;
        const bool isOther = manager.mode == MODE_PLAYING && active.station != ms_nListeningTo;
        if (isOff || isOther)
        {
            StopListening();
        }
        return;
    }

    SStation& station = ms_aStations[active.station];

    const bool justStarted = ms_nPlayingSince == 0;
    if (justStarted)
    {
        ms_nPlayingSince = std::max(g_serverTime, 1u);
        ms_nLastProgressAt = g_serverTime;
        ms_bMismatch = false;
        ms_bSendNow = true;
        ms_bCalibrate = ms_nPendingStation == active.station && station.timeline.exact;
        ms_nPendingStation = 0;
        ms_nListeningTo = active.station;
    }

    if (justStarted || ms_segment.trackId != active.trackQueue[0])
    {
        BeginSegment(active, justStarted);
        if (!justStarted)
        {
            ms_bCalibrate = false;
        }
    }

    Measure();

    // the sound is frozen (alt-tab, pause menu), let somebody else lead
    if (g_serverTime - ms_nLastProgressAt > NO_PROGRESS_TIMEOUT_MS)
    {
        return;
    }

    if (IsFollowing(station))
    {
        Follow(manager, station);
        return;
    }

    // either we are the leader or there is nobody, then the server will choose us
    Lead(manager, station);
}

void CRadioVehicleSync::Reset()
{
    ms_mapStations.clear();
    ms_vehicleId = vehicleid_t();
    ms_nTarget = 0;
    ms_nUnconfirmed = 0;
}

// 0 - the radio is being tuned or there is no radio
int CRadioVehicleSync::GetSettledStation()
{
    const SManager& manager = GetManager();
    if (manager.startRequested || manager.stationsListed || manager.stationsListDown || manager.scriptRequest >= 0)
    {
        return 0;
    }

    if (manager.mode == MODE_PLAYING ||
        (manager.mode == MODE_STOPPED && manager.active.station == RadioShared::STATION_OFF))
    {
        return std::max<int>(manager.active.station, 0);
    }
    return 0;
}

bool CRadioVehicleSync::HasOtherPlayers(CVehicle* pVehicle)
{
    for (CNetworkPlayer* pNetworkPlayer : CNetworkPlayerManager::m_pPlayers)
    {
        CPlayerPed* pPed = pNetworkPlayer->m_pPed;
        if (pPed && pPed->m_nPedFlags.bInVehicle && pPed->m_pVehicle == pVehicle)
        {
            return true;
        }
    }
    return false;
}

void CRadioVehicleSync::HandlePacket(const Packets::Radio::RadioVehicleStation& packet)
{
    if (!RadioShared::IsSharedVehicleStation(packet.station))
    {
        return;
    }

    const bool isMine = packet.senderPlayerid == CNetworkPlayerManager::m_localPlayerId;
    const bool isInside = packet.vehicleid == ms_vehicleId;

    if (isMine)
    {
        if (isInside && ms_nUnconfirmed > 0)
        {
            ms_nUnconfirmed--;
        }
        return;
    }

    // Our own change is still on its way, so the server will send it to everyone after this one
    if (isInside && ms_nUnconfirmed > 0)
    {
        return;
    }

    // Without the files there is only silence instead of the own station. Don't make the others leave it
    int station = packet.station;
    if (station == RadioShared::STATION_USER_TRACKS && !COwnRadio::IsAvailable())
    {
        station = RadioShared::STATION_OFF;
        if (isInside)
        {
            COwnRadio::TellThatFileIsMissing();
        }
    }
    ms_mapStations[packet.vehicleid] = station;

    if (isInside)
    {
        ms_nTarget = station;
        ms_nTargetSince = g_serverTime;
        ms_nLastRetuneAt = 0;
        return;
    }

    // it will play when somebody gets in
    CNetworkVehicle* pNetworkVehicle = CNetworkVehicleManager::GetVehicle(packet.vehicleid);
    if (pNetworkVehicle && pNetworkVehicle->m_pVehicle)
    {
        pNetworkVehicle->m_pVehicle->m_vehicleAudio.m_settings.m_nRadioID = static_cast<eRadioID>(station);
    }
}

void CRadioVehicleSync::Process()
{
    static constexpr uint32_t TARGET_TIMEOUT_MS = 15000;
    static constexpr uint32_t RETUNE_INTERVAL_MS = 5000;
    static constexpr uint32_t CONFIRM_TIMEOUT_MS = 3000;

    CPlayerPed* pLocalPed = FindPlayerPed(0);
    CVehicle* pVehicle = pLocalPed && pLocalPed->m_nPedFlags.bInVehicle ? pLocalPed->m_pVehicle : nullptr;
    CNetworkVehicle* pNetworkVehicle = pVehicle ? CNetworkVehicleManager::GetVehicle(pVehicle) : nullptr;

    if (!pNetworkVehicle || pVehicle->m_vehicleAudio.m_settings.m_nRadioType != RADIO_CIVILIAN)
    {
        ms_vehicleId = vehicleid_t();
        ms_nTarget = 0;
        ms_nUnconfirmed = 0;
        return;
    }

    if (pNetworkVehicle->m_vehicleId != ms_vehicleId)
    {
        ms_vehicleId = pNetworkVehicle->m_vehicleId;
        ms_nTarget = 0;
        ms_nUnconfirmed = 0;

        // got in to somebody, listen to what they are listening
        auto it = ms_mapStations.find(ms_vehicleId);
        if (it != ms_mapStations.end() && HasOtherPlayers(pVehicle))
        {
            ms_nTarget = it->second;
            ms_nTargetSince = g_serverTime;
            ms_nLastRetuneAt = 0;
        }
    }

    if (ms_nUnconfirmed > 0 && g_serverTime - ms_nAnnouncedAt > CONFIRM_TIMEOUT_MS)
    {
        ms_nUnconfirmed = 0;
    }

    const int station = GetSettledStation();

    if (ms_nTarget != 0)
    {
        if (station == ms_nTarget)
        {
            ms_nTarget = 0;
        }
        else if (g_serverTime - ms_nTargetSince > TARGET_TIMEOUT_MS)
        {
            // couldn't switch it, don't make the others switch back to ours
            ms_nTarget = 0;
            ms_mapStations[ms_vehicleId] = station;
        }
        else if (station != 0 && (ms_nLastRetuneAt == 0 || g_serverTime - ms_nLastRetuneAt > RETUNE_INTERVAL_MS))
        {
            Retune(ms_nTarget);
            ms_nLastRetuneAt = std::max(g_serverTime, 1u);
        }
        return;
    }

    if (!RadioShared::IsSharedVehicleStation(station) ||
        (station == RadioShared::STATION_USER_TRACKS && !COwnRadio::IsAvailable()))
    {
        return;
    }

    auto it = ms_mapStations.find(ms_vehicleId);
    if (it != ms_mapStations.end() && it->second == station)
    {
        return;
    }

    ms_mapStations[ms_vehicleId] = station;
    ms_nUnconfirmed++;
    ms_nAnnouncedAt = g_serverTime;

    Packets::Radio::RadioVehicleStation packet{};
    packet.vehicleid = ms_vehicleId;
    packet.station = station;
    GetPacketFactory().Send(packet);
}
