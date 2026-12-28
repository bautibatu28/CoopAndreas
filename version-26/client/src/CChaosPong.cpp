#include "stdafx.h"
#include "CChaosPong.h"
#include "CChaosGames.h"
#include "CChaosHud.h"
#include "CChaosMode.h"
#include "CChaosTools.h"
#include "CModLog.h"
#include "CServerTime.h"
#include "CSound.h"
#include "UI/CBigFont.h"
#include "UI/CShapes.h"

using namespace ChaosTools;
using namespace ChaosShared;
using Shapes::FromHue;

// Everything is measured in the table: 0 - 1 from the left to the right and from the top to the bottom
static constexpr float PADDLE_X = 0.045f;  // from each end
static constexpr float PADDLE_HALF = 0.115f;
static constexpr float BALL_HALF = 0.022f;
static constexpr float BALL_HALF_X = 0.014f;
static constexpr float PADDLE_SPEED = 1.45f;  // per second
static constexpr float FIRST_SPEED = 0.62f;
static constexpr float TOP_SPEED = 1.9f;
static constexpr float FASTER = 1.075f;  // after each hit

static constexpr int WINNING_SCORE = 5;
static constexpr uint32_t DURATION_MS = 120000;
static constexpr uint32_t LAST_POINT_MS = 95000;  // after this whoever is winning wins
static constexpr uint32_t INTRO_MS = 4500;
static constexpr uint32_t SERVE_MS = 1100;
static constexpr uint32_t OUTRO_MS = 5500;
static constexpr uint32_t SEND_MS = 45;
static constexpr uint32_t LOST_MS = 9000;  // without any news from the other one
static constexpr int COMPUTER_PRIZE = 5000;
static constexpr int NOBODY = -1;

struct SBall
{
    int turn = 0;        // each hit and each serve is the next one
    uint32_t hitAt = 0;  // server time
    float x = 0.5f;
    float y = 0.5f;
    float speedX = 0.0f;
    float speedY = 0.0f;
};

static bool bPlaying = false;
static SChaosRun current;
static playerid_t aPlayers[2]{};
static bool bComputer = false;  // the second one
static int nSide = NOBODY;      // of this player
static SBall ball;
static int aScore[2]{};
static bool bFinished = false;
static uint32_t nFinishedAt = 0;  // GetTickCount
static int nPrize = 0;
static bool bPaid = false;
static float aPaddles[2] = {0.5f, 0.5f};
static float fOtherGoal[2] = {0.5f, 0.5f};
static uint32_t nHeardAt = 0;
static uint32_t nSentAt = 0;
static uint32_t nLastFrame = 0;
static uint32_t nOverAt = 0;  // the start of the one which is over, nobody pays twice
static float fInput = 0.0f;  // -1 - up, 1 - down
static float fComputerMistake = 0.0f;

static int GetWinner()
{ return aScore[0] == aScore[1] ? NOBODY : (aScore[0] > aScore[1] ? 0 : 1); }

static std::wstring GetPlayerName(int side)
{ return side == 1 && bComputer ? L"La compu" : GetName(aPlayers[side]); }

static float GetSeconds(uint32_t since)
{ return static_cast<int32_t>(g_serverTime - since) / 1000.0f; }

// it bounces between the top and the bottom
static float Fold(float y)
{
    static constexpr float TOP = BALL_HALF;
    static constexpr float SPAN = 1.0f - 2.0f * BALL_HALF;
    float place = fmodf(y - TOP, 2.0f * SPAN);
    if (place < 0.0f)
    {
        place += 2.0f * SPAN;
    }
    return TOP + (place > SPAN ? 2.0f * SPAN - place : place);
}

static float GetBallY(float time)
{ return Fold(ball.y + ball.speedY * time); }

static float GetPlane(int side)
{
    const float distance = PADDLE_X + BALL_HALF_X + 0.008f;
    return side == 0 ? distance : 1.0f - distance;
}

static float Random(uint32_t salt, float from, float to)
{ return Roll(current, 1000 + ball.turn * 8 + salt, from, to); }

// to the one who has lost the point
static void Serve(int loser, uint32_t at)
{
    ball.turn++;
    ball.hitAt = at;
    ball.x = 0.5f;
    ball.y = Random(1, 0.3f, 0.7f);
    ball.speedX = FIRST_SPEED * (loser == 0 ? -1.0f : 1.0f);
    ball.speedY = Random(2, 0.25f, 0.6f) * (Roll(current, 2000 + ball.turn) % 2 == 0 ? 1.0f : -1.0f);
}

static void Send()
{
    nSentAt = GetTickCount();
    Packets::Chaos::ChaosPong packet{};
    packet.startedAt = current.startedAt;
    packet.side = nSide;
    packet.paddle = aPaddles[nSide];
    packet.turn = std::min(ball.turn, MAX_PONG_TURN);
    packet.hitAt = ball.hitAt;
    packet.x = ball.x;
    packet.y = ball.y;
    packet.speedX = ball.speedX;
    packet.speedY = ball.speedY;
    packet.score[0] = aScore[0];
    packet.score[1] = aScore[1];
    packet.finished = bFinished;
    packet.prize = bPaid && nSide == 1 - GetWinner() ? nPrize : 0;
    GetPacketFactory().Send(packet);
}

static void Finish()
{
    if (bFinished)
    {
        return;
    }
    bFinished = true;
    nOverAt = current.startedAt;
    nFinishedAt = GetTickCount();
    const int winner = GetWinner();
    CModLog::Write("Ping pong: %d a %d", aScore[0], aScore[1]);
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

    int& money = CWorld::Players[0].m_nMoney;
    if (bComputer)
    {
        nPrize = winner == 0 ? COMPUTER_PRIZE : std::max(money, 0) / 10;
        money += winner == 0 ? nPrize : -nPrize;
        bPaid = true;
    }
    else if (nSide != NOBODY && nSide != winner)
    {
        nPrize = std::clamp(money / 2, 0, MAX_PONG_PRIZE);
        money -= nPrize;
        bPaid = true;
    }
}

static void Score(int side, uint32_t at)
{
    aScore[side] = std::min(aScore[side] + 1, MAX_PONG_SCORE);
    CSound::Play(side == nSide || nSide == NOBODY ? SOUND_RIGHT : SOUND_WRONG, 0.8f);
    const bool isLate = current.elapsed > LAST_POINT_MS && aScore[0] != aScore[1];
    if (aScore[side] >= WINNING_SCORE || isLate)
    {
        ball.turn++;
        ball.hitAt = at;
        ball.x = 0.5f;
        ball.y = 0.5f;
        ball.speedX = ball.speedY = 0.0f;
        Finish();
        return;
    }
    Serve(1 - side, at + SERVE_MS);
}

// Only the one to whom the ball flies decides it
static void JudgeBall(int side)
{
    const bool isComing = side == 0 ? ball.speedX < 0.0f : ball.speedX > 0.0f;
    if (!isComing || bFinished)
    {
        return;
    }
    const float needed = (GetPlane(side) - ball.x) / ball.speedX;  // s
    if (GetSeconds(ball.hitAt) < needed)
    {
        return;
    }
    const uint32_t at = ball.hitAt + static_cast<uint32_t>(std::max(needed, 0.0f) * 1000.0f);
    const float y = GetBallY(needed);
    const float offset = (y - aPaddles[side]) / (PADDLE_HALF + BALL_HALF);
    if (fabsf(offset) > 1.0f)
    {
        Score(1 - side, at);
        return;
    }
    // the closer to the edge of the paddle, the steeper it flies away
    const float speed = std::min(fabsf(ball.speedX) * FASTER, TOP_SPEED);
    ball.turn++;
    ball.hitAt = at;
    ball.x = GetPlane(side);
    ball.y = y;
    ball.speedX = side == 0 ? speed : -speed;
    ball.speedY = offset * speed * 1.05f + Random(3, -0.12f, 0.12f);
    CSound::Play(SOUND_PADDLE, 0.8f, 1.0f + 0.25f * speed);
}

static void MoveComputer(float step)
{
    // it isn't very good, and it gets worse when the ball is fast
    const bool isComing = ball.speedX > 0.0f;
    float goal = 0.5f;
    if (isComing)
    {
        static int nTurn = -1;
        if (nTurn != ball.turn)
        {
            nTurn = ball.turn;
            fComputerMistake = GetRandom(-0.17f, 0.17f) * (0.7f + fabsf(ball.speedX) * 0.5f);
        }
        goal = GetBallY((GetPlane(1) - ball.x) / ball.speedX) + fComputerMistake;
    }
    const float reach = 0.75f * step;
    aPaddles[1] = std::clamp(aPaddles[1] + std::clamp(goal - aPaddles[1], -reach, reach), PADDLE_HALF, 1.0f - PADDLE_HALF);
}

void CChaosPong::HandlePacket(const Packets::Chaos::ChaosPong& packet)
{
    if (!bPlaying || packet.startedAt != current.startedAt || packet.side == nSide || !(packet.senderPlayerid.value == aPlayers[packet.side]))
    {
        return;
    }
    nHeardAt = GetTickCount();
    fOtherGoal[packet.side] = std::clamp(packet.paddle, PADDLE_HALF, 1.0f - PADDLE_HALF);
    if (packet.turn > ball.turn)
    {
        const bool isPoint = packet.score[0] != aScore[0] || packet.score[1] != aScore[1];
        ball.turn = packet.turn;
        ball.hitAt = packet.hitAt;
        ball.x = packet.x;
        ball.y = packet.y;
        ball.speedX = packet.speedX;
        ball.speedY = packet.speedY;
        if (isPoint)
        {
            const int side = packet.score[0] != aScore[0] ? 0 : 1;
            CSound::Play(side == nSide || nSide == NOBODY ? SOUND_RIGHT : SOUND_WRONG, 0.8f);
        }
        else
        {
            CSound::Play(SOUND_PADDLE, nSide == NOBODY ? 0.5f : 0.8f, 1.0f + 0.25f * fabsf(ball.speedX));
        }
        aScore[0] = packet.score[0];
        aScore[1] = packet.score[1];
    }
    if (packet.finished)
    {
        Finish();
    }
    // he has paid
    if (packet.finished && bFinished && packet.prize > 0 && packet.side == 1 - GetWinner() && nPrize == 0)
    {
        nPrize = packet.prize;
        if (nSide == GetWinner() && !bPaid)
        {
            bPaid = true;
            CWorld::Players[0].m_nMoney += nPrize;
            CSound::Play(SOUND_COIN);
        }
    }
}

static void BeginPong(SChaosRun& run)
{
    current = run;
    bPlaying = run.elapsed < DURATION_MS / 2 && run.startedAt != nOverAt;
    const std::vector<playerid_t> aIds = GetEverybody();
    bComputer = aIds.size() < 2;
    const size_t first = Roll(run, 5) % aIds.size();
    aPlayers[0] = aIds[first];
    aPlayers[1] = bComputer ? playerid_t() : aIds[(first + 1 + Roll(run, 6) % (aIds.size() - 1)) % aIds.size()];
    nSide = IsMe(aPlayers[0]) ? 0 : (!bComputer && IsMe(aPlayers[1]) ? 1 : NOBODY);
    ball = SBall();
    aScore[0] = aScore[1] = 0;
    bFinished = bPaid = false;
    nPrize = 0;
    aPaddles[0] = aPaddles[1] = fOtherGoal[0] = fOtherGoal[1] = 0.5f;
    nHeardAt = GetTickCount();
    nSentAt = 0;
    nLastFrame = GetTickCount();
    fInput = 0.0f;
    // both begin with the same ball
    Serve(static_cast<int>(Roll(run, 7) % 2), run.startedAt + INTRO_MS);
}

static void ProcessPong(SChaosRun& run)
{
    if (!bPlaying)
    {
        return;
    }
    current.elapsed = run.elapsed;
    const float step = std::min<uint32_t>(GetTickCount() - nLastFrame, 100) / 1000.0f;
    nLastFrame = GetTickCount();

    if (nSide != NOBODY)
    {
        SetInvincible(true);
        aPaddles[nSide] = std::clamp(aPaddles[nSide] + fInput * PADDLE_SPEED * step, PADDLE_HALF, 1.0f - PADDLE_HALF);
        JudgeBall(nSide);
        if (bComputer)
        {
            MoveComputer(step);
            JudgeBall(1);
        }
        else if (GetTickCount() - nSentAt >= SEND_MS)
        {
            Send();
        }
    }
    for (int side = 0; side < 2; side++)
    {
        if (side != nSide && !(side == 1 && bComputer))
        {
            aPaddles[side] += (fOtherGoal[side] - aPaddles[side]) * (1.0f - expf(-step * 22.0f));
        }
    }

    // nobody pays if the other one has left
    const bool isAlone = !bComputer && ((nSide != 0 && !CNetworkPlayerManager::GetPlayer(aPlayers[0])) ||
                                           (nSide != 1 && !CNetworkPlayerManager::GetPlayer(aPlayers[1])));
    const bool isSilent = !bComputer && !bFinished && run.elapsed > INTRO_MS && GetTickCount() - nHeardAt > LOST_MS;
    if ((bFinished && GetTickCount() - nFinishedAt > OUTRO_MS) || isAlone || isSilent)
    {
        CChaosMode::FinishEarly(run.id, run.startedAt);
    }
}

static void EndPong(SChaosRun&)
{
    if (bPlaying && nSide != NOBODY)
    {
        SetInvincible(false);
    }
    bPlaying = false;
    nSide = NOBODY;
}

bool CChaosPong::IsPlaying()
{ return bPlaying && nSide != NOBODY; }

bool CChaosPong::HoldControls(CPad* pPad)
{
    if (!bPlaying || nSide == NOBODY || FrontEndMenuManager.m_bMenuActive || CCutsceneMgr::ms_running)
    {
        return false;
    }
    if (bFinished)
    {
        return false;
    }
    CControllerState& state = pPad->NewState;
    CPlayerPed* pPed = GetPlayer();
    const bool isDriving = pPed && GetDrivenVehicle(pPed);
    float input = abs(state.LeftStickY) > 25 ? state.LeftStickY / 128.0f : 0.0f;
    if (isDriving && input == 0.0f)
    {
        input = state.ButtonCross != 0 ? -1.0f : (state.ButtonSquare != 0 ? 1.0f : 0.0f);
    }
    fInput = std::clamp(input, -1.0f, 1.0f);

    const short start = state.Start;
    state = CControllerState{};
    state.Start = start;
    if (isDriving)
    {
        state.RightShoulder1 = 255;  // the handbrake
    }
    return true;
}

// Drawing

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

void CChaosPong::Draw()
{
    static const SShapeColor aColors[2] = {{255.0f, 95.0f, 80.0f}, {80.0f, 170.0f, 255.0f}};
    if (!bPlaying || !CBigFont::IsReady())
    {
        return;
    }
    const float unit = RsGlobal.maximumHeight / 1080.0f;
    const bool isMine = nSide != NOBODY;
    // the ones who only watch still have to see where they go
    const float height = (isMine ? 600.0f : 330.0f) * unit;
    const float width = height * 1.62f;
    const float left = (RsGlobal.maximumWidth - width) * 0.5f;
    const float top = isMine ? (RsGlobal.maximumHeight - height) * 0.54f : 120.0f * unit;
    const float size = height / (600.0f * unit);  // of everything that is on it
    const float edge = 7.0f * unit * size;
    const float middle = left + width * 0.5f;
    const float bar = 70.0f * unit * size;

    if (isMine)
    {
        Shapes::Box(0.0f, 0.0f, static_cast<float>(RsGlobal.maximumWidth), static_cast<float>(RsGlobal.maximumHeight), {0.0f, 0.0f, 0.0f, 0.45f});
    }
    Shapes::Box(left - edge, top - edge - bar, width + edge * 2.0f, height + edge * 2.0f + bar, {12.0f, 14.0f, 26.0f, 0.95f});
    Shapes::Box(left, top, width, height, {16.0f, 74.0f, 66.0f, 0.96f}, {18.0f, 60.0f, 92.0f, 0.96f}, {14.0f, 46.0f, 76.0f, 0.96f}, {12.0f, 58.0f, 52.0f, 0.96f});
    const SShapeColor line = {255.0f, 255.0f, 255.0f, 0.75f};
    Shapes::Box(left, top, width, edge * 0.6f, line);
    Shapes::Box(left, top + height - edge * 0.6f, width, edge * 0.6f, line);
    for (int i = 0; i < 15; i++)
    {
        Shapes::Box(middle - edge * 0.3f, top + height * (i + 0.2f) / 15.0f, edge * 0.6f, height * 0.6f / 15.0f, line.WithAlpha(0.45f));
    }

    const float paddleWidth = 0.016f * width;
    for (int side = 0; side < 2; side++)
    {
        const float x = left + (side == 0 ? PADDLE_X : 1.0f - PADDLE_X) * width - paddleWidth * 0.5f;
        const float y = top + (aPaddles[side] - PADDLE_HALF) * height;
        Shapes::Box(x + 3.0f * unit, y + 4.0f * unit, paddleWidth, PADDLE_HALF * 2.0f * height, {0.0f, 0.0f, 0.0f, 0.4f});
        Shapes::Box(x, y, paddleWidth, PADDLE_HALF * 2.0f * height, aColors[side], aColors[side], aColors[side].Darker(0.65f), aColors[side].Darker(0.65f));
    }

    if (!bFinished)
    {
        // it waits at the paddle of the other one until he says what has happened
        const float time = std::max(GetSeconds(ball.hitAt), 0.0f);
        const float x = std::clamp(ball.x + ball.speedX * time, GetPlane(0), GetPlane(1));
        const float needed = fabsf(ball.speedX) > 0.01f ? (GetPlane(ball.speedX < 0.0f ? 0 : 1) - ball.x) / ball.speedX : 0.0f;
        const float y = GetBallY(std::min(time, std::max(needed, 0.0f)));
        const float ballHeight = BALL_HALF * 2.0f * height;
        for (int i = 6; i > 0; i--)
        {
            const float before = std::min(time, std::max(needed, 0.0f)) - i * 0.018f;
            if (before > 0.0f)
            {
                const float part = 1.0f - i / 7.0f;
                Shapes::Turned(left + (ball.x + ball.speedX * before) * width, top + GetBallY(before) * height, ballHeight * (0.4f + 0.5f * part),
                    ballHeight * (0.4f + 0.5f * part), before * 9.0f, {255.0f, 220.0f, 90.0f, 0.38f * part});
            }
        }
        const bool isWaiting = GetSeconds(ball.hitAt) < 0.0f;
        const float pulse = isWaiting ? 1.0f + 0.25f * sinf(GetTickCount() / 90.0f) : 1.0f;
        Shapes::Turned(left + x * width, top + y * height, ballHeight * pulse, ballHeight * pulse, time * 9.0f, {255.0f, 246.0f, 200.0f});
    }
    Shapes::Flush();

    if (!CBigFont::Begin())
    {
        return;
    }
    const float barY = top - edge - bar * 0.5f;
    const std::wstring score = std::to_wstring(aScore[0]) + L"  -  " + std::to_wstring(aScore[1]);
    CBigFont::Draw(BIG_FONT_TITLE, score, Text(middle, barY, {255.0f, 255.0f, 255.0f}, 0.75f * size));
    DrawFitted(BIG_FONT_MEDIUM, GetPlayerName(0), left + width * 0.2f, barY, aColors[0], width * 0.36f, size);
    DrawFitted(BIG_FONT_MEDIUM, GetPlayerName(1), left + width * 0.8f, barY, aColors[1], width * 0.36f, size);

    const float untilStart = -GetSeconds(current.startedAt + INTRO_MS);
    if (bFinished)
    {
        const int winner = GetWinner();
        if (winner == NOBODY)
        {
            DrawFitted(BIG_FONT_TITLE, L"EMPATE", middle, top + height * 0.42f, {}, width * 0.9f, size);
        }
        else
        {
            DrawFitted(BIG_FONT_TITLE, L"GAN\u00D3 " + GetPlayerName(winner), middle, top + height * 0.4f, aColors[winner], width * 0.9f, size);
            if (nPrize > 0)
            {
                const bool isPlusForAll = !(bComputer && winner == 1);
                DrawFitted(BIG_FONT_MEDIUM, (isPlusForAll ? L"+$" : L"-$") + std::to_wstring(nPrize), middle, top + height * 0.6f,
                    isPlusForAll ? SShapeColor{120.0f, 255.0f, 140.0f} : SShapeColor{255.0f, 110.0f, 90.0f}, width * 0.9f, size);
            }
        }
    }
    else if (untilStart > 0.0f)
    {
        const std::wstring prize = bComputer ? L"Si gan\u00E1s: +$5000" : L"El que gana se lleva la MITAD de la plata del otro";
        DrawFitted(BIG_FONT_MEDIUM, prize, middle, top + height * 0.24f, {255.0f, 220.0f, 110.0f}, width * 0.92f, size);
        const float second = untilStart - floorf(untilStart);
        CBigFont::Draw(BIG_FONT_TITLE, std::to_wstring(static_cast<int>(untilStart) + 1), Text(middle, top + height * 0.46f, {255.0f, 255.0f, 255.0f}, (1.1f + 0.5f * second) * size));
        if (isMine)
        {
            DrawFitted(BIG_FONT_NORMAL, L"W y S (o las flechas) para subir y bajar. A 5 puntos", middle, top + height * 0.78f, {}, width * 0.92f, size);
        }
    }
    CBigFont::End();
}

static const SChaosEffect aEffects[] = {
    {158, L"Ping pong por la plata", DURATION_MS, CHAOS_GROUP_SCREEN, false, BeginPong, ProcessPong, EndPong},
};

const SChaosEffect* CChaosPong::GetAll(int& count)
{
    count = static_cast<int>(std::size(aEffects));
    return aEffects;
}
