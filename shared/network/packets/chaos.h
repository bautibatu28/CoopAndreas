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
static constexpr int MAX_ACTIVE_EFFECTS = 20;
static constexpr int MAX_EFFECT_ID = 255;
static constexpr int EFFECT_NONE = 0;
static constexpr int MAX_VOTES = 63;

// how hard everything is, and how much of it there is at the same time
enum ePower
{
    POWER_CALM,
    POWER_HEAVY,
    POWER_HELL,
    POWER_COUNT
};

static constexpr int NEXTBOT_COUNT = 2;
static constexpr int MAX_SPIDER_TURN = 4095;
static constexpr int MAX_SPIDER_STATE = 31;
static constexpr int MAX_HALF_SHOTS = 15;
static constexpr int MAX_HALF_TURN = 320;   // 0.01 rad
static constexpr int MAX_HALF_SPEED = 1000;  // 0.1 m/s
static constexpr int MAX_SPIDER_HITS = 15;
static constexpr float MAX_COORDINATE = 20000.0f;
static constexpr float MAX_SPEED = 5.0f;

// what one player does and the others have to do too
enum eAction
{
    ACTION_PUSH_VEHICLE,  // only whoever moves it
    ACTION_EXPLODE,
    ACTION_EXPLODE_VEHICLE,
    ACTION_ROCKET,  // it falls from the sky, everybody sees it before it explodes
    ACTION_PHONE,   // what the player does with his phone, repeated while he has it in the hand
    ACTION_MISSION_FAILED,  // somebody laughs at everybody
    ACTION_COUNT
};

enum ePhone
{
    PHONE_AWAY,
    PHONE_LOOKING,  // it rings
    PHONE_TALKING,
    PHONE_COUNT
};

// the player who has been chosen has to do something quickly
enum eChallengePhase
{
    CHALLENGE_DOING,
    CHALLENGE_DONE,
    CHALLENGE_FAILED,
    CHALLENGE_PHASE_COUNT
};
static constexpr int MAX_CHALLENGE_TASK = 15;
static constexpr int MAX_CHALLENGE_GOAL = 500;

static constexpr int MAX_PONG_SCORE = 15;
static constexpr int MAX_PONG_TURN = 65535;
static constexpr float MAX_PONG_SPEED = 20.0f;
static constexpr int MAX_PONG_PRIZE = 1000000000;

// there is a price on the head of one of the players
enum eHuntPhase
{
    HUNT_HIDING,  // he can't be hurt yet, and nobody sees him on the map
    HUNT_ON,
    HUNT_KILLED,  // by another player, who gets the money
    HUNT_ESCAPED,
    HUNT_DIED,              // by himself
    HUNT_KILLED_BY_OTHERS,  // the police, the pedestrians
    HUNT_HID_TOO_LONG,
    HUNT_PHASE_COUNT
};
static constexpr int MAX_HUNT_MS = 200000;

// what a player can pay for, so that it happens to another one
enum ePrank
{
    PRANK_GIRLS,
    PRANK_ROCKETS,
    PRANK_CONTROLS,
    PRANK_DRUNK,
    PRANK_SKY,
    PRANK_WANTED,
    PRANK_SLEEPY,
    PRANK_RANDOM,
    PRANK_COUNT
};

// the small games for money, and the ones who have already got out of the laboratory
enum eGame
{
    GAME_DUEL,
    GAME_PENALTIES,
    GAME_TUG,
    GAME_BIKES,
    GAME_HORSES,
    GAME_ESCAPE,
    GAME_COUNT
};
static constexpr int MAX_GAME_SIDE = 63;
static constexpr int MAX_GAME_TURN = 65535;
static constexpr int MAX_GAME_VALUE = 1000000000;

// the pedestrians who have a role
enum eActor
{
    ACTOR_FAN,    // he doesn't stop talking
    ACTOR_ALIEN,  // it only looks like one
    ACTOR_BEAST,  // of the mountain
    ACTOR_DEAD,   // the ones of the errand, see CErrandCrew
    ACTOR_PRIEST,
    ACTOR_HIPPIE,
    ACTOR_THIEF,
    ACTOR_GUARD,
    ACTOR_SOY,
    ACTOR_CULT,   // the ones who want the president, see CGuardChase
    ACTOR_COUNT
};
static constexpr int MAX_ACTOR_VARIANT = 7;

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
    int32_t power = ChaosShared::POWER_HEAVY;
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
        serialize_int(stream, power, 0, ChaosShared::POWER_COUNT - 1);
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
    int32_t phone = ChaosShared::PHONE_AWAY;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, action, 0, ChaosShared::ACTION_COUNT - 1);
        if (action == ChaosShared::ACTION_PHONE)
        {
            serialize_int(stream, phone, 0, ChaosShared::PHONE_COUNT - 1);
            return true;
        }
        if (action == ChaosShared::ACTION_MISSION_FAILED)
        {
            return true;
        }
        if (action != ChaosShared::ACTION_EXPLODE && action != ChaosShared::ACTION_ROCKET)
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

// player -> everyone, several times per second: how the one who has been chosen is doing
class ChaosChallenge : public Packet
{
    DEFINE_PACKET_TYPE(ChaosChallenge, ePacketType::CHAOS_CHALLENGE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t startedAt = 0;  // of the effect
    int32_t task = 0;
    int32_t variant = 0;  // the words that have to be written, for example
    int32_t phase = ChaosShared::CHALLENGE_DOING;
    int32_t progress = 0;
    int32_t goal = 1;
    uint32_t endsAt = 0;  // server time

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, task, 0, ChaosShared::MAX_CHALLENGE_TASK);
        serialize_int(stream, variant, 0, 15);
        serialize_int(stream, phase, 0, ChaosShared::CHALLENGE_PHASE_COUNT - 1);
        serialize_int(stream, progress, 0, ChaosShared::MAX_CHALLENGE_GOAL);
        serialize_int(stream, goal, 1, ChaosShared::MAX_CHALLENGE_GOAL);
        serialize_uint32(stream, endsAt);
        return true;
    }
};

// Each of the two who play -> everyone, many times per second.
//
// The ball isn't sent all the time, only where and when it was hit for the last time. The one to whom it flies decides whether he
// has hit it, so nobody loses because of his ping
class ChaosPong : public Packet
{
    DEFINE_PACKET_TYPE(ChaosPong, ePacketType::CHAOS_PONG, ePacketChannel::SYNC);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t startedAt = 0;  // of the effect
    int32_t side = 0;
    float paddle = 0.5f;

    int32_t turn = 0;  // the bigger one is the newer one
    uint32_t hitAt = 0;  // server time
    float x = 0.5f;
    float y = 0.5f;
    float speedX = 0.0f;
    float speedY = 0.0f;
    int32_t score[2]{};
    bool finished = false;
    int32_t prize = 0;  // what the loser has paid, he says it himself

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, side, 0, 1);
        serialize_int(stream, turn, 0, ChaosShared::MAX_PONG_TURN);
        serialize_uint32(stream, hitAt);
        for (float* pValue : {&paddle, &x, &y, &speedX, &speedY})
        {
            serialize_float(stream, *pValue);
            if (Stream::IsReading && !(std::isfinite(*pValue) && std::fabs(*pValue) <= ChaosShared::MAX_PONG_SPEED))
            {
                return false;
            }
        }
        serialize_int(stream, score[0], 0, ChaosShared::MAX_PONG_SCORE);
        serialize_int(stream, score[1], 0, ChaosShared::MAX_PONG_SCORE);
        serialize_bool(stream, finished);
        serialize_int(stream, prize, 0, ChaosShared::MAX_PONG_PRIZE);
        return true;
    }
};

// The one who is wanted -> everyone, several times per second. Only his computer knows who has hurt him and how much is left
class ChaosHunt : public Packet
{
    DEFINE_PACKET_TYPE(ChaosHunt, ePacketType::CHAOS_HUNT, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t startedAt = 0;  // of the effect
    int32_t phase = ChaosShared::HUNT_HIDING;
    int32_t leftMs = 0;     // of this phase, or when it has ended
    bool isInside = false;  // of a building, the clock has stopped
    playerid_t killerPlayerid{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, phase, 0, ChaosShared::HUNT_PHASE_COUNT - 1);
        serialize_int(stream, leftMs, 0, ChaosShared::MAX_HUNT_MS);
        serialize_bool(stream, isInside);
        if (phase == ChaosShared::HUNT_KILLED)
        {
            serialize_playerid(stream, killerPlayerid);
        }
        return true;
    }
};

// player -> server -> the one to whom it has to happen. The server sends it only to him
class ChaosPrank : public Packet
{
    DEFINE_PACKET_TYPE(ChaosPrank, ePacketType::CHAOS_PRANK, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    playerid_t targetPlayerid{};
    int32_t prank = ChaosShared::PRANK_GIRLS;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_playerid(stream, targetPlayerid);
        serialize_int(stream, prank, 0, ChaosShared::PRANK_COUNT - 1);
        return true;
    }
};

// player -> everyone: what he does in one of the small games. What the numbers mean depends on the game
class ChaosGame : public Packet
{
    DEFINE_PACKET_TYPE(ChaosGame, ePacketType::CHAOS_GAME, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t startedAt = 0;  // of the effect
    int32_t game = ChaosShared::GAME_DUEL;
    int32_t side = 0;
    int32_t turn = 0;
    int32_t values[4]{};
    bool finished = false;
    int32_t prize = 0;  // what the loser has paid, he says it himself

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, game, 0, ChaosShared::GAME_COUNT - 1);
        serialize_int(stream, side, 0, ChaosShared::MAX_GAME_SIDE);
        serialize_int(stream, turn, 0, ChaosShared::MAX_GAME_TURN);
        for (int32_t& value : values)
        {
            serialize_int(stream, value, -ChaosShared::MAX_GAME_VALUE, ChaosShared::MAX_GAME_VALUE);
        }
        serialize_bool(stream, finished);
        serialize_int(stream, prize, 0, ChaosShared::MAX_PONG_PRIZE);
        return true;
    }
};

// whoever moves a pedestrian -> everyone, repeated while he plays that role
class ChaosActor : public Packet
{
    DEFINE_PACKET_TYPE(ChaosActor, ePacketType::CHAOS_ACTOR, ePacketChannel::EVENT);

public:
    pedid_t pedid{};
    int32_t actor = ChaosShared::ACTOR_FAN;
    int32_t variant = 0;
    uint32_t startedAt = 0;  // server time, of what he says

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_pedid(stream, pedid);
        serialize_int(stream, actor, 0, ChaosShared::ACTOR_COUNT - 1);
        serialize_int(stream, variant, 0, ChaosShared::MAX_ACTOR_VARIANT);
        serialize_uint32(stream, startedAt);
        return true;
    }
};

// whoever is chased by the spider -> everyone. It is moved by his computer, so it is always where he sees it. When it goes to
// another one, `owner` is the next one, and `turn` is one more
class ChaosSpider : public Packet
{
    DEFINE_PACKET_TYPE(ChaosSpider, ePacketType::CHAOS_SPIDER, ePacketChannel::SYNC);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t startedAt = 0;  // of the effect
    playerid_t owner{};
    int32_t turn = 0;
    int32_t state = 0;
    bool isBorn = false;  // it is already somewhere
    int32_t hits = 0;     // whoever shoots at it says only this, and where
    CVector position{};
    CVector front{};
    CVector up{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, startedAt);
        serialize_int(stream, hits, 0, ChaosShared::MAX_SPIDER_HITS);
        if (hits > 0)
        {
            return ChaosShared::SerializeVector(stream, position, ChaosShared::MAX_COORDINATE);
        }
        serialize_playerid(stream, owner);
        serialize_int(stream, turn, 0, ChaosShared::MAX_SPIDER_TURN);
        serialize_int(stream, state, 0, ChaosShared::MAX_SPIDER_STATE);
        serialize_bool(stream, isBorn);
        if (!isBorn)
        {
            return true;
        }
        return ChaosShared::SerializeVector(stream, position, ChaosShared::MAX_COORDINATE) && ChaosShared::SerializeVector(stream, front, 1.1f) &&
               ChaosShared::SerializeVector(stream, up, 1.1f);
    }
};

// player -> everyone: a rocket of whoever has got the physics of Half-Life. It is told twice, when it leaves and when it explodes
class HalfRocket : public Packet
{
    DEFINE_PACKET_TYPE(HalfRocket, ePacketType::HALF_ROCKET, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint32_t number = 0;  // of this player
    bool hasExploded = false;
    CVector position{};
    CVector direction{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_uint32(stream, number);
        serialize_bool(stream, hasExploded);
        return ChaosShared::SerializeVector(stream, position, ChaosShared::MAX_COORDINATE) &&
               (hasExploded || ChaosShared::SerializeVector(stream, direction, 1.1f));
    }
};

// player -> everyone, while he has got the physics of Half-Life: how his body moves. Where he is comes with the rest
class HalfBody : public Packet
{
    DEFINE_PACKET_TYPE(HalfBody, ePacketType::HALF_BODY, ePacketChannel::SYNC);

public:
    SenderPlayerId senderPlayerid{};
    bool isActive = false;
    bool isOnGround = true;
    bool isDucked = false;
    bool isLongJump = false;
    int32_t shots = 0;   // it goes round
    int32_t yaw = 0;     // 0.01 rad
    int32_t pitch = 0;
    int32_t speed[3]{};  // 0.1 m/s

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_bool(stream, isActive);
        serialize_bool(stream, isOnGround);
        serialize_bool(stream, isDucked);
        serialize_bool(stream, isLongJump);
        serialize_int(stream, shots, 0, ChaosShared::MAX_HALF_SHOTS);
        serialize_int(stream, yaw, -ChaosShared::MAX_HALF_TURN, ChaosShared::MAX_HALF_TURN);
        serialize_int(stream, pitch, -ChaosShared::MAX_HALF_TURN, ChaosShared::MAX_HALF_TURN);
        for (int32_t& value : speed)
        {
            serialize_int(stream, value, -ChaosShared::MAX_HALF_SPEED, ChaosShared::MAX_HALF_SPEED);
        }
        return true;
    }
};
}  // namespace Packets::Chaos
