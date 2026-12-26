#pragma once

#include <cstdint>
#include <string>
#include "network/packets/emotes.h"

// Kisses and greetings, see Packets::Emotes::PlayerInteraction
class CInteractionSync
{
public:
    static void Reset();
    static void Process();
    static void Draw();
    static void HandlePacket(const Packets::Emotes::PlayerInteraction& packet);

    // true - the key was for the question on the screen
    static bool WndProc(UINT message, WPARAM wParam, LPARAM lParam);

    static void Ask(int interaction);

private:
    struct SQuestion
    {
        bool active = false;
        playerid_t playerid{};
        int interaction = 0;
        uint32_t askedAt = 0;
    };

    struct SMeeting
    {
        bool active = false;
        int emote = 0;
        uint32_t startsAt = 0;  // server time
        uint32_t lastProcessedAt = 0;
        CVector2D position{};
        float heading = 0.0f;
    };

    static void Answer(bool accept);
    static void Meet(int interaction, bool hasAsked, uint32_t startsAt, float centerX, float centerY, float heading);
    static void ShowNotice(const std::wstring& text);

    static SQuestion ms_incoming;
    static SQuestion ms_outgoing;
    static SMeeting ms_meeting;

    static std::wstring ms_sNotice;
    static inline uint32_t ms_nNoticeAt = 0;
};
