#pragma once

#include <string>

enum eBigFont
{
    BIG_FONT_SMALL,   // the details
    BIG_FONT_NORMAL,
    BIG_FONT_MEDIUM,  // the messages
    BIG_FONT_TITLE,   // what is announced
    BIG_FONT_COUNT
};

struct SBigText
{
    static constexpr int LAYER_BACK = 1;  // the outline and the shadow
    static constexpr int LAYER_FRONT = 2;

    float x = 0.0f;  // the centre
    float y = 0.0f;
    float scale = 1.0f;
    float angle = 0.0f;  // rad
    uint8_t red = 255;
    uint8_t green = 255;
    uint8_t blue = 255;
    float alpha = 1.0f;
    int layers = LAYER_BACK | LAYER_FRONT;
};

// Big letters with an outline, which can be moved, scaled and turned one by one.
//
// Each letter is painted by Windows when it is needed for the first time, and it is kept in a texture of the game. D3DX isn't
// used: in Wine some of the letters disappear when there is more than one size, and it is much slower.
//
// Everything has to be drawn between Begin() and End()
class CBigFont
{
public:
    static void Init();
    static bool IsReady();
    // paints the next one of the usual letters. Called in each frame, so there is no pause when they are needed
    static void Prepare();

    static float GetHeight(eBigFont font);
    static float GetAdvance(eBigFont font, wchar_t letter);
    static float GetWidth(eBigFont font, const std::wstring& text);

    static bool Begin();
    static void End();
    static void Draw(eBigFont font, const std::wstring& text, const SBigText& params);
    // with {rrggbb} inside, like in the chat
    static float GetSegmentsWidth(eBigFont font, const std::wstring& text);
    static void DrawSegments(eBigFont font, const std::wstring& text, float left, float centreY, float alpha = 1.0f);
};
