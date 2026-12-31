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

static constexpr int MAX_SKIN = 299;
static constexpr uint32_t SKIN_HEARTBEAT_MS = 5000;

static constexpr int MAX_INTERACTION = 31;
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
    uint32_t startedAt = 0;  // server time

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, emote, EmoteShared::EMOTE_NONE, EmoteShared::MAX_EMOTE_ID);
        serialize_uint32(stream, startedAt);
        return true;
    }
};

// the player looks like someone else, 0 - CJ in his own clothes
class PlayerSkin : public Packet
{
    DEFINE_PACKET_TYPE(PlayerSkin, ePacketType::PLAYER_SKIN, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t skin = 0;
    // not 0 - one of the skins which aren't in the game, by the hash of its name
    uint32_t customSkin = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, skin, 0, EmoteShared::MAX_SKIN);
        bool isCustom = customSkin != 0;
        serialize_bool(stream, isCustom);
        if (isCustom)
        {
            serialize_uint32(stream, customSkin);
        }
        else
        {
            customSkin = 0;  // the same object is used for all the packets that come
        }
        return true;
    }
};

// What each one carries, one for each slot. The others see it hanging from him
class PlayerWeapons : public Packet
{
    DEFINE_PACKET_TYPE(PlayerWeapons, ePacketType::PLAYER_WEAPONS, ePacketChannel::EVENT);

public:
    static constexpr int SLOTS = 13;
    static constexpr int MAX_WEAPON = 46;

    SenderPlayerId senderPlayerid{};
    int32_t weapons[SLOTS]{};  // 0 - nothing

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        for (int32_t& weapon : weapons)
        {
            serialize_int(stream, weapon, 0, MAX_WEAPON);
        }
        return true;
    }
};

// Something that two players do together. One of them asks, the other one accepts or refuses. The one who accepts
// decides where and when it happens, then both play their own part as a usual emote
class PlayerInteraction : public Packet
{
    DEFINE_PACKET_TYPE(PlayerInteraction, ePacketType::PLAYER_INTERACTION, ePacketChannel::EVENT);

public:
    enum eStage
    {
        STAGE_REQUEST,
        STAGE_ACCEPT,
        STAGE_REFUSE,

        STAGE_COUNT
    };

    SenderPlayerId senderPlayerid{};
    playerid_t targetPlayerid{};
    int32_t stage = STAGE_REQUEST;
    int32_t interaction = 0;

    // only for STAGE_ACCEPT
    uint32_t startsAt = 0;  // server time
    float centerX = 0.0f;
    float centerY = 0.0f;
    float heading = 0.0f;  // of the one who has asked, the other one faces him

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_playerid(stream, targetPlayerid);
        serialize_int(stream, stage, STAGE_REQUEST, STAGE_COUNT - 1);
        serialize_int(stream, interaction, 0, EmoteShared::MAX_INTERACTION);
        if (stage == STAGE_ACCEPT)
        {
            serialize_uint32(stream, startsAt);
            serialize_float(stream, centerX);
            serialize_float(stream, centerY);
            serialize_float(stream, heading);
        }
        return true;
    }
};
}  // namespace Packets::Emotes
