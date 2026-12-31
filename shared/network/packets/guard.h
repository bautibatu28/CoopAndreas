#pragma once

#include <cstdint>
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// The bodyguards of the president: he speaks in public, somebody shoots at him, one of the players jumps in front of the bullet,
// and all of them take him to where he says. It happens once
namespace GuardShared
{
enum eStage
{
    STAGE_WAITING,  // he is there every day, for whoever finds him
    STAGE_SPEECH,
    STAGE_CHECK,    // whoever presses the key at the best moment is the one who jumps
    STAGE_JUMP,
    STAGE_ESCORT,
    STAGE_HOME,     // they have arrived
    STAGE_LOST,     // he is dead. After a while he is waiting again
    STAGE_OVER,
    STAGE_COUNT
};

enum eEvent
{
    EVENT_ARRIVE,   // somebody has found him, and the others are there too
    EVENT_HERE,     // this player is watching the scene of this stage
    EVENT_NEXT,     // it has ended. `value` is the stage
    EVENT_SCORE,    // 0 - he hasn't pressed it, or too late
    EVENT_CAR,      // whoever had to bring the car has brought it
    EVENT_LEFT,     // it has begun to move
    EVENT_ARRIVED,
    EVENT_LOST,
    EVENT_COUNT
};

static constexpr int MAX_VALUE = 100;
static constexpr int MAX_TRIES = 3;
static constexpr uint32_t AGAIN_MS = 25000;      // after they have lost him
static constexpr uint32_t CHECK_MS = 4200;       // how long they have got
static constexpr uint32_t CHECK_LATE_MS = 1500;  // and what their answers take
}  // namespace GuardShared

namespace Packets::Guard
{
// server -> everyone
class GuardState : public Packet
{
    DEFINE_PACKET_TYPE(GuardState, ePacketType::GUARD_STATE, ePacketChannel::EVENT);

public:
    int32_t stage = GuardShared::STAGE_WAITING;
    uint32_t startedAt = 0;  // of this stage, server time. 0 - it was before the server has started
    int32_t tries = 0;       // how many times nobody has jumped
    bool hasLeft = false;    // the car isn't where it was any more
    bool hasJumper = false;
    playerid_t jumper{};
    bool hasOwner = false;
    playerid_t owner{};      // he brings the car
    bool hasCar = false;
    vehicleid_t car{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, stage, 0, GuardShared::STAGE_COUNT - 1);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, tries, 0, GuardShared::MAX_TRIES);
        serialize_bool(stream, hasLeft);
        serialize_bool(stream, hasJumper);
        if (hasJumper)
        {
            serialize_playerid(stream, jumper);
        }
        serialize_bool(stream, hasOwner);
        if (hasOwner)
        {
            serialize_playerid(stream, owner);
        }
        serialize_bool(stream, hasCar);
        if (hasCar)
        {
            serialize_vehicleid(stream, car);
        }
        return true;
    }
};

// player -> server
class GuardEvent : public Packet
{
    DEFINE_PACKET_TYPE(GuardEvent, ePacketType::GUARD_EVENT, ePacketChannel::EVENT);

public:
    int32_t event = GuardShared::EVENT_ARRIVE;
    int32_t value = 0;
    vehicleid_t car{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, event, 0, GuardShared::EVENT_COUNT - 1);
        serialize_int(stream, value, 0, GuardShared::MAX_VALUE);
        if (event == GuardShared::EVENT_CAR)
        {
            serialize_vehicleid(stream, car);
        }
        return true;
    }
};
}  // namespace Packets::Guard
