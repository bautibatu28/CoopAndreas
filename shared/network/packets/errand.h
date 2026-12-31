#pragma once

#include <cstdint>
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// A long errand: somebody pays for taking food to all the cemeteries. It can be done in several days, or by several players at the
// same time in different places. When all of it has been delivered, whoever was asleep there wakes up
namespace ErrandShared
{
enum eStage
{
    STAGE_OFFER,    // he waits for somebody who wants to earn some money
    STAGE_DELIVER,
    STAGE_CURSED,   // all of them have eaten. He has to be found again, he still has to pay
    STAGE_FIGHT,
    STAGE_OVER,     // it doesn't happen again
    STAGE_COUNT
};

enum eSite
{
    SITE_GHOST_TOWN,
    SITE_BARRANCAS,
    SITE_SAN_FIERRO,
    SITE_VINEWOOD,
    SITE_PALOMINO,
    SITE_COUNT,
    SITE_FIGHT = SITE_COUNT,  // the last night, next to the first one
    PLACE_COUNT
};

enum eEvent
{
    EVENT_ACCEPT,
    EVENT_ARRIVE,     // somebody has come to one of the places. `value`: how many players there are
    EVENT_DIG,        // one step. `value`: how many players there are
    EVENT_CLAIM,      // he can make `value` of the ones who are waiting to appear
    EVENT_KILLED,     // `value` of his ones aren't there any more
    EVENT_RELEASE,    // `value` of his ones have to be made by somebody else
    EVENT_STOLEN,     // one of his ones has taken the bag
    EVENT_RECOVERED,
    EVENT_RETURN,     // somebody has come back to be paid. `value`: how many players there are
    EVENT_HAVE,       // he still has `value` of them, from time to time. Nobody is waited for if he has been lost on the way
    EVENT_COUNT
};

static constexpr int DIG_STEPS = 24;
static constexpr uint32_t DIG_STEP_MS = 500;
static constexpr int ALL_DONE = (1 << SITE_COUNT) - 1;
static constexpr int MAX_CROWD = 63;
static constexpr int MAX_VALUE = 63;
static constexpr int WAVE_COUNT = 3;

static constexpr uint32_t HOT_MS = 9 * 60 * 1000;     // from one delivery to the next one
static constexpr uint32_t WAKE_UP_MS = 15000;         // nothing is ready before

static constexpr int PAY_HOT = 2000;
static constexpr int PAY_COLD = 1000;
static constexpr int PAY_AT_THE_END = 10000;

// some of them have to be sent away before anybody can dig
inline bool IsTaken(int site)
{ return site == SITE_PALOMINO; }

inline int CountBits(int mask)
{
    int count = 0;
    for (; mask != 0; mask &= mask - 1)
    {
        count++;
    }
    return count;
}
}  // namespace ErrandShared

namespace Packets::Errand
{
// server -> everyone
class ErrandState : public Packet
{
    DEFINE_PACKET_TYPE(ErrandState, ePacketType::ERRAND_STATE, ePacketChannel::EVENT);

public:
    struct SPlace
    {
        int32_t progress = 0;    // 0..DIG_STEPS
        int32_t waiting = 0;     // the ones who have to appear
        int32_t alive = 0;       // the ones who are there
        bool hasBegun = false;   // they have been called
        bool isStolen = false;   // the bag
    };

    int32_t stage = ErrandShared::STAGE_OFFER;
    int32_t done = 0;          // a bit for each site
    int32_t wave = 0;
    bool wasHot = true;        // the last one that was delivered
    uint32_t startedAt = 0;    // of this stage, server time. 0 - it was before the server has started
    uint32_t hotSince = 0;     // server time, 0 - they don't get cold
    uint32_t waveAt = 0;       // server time
    SPlace aPlaces[ErrandShared::PLACE_COUNT];

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        using namespace ErrandShared;
        serialize_int(stream, stage, 0, STAGE_COUNT - 1);
        serialize_int(stream, done, 0, ALL_DONE);
        serialize_int(stream, wave, 0, WAVE_COUNT);
        serialize_bool(stream, wasHot);
        serialize_uint32(stream, startedAt);
        serialize_uint32(stream, hotSince);
        serialize_uint32(stream, waveAt);
        for (SPlace& place : aPlaces)
        {
            serialize_int(stream, place.progress, 0, DIG_STEPS);
            serialize_int(stream, place.waiting, 0, MAX_CROWD);
            serialize_int(stream, place.alive, 0, MAX_CROWD);
            serialize_bool(stream, place.hasBegun);
            serialize_bool(stream, place.isStolen);
        }
        return true;
    }
};

// server -> one player: he has to make them
class ErrandGrant : public Packet
{
    DEFINE_PACKET_TYPE(ErrandGrant, ePacketType::ERRAND_GRANT, ePacketChannel::EVENT);

public:
    int32_t place = 0;
    int32_t count = 1;
    int32_t first = 0;  // how many of them there were before, so they aren't all the same

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, place, 0, ErrandShared::PLACE_COUNT - 1);
        serialize_int(stream, count, 1, ErrandShared::MAX_VALUE);
        serialize_int(stream, first, 0, 255);
        return true;
    }
};

// player -> server
class ErrandEvent : public Packet
{
    DEFINE_PACKET_TYPE(ErrandEvent, ePacketType::ERRAND_EVENT, ePacketChannel::EVENT);

public:
    int32_t event = ErrandShared::EVENT_ACCEPT;
    int32_t place = 0;
    int32_t value = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, event, 0, ErrandShared::EVENT_COUNT - 1);
        serialize_int(stream, place, 0, ErrandShared::PLACE_COUNT - 1);
        serialize_int(stream, value, 0, ErrandShared::MAX_VALUE);
        return true;
    }
};
}  // namespace Packets::Errand
