#pragma once

#include <cmath>
#include <cstdint>
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// Somebody lives on the mountain. He is met only once, and the server remembers it for ever
namespace StoryShared
{
enum eStage
{
    STAGE_BEAST,   // he walks there at night
    STAGE_COOK,    // they have taken him away, and the owner of the house is back
    STAGE_NOBODY,  // the cook has already told what he had to tell
    STAGE_COUNT
};

enum eEvent
{
    EVENT_CLAIM,    // this player is the closest one, the beast walks on his computer
    EVENT_RELEASE,  // he isn't there any more. With a heading: this player can't go on, but there is somebody next to the beast.
                    // The place is where he is and the heading is how much health he has left, 0..1
    EVENT_BEATEN,
    EVENT_COOK,     // somebody has come to the cook
    EVENT_COUNT
};

static constexpr int SPOT_COUNT = 3;
static constexpr float MAX_COORDINATE = 20000.0f;
static constexpr uint32_t COOK_AFTER_MS = 45000;  // he doesn't come out while the others are still there

inline bool IsGoodCoordinate(float value)
{ return std::isfinite(value) && std::fabs(value) <= MAX_COORDINATE; }
}  // namespace StoryShared

namespace Packets::Story
{
// server -> everyone
class StoryState : public Packet
{
    DEFINE_PACKET_TYPE(StoryState, ePacketType::STORY_STATE, ePacketChannel::EVENT);

public:
    int32_t stage = StoryShared::STAGE_BEAST;
    int32_t spot = 0;
    bool hasOwner = false;
    playerid_t owner{};
    uint32_t startedAt = 0;  // of this stage, server time. 0 - it was before the server has started
    CVector place{};         // where the last thing has happened
    float heading = 0.0f;    // STAGE_BEAST: how much health he has left if somebody has to go on with him, or 0

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, stage, 0, StoryShared::STAGE_COUNT - 1);
        serialize_int(stream, spot, 0, StoryShared::SPOT_COUNT - 1);
        serialize_bool(stream, hasOwner);
        if (hasOwner)
        {
            serialize_playerid(stream, owner);
        }
        serialize_uint32(stream, startedAt);
        serialize_float(stream, place.x);
        serialize_float(stream, place.y);
        serialize_float(stream, place.z);
        serialize_float(stream, heading);
        return StoryShared::IsGoodCoordinate(place.x) && StoryShared::IsGoodCoordinate(place.y) &&
               StoryShared::IsGoodCoordinate(place.z) && std::isfinite(heading);
    }
};

// player -> server
class StoryEvent : public Packet
{
    DEFINE_PACKET_TYPE(StoryEvent, ePacketType::STORY_EVENT, ePacketChannel::EVENT);

public:
    int32_t event = StoryShared::EVENT_CLAIM;
    CVector place{};
    float heading = 0.0f;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, event, 0, StoryShared::EVENT_COUNT - 1);
        serialize_float(stream, place.x);
        serialize_float(stream, place.y);
        serialize_float(stream, place.z);
        serialize_float(stream, heading);
        return StoryShared::IsGoodCoordinate(place.x) && StoryShared::IsGoodCoordinate(place.y) &&
               StoryShared::IsGoodCoordinate(place.z) && std::isfinite(heading);
    }
};
}  // namespace Packets::Story
