#pragma once

#include <cstdint>
#include "network/packet.h"
#include "serialize.h"

// SA Rainbomizer rolls its own dice on every computer. The host shares what has come out, so everyone sees the same
namespace ChaosShared
{
static constexpr int CHUNK_SIZE = 480;
static constexpr int MAX_CHUNKS = 24;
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
}  // namespace Packets::Chaos
