#pragma once

#include <cstdint>
#include "network/packet.h"
#include "network/serializable_types.h"
#include "serialize.h"

namespace EmoteShared
{
static constexpr int EMOTE_NONE = 0;
static constexpr int MAX_EMOTE_ID = 127;

// the current emote is repeated so often, so the players who have joined later see it too
static constexpr uint32_t HEARTBEAT_MS = 3000;
static constexpr uint32_t TIMEOUT_MS = 10000;
}  // namespace EmoteShared

namespace Packets::Emotes
{
// the player is dancing, clapping, waving, etc. EMOTE_NONE - not anymore
class PlayerEmote : public Packet
{
    DEFINE_PACKET_TYPE(PlayerEmote, ePacketType::PLAYER_EMOTE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t emote = EmoteShared::EMOTE_NONE;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, emote, EmoteShared::EMOTE_NONE, EmoteShared::MAX_EMOTE_ID);
        return true;
    }
};
}  // namespace Packets::Emotes
