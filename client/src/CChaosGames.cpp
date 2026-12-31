#include "stdafx.h"
#include "CChaosGames.h"
#include "CChaosFiles.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CServerTime.h"
#include "CSound.h"
#include "CWallet.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"
#include <map>

using namespace ChaosTools;
using namespace ChaosShared;
using Shapes::FromHue;

static constexpr uint32_t INTRO_MS = 5500;
static constexpr uint32_t OUTRO_MS = 5500;
static constexpr uint32_t REPEAT_MS = 400;
static constexpr uint32_t LOST_MS = 9000;  // without any news from the other one
static constexpr int COMPUTER_PRIZE = 4000;
static constexpr int NOBODY = -1;

static bool bRunning = false;
static SChaosRun current;
static int nGame = GAME_DUEL;
static playerid_t aPlayers[2]{};
static bool bComputer = false;  // the second one
static int nSide = NOBODY;
static bool bFinished = false;
static int nWinner = NOBODY;
static uint32_t nFinishedAt = 0;  // GetTickCount
static int nPrize = 0;
static bool bPaid = false;
static uint32_t nHeardAt = 0;
static uint32_t nSentAt = 0;
static uint32_t nOverAt = 0;  // the start of the one which is over, nobody pays twice
static int aScore[2]{};

// what has been pressed since the last frame
static bool bPressed = false;
static int nDirection = NOBODY;  // 0 - right, 1 - down, 2 - left, 3 - up
static bool bOldFire = false;
static int nOldDirection = NOBODY;

static const SShapeColor aColors[2] = {{255.0f, 95.0f, 80.0f}, {80.0f, 170.0f, 255.0f}};

static uint32_t GetTime()  // ms since the game itself has begun
{ return current.elapsed > INTRO_MS ? current.elapsed - INTRO_MS : 0; }

static bool HasBegun()
{ return current.elapsed >= INTRO_MS; }

static std::wstring GetPlayerName(int side)
{ return side == 1 && bComputer ? L"La compu" : GetName(aPlayers[side]); }

static bool IsJudge()
{ return nSide == 0; }

static void Send(int turn, int a, int b = 0, int c = 0, int d = 0)
{
    nSentAt = GetTickCount();
    Packets::Chaos::ChaosGame packet{};
    packet.startedAt = current.startedAt;
    packet.game = nGame;
    packet.side = std::clamp(nSide, 0, MAX_GAME_SIDE);
    packet.turn = std::clamp(turn, 0, MAX_GAME_TURN);
    packet.values[0] = a;
    packet.values[1] = b;
    packet.values[2] = c;
    packet.values[3] = d;
    packet.finished = bFinished;
    packet.prize = bPaid && nSide != nWinner ? nPrize : 0;
    GetPacketFactory().Send(packet);
}

void CChaosGames::LaughAtLoser()
{
    static uint32_t nLaughedAt = 0;
    const ClipPtr pClip = CChaosFiles::GetClip(FILE_LOSER);
    if (pClip && (nLaughedAt == 0 || GetTickCount() - nLaughedAt > 9000))
    {
        nLaughedAt = std::max<uint32_t>(GetTickCount(), 1);
        CSound::PlayClip(pClip, 0.95f);
    }
}

static void Finish(int winner)
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    nWinner = winner;
    nOverAt = current.startedAt;
    nFinishedAt = GetTickCount();
    CModLog::Write("Minijuego %d: gano %d (%d a %d)", nGame, winner, aScore[0], aScore[1]);
    if (winner == NOBODY)
    {
        CChaosHud::Announce(L"\u00A1Empate!");
        return;
    }
    CChaosHud::Announce(winner == nSide ? L"\u00A1Ganaste!" : L"\u00A1Gan\u00F3 " + GetPlayerName(winner) + L"!");
    CSound::Play(winner == nSide || nSide == NOBODY ? SOUND_START : SOUND_WRONG);
    if (nSide != NOBODY && winner != nSide)
    {
        CChaosGames::LaughAtLoser();
    }
    const int money = std::max(CWallet::GetMoney(), 0);
    if (bComputer && nSide == 0)
    {
        nPrize = winner == 0 ? COMPUTER_PRIZE : money / 10;
        CWallet::Add(winner == 0 ? nPrize : -nPrize);
        bPaid = true;
    }
    else if (nSide != NOBODY && nSide != winner)
    {
        nPrize = std::clamp(money / 4, std::min(money, 500), MAX_PONG_PRIZE);
        CWallet::Add(-nPrize);
        bPaid = true;
    }
}

// The duel ---------------------------------------------------------------------------------------------------------------------

static constexpr int DUEL_ROUNDS = 3;
static constexpr uint32_t DUEL_ROUND_MS = 10000;
static constexpr int DUEL_EARLY = 9000;
static constexpr int DUEL_ASLEEP = 5000;
static constexpr uint32_t DUEL_DECIDED_MS = 3400;  // after the shout, also what comes from far away is here

static int aReactions[2][DUEL_ROUNDS]{};  // ms, 0 - nothing yet

static uint32_t GetShout(int round)  // when, in the round
{ return 2600 + Roll(current, 40 + round) % 3800; }

static int GetDuelRound()
{ return std::min(static_cast<int>(GetTime() / DUEL_ROUND_MS), DUEL_ROUNDS - 1); }

static int GetReaction(int side, int round)
{ return aReactions[side][round] != 0 ? aReactions[side][round] : DUEL_ASLEEP; }

static int GetRoundWinner(int round)
{
    const int a = GetReaction(0, round);
    const int b = GetReaction(1, round);
    return a == b ? NOBODY : (a < b ? 0 : 1);
}

static bool IsRoundDecided(int round)
{ return HasBegun() && GetTime() >= round * DUEL_ROUND_MS + GetShout(round) + DUEL_DECIDED_MS; }

static void ProcessDuel()
{
    if (!HasBegun() || bFinished)
    {
        return;
    }
    const int round = GetDuelRound();
    const uint32_t inRound = GetTime() - round * DUEL_ROUND_MS;
    const uint32_t shout = GetShout(round);
    static int nShouted = -1;
    if (inRound >= shout && inRound < shout + 1000 && nShouted != static_cast<int>(current.startedAt % 100000) * 8 + round)
    {
        nShouted = static_cast<int>(current.startedAt % 100000) * 8 + round;
        CSound::Play(SOUND_BOOM, 0.8f, 1.5f);
    }
    if (nSide != NOBODY)
    {
        int& mine = aReactions[nSide][round];
        if (bPressed && mine == 0 && inRound < shout + 2500)
        {
            mine = inRound < shout ? DUEL_EARLY : std::max(static_cast<int>(inRound - shout), 1);
            CSound::Play(mine == DUEL_EARLY ? SOUND_WRONG : SOUND_IMPACT, 0.9f, 1.4f);
            Send(round, aReactions[nSide][0], aReactions[nSide][1], aReactions[nSide][2]);
        }
        if (bComputer)
        {
            const int machine = 270 + static_cast<int>(Roll(current, 80 + round) % 260);
            if (aReactions[1][round] == 0 && inRound >= shout + machine)
            {
                aReactions[1][round] = machine;
            }
        }
        else if (GetTickCount() - nSentAt > REPEAT_MS)
        {
            Send(round, aReactions[nSide][0], aReactions[nSide][1], aReactions[nSide][2]);
        }
    }
    aScore[0] = aScore[1] = 0;
    int decided = 0;
    for (int i = 0; i < DUEL_ROUNDS; i++)
    {
        if (IsRoundDecided(i))
        {
            decided++;
            const int winner = GetRoundWinner(i);
            if (winner != NOBODY)
            {
                aScore[winner]++;
            }
        }
    }
    if (decided == DUEL_ROUNDS || aScore[0] == 2 || aScore[1] == 2)
    {
        Finish(aScore[0] == aScore[1] ? NOBODY : (aScore[0] > aScore[1] ? 0 : 1));
    }
}

// The penalties ----------------------------------------------------------------------------------------------------------------

static constexpr uint32_t SHOT_MS = 6400;
static constexpr uint32_t SHOT_CHOOSE_MS = 3200;
static constexpr uint32_t SHOT_KICK_MS = 4000;  // the other one has heard it until then
static constexpr int MIN_SHOTS = 6;
static constexpr int MAX_SHOTS = 10;

static int aPicks[2][MAX_SHOTS]{};  // 0 - none, 1 - left, 2 - the middle, 3 - right

static int GetShooter(int shot)
{ return static_cast<int>((Roll(current, 9) + shot) % 2); }

static int GetPick(int side, int shot)
{
    const bool isMachine = side == 1 && bComputer;
    return aPicks[side][shot] != 0 && !isMachine ? aPicks[side][shot] : 1 + static_cast<int>(Roll(current, 300 + shot * 2 + side) % 3);
}

static bool IsGoal(int shot)
{ return GetPick(GetShooter(shot), shot) != GetPick(1 - GetShooter(shot), shot); }

static int GetShot()
{ return std::min(static_cast<int>(GetTime() / SHOT_MS), MAX_SHOTS - 1); }

static int PackPicks(int from, int to)
{
    int packed = 0;
    for (int i = from; i < to; i++)
    {
        packed |= aPicks[nSide][i] << ((i - from) * 2);
    }
    return packed;
}

static void ProcessPenalties()
{
    if (!HasBegun() || bFinished)
    {
        return;
    }
    const int shot = GetShot();
    const uint32_t inShot = GetTime() - shot * SHOT_MS;
    if (nSide != NOBODY)
    {
        if (nDirection != NOBODY && inShot < SHOT_CHOOSE_MS)
        {
            static constexpr int aPickOf[4] = {3, 2, 1, 2};
            aPicks[nSide][shot] = aPickOf[nDirection];
            CSound::Play(SOUND_CLICK, 0.8f);
            Send(shot, PackPicks(0, 5), PackPicks(5, MAX_SHOTS));
        }
        else if (!bComputer && GetTickCount() - nSentAt > REPEAT_MS)
        {
            Send(shot, PackPicks(0, 5), PackPicks(5, MAX_SHOTS));
        }
    }
    static int nHeardShot = -1;
    const int id = static_cast<int>(current.startedAt % 100000) * 16 + shot;
    if (inShot >= SHOT_KICK_MS + 500 && nHeardShot != id)
    {
        nHeardShot = id;
        const bool isGood = nSide == NOBODY || (GetShooter(shot) == nSide) == IsGoal(shot);
        CSound::Play(isGood ? SOUND_RIGHT : SOUND_WRONG, 0.9f);
    }
    aScore[0] = aScore[1] = 0;
    int taken = 0;
    for (int i = 0; i < MAX_SHOTS; i++)
    {
        if (GetTime() >= i * SHOT_MS + SHOT_KICK_MS + 1500)
        {
            taken++;
            aScore[GetShooter(i)] += IsGoal(i) ? 1 : 0;
        }
    }
    if (taken == MAX_SHOTS || (taken >= MIN_SHOTS && taken % 2 == 0 && aScore[0] != aScore[1]))
    {
        Finish(aScore[0] == aScore[1] ? NOBODY : (aScore[0] > aScore[1] ? 0 : 1));
    }
}

// The tug of war ---------------------------------------------------------------------------------------------------------------

static constexpr uint32_t TUG_MS = 24000;
static constexpr float TUG_LEAD = 20.0f;  // presses more than the other one
static constexpr uint32_t TUG_MIN_GAP_MS = 55;

static int aPulls[2]{};
static uint32_t nPulledAt = 0;
static float fRope = 0.0f;  // what is seen, -1 - the first one has won
static float fMachine = 0.0f;

static float GetRope()
{ return std::clamp((aPulls[1] - aPulls[0]) / TUG_LEAD, -1.0f, 1.0f); }

static void ProcessTug(float step)
{
    fRope += (GetRope() - fRope) * (1.0f - expf(-step * 9.0f));
    if (!HasBegun() || bFinished || nSide == NOBODY)
    {
        return;
    }
    if (bPressed && GetTickCount() - nPulledAt >= TUG_MIN_GAP_MS)
    {
        nPulledAt = GetTickCount();
        aPulls[nSide]++;
        CSound::Play(SOUND_PADDLE, 0.35f, 0.7f + 0.02f * (aPulls[nSide] % 12));
    }
    if (bComputer)
    {
        fMachine += step * (5.6f + 1.3f * sinf(GetTime() / 1700.0f));
        aPulls[1] = static_cast<int>(fMachine);
    }
    if (IsJudge() && (fabsf(GetRope()) >= 1.0f || GetTime() >= TUG_MS))
    {
        const int lead = aPulls[0] - aPulls[1];
        Finish(lead == 0 ? NOBODY : (lead > 0 ? 0 : 1));
        Send(1, aPulls[0], aPulls[1], 0, nWinner + 1);
        return;
    }
    if (GetTickCount() - nSentAt > 90)
    {
        Send(0, aPulls[nSide]);
    }
}

// The bikes of light -----------------------------------------------------------------------------------------------------------

static constexpr int BIKES_WIDTH = 72;
static constexpr int BIKES_HEIGHT = 42;
static constexpr uint32_t BIKES_TICK_MS = 85;
static constexpr int BIKES_POINTS = 2;
static constexpr uint32_t BIKES_LAST_MS = 85000;  // after this whoever is ahead wins

enum eBikeNews
{
    BIKE_ALIVE,
    BIKE_TURN,
    BIKE_CRASH,
    BIKE_ROUND,  // from the judge
};

struct SGameCell
{
    int x = 0;
    int y = 0;
    bool operator==(const SGameCell& other) const { return x == other.x && y == other.y; }
};

struct SBike
{
    std::vector<std::pair<int, int>> aTurns;  // the tick and the direction from then on
    std::vector<SGameCell> aPath;                 // where it was in each tick
    int known = 0;                            // the last tick that its player has told
    int crashedAt = -1;                       // tick
};

static SBike aBikes[2];
static int nBikeRound = 0;
static uint32_t nBikesStart = 0;  // server time
static uint32_t nBikesOverAt = 0; // GetTickCount, somebody has crashed

static void ResetBikes(int round, uint32_t start)
{
    nBikeRound = round;
    nBikesStart = start;
    nBikesOverAt = 0;
    for (int side = 0; side < 2; side++)
    {
        SBike& bike = aBikes[side];
        bike = SBike();
        bike.aTurns.push_back({0, side == 0 ? 0 : 2});
        bike.aPath.push_back({side == 0 ? 12 : BIKES_WIDTH - 13, BIKES_HEIGHT / 2});
    }
}

static int GetBikeTick()
{
    const int32_t passed = static_cast<int32_t>(g_serverTime - nBikesStart);
    return passed > 0 ? passed / static_cast<int>(BIKES_TICK_MS) : 0;
}

static int GetBikeDirection(const SBike& bike, int tick)
{
    int direction = bike.aTurns.front().second;
    for (const auto& turn : bike.aTurns)
    {
        if (turn.first <= tick)
        {
            direction = turn.second;
        }
    }
    return direction;
}

static SGameCell GetNextCell(SGameCell cell, int direction)
{
    static constexpr int aX[4] = {1, 0, -1, 0};
    static constexpr int aY[4] = {0, 1, 0, -1};
    cell.x += aX[direction];
    cell.y += aY[direction];
    return cell;
}

static bool IsInField(const SGameCell& cell)
{ return cell.x >= 0 && cell.y >= 0 && cell.x < BIKES_WIDTH && cell.y < BIKES_HEIGHT; }

static void MoveBike(SBike& bike, int tick)
{
    const int last = bike.crashedAt >= 0 ? std::min(tick, bike.crashedAt) : tick;
    while (static_cast<int>(bike.aPath.size()) <= last && bike.aPath.size() < 3000)
    {
        bike.aPath.push_back(GetNextCell(bike.aPath.back(), GetBikeDirection(bike, static_cast<int>(bike.aPath.size()))));
    }
}

static void TurnBike(SBike& bike, int tick, int direction)
{
    while (bike.aTurns.size() > 1 && bike.aTurns.back().first >= tick)
    {
        bike.aTurns.pop_back();
    }
    bike.aTurns.push_back({tick, direction});
    if (static_cast<int>(bike.aPath.size()) > tick)
    {
        bike.aPath.resize(std::max(tick, 1));  // it was only a guess
    }
}

// the first tick where it has run into something, -1 - nowhere
static int FindCrash(int side)
{
    const SBike& bike = aBikes[side];
    const SBike& other = aBikes[1 - side];
    const bool isMachine = side == 1 && bComputer;
    const int known = bComputer ? static_cast<int>(other.aPath.size()) - 1 : other.known;
    static std::vector<int> aTaken;  // the tick + 1 when each cell was taken by the other one
    aTaken.assign(BIKES_WIDTH * BIKES_HEIGHT, 0);
    for (int i = 0; i <= std::min(known, static_cast<int>(other.aPath.size()) - 1); i++)
    {
        if (IsInField(other.aPath[i]))
        {
            aTaken[other.aPath[i].y * BIKES_WIDTH + other.aPath[i].x] = i + 1;
        }
    }
    static std::vector<bool> aOwn;
    aOwn.assign(BIKES_WIDTH * BIKES_HEIGHT, false);
    for (int i = 0; i < static_cast<int>(bike.aPath.size()); i++)
    {
        const SGameCell& cell = bike.aPath[i];
        if (!IsInField(cell))
        {
            return i;
        }
        const int place = cell.y * BIKES_WIDTH + cell.x;
        if (aOwn[place] || (aTaken[place] != 0 && aTaken[place] - 1 <= i))
        {
            return i;
        }
        aOwn[place] = true;
    }
    (void)isMachine;
    return -1;
}

static bool IsFree(const SGameCell& cell)
{
    if (!IsInField(cell))
    {
        return false;
    }
    for (const SBike& bike : aBikes)
    {
        if (std::find(bike.aPath.begin(), bike.aPath.end(), cell) != bike.aPath.end())
        {
            return false;
        }
    }
    return true;
}

static int GetFreeWay(SGameCell cell, int direction, int limit)
{
    int count = 0;
    while (count < limit && IsFree(cell = GetNextCell(cell, direction)))
    {
        count++;
    }
    return count;
}

static void SteerMachine(int tick)
{
    static int nLastTick = -1;
    SBike& bike = aBikes[1];
    if (tick == nLastTick || bike.crashedAt >= 0 || bike.aPath.empty())
    {
        return;
    }
    nLastTick = tick;
    const int direction = GetBikeDirection(bike, tick);
    const SGameCell cell = bike.aPath.back();
    const int ahead = GetFreeWay(cell, direction, 30);
    if (ahead > 4 && rand() % 26 != 0)
    {
        return;
    }
    const int left = (direction + 3) % 4;
    const int right = (direction + 1) % 4;
    const int leftWay = GetFreeWay(cell, left, 30);
    const int rightWay = GetFreeWay(cell, right, 30);
    const int best = std::max(leftWay, rightWay);
    // now and then it sees it too late
    if (best > (ahead > 4 ? 8 : ahead) && (ahead <= 1 || ahead > 4 || rand() % 3 != 0))
    {
        TurnBike(bike, static_cast<int>(bike.aPath.size()), leftWay > rightWay ? left : right);
    }
}

static void SendRound()
{ Send(BIKE_ROUND, static_cast<int>(nBikesStart % 1000000000u), aScore[0] * 16 + aScore[1], nBikeRound, 0); }

static void JudgeBikes()
{
    static uint32_t nRoundSentAt = 0;
    if (aBikes[0].crashedAt < 0 && aBikes[1].crashedAt < 0)
    {
        if (!bComputer && GetTickCount() - nRoundSentAt > 600)
        {
            nRoundSentAt = GetTickCount();
            SendRound();
        }
        return;
    }
    if (nBikesOverAt == 0)
    {
        nBikesOverAt = std::max<uint32_t>(GetTickCount(), 1);
        return;
    }
    if (GetTickCount() - nBikesOverAt < 900)
    {
        return;  // perhaps the other one has crashed too
    }
    const int a = aBikes[0].crashedAt;
    const int b = aBikes[1].crashedAt;
    const int winner = a == b ? NOBODY : (b < 0 ? 1 : (a < 0 ? 0 : (a > b ? 0 : 1)));
    if (winner != NOBODY)
    {
        aScore[winner]++;
    }
    if (aScore[0] >= BIKES_POINTS || aScore[1] >= BIKES_POINTS || (GetTime() > BIKES_LAST_MS && aScore[0] != aScore[1]))
    {
        Finish(aScore[0] > aScore[1] ? 0 : 1);
        Send(BIKE_ROUND, 0, aScore[0] * 16 + aScore[1], nBikeRound, nWinner + 1);
        return;
    }
    ResetBikes(nBikeRound + 1, g_serverTime + 2800);
    nRoundSentAt = GetTickCount();
    SendRound();
}

static void ProcessBikes()
{
    if (!HasBegun() || bFinished)
    {
        return;
    }
    const int tick = GetBikeTick();
    if (nSide != NOBODY && static_cast<int32_t>(g_serverTime - nBikesStart) > 0)
    {
        SBike& mine = aBikes[nSide];
        if (nDirection != NOBODY && mine.crashedAt < 0)
        {
            const int next = tick + 1;
            const int now = GetBikeDirection(mine, tick);
            if (nDirection != now && nDirection != (now + 2) % 4)
            {
                TurnBike(mine, next, nDirection);
                CSound::Play(SOUND_PADDLE, 0.4f, 1.6f);
                Send(BIKE_TURN, next, nDirection, nBikeRound);
            }
        }
        if (bComputer)
        {
            SteerMachine(tick);
        }
    }
    for (SBike& bike : aBikes)
    {
        MoveBike(bike, tick);
    }
    if (nSide == NOBODY)
    {
        return;
    }
    for (int side = 0; side < 2; side++)
    {
        const bool isMine = side == nSide || (side == 1 && bComputer);
        SBike& bike = aBikes[side];
        const int crash = isMine && bike.crashedAt < 0 ? FindCrash(side) : -1;
        if (crash >= 0)
        {
            bike.crashedAt = crash;
            bike.aPath.resize(crash + 1);
            CSound::Play(SOUND_IMPACT, 0.9f);
            if (side == nSide && !bComputer)
            {
                Send(BIKE_CRASH, crash, 0, nBikeRound);
            }
        }
    }
    if (!bComputer && GetTickCount() - nSentAt > 100 && aBikes[nSide].crashedAt < 0)
    {
        Send(BIKE_ALIVE, tick, 0, nBikeRound);
    }
    if (IsJudge())
    {
        JudgeBikes();
    }
}

static void HearAboutBikes(const Packets::Chaos::ChaosGame& packet)
{
    if (packet.turn == BIKE_ROUND)
    {
        if (packet.side != 0)
        {
            return;
        }
        aScore[0] = std::clamp(packet.values[1] / 16, 0, 9);
        aScore[1] = std::clamp(packet.values[1] % 16, 0, 9);
        if (!packet.finished && (packet.values[2] > nBikeRound || (packet.values[2] == nBikeRound && nBikesStart % 1000000000u != static_cast<uint32_t>(packet.values[0]))))
        {
            // the billions are the ones of now
            const uint32_t base = g_serverTime - g_serverTime % 1000000000u;
            ResetBikes(packet.values[2], base + static_cast<uint32_t>(packet.values[0]));
        }
        return;
    }
    if (packet.values[2] != nBikeRound || packet.values[0] < 0 || packet.values[0] > 3000)
    {
        return;
    }
    SBike& bike = aBikes[packet.side];
    if (packet.turn == BIKE_TURN && packet.values[1] >= 0 && packet.values[1] < 4)
    {
        TurnBike(bike, packet.values[0], packet.values[1]);
        bike.known = std::max(bike.known, packet.values[0] - 1);
    }
    else if (packet.turn == BIKE_CRASH)
    {
        bike.crashedAt = packet.values[0];
        MoveBike(bike, packet.values[0]);
        bike.aPath.resize(std::min<size_t>(bike.aPath.size(), packet.values[0] + 1));
        bike.known = packet.values[0];
        CSound::Play(SOUND_IMPACT, 0.9f);
    }
    else
    {
        bike.known = std::max(bike.known, packet.values[0]);
    }
}

// The horses -------------------------------------------------------------------------------------------------------------------

static constexpr int HORSES = 5;
static constexpr uint32_t BET_MS = 10000;
static constexpr uint32_t RACE_MS = 15000;
static constexpr int HORSE_PAYS = 4;  // times

static const wchar_t* aHorseNames[HORSES] = {L"Rocinante", L"Pampero", L"Rel\u00E1mpago", L"Lobiz\u00F3n", L"Fideo"};
static int nMyHorse = NOBODY;
static int nMyBet = 0;
static std::map<uint32_t, int> aBets;  // of the others
static bool bRaceOver = false;

static float GetHorseTime(int horse)  // s, until the end
{ return 11.2f + 2.6f * static_cast<float>(Roll(current, 500 + horse) % 1000) / 999.0f + 0.01f * horse; }

static int GetFastestHorse()
{
    int best = 0;
    for (int i = 1; i < HORSES; i++)
    {
        best = GetHorseTime(i) < GetHorseTime(best) ? i : best;
    }
    return best;
}

// 0 - 1
static float GetHorsePlace(int horse, float time)
{
    const float part = std::clamp(time / GetHorseTime(horse), 0.0f, 1.0f);
    const float phase = static_cast<float>(Roll(current, 600 + horse) % 628) / 100.0f;
    const float wave = 0.085f * sinf(part * 9.0f + phase) + 0.05f * sinf(part * 17.0f + phase * 2.0f);
    return std::clamp(part + wave * sinf(part * 3.14159f), 0.0f, 1.0f);
}

static float GetRaceSeconds()
{ return current.elapsed > BET_MS ? (current.elapsed - BET_MS) / 1000.0f : 0.0f; }

static void ProcessHorses()
{
    if (current.elapsed < BET_MS)
    {
        if (nMyHorse != NOBODY && GetTickCount() - nSentAt > 1000)
        {
            Send(0, nMyHorse);
        }
        return;
    }
    static uint32_t nStepAt = 0;
    if (!bRaceOver && GetTickCount() - nStepAt > 170)
    {
        nStepAt = GetTickCount();
        CSound::Play(SOUND_PADDLE, 0.3f, GetRandom(0.5f, 0.7f));
    }
    if (bRaceOver || GetRaceSeconds() < GetHorseTime(GetFastestHorse()))
    {
        return;
    }
    bRaceOver = true;
    bFinished = true;
    nFinishedAt = GetTickCount();
    nOverAt = current.startedAt;
    CChaosHud::Announce(L"\u00A1Gan\u00F3 " + std::wstring(aHorseNames[GetFastestHorse()]) + L"!");
    if (nMyHorse == NOBODY)
    {
        CSound::Play(SOUND_START);
        return;
    }
    if (nMyHorse == GetFastestHorse())
    {
        CWallet::Add(nMyBet * HORSE_PAYS);
        CSound::Play(SOUND_COIN);
        return;
    }
    CSound::Play(SOUND_WRONG);
    CChaosGames::LaughAtLoser();
}

static void Bet(int horse)
{
    const int money = std::max(CWallet::GetMoney(), 0);
    if (nMyHorse == NOBODY)
    {
        nMyBet = std::min(std::clamp(money / 10, 200, 5000), money);
        CWallet::Add(-nMyBet);
    }
    nMyHorse = horse;
    CSound::Play(SOUND_VOTE_CAST);
    Send(0, nMyHorse);
}

// All of them ------------------------------------------------------------------------------------------------------------------

static void BeginGame(SChaosRun& run)
{
    current = run;
    nGame = GetParam(run);
    const uint32_t duration = CChaosEffects::Find(run.id)->durationMs;
    bRunning = run.elapsed < duration / 2 && run.startedAt != nOverAt;
    const std::vector<playerid_t> aIds = GetEverybody();
    bComputer = nGame != GAME_HORSES && aIds.size() < 2;
    const size_t first = Roll(run, 5) % aIds.size();
    aPlayers[0] = aIds[first];
    aPlayers[1] = aIds.size() < 2 ? playerid_t() : aIds[(first + 1 + Roll(run, 6) % (aIds.size() - 1)) % aIds.size()];
    nSide = IsMe(aPlayers[0]) ? 0 : (aIds.size() >= 2 && IsMe(aPlayers[1]) ? 1 : NOBODY);
    if (nGame == GAME_HORSES)
    {
        nSide = NOBODY;
    }
    bFinished = bPaid = false;
    nWinner = NOBODY;
    nPrize = 0;
    aScore[0] = aScore[1] = 0;
    nHeardAt = GetTickCount();
    nSentAt = 0;
    bPressed = false;
    nDirection = NOBODY;
    memset(aReactions, 0, sizeof(aReactions));
    memset(aPicks, 0, sizeof(aPicks));
    aPulls[0] = aPulls[1] = 0;
    fRope = fMachine = 0.0f;
    ResetBikes(0, run.startedAt + INTRO_MS + 1500);
    nMyHorse = NOBODY;
    nMyBet = 0;
    aBets.clear();
    bRaceOver = false;
}

static void ProcessGame(SChaosRun& run)
{
    if (!bRunning)
    {
        return;
    }
    static uint32_t nLastFrame = 0;
    const float step = std::min<uint32_t>(GetTickCount() - nLastFrame, 100) / 1000.0f;
    nLastFrame = GetTickCount();
    current.elapsed = run.elapsed;
    if (nSide != NOBODY)
    {
        SetInvincible(true);
    }
    switch (nGame)
    {
        case GAME_DUEL:
            ProcessDuel();
            break;
        case GAME_PENALTIES:
            ProcessPenalties();
            break;
        case GAME_TUG:
            ProcessTug(step);
            break;
        case GAME_BIKES:
            ProcessBikes();
            break;
        case GAME_HORSES:
            ProcessHorses();
            break;
        default:
            break;
    }
    bPressed = false;
    nDirection = NOBODY;
    // the winner may not have heard yet how much it was
    if (bFinished && nSide != NOBODY && !bComputer && nSide != nWinner && nWinner != NOBODY && GetTickCount() - nSentAt > 500 && nGame != GAME_BIKES)
    {
        Send(0, nGame == GAME_TUG ? aPulls[nSide] : aReactions[nSide][0], aReactions[nSide][1], aReactions[nSide][2], nWinner + 1);
    }
    else if (bFinished && nGame == GAME_BIKES && nSide != NOBODY && !bComputer && GetTickCount() - nSentAt > 500)
    {
        Send(nSide == 0 ? BIKE_ROUND : BIKE_ALIVE, 0, aScore[0] * 16 + aScore[1], nBikeRound, nWinner + 1);
    }

    // nobody pays if the other one has left
    const bool isMatch = nGame != GAME_HORSES && !bComputer;
    const bool isAlone = isMatch && ((nSide != 0 && !CNetworkPlayerManager::GetPlayer(aPlayers[0])) ||
                                        (nSide != 1 && !CNetworkPlayerManager::GetPlayer(aPlayers[1])));
    const bool isSilent = isMatch && !bFinished && run.elapsed > INTRO_MS + 2000 && GetTickCount() - nHeardAt > LOST_MS;
    if ((bFinished && GetTickCount() - nFinishedAt > OUTRO_MS) || isAlone || isSilent)
    {
        CChaosMode::FinishEarly(run.id, run.startedAt);
    }
}

static void EndGame(SChaosRun&)
{
    if (bRunning && nSide != NOBODY)
    {
        SetInvincible(false);
    }
    if (bRunning && nGame == GAME_HORSES && !bRaceOver && nMyHorse != NOBODY)
    {
        CWallet::Add(nMyBet);  // there wasn't any race
    }
    bRunning = false;
    nSide = NOBODY;
}

void CChaosGames::HandlePacket(const Packets::Chaos::ChaosGame& packet)
{
    if (!bRunning || packet.startedAt != current.startedAt || packet.game != nGame)
    {
        return;
    }
    if (nGame == GAME_HORSES)
    {
        if (packet.values[0] >= 0 && packet.values[0] < HORSES)
        {
            aBets[packet.senderPlayerid.value.value()] = packet.values[0];
        }
        return;
    }
    if (packet.side > 1 || packet.side == nSide || !(packet.senderPlayerid.value == aPlayers[packet.side]))
    {
        return;
    }
    nHeardAt = GetTickCount();
    switch (nGame)
    {
        case GAME_DUEL:
            for (int i = 0; i < DUEL_ROUNDS && !packet.finished; i++)
            {
                aReactions[packet.side][i] = std::clamp(packet.values[i], 0, DUEL_EARLY);
            }
            break;
        case GAME_PENALTIES:
            for (int i = 0; i < MAX_SHOTS && !packet.finished; i++)
            {
                aPicks[packet.side][i] = packet.values[i / 5] >> (i % 5 * 2) & 3;
            }
            break;
        case GAME_TUG:
            if (packet.side == 0 && packet.finished && packet.turn == 1)
            {
                aPulls[0] = packet.values[0];
                aPulls[1] = packet.values[1];
                Finish(std::clamp(packet.values[3] - 1, -1, 1));
            }
            else if (!bFinished)
            {
                aPulls[packet.side] = std::max(aPulls[packet.side], std::clamp(packet.values[0], 0, 2000));
            }
            break;
        case GAME_BIKES:
            HearAboutBikes(packet);
            if (packet.finished && packet.side == 0 && packet.turn == BIKE_ROUND)
            {
                Finish(std::clamp(packet.values[3] - 1, -1, 1));
            }
            break;
        default:
            break;
    }
    // he has paid
    if (packet.finished && bFinished && packet.prize > 0 && nWinner != NOBODY && packet.side == 1 - nWinner && nPrize == 0)
    {
        nPrize = packet.prize;
        if (nSide == nWinner && !bPaid)
        {
            bPaid = true;
            CWallet::Add(nPrize);
            CSound::Play(SOUND_COIN);
        }
    }
}

// The controls -----------------------------------------------------------------------------------------------------------------

bool CChaosGames::IsPlaying()
{ return bRunning && nSide != NOBODY && !bFinished; }

bool CChaosGames::HandleKey(int key)
{
    if (!bRunning)
    {
        return false;
    }
    if (nGame == GAME_HORSES)
    {
        if (current.elapsed < BET_MS && key >= '1' && key < '1' + HORSES)
        {
            Bet(key - '1');
            return true;
        }
        return false;
    }
    if (!IsPlaying())
    {
        return false;
    }
    switch (key)
    {
        case VK_SPACE:
            bPressed = true;
            return true;
        case 'D':
        case VK_RIGHT:
            nDirection = 0;
            return true;
        case 'S':
        case VK_DOWN:
            nDirection = 1;
            return true;
        case 'A':
        case VK_LEFT:
            nDirection = 2;
            return true;
        case 'W':
        case VK_UP:
            nDirection = 3;
            return true;
        default:
            return false;
    }
}

bool CChaosGames::HoldControls(CPad* pPad)
{
    if (!IsPlaying() || FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running)
    {
        bOldFire = false;
        return false;
    }
    CControllerState& state = pPad->NewState;
    // the mouse, or a gamepad
    const bool isFire = state.ButtonCircle != 0;
    if (isFire && !bOldFire)
    {
        bPressed = true;
    }
    bOldFire = isFire;
    int direction = NOBODY;
    if (abs(state.LeftStickX) > 90)
    {
        direction = state.LeftStickX > 0 ? 0 : 2;
    }
    else if (abs(state.LeftStickY) > 90)
    {
        direction = state.LeftStickY > 0 ? 1 : 3;
    }
    if (direction != NOBODY && direction != nOldDirection && nDirection == NOBODY)
    {
        nDirection = direction;
    }
    nOldDirection = direction;

    CPlayerPed* pPed = GetPlayer();
    const bool isDriving = pPed && GetDrivenVehicle(pPed);
    const short start = state.Start;
    state = CControllerState{};
    state.Start = start;
    if (isDriving)
    {
        state.RightShoulder1 = 255;  // the handbrake
    }
    return true;
}

// Drawing ----------------------------------------------------------------------------------------------------------------------

struct SBoard
{
    float left, top, width, height;
    float unit;  // of a board of 600 units
    float pixel;
    bool isMine;
    float X(float part) const { return left + width * part; }
    float Y(float part) const { return top + height * part; }
};

static SBigText Text(float x, float y, const SShapeColor& color, float scale = 1.0f)
{
    SBigText text;
    text.x = x;
    text.y = y;
    text.scale = scale;
    text.red = static_cast<uint8_t>(color.red);
    text.green = static_cast<uint8_t>(color.green);
    text.blue = static_cast<uint8_t>(color.blue);
    return text;
}

static void DrawFitted(eBigFont font, const std::wstring& text, float x, float y, const SShapeColor& color, float maxWidth, float scale = 1.0f)
{
    const float width = CBigFont::GetWidth(font, text) * scale;
    CBigFont::Draw(font, text, Text(x, y, color, scale * std::min(1.0f, maxWidth / std::max(width, 1.0f))));
}

// a circle, or a half of it, of boxes
static void DrawDisc(float x, float y, float radius, const SShapeColor& color)
{
    static constexpr int PIECES = 9;
    for (int i = 0; i < PIECES; i++)
    {
        Shapes::Turned(x, y, radius * 2.0f, radius * 2.0f * 0.18f, 3.14159f * i / PIECES, color);
    }
    Shapes::Turned(x, y, radius * 1.42f, radius * 1.42f, 0.4f, color);
}

// somebody who stands there. `lean`: rad, to the right
static void DrawPerson(float x, float feet, float size, const SShapeColor& color, float lean, float arm, bool hasHat)
{
    const float c = cosf(lean);
    const float s = sinf(lean);
    auto part = [&](float px, float py, float width, float height, float angle, const SShapeColor& what)
    {
        // py goes up from the feet
        Shapes::Turned(x + (px * c + py * s) * size, feet - (py * c - px * s) * size, width * size, height * size, lean + angle, what);
    };
    part(-0.09f, 0.22f, 0.10f, 0.44f, 0.10f, color.Darker(0.55f));
    part(0.09f, 0.22f, 0.10f, 0.44f, -0.10f, color.Darker(0.55f));
    part(0.0f, 0.60f, 0.30f, 0.40f, 0.0f, color);
    part(0.0f, 0.90f, 0.17f, 0.20f, 0.0f, {235.0f, 190.0f, 150.0f, color.alpha});
    part(cosf(arm) * 0.21f, 0.70f + sinf(arm) * 0.21f, 0.42f, 0.08f, -arm, color.Darker(0.8f));
    if (hasHat)
    {
        part(0.0f, 1.01f, 0.40f, 0.05f, 0.0f, color.Darker(0.35f));
        part(0.0f, 1.07f, 0.21f, 0.13f, 0.0f, color.Darker(0.35f));
    }
}

static void DrawDuelShapes(const SBoard& board)
{
    Shapes::Box(board.left, board.top, board.width, board.height * 0.68f, {255.0f, 120.0f, 60.0f}, {255.0f, 140.0f, 70.0f}, {255.0f, 205.0f, 120.0f},
        {255.0f, 190.0f, 110.0f});
    DrawDisc(board.X(0.5f), board.Y(0.52f), board.height * 0.16f, {255.0f, 235.0f, 150.0f});
    // the mountains, and the sand
    for (int i = 0; i < 6; i++)
    {
        const float width = board.width * (0.10f + 0.03f * (i % 3));
        const float height = board.height * (0.10f + 0.05f * ((i * 7) % 3));
        Shapes::Box(board.X(0.02f + 0.162f * i), board.Y(0.68f) - height, width, height, {150.0f, 70.0f, 55.0f}, {150.0f, 70.0f, 55.0f}, {110.0f, 50.0f, 45.0f},
            {110.0f, 50.0f, 45.0f});
    }
    Shapes::Box(board.left, board.Y(0.68f), board.width, board.height * 0.32f, {226.0f, 170.0f, 100.0f}, {226.0f, 170.0f, 100.0f}, {170.0f, 112.0f, 62.0f},
        {170.0f, 112.0f, 62.0f});
    const int round = GetDuelRound();
    const uint32_t inRound = HasBegun() ? GetTime() - round * DUEL_ROUND_MS : 0;
    const bool isDecided = HasBegun() && IsRoundDecided(round);
    const float after = isDecided ? std::min((inRound - GetShout(round) - DUEL_DECIDED_MS) / 350.0f, 1.0f) : 0.0f;
    for (int side = 0; side < 2; side++)
    {
        const bool hasShot = HasBegun() && aReactions[side][round] != 0 && aReactions[side][round] < DUEL_ASLEEP;
        const bool hasLost = isDecided && GetRoundWinner(round) == 1 - side;
        const float x = board.X(side == 0 ? 0.2f : 0.8f);
        const float direction = side == 0 ? 1.0f : -1.0f;
        const float fall = hasLost ? after * 1.5f : 0.0f;
        const float armAngle = hasShot || (isDecided && !hasLost) ? 0.0f : -1.3f;
        DrawPerson(x, board.Y(0.9f), board.height * 0.36f, aColors[side], -direction * fall, side == 0 ? armAngle : 3.14159f - armAngle, true);
        if (hasShot && !isDecided)
        {
            DrawDisc(x + direction * board.height * 0.19f, board.Y(0.9f) - board.height * 0.36f * 0.70f, board.height * 0.025f, {255.0f, 240.0f, 160.0f});
        }
    }
}

static void DrawDuelText(const SBoard& board)
{
    const int round = GetDuelRound();
    const uint32_t inRound = GetTime() - round * DUEL_ROUND_MS;
    const uint32_t shout = GetShout(round);
    const float middle = board.X(0.5f);
    if (inRound < shout)
    {
        const bool isEarly = nSide != NOBODY && aReactions[nSide][round] == DUEL_EARLY;
        DrawFitted(BIG_FONT_TITLE, isEarly ? L"\u00A1TE APURASTE!" : L"ESPER\u00C1...", middle, board.Y(0.24f), {255.0f, 255.0f, 255.0f}, board.width * 0.8f,
            board.unit);
    }
    else if (!IsRoundDecided(round))
    {
        const float grow = 1.0f + 0.5f * std::max(1.0f - (inRound - shout) / 200.0f, 0.0f);
        DrawFitted(BIG_FONT_TITLE, L"\u00A1FUEGO!", middle, board.Y(0.24f), {255.0f, 60.0f, 40.0f}, board.width * 0.9f, board.unit * 1.5f * grow);
    }
    else
    {
        const int winner = GetRoundWinner(round);
        DrawFitted(BIG_FONT_TITLE, winner == NOBODY ? L"Nadie" : L"Punto para " + GetPlayerName(winner), middle, board.Y(0.24f),
            winner == NOBODY ? SShapeColor{} : aColors[winner], board.width * 0.85f, board.unit);
        for (int side = 0; side < 2; side++)
        {
            const int reaction = GetReaction(side, round);
            const std::wstring text = reaction == DUEL_EARLY ? L"se apur\u00F3" : (reaction >= DUEL_ASLEEP ? L"se durmi\u00F3" : std::to_wstring(reaction) + L" ms");
            DrawFitted(BIG_FONT_MEDIUM, text, board.X(side == 0 ? 0.2f : 0.8f), board.Y(0.46f), {255.0f, 244.0f, 200.0f}, board.width * 0.34f, board.unit);
        }
    }
}

static void DrawPenaltiesShapes(const SBoard& board)
{
    for (int i = 0; i < 6; i++)
    {
        const SShapeColor grass = i % 2 == 0 ? SShapeColor{44.0f, 130.0f, 58.0f} : SShapeColor{52.0f, 146.0f, 66.0f};
        Shapes::Box(board.X(i / 6.0f), board.top, board.width / 6.0f, board.height, grass, grass, grass.Darker(0.7f), grass.Darker(0.7f));
    }
    const float goalLeft = board.X(0.2f);
    const float goalTop = board.Y(0.18f);
    const float goalWidth = board.width * 0.6f;
    const float goalHeight = board.height * 0.4f;
    Shapes::Box(goalLeft, goalTop, goalWidth, goalHeight, {10.0f, 30.0f, 20.0f, 0.55f});
    for (int i = 1; i < 16; i++)
    {
        Shapes::Box(goalLeft + goalWidth * i / 16.0f, goalTop, 1.5f * board.unit, goalHeight, {255.0f, 255.0f, 255.0f, 0.22f});
    }
    for (int i = 1; i < 7; i++)
    {
        Shapes::Box(goalLeft, goalTop + goalHeight * i / 7.0f, goalWidth, 1.5f * board.unit, {255.0f, 255.0f, 255.0f, 0.22f});
    }
    const float post = 9.0f * board.unit;
    const SShapeColor white;
    Shapes::Box(goalLeft - post, goalTop - post, goalWidth + post * 2.0f, post, white);
    Shapes::Box(goalLeft - post, goalTop, post, goalHeight, white);
    Shapes::Box(goalLeft + goalWidth, goalTop, post, goalHeight, white);

    const int shot = GetShot();
    const uint32_t inShot = HasBegun() ? GetTime() - shot * SHOT_MS : 0;
    const int shooter = GetShooter(shot);
    const float flight = std::clamp((static_cast<float>(inShot) - SHOT_KICK_MS) / 420.0f, 0.0f, 1.0f);
    const int kick = GetPick(shooter, shot) - 2;
    const int dive = GetPick(1 - shooter, shot) - 2;
    const float keeperX = board.X(0.5f) + dive * flight * goalWidth * 0.30f;
    DrawPerson(keeperX, goalTop + goalHeight - (dive != 0 ? flight * 24.0f * board.unit : 0.0f), board.height * 0.27f, aColors[1 - shooter], dive * flight * 1.1f, dive < 0 ? 2.4f : 0.7f, false);
    const bool isGoal = IsGoal(shot);
    const float saved = !isGoal && flight >= 1.0f ? std::min((inShot - SHOT_KICK_MS - 420) / 500.0f, 1.0f) : 0.0f;
    const float ballX = board.X(0.5f) + kick * flight * goalWidth * 0.36f + saved * kick * 40.0f * board.unit;
    const float ballY = board.Y(0.86f) + (goalTop + goalHeight * (kick == 0 ? 0.35f : 0.45f) - board.Y(0.86f)) * flight + saved * 90.0f * board.unit;
    DrawDisc(ballX, ballY, (15.0f - 5.0f * flight) * board.unit, white);
    DrawDisc(ballX + 2.0f * board.unit, ballY, 5.0f * board.unit, {30.0f, 30.0f, 30.0f});
    if (flight <= 0.0f)
    {
        DrawPerson(board.X(0.42f), board.Y(0.97f), board.height * 0.3f, aColors[shooter], 0.12f, -0.8f, false);
    }
    // what has happened so far
    for (int side = 0; side < 2; side++)
    {
        int place = 0;
        for (int i = 0; i < MAX_SHOTS; i++)
        {
            if (GetShooter(i) != side || (place >= 3 && i > shot))
            {
                continue;
            }
            const bool isTaken = HasBegun() && GetTime() >= i * SHOT_MS + SHOT_KICK_MS + 1500;
            const SShapeColor color = !isTaken ? SShapeColor{255.0f, 255.0f, 255.0f, 0.25f} : (IsGoal(i) ? SShapeColor{90.0f, 255.0f, 120.0f} : SShapeColor{255.0f, 80.0f, 70.0f});
            const float x = side == 0 ? board.X(0.03f) + place * 24.0f * board.unit + 10.0f * board.unit : board.X(0.97f) - place * 24.0f * board.unit - 10.0f * board.unit;
            DrawDisc(x, board.Y(0.06f), 8.0f * board.unit, color);
            place++;
        }
    }
}

static void DrawPenaltiesText(const SBoard& board)
{
    const int shot = GetShot();
    const uint32_t inShot = GetTime() - shot * SHOT_MS;
    const float middle = board.X(0.5f);
    if (inShot < SHOT_CHOOSE_MS)
    {
        std::wstring text = L"Patea " + GetPlayerName(GetShooter(shot));
        if (nSide != NOBODY)
        {
            text = GetShooter(shot) == nSide ? L"PATE\u00C1:  A   W   D" : L"ATAJ\u00C1:  A   W   D";
        }
        DrawFitted(BIG_FONT_TITLE, text, middle, board.Y(0.70f), {255.0f, 230.0f, 120.0f}, board.width * 0.8f, board.unit * 0.8f);
        const int mine = nSide != NOBODY ? aPicks[nSide][shot] : 0;
        static const wchar_t* aWhere[] = {L"", L"a la izquierda", L"al medio", L"a la derecha"};
        if (mine != 0)
        {
            DrawFitted(BIG_FONT_NORMAL, aWhere[mine], middle, board.Y(0.79f), {}, board.width * 0.5f, board.unit);
        }
    }
    else if (inShot >= SHOT_KICK_MS + 450)
    {
        const bool isGoal = IsGoal(shot);
        DrawFitted(BIG_FONT_TITLE, isGoal ? L"\u00A1GOOOL!" : L"\u00A1ATAJ\u00D3!", middle, board.Y(0.70f),
            isGoal ? SShapeColor{120.0f, 255.0f, 140.0f} : SShapeColor{255.0f, 120.0f, 100.0f}, board.width * 0.8f, board.unit * 1.2f);
    }
}

static void DrawTugShapes(const SBoard& board)
{
    Shapes::Box(board.left, board.top, board.width, board.height * 0.66f, {90.0f, 170.0f, 235.0f}, {110.0f, 185.0f, 240.0f}, {190.0f, 225.0f, 245.0f}, {190.0f, 225.0f, 245.0f});
    Shapes::Box(board.left, board.Y(0.66f), board.width, board.height * 0.34f, {96.0f, 160.0f, 74.0f}, {96.0f, 160.0f, 74.0f}, {60.0f, 108.0f, 48.0f}, {60.0f, 108.0f, 48.0f});
    // the mud
    Shapes::Box(board.X(0.42f), board.Y(0.74f), board.width * 0.16f, board.height * 0.10f, {110.0f, 72.0f, 40.0f}, {110.0f, 72.0f, 40.0f}, {80.0f, 50.0f, 28.0f}, {80.0f, 50.0f, 28.0f});
    const float shift = fRope * board.width * 0.115f;
    const float shake = HasBegun() && !bFinished ? sinf(GetTickCount() / 45.0f) * 2.0f * board.unit : 0.0f;
    const float rope = board.Y(0.60f) + shake;
    Shapes::Box(board.X(0.13f) + shift, rope - 4.0f * board.unit, board.width * 0.74f, 8.0f * board.unit, {214.0f, 180.0f, 120.0f}, {214.0f, 180.0f, 120.0f}, {150.0f, 118.0f, 70.0f}, {150.0f, 118.0f, 70.0f});
    Shapes::Box(board.X(0.5f) + shift - 6.0f * board.unit, rope - 6.0f * board.unit, 12.0f * board.unit, 46.0f * board.unit, {240.0f, 50.0f, 50.0f});
    for (int side = 0; side < 2; side++)
    {
        const float direction = side == 0 ? -1.0f : 1.0f;
        const float pull = 0.30f + 0.10f * sinf(aPulls[side] * 1.3f);
        const bool hasFallen = bFinished && nWinner == 1 - side;
        for (int i = 0; i < 2; i++)
        {
            const float x = board.X(0.5f) + direction * board.width * (0.20f + 0.12f * i) + shift;
            DrawPerson(x, board.Y(0.80f), board.height * 0.32f, aColors[side].Darker(i == 0 ? 1.0f : 0.75f), hasFallen ? -direction * 1.4f : direction * pull,
                side == 0 ? 0.2f : 2.94f, false);
        }
    }
    Shapes::Box(board.X(0.1f), board.Y(0.92f), board.width * 0.8f, 14.0f * board.unit, {0.0f, 0.0f, 0.0f, 0.4f});
    const float centre = board.X(0.5f);
    const float length = fRope * board.width * 0.4f;
    Shapes::Box(length < 0.0f ? centre + length : centre, board.Y(0.92f), fabsf(length), 14.0f * board.unit, aColors[length < 0.0f ? 0 : 1]);
}

static void DrawTugText(const SBoard& board)
{
    const int left = static_cast<int>((TUG_MS - std::min(GetTime(), TUG_MS)) / 1000);
    DrawFitted(BIG_FONT_TITLE, std::to_wstring(left), board.X(0.5f), board.Y(0.12f), {}, board.width * 0.3f, board.unit);
    if (nSide != NOBODY)
    {
        const float beat = 1.0f + 0.08f * sinf(GetTickCount() / 60.0f);
        DrawFitted(BIG_FONT_TITLE, L"\u00A1ESPACIO! \u00A1ESPACIO!", board.X(0.5f), board.Y(0.30f), {255.0f, 230.0f, 90.0f}, board.width * 0.8f, board.unit * 0.85f * beat);
    }
}

static void DrawBikesShapes(const SBoard& board)
{
    Shapes::Box(board.left, board.top, board.width, board.height, {8.0f, 10.0f, 24.0f}, {10.0f, 8.0f, 30.0f}, {6.0f, 6.0f, 16.0f}, {6.0f, 8.0f, 18.0f});
    const float cell = std::min(board.width / BIKES_WIDTH, board.height / BIKES_HEIGHT);
    const float left = board.left + (board.width - cell * BIKES_WIDTH) * 0.5f;
    const float top = board.top + (board.height - cell * BIKES_HEIGHT) * 0.5f;
    for (int x = 0; x <= BIKES_WIDTH; x += 6)
    {
        Shapes::Box(left + x * cell, top, 1.0f, BIKES_HEIGHT * cell, {70.0f, 90.0f, 160.0f, 0.30f});
    }
    for (int y = 0; y <= BIKES_HEIGHT; y += 6)
    {
        Shapes::Box(left, top + y * cell, BIKES_WIDTH * cell, 1.0f, {70.0f, 90.0f, 160.0f, 0.30f});
    }
    const float edge = 3.0f * board.unit;
    const SShapeColor border = {120.0f, 160.0f, 255.0f, 0.9f};
    Shapes::Box(left - edge, top - edge, BIKES_WIDTH * cell + edge * 2.0f, edge, border);
    Shapes::Box(left - edge, top + BIKES_HEIGHT * cell, BIKES_WIDTH * cell + edge * 2.0f, edge, border);
    Shapes::Box(left - edge, top, edge, BIKES_HEIGHT * cell, border);
    Shapes::Box(left + BIKES_WIDTH * cell, top, edge, BIKES_HEIGHT * cell, border);
    for (int side = 0; side < 2; side++)
    {
        const SBike& bike = aBikes[side];
        const std::vector<SGameCell>& aPath = bike.aPath;
        const bool isOff = bike.crashedAt >= 0;
        const SShapeColor color = aColors[side].WithAlpha(isOff ? 0.4f : 0.95f);
        // whole straight pieces, there are many cells
        for (size_t i = 0; i < aPath.size();)
        {
            size_t end = i;
            while (end + 1 < aPath.size() && (aPath[end + 1].x == aPath[i].x || aPath[end + 1].y == aPath[i].y))
            {
                end++;
            }
            const int minX = std::max(std::min(aPath[i].x, aPath[end].x), 0);
            const int maxX = std::min(std::max(aPath[i].x, aPath[end].x), BIKES_WIDTH - 1);
            const int minY = std::max(std::min(aPath[i].y, aPath[end].y), 0);
            const int maxY = std::min(std::max(aPath[i].y, aPath[end].y), BIKES_HEIGHT - 1);
            const float x = left + (minX + 0.22f) * cell;
            const float y = top + (minY + 0.22f) * cell;
            const float width = (maxX - minX + 0.56f) * cell;
            const float height = (maxY - minY + 0.56f) * cell;
            Shapes::Box(x - cell * 0.35f, y - cell * 0.35f, width + cell * 0.7f, height + cell * 0.7f, color.WithAlpha(color.alpha * 0.22f));
            Shapes::Box(x, y, width, height, color);
            i = std::max(end, i + 1);
        }
        if (!aPath.empty())
        {
            const float x = left + (std::clamp(aPath.back().x, 0, BIKES_WIDTH - 1) + 0.5f) * cell;
            const float y = top + (std::clamp(aPath.back().y, 0, BIKES_HEIGHT - 1) + 0.5f) * cell;
            const float size = isOff ? cell * (2.2f + 0.8f * sinf(GetTickCount() / 70.0f)) : cell * 1.25f;
            Shapes::Turned(x, y, size, size, isOff ? GetTickCount() / 150.0f : 0.0f, isOff ? SShapeColor{255.0f, 200.0f, 80.0f} : SShapeColor{});
        }
    }
}

static void DrawBikesText(const SBoard& board)
{
    const int32_t until = static_cast<int32_t>(nBikesStart - g_serverTime);
    if (until > 0)
    {
        CBigFont::Draw(BIG_FONT_TITLE, std::to_wstring(until / 1000 + 1), Text(board.X(0.5f), board.Y(0.42f), {}, 1.3f * board.unit));
        if (nSide != NOBODY)
        {
            DrawFitted(BIG_FONT_NORMAL, nSide == 0 ? L"Sos la roja" : L"Sos la azul", board.X(0.5f), board.Y(0.62f), aColors[nSide], board.width * 0.5f, board.unit);
        }
    }
}

static SShapeColor GetHorseColor(int horse)
{
    static const SShapeColor aHorses[HORSES] = {{236.0f, 226.0f, 206.0f}, {150.0f, 92.0f, 50.0f}, {255.0f, 206.0f, 70.0f}, {70.0f, 64.0f, 80.0f}, {225.0f, 110.0f, 90.0f}};
    return aHorses[horse];
}

static void DrawHorse(float x, float y, float size, const SShapeColor& color, const SShapeColor& rider, float gallop)
{
    const float bounce = fabsf(sinf(gallop)) * 0.06f * size;
    y -= bounce;
    for (int i = 0; i < 4; i++)
    {
        const float swing = sinf(gallop + (i % 2) * 1.6f + (i / 2) * 2.4f) * 0.65f;
        const float legX = x + ((i / 2 == 0 ? -0.30f : 0.28f) + 0.04f * (i % 2)) * size;
        Shapes::Turned(legX + sinf(-swing) * 0.16f * size, y + 0.30f * size, 0.07f * size, 0.36f * size, swing, color.Darker(i % 2 == 0 ? 0.6f : 0.75f));
    }
    Shapes::Turned(x, y, 0.80f * size, 0.32f * size, -0.03f, color);
    Shapes::Turned(x + 0.42f * size, y - 0.22f * size, 0.18f * size, 0.46f * size, 0.55f, color);
    Shapes::Turned(x + 0.60f * size, y - 0.40f * size, 0.32f * size, 0.15f * size, 0.25f, color);
    Shapes::Turned(x + 0.36f * size, y - 0.28f * size, 0.07f * size, 0.44f * size, 0.55f, color.Darker(0.5f));
    Shapes::Turned(x - 0.47f * size, y - 0.02f * size, 0.24f * size, 0.08f * size, -0.7f + 0.3f * sinf(gallop), color.Darker(0.5f));
    Shapes::Turned(x + 0.02f * size, y - 0.32f * size, 0.18f * size, 0.34f * size, 0.35f, rider);
    Shapes::Turned(x + 0.10f * size, y - 0.54f * size, 0.14f * size, 0.14f * size, 0.0f, {235.0f, 190.0f, 150.0f});
    Shapes::Turned(x + 0.10f * size, y - 0.61f * size, 0.20f * size, 0.07f * size, 0.1f, rider.Darker(0.7f));
}

static void DrawHorsesShapes(const SBoard& board)
{
    Shapes::Box(board.left, board.top, board.width, board.height, {92.0f, 158.0f, 78.0f}, {92.0f, 158.0f, 78.0f}, {60.0f, 116.0f, 54.0f}, {60.0f, 116.0f, 54.0f});
    const float seconds = GetRaceSeconds();
    const float laneTop = board.Y(0.16f);
    const float lane = board.height * 0.80f / HORSES;
    const float from = board.X(0.21f);  // the names are before them
    const float to = board.X(0.86f);
    for (int i = 0; i < HORSES; i++)
    {
        const SShapeColor dirt = i % 2 == 0 ? SShapeColor{186.0f, 140.0f, 92.0f} : SShapeColor{172.0f, 128.0f, 84.0f};
        Shapes::Box(board.left, laneTop + lane * i, board.width, lane - 3.0f * board.unit, dirt);
    }
    for (int i = 0; i < 20; i++)
    {
        const float height = lane * HORSES / 20.0f;
        for (int column = 0; column < 2; column++)
        {
            Shapes::Box(to + lane * 0.62f + column * height * 0.7f, laneTop + height * i, height * 0.7f, height, (i + column) % 2 == 0 ? SShapeColor{} : SShapeColor{25.0f, 25.0f, 25.0f});
        }
    }
    for (int i = 0; i < HORSES; i++)
    {
        const float place = GetHorsePlace(i, seconds);
        const float gallop = seconds > 0.0f && !bRaceOver ? seconds * (14.0f + i * 0.4f) + i : 0.4f * sinf(GetTickCount() / 500.0f + i);
        DrawHorse(from + (to - from) * place, laneTop + lane * (i + 0.52f), lane * 0.95f, GetHorseColor(i), FromHue(i / 5.0f, 0.75f), gallop);
        if (nMyHorse == i)
        {
            Shapes::Box(board.left, laneTop + lane * i, 8.0f * board.unit, lane - 3.0f * board.unit, FromHue(GetTickCount() / 1500.0f, 0.8f));
        }
    }
}

static void DrawHorsesText(const SBoard& board)
{
    const float laneTop = board.Y(0.16f);
    const float lane = board.height * 0.80f / HORSES;
    const bool isBetting = current.elapsed < BET_MS;
    if (isBetting)
    {
        const int left = static_cast<int>((BET_MS - current.elapsed) / 1000) + 1;
        const std::wstring text = nMyHorse == NOBODY ? L"Apost\u00E1 del 1 al 5 (el 10%, paga x" + std::to_wstring(HORSE_PAYS) + L")   " + std::to_wstring(left)
                                                     : L"Apostaste " + CWallet::GetText(nMyBet) + L" a " + aHorseNames[nMyHorse] + L"   " + std::to_wstring(left);
        DrawFitted(BIG_FONT_MEDIUM, text, board.X(0.5f), board.Y(0.08f), {255.0f, 236.0f, 140.0f}, board.width * 0.94f, board.unit);
    }
    else if (bRaceOver)
    {
        const bool hasWon = nMyHorse == GetFastestHorse();
        std::wstring text = L"Gan\u00F3 " + std::wstring(aHorseNames[GetFastestHorse()]);
        if (nMyHorse != NOBODY)
        {
            text += hasWon ? L":  +" + CWallet::GetText(nMyBet * HORSE_PAYS) : L":  perdiste " + CWallet::GetText(nMyBet);
        }
        DrawFitted(BIG_FONT_MEDIUM, text, board.X(0.5f), board.Y(0.08f), nMyHorse == NOBODY ? SShapeColor{} : (hasWon ? SShapeColor{120.0f, 255.0f, 140.0f} : SShapeColor{255.0f, 120.0f, 100.0f}),
            board.width * 0.94f, board.unit);
    }
    else
    {
        DrawFitted(BIG_FONT_MEDIUM, L"\u00A1Largaron!", board.X(0.5f), board.Y(0.08f), {}, board.width * 0.9f, board.unit);
    }
    for (int i = 0; i < HORSES; i++)
    {
        std::wstring text = L"{ffffff}" + std::to_wstring(i + 1) + L". " + aHorseNames[i];
        for (const auto& bet : aBets)
        {
            if (bet.second == i)
            {
                text += L"  {ffe28c}" + GetName(playerid_t(bet.first));
            }
        }
        CBigFont::DrawSegments(BIG_FONT_SMALL, text, board.X(0.02f), laneTop + lane * i + 14.0f * board.pixel, 0.95f);
    }
}

static const wchar_t* GetTitle()
{
    static const wchar_t* aTitles[] = {L"DUELO DEL OESTE", L"PENALES", L"CINCHADA", L"MOTOS DE LUZ", L"CARRERA DE CABALLOS"};
    return aTitles[nGame];
}

static const wchar_t* GetHelp()
{
    static const wchar_t* aHelp[] = {L"Cuando diga FUEGO apret\u00E1 ESPACIO o el clic. Si te apur\u00E1s, perd\u00E9s. Al mejor de 3",
        L"A: izquierda, W: al medio, D: derecha. Si el arquero elige lo mismo, ataja", L"Apret\u00E1 ESPACIO lo m\u00E1s r\u00E1pido que puedas",
        L"Dobl\u00E1 con las flechas o WASD. No choques contra nada. A 2 puntos", L""};
    return aHelp[nGame];
}

void CChaosGames::Draw()
{
    if (!bRunning || !CBigFont::IsReady())
    {
        return;
    }
    const float screenUnit = RsGlobal.maximumHeight / 1080.0f;
    const bool isForAll = nGame == GAME_HORSES;
    SBoard board;
    board.isMine = nSide != NOBODY || isForAll;
    // the ones who only watch still have to see where they go
    board.height = (isForAll ? 430.0f : (board.isMine ? 600.0f : 330.0f)) * screenUnit;
    board.width = board.height * (isForAll ? 2.1f : 1.62f);
    board.left = (RsGlobal.maximumWidth - board.width) * 0.5f;
    board.top = board.isMine && !isForAll ? (RsGlobal.maximumHeight - board.height) * 0.54f : 130.0f * screenUnit;
    board.unit = board.height / 600.0f / std::max(screenUnit, 0.01f);
    if (isForAll)
    {
        board.unit = 0.85f;
    }
    // Shapes are in pixels, the letters have their own scale
    SBoard shapes = board;
    shapes.unit = board.height / 600.0f;
    board.pixel = shapes.pixel = shapes.unit;

    const float edge = 7.0f * shapes.unit;
    const float bar = isForAll ? 0.0f : 70.0f * shapes.unit;
    if (nSide != NOBODY)
    {
        Shapes::Box(0.0f, 0.0f, static_cast<float>(RsGlobal.maximumWidth), static_cast<float>(RsGlobal.maximumHeight), {0.0f, 0.0f, 0.0f, 0.45f});
    }
    Shapes::Box(board.left - edge, board.top - edge - bar, board.width + edge * 2.0f, board.height + edge * 2.0f + bar, {12.0f, 14.0f, 26.0f, 0.95f});
    switch (nGame)
    {
        case GAME_DUEL:
            DrawDuelShapes(shapes);
            break;
        case GAME_PENALTIES:
            DrawPenaltiesShapes(shapes);
            break;
        case GAME_TUG:
            DrawTugShapes(shapes);
            break;
        case GAME_BIKES:
            DrawBikesShapes(shapes);
            break;
        default:
            DrawHorsesShapes(shapes);
            break;
    }
    const bool isIntro = !HasBegun() && !isForAll;
    if (isIntro || (bFinished && !isForAll))
    {
        Shapes::Box(board.left, board.Y(0.12f), board.width, board.height * 0.62f, {8.0f, 8.0f, 18.0f, 0.78f});
    }
    Shapes::Flush();
    if (!CBigFont::Begin())
    {
        return;
    }
    if (isForAll)
    {
        DrawHorsesText(board);
        CBigFont::End();
        return;
    }
    const float middle = board.X(0.5f);
    const float barY = board.top - edge - bar * 0.5f;
    if (nGame != GAME_TUG)
    {
        const std::wstring score = std::to_wstring(aScore[0]) + L"  -  " + std::to_wstring(aScore[1]);
        CBigFont::Draw(BIG_FONT_TITLE, score, Text(middle, barY, {}, 0.75f * board.unit));
    }
    DrawFitted(BIG_FONT_MEDIUM, GetPlayerName(0), board.X(0.2f), barY, aColors[0], board.width * 0.36f, board.unit);
    DrawFitted(BIG_FONT_MEDIUM, GetPlayerName(1), board.X(0.8f), barY, aColors[1], board.width * 0.36f, board.unit);
    if (isIntro)
    {
        const float left = (INTRO_MS - current.elapsed) / 1000.0f;
        DrawFitted(BIG_FONT_TITLE, GetTitle(), middle, board.Y(0.22f), FromHue(0.12f, 0.7f), board.width * 0.9f, board.unit);
        DrawFitted(BIG_FONT_MEDIUM, bComputer ? L"Si gan\u00E1s: +" + CWallet::GetText(COMPUTER_PRIZE) : L"El que gana se lleva un CUARTO de la plata del otro", middle, board.Y(0.36f),
            {255.0f, 220.0f, 110.0f}, board.width * 0.92f, board.unit);
        CBigFont::Draw(BIG_FONT_TITLE, std::to_wstring(static_cast<int>(left) + 1), Text(middle, board.Y(0.52f), {}, 1.2f * board.unit));
        if (nSide != NOBODY)
        {
            DrawFitted(BIG_FONT_NORMAL, GetHelp(), middle, board.Y(0.67f), {}, board.width * 0.94f, board.unit);
        }
    }
    else if (bFinished)
    {
        if (nWinner == NOBODY)
        {
            DrawFitted(BIG_FONT_TITLE, L"EMPATE", middle, board.Y(0.40f), {}, board.width * 0.9f, board.unit);
        }
        else
        {
            DrawFitted(BIG_FONT_TITLE, L"GAN\u00D3 " + GetPlayerName(nWinner), middle, board.Y(0.36f), aColors[nWinner], board.width * 0.9f, board.unit);
            if (nPrize > 0)
            {
                const bool isPlus = !(bComputer && nWinner == 1);
                DrawFitted(BIG_FONT_MEDIUM, (isPlus ? L"+" : L"") + CWallet::GetText(isPlus ? nPrize : -nPrize), middle, board.Y(0.55f),
                    isPlus ? SShapeColor{120.0f, 255.0f, 140.0f} : SShapeColor{255.0f, 110.0f, 90.0f}, board.width * 0.9f, board.unit);
            }
        }
    }
    else
    {
        switch (nGame)
        {
            case GAME_DUEL:
                DrawDuelText(board);
                break;
            case GAME_PENALTIES:
                DrawPenaltiesText(board);
                break;
            case GAME_TUG:
                DrawTugText(board);
                break;
            default:
                DrawBikesText(board);
                break;
        }
    }
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    {171, L"Duelo del oeste", 50000, CHAOS_GROUP_SCREEN, false, BeginGame, ProcessGame, EndGame, GAME_DUEL},
    {172, L"Penales por la plata", 80000, CHAOS_GROUP_SCREEN, false, BeginGame, ProcessGame, EndGame, GAME_PENALTIES},
    {173, L"Cinchada por la plata", 45000, CHAOS_GROUP_SCREEN, false, BeginGame, ProcessGame, EndGame, GAME_TUG},
    {174, L"Motos de luz", 120000, CHAOS_GROUP_SCREEN, false, BeginGame, ProcessGame, EndGame, GAME_BIKES},
    {175, L"Carrera de caballos", 34000, CHAOS_GROUP_SCREEN, false, BeginGame, ProcessGame, EndGame, GAME_HORSES},
};

const SChaosEffect* CChaosGames::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
