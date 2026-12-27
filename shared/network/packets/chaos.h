#pragma once

#include <cstdint>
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
}  // namespace Packets::Chaos
