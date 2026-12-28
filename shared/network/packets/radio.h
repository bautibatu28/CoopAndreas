#pragma once

#include <cstdint>
#include "network/ids.h"
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// How the radio sync works:
//
// Every station has a "leader", one of the players that are listening to it. The leader's game keeps picking the
// songs, adverts and DJ lines as usual, and announces what is playing and since when. The other listeners play the
// same queue at the same position. The server chooses the leader, remembers the last state of every station
// and hands the station over to another listener when the leader stops listening.

namespace RadioShared
{
// the stations that can be synced: from Playback FM to WCTR. The police radio is always local. The own station, which takes the
// place of the user tracks, doesn't need it: it is always on the air, and the clock of the server says where it is now
static constexpr int FIRST_STATION = 1;
static constexpr int LAST_STATION = 11;
static constexpr int STATION_USER_TRACKS = 12;
static constexpr int STATION_OFF = 13;

static constexpr int QUEUE_SIZE = 5;
static constexpr int MAX_TRACK_ID = 8191;
static constexpr int MAX_TRACK_TYPE = 5;  // indent, advert, dj banter, intro, track, outro
static constexpr int MAX_TRACK_INDEX = 30;

static constexpr uint32_t HEARTBEAT_INTERVAL_MS = 2000;
static constexpr uint32_t LEADER_TIMEOUT_MS = 5000;

inline bool IsSyncedStation(int station)
{ return station >= FIRST_STATION && station <= LAST_STATION; }

inline bool IsSharedVehicleStation(int station)
{ return IsSyncedStation(station) || station == STATION_USER_TRACKS || station == STATION_OFF; }

struct Timeline
{
    int32_t trackIds[QUEUE_SIZE] = {-1, -1, -1, -1, -1};
    int32_t trackTypes[QUEUE_SIZE] = {0, 0, 0, 0, 0};
    int32_t trackIndices[QUEUE_SIZE] = {-1, -1, -1, -1, -1};
    int32_t count = 0;

    // the server time when trackIds[0] was at 0 ms. It wraps around, always compare it by a signed difference
    uint32_t startedAt = 0;

    // false until the leader has measured the real playback position of trackIds[0]
    bool exact = false;
};
}  // namespace RadioShared

namespace Packets::Radio
{
// client -> server: what the sender is listening to, sent periodically
// server -> client: the state of the station according to its leader
class RadioStationState : public Packet
{
    DEFINE_PACKET_TYPE(RadioStationState, ePacketType::RADIO_STATION_STATE, ePacketChannel::EVENT);

public:
    playerid_t leaderPlayerid{};  // set by the server
    int32_t station = RadioShared::FIRST_STATION;
    bool listening = false;  // false - the sender is not listening to the station anymore
    RadioShared::Timeline timeline{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_playerid(stream, leaderPlayerid);
        serialize_int(stream, station, RadioShared::FIRST_STATION, RadioShared::LAST_STATION);
        serialize_bool(stream, listening);
        if (!listening)
        {
            return true;
        }

        serialize_int(stream, timeline.count, 1, RadioShared::QUEUE_SIZE);
        for (int i = 0; i < RadioShared::QUEUE_SIZE; i++)
        {
            if (i >= timeline.count)
            {
                if (Stream::IsReading)
                {
                    timeline.trackIds[i] = -1;
                    timeline.trackTypes[i] = 0;
                    timeline.trackIndices[i] = -1;
                }
                continue;
            }
            serialize_int(stream, timeline.trackIds[i], 0, RadioShared::MAX_TRACK_ID);
            serialize_int(stream, timeline.trackTypes[i], 0, RadioShared::MAX_TRACK_TYPE);
            serialize_int(stream, timeline.trackIndices[i], -1, RadioShared::MAX_TRACK_INDEX);
        }
        serialize_uint32(stream, timeline.startedAt);
        serialize_bool(stream, timeline.exact);
        return true;
    }
};

// The station of a vehicle belongs to the server. Somebody inside asks for another one, and only when he has pressed the button:
// what his game plays by itself doesn't matter. The server numbers the changes and sends each of them to everybody, the sender
// too, so if two players switch it at the same time, the last one wins for all of them
class RadioVehicleStation : public Packet
{
    DEFINE_PACKET_TYPE(RadioVehicleStation, ePacketType::RADIO_VEHICLE_STATION, ePacketChannel::EVENT);

public:
    playerid_t senderPlayerid{};  // set by the server
    vehicleid_t vehicleid{};
    int32_t station = RadioShared::STATION_OFF;
    bool isFirst = false;  // client -> server: nobody has chosen anything, this is what was playing. It never replaces a choice
    uint32_t revision = 0;  // set by the server, the bigger one is the newer one

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_playerid(stream, senderPlayerid);
        serialize_vehicleid(stream, vehicleid);
        serialize_int(stream, station, RadioShared::FIRST_STATION, RadioShared::STATION_OFF);
        serialize_bool(stream, isFirst);
        serialize_uint32(stream, revision);
        return true;
    }
};

// server -> client: where the own station is, (server time + base) % its length
// host -> server: the host has moved it
class OwnRadioClock : public Packet
{
    DEFINE_PACKET_TYPE(OwnRadioClock, ePacketType::OWN_RADIO_CLOCK, ePacketChannel::EVENT);

public:
    uint32_t base = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_uint32(stream, base);
        return true;
    }
};

// everyone -> everyone: the sender has the files of the own station, and which ones
class OwnRadioFile : public Packet
{
    DEFINE_PACKET_TYPE(OwnRadioFile, ePacketType::OWN_RADIO_FILE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t fingerprint = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, fingerprint);
        return true;
    }
};
}  // namespace Packets::Radio
