#pragma once

#include <cmath>
#include <cstdint>
#include "config.h"
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// SA Rainbomizer rolls its own dice on every computer. The host shares what has come out, so everyone sees the same
namespace ChaosShared
{
static constexpr int CHUNK_SIZE = 480;
static constexpr int MAX_CHUNKS = 24;

// the chaos mode: something random happens to everybody from time to time
static constexpr int OPTION_COUNT = 3;
static constexpr int MAX_ACTIVE_EFFECTS = 14;
static constexpr int MAX_EFFECT_ID = 255;
static constexpr int EFFECT_NONE = 0;
static constexpr int MAX_VOTES = 63;

static constexpr int NEXTBOT_COUNT = 2;
static constexpr float MAX_COORDINATE = 20000.0f;
static constexpr float MAX_SPEED = 5.0f;

// what one player does and the others have to do too
enum eAction
{
    ACTION_PUSH_VEHICLE,  // only whoever moves it
    ACTION_EXPLODE,
    ACTION_EXPLODE_VEHICLE,
    ACTION_COUNT
};

// false - it has been spoiled on the way, or somebody is joking
template <typename Stream>
bool SerializeVector(Stream& stream, CVector& vector, float limit)
{
    serialize_float(stream, vector.x);
    serialize_float(stream, vector.y);
    serialize_float(stream, vector.z);
    for (float value : {vector.x, vector.y, vector.z})
    {
        if (Stream::IsReading && !(std::isfinite(value) && std::fabs(value) <= limit))
        {
            return false;
        }
    }
    return true;
}
}  // namespace ChaosShared

namespace Packets::Chaos
{
// host -> everyone: a part of the colours of the vehicles and of the sky
class WorldLook : public Packet
{
    DEFINE_PACKET_TYPE(WorldLook, ePacketType::WORLD_LOOK, ePacketChannel::EVENT);

public:
    int32_t chunk = 0;
    uint8_t data[ChaosShared::CHUNK_SIZE]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, chunk, 0, ChaosShared::MAX_CHUNKS - 1);
        serialize_bytes(stream, data, ChaosShared::CHUNK_SIZE);
        return true;
    }
};

// host -> everyone, periodically
class ChaosState : public Packet
{
    DEFINE_PACKET_TYPE(ChaosState, ePacketType::CHAOS_STATE, ePacketChannel::EVENT);

public:
    uint32_t colourSeed = 0;
    bool riot = false;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_uint32(stream, colourSeed);
        serialize_bool(stream, riot);
        return true;
    }
};

// host -> everyone, periodically and when something changes. It holds everything, so the players who have joined later, or the
// one who becomes the host, just go on with it
class ChaosModeState : public Packet
{
    DEFINE_PACKET_TYPE(ChaosModeState, ePacketType::CHAOS_MODE_STATE, ePacketChannel::EVENT);

public:
    struct SActiveEffect
    {
        int32_t effect = ChaosShared::EFFECT_NONE;
        uint32_t seed = 0;       // everybody makes the same random choices with it
        uint32_t startedAt = 0;  // server time
    };

    bool enabled = false;
    bool mild = false;  // without the effects which kill
    uint32_t intervalMs = 0;
    uint32_t nextVoteAt = 0;  // server time

    bool voting = false;
    uint32_t voteEndsAt = 0;  // server time
    int32_t options[ChaosShared::OPTION_COUNT]{};
    int32_t votes[ChaosShared::OPTION_COUNT]{};

    int32_t activeCount = 0;
    SActiveEffect active[ChaosShared::MAX_ACTIVE_EFFECTS]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_bool(stream, enabled);
        if (!enabled)
        {
            return true;
        }
        serialize_bool(stream, mild);
        serialize_uint32(stream, intervalMs);
        serialize_uint32(stream, nextVoteAt);
        serialize_bool(stream, voting);
        if (voting)
        {
            serialize_uint32(stream, voteEndsAt);
            for (int i = 0; i < ChaosShared::OPTION_COUNT; i++)
            {
                serialize_int(stream, options[i], 0, ChaosShared::MAX_EFFECT_ID);
                serialize_int(stream, votes[i], 0, ChaosShared::MAX_VOTES);
            }
        }
        serialize_int(stream, activeCount, 0, ChaosShared::MAX_ACTIVE_EFFECTS);
        for (int i = 0; i < activeCount; i++)
        {
            serialize_int(stream, active[i].effect, 0, ChaosShared::MAX_EFFECT_ID);
            serialize_uint32(stream, active[i].seed);
            serialize_uint32(stream, active[i].startedAt);
        }
        return true;
    }
};

// player -> host
class ChaosVote : public Packet
{
    DEFINE_PACKET_TYPE(ChaosVote, ePacketType::CHAOS_VOTE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t voteEndsAt = 0;  // which vote it is for, it may come late
    int32_t option = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, voteEndsAt);
        serialize_int(stream, option, 0, ChaosShared::OPTION_COUNT - 1);
        return true;
    }
};

// player -> everyone
class ChaosAction : public Packet
{
    DEFINE_PACKET_TYPE(ChaosAction, ePacketType::CHAOS_ACTION, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t action = ChaosShared::ACTION_PUSH_VEHICLE;
    vehicleid_t vehicleid{};
    CVector position{};
    CVector speed{};
    CVector turn{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, action, 0, ChaosShared::ACTION_COUNT - 1);
        if (action != ChaosShared::ACTION_EXPLODE)
        {
            serialize_vehicleid(stream, vehicleid);
        }
        if (action == ChaosShared::ACTION_PUSH_VEHICLE)
        {
            return ChaosShared::SerializeVector(stream, speed, ChaosShared::MAX_SPEED) &&
                   ChaosShared::SerializeVector(stream, turn, ChaosShared::MAX_SPEED);
        }
        return ChaosShared::SerializeVector(stream, position, ChaosShared::MAX_COORDINATE);
    }
};

// host -> everyone, several times per second: where the picture which chases the players is
class ChaosNextbot : public Packet
{
    DEFINE_PACKET_TYPE(ChaosNextbot, ePacketType::CHAOS_NEXTBOT, ePacketChannel::SYNC);

public:
    int32_t index = 0;
    uint32_t startedAt = 0;  // of its effect, so an old one isn't taken for the new one
    CVector position{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, index, 0, ChaosShared::NEXTBOT_COUNT - 1);
        serialize_uint32(stream, startedAt);
        return ChaosShared::SerializeVector(stream, position, ChaosShared::MAX_COORDINATE);
    }
};
}  // namespace Packets::Chaos
