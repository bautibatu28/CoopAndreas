#pragma once

#include <cstdint>
#include <cmath>
#include "config.h"
#include "network/packet.h"
#include "network/serializable_types.h"
#include "network/CNetworkEntitySerializer.h"
#include "network/eNetworkEntityType.h"
#include "serialize.h"

// The moments of the missions which the original game gives only to one player: the dance, the shooting from a vehicle that
// somebody else drives, the races, etc. The host keeps the state and repeats it, so nothing breaks if somebody is late
namespace TeamShared
{
static constexpr int MAX_TEAM = Config::MAX_SERVER_PLAYERS;
static constexpr int DANCE_STYLES = 3;
static constexpr int DANCE_MOVES = 33;  // the loop, 16 good ones and 16 bad ones
static constexpr int MAX_SCORE = 999999;
static constexpr int MAX_MODEL = 19999;

enum eDance
{
    DANCE_PARTY,     // the best score of everybody is the one that counts
    DANCE_LOWRIDER,  // the points are added to the ones of the lowrider
    DANCE_COUNT
};

enum eRacePhase
{
    RACE_NONE,
    RACE_GRID,
    RACE_THREE,
    RACE_TWO,
    RACE_ONE,
    RACE_GO,
    RACE_PHASE_COUNT
};

enum eAction
{
    ACTION_JETPACK,     // host -> everyone
    ACTION_AIR_DROP,    // host -> one player: jump with a parachute from `position`
    ACTION_CARRY,       // host -> everyone: the player `target` has a box in his hands or not
    ACTION_THROW_BOX,   // player -> host: from `position` (relative to the train) towards `direction`
    ACTION_PROGRESS,    // host -> everyone: how far the story has got, see GetProgressValue
    ACTION_COUNT
};

// how many places there are to save the game, and how many cities are open
inline int GetProgressValue(int savePlaces, int cities)
{ return savePlaces | cities << 5; }

template <typename Stream>
bool SerializeVector(Stream& stream, CVector& vector)
{
    serialize_float(stream, vector.x);
    serialize_float(stream, vector.y);
    serialize_float(stream, vector.z);
    return true;
}

inline bool IsSane(float value, float limit)
{ return std::isfinite(value) && std::fabs(value) <= limit; }

inline bool IsSane(const CVector& vector, float limit)
{ return IsSane(vector.x, limit) && IsSane(vector.y, limit) && IsSane(vector.z, limit); }
}  // namespace TeamShared

namespace Packets::Team
{
// host -> everyone while there is a mission: what the host sees, nobody has to stay with a black screen
class Scene : public Packet
{
    DEFINE_PACKET_TYPE(Scene, ePacketType::TEAM_SCENE, ePacketChannel::EVENT);

public:
    bool isBlack = false;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_bool(stream, isBlack);
        return true;
    }
};

// host -> everyone: all the players are attached to a vehicle or to a turret and shoot from there
class Ride : public Packet
{
    DEFINE_PACKET_TYPE(Ride, ePacketType::TEAM_RIDE, ePacketChannel::EVENT);

public:
    struct SSeat
    {
        playerid_t playerid{};
        CVector offset{};
        int32_t side = 0;  // 0 - forward, 1 - left, 2 - back, 3 - right
    };

    int32_t id = 0;  // 0 - nobody rides
    CNetworkEntitySerializer entity{};
    int32_t weapon = 0;
    float limit = 0.0f;  // how far to the sides, radians
    bool hasView = false;
    float viewHeading = 0.0f;  // degrees, where to look in the beginning
    float viewLimit = 0.0f;
    bool canThrowBoxes = false;
    int32_t seatCount = 0;
    SSeat seats[TeamShared::MAX_TEAM]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, id, 0, 0xFFFF);
        if (id == 0)
        {
            return true;
        }
        serialize_object(stream, entity);
        serialize_int(stream, weapon, 0, 63);
        serialize_float(stream, limit);
        serialize_bool(stream, hasView);
        if (hasView)
        {
            serialize_float(stream, viewHeading);
            serialize_float(stream, viewLimit);
        }
        serialize_bool(stream, canThrowBoxes);
        serialize_int(stream, seatCount, 0, TeamShared::MAX_TEAM);
        for (int i = 0; i < seatCount; i++)
        {
            serialize_playerid(stream, seats[i].playerid);
            if (!TeamShared::SerializeVector(stream, seats[i].offset))
            {
                return false;
            }
            serialize_int(stream, seats[i].side, 0, 3);
        }
        return true;
    }
};

// host -> everyone: the minigame with the arrows, everybody plays it in his own game
class Dance : public Packet
{
    DEFINE_PACKET_TYPE(Dance, ePacketType::TEAM_DANCE, ePacketChannel::EVENT);

public:
    struct SDancer
    {
        playerid_t playerid{};
        CVector position{};
    };

    int32_t id = 0;  // 0 - it is over
    int32_t kind = TeamShared::DANCE_PARTY;
    int32_t track = 0;
    float heading = 0.0f;  // degrees
    int32_t hostScore = 0;
    int32_t dancerCount = 0;
    SDancer dancers[TeamShared::MAX_TEAM]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, id, 0, 0xFFFF);
        if (id == 0)
        {
            return true;
        }
        serialize_int(stream, kind, 0, TeamShared::DANCE_COUNT - 1);
        serialize_int(stream, track, 0, 15);
        serialize_float(stream, heading);
        serialize_int(stream, hostScore, 0, TeamShared::MAX_SCORE);
        serialize_int(stream, dancerCount, 0, TeamShared::MAX_TEAM);
        for (int i = 0; i < dancerCount; i++)
        {
            serialize_playerid(stream, dancers[i].playerid);
            if (!TeamShared::SerializeVector(stream, dancers[i].position))
            {
                return false;
            }
        }
        return true;
    }
};

// player -> everyone
class DanceScore : public Packet
{
    DEFINE_PACKET_TYPE(DanceScore, ePacketType::TEAM_DANCE_SCORE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t id = 0;
    int32_t score = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, id, 0, 0xFFFF);
        serialize_int(stream, score, 0, TeamShared::MAX_SCORE);
        return true;
    }
};

// player -> everyone: the step which he is dancing
class DanceMove : public Packet
{
    DEFINE_PACKET_TYPE(DanceMove, ePacketType::TEAM_DANCE_MOVE, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t style = 0;
    int32_t move = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, style, 0, TeamShared::DANCE_STYLES - 1);
        serialize_int(stream, move, 0, TeamShared::DANCE_MOVES - 1);
        return true;
    }
};

// host -> everyone: the others race too, and the checkpoint counts for everybody no matter who takes it
class Race : public Packet
{
    DEFINE_PACKET_TYPE(Race, ePacketType::TEAM_RACE, ePacketChannel::EVENT);

public:
    struct SRacer
    {
        playerid_t playerid{};
        CVector position{};
    };

    int32_t id = 0;
    int32_t phase = TeamShared::RACE_NONE;
    int32_t model = 0;
    float heading = 0.0f;  // radians
    int32_t racerCount = 0;
    SRacer racers[TeamShared::MAX_TEAM]{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_int(stream, id, 0, 0xFFFF);
        if (id == 0)
        {
            return true;
        }
        serialize_int(stream, phase, 0, TeamShared::RACE_PHASE_COUNT - 1);
        serialize_int(stream, model, 0, TeamShared::MAX_MODEL);
        serialize_float(stream, heading);
        serialize_int(stream, racerCount, 0, TeamShared::MAX_TEAM);
        for (int i = 0; i < racerCount; i++)
        {
            serialize_playerid(stream, racers[i].playerid);
            if (!TeamShared::SerializeVector(stream, racers[i].position))
            {
                return false;
            }
        }
        return true;
    }
};

// something that happens once
class Action : public Packet
{
    DEFINE_PACKET_TYPE(Action, ePacketType::TEAM_ACTION, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    int32_t action = 0;
    playerid_t target{};
    int32_t value = 0;
    CVector position{};
    CVector direction{};

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_int(stream, action, 0, TeamShared::ACTION_COUNT - 1);
        serialize_playerid(stream, target);
        serialize_int(stream, value, 0, 1000);
        return TeamShared::SerializeVector(stream, position) && TeamShared::SerializeVector(stream, direction);
    }
};

// in which interior the player is, 0 - outside. Every player sends his own one
class Area : public Packet
{
    DEFINE_PACKET_TYPE(Area, ePacketType::TEAM_AREA, ePacketChannel::EVENT);

public:
    SenderPlayerId senderPlayerid{};
    uint8_t area = 0;

private:
    template <typename Stream>
    bool Serialize(Stream& stream)
    {
        serialize_object(stream, senderPlayerid);
        serialize_bits(stream, area, 8);
        return true;
    }
};
}  // namespace Packets::Team
