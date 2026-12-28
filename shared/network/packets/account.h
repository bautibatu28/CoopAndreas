#pragma once

#include <cmath>
#include <cstdint>
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

// What a player keeps when he leaves: the money and the skills. The server writes them in a file under his name
namespace AccountShared
{
static constexpr int FIRST_MONEY = 10000;
static constexpr int MAX_MONEY = 1000000000;
static constexpr float MAX_STAT = 1000.0f;

// the numbers which the game itself uses: stamina, muscle, health, the skill with each weapon, driving, flying, lungs, bikes
static constexpr int aStats[] = {22, 23, 24, 69, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 160, 223, 225, 229, 230};
static constexpr int STAT_COUNT = sizeof(aStats) / sizeof(aStats[0]);
}  // namespace AccountShared

namespace Packets::Players
{
// server -> client: what he had. client -> server: what he has now
class PlayerAccount : public Packet
{
    DEFINE_PACKET_TYPE(PlayerAccount, ePacketType::PLAYER_ACCOUNT, ePacketChannel::EVENT);

public:
    int32_t money = AccountShared::FIRST_MONEY;
    bool hasStats = false;  // false - he has just been registered
    float stats[AccountShared::STAT_COUNT]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, money, -AccountShared::MAX_MONEY, AccountShared::MAX_MONEY);
        serialize_bool(stream, hasStats);
        if (!hasStats)
        {
            return true;
        }
        for (float& stat : stats)
        {
            serialize_float(stream, stat);
            if (Stream::IsReading && !(std::isfinite(stat) && stat >= 0.0f && stat <= AccountShared::MAX_STAT))
            {
                return false;
            }
        }
        return true;
    }
};
}  // namespace Packets::Players
