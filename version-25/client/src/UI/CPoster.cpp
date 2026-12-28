#include "stdafx.h"
#include "CPoster.h"
#include "CBigFont.h"
#include "CMenuIcons.h"
#include "CShapes.h"

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#include "../images/stb_image.h"
#include "../images/poster.h"

// the inside of the frame, in the pixels of the picture
static constexpr float FRAME_X = 220.0f;
static constexpr float FRAME_Y = 259.5f;
static constexpr float FRAME_WIDTH = 274.0f;
static constexpr float TALLEST_LETTER = 84.0f;
static constexpr size_t MAX_NAME = 40;

static RwRaster* pPaper = nullptr;
static RwRaster* pLetters = nullptr;
static int nMadeFor = 0;  // the height of the screen
static bool bFailed = false;

static RwRaster* Load(const unsigned char* pFile, size_t size, int wantedWidth, int wantedHeight, int newWidth, int newHeight, bool isMask)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pPixels = stbi_load_from_memory(pFile, static_cast<int>(size), &width, &height, &channels, 4);
    if (!pPixels)
    {
        return nullptr;
    }
    RwRaster* pRaster = nullptr;
    if (width == wantedWidth && height == wantedHeight)
    {
        std::vector<uint32_t> aPixels(static_cast<size_t>(width) * height);
        for (size_t i = 0; i < aPixels.size(); i++)
        {
            const stbi_uc* pPixel = pPixels + i * 4;
            // the letters are painted later, here is only where they are
            aPixels[i] = isMask ? static_cast<uint32_t>(pPixel[0]) << 24 | 0xFFFFFF
                                : static_cast<uint32_t>(pPixel[3]) << 24 | pPixel[0] << 16 | pPixel[1] << 8 | pPixel[2];
        }
        pRaster = CMenuIcons::CreateRaster(aPixels.data(), width, height, newWidth, newHeight);
    }
    stbi_image_free(pPixels);
    return pRaster;
}

static bool Prepare(float height)
{
    if (pPaper && pLetters && nMadeFor == RsGlobal.maximumHeight)
    {
        return true;
    }
    if (bFailed)
    {
        return false;
    }
    if (pPaper)
    {
        RwRasterDestroy(pPaper);
        pPaper = nullptr;
    }
    nMadeFor = RsGlobal.maximumHeight;
    // not smaller than it is drawn, the thin lines would disappear
    const float scale = std::clamp(height / POSTER_HEIGHT, 0.4f, 1.0f);
    pPaper = Load(aPosterPng, sizeof(aPosterPng), POSTER_WIDTH, POSTER_HEIGHT, static_cast<int>(POSTER_WIDTH * scale),
        static_cast<int>(POSTER_HEIGHT * scale), false);
    if (!pLetters)
    {
        pLetters = Load(aPosterLettersPng, sizeof(aPosterLettersPng), LETTERS_WIDTH, LETTERS_HEIGHT, LETTERS_WIDTH, LETTERS_HEIGHT, true);
    }
    bFailed = !pPaper || !pLetters;
    return !bFailed;
}

static const SPosterLetter* FindLetter(wchar_t letter)
{
    const auto it = std::find_if(
        std::begin(aPosterLetters), std::end(aPosterLetters), [letter](const SPosterLetter& known) { return known.letter == letter; });
    return it == std::end(aPosterLetters) ? nullptr : it;
}

// The rectangle is in the pixels of the picture, from the centre of the poster
static void AddQuad(std::vector<RwIm2DVertex>& aVertices, const CPoster::SParams& params, float left, float top, float width, float height,
    float u1, float v1, float u2, float v2, uint32_t color)
{
    const float scale = params.height / POSTER_HEIGHT;
    const float c = cosf(params.angle) * scale;
    const float s = sinf(params.angle) * scale;
    for (int i : {0, 1, 2, 0, 2, 3})
    {
        const bool isRight = i == 1 || i == 2;
        const bool isBottom = i >= 2;
        const float x = left + (isRight ? width : 0.0f);
        const float y = top + (isBottom ? height : 0.0f);
        RwIm2DVertex vertex{};
        vertex.x = params.x + x * c - y * s;
        vertex.y = params.y + x * s + y * c;
        vertex.z = CSprite2d::NearScreenZ;
        vertex.rhw = CSprite2d::RecipNearClip;
        vertex.emissiveColor = color;
        vertex.u = isRight ? u2 : u1;
        vertex.v = isBottom ? v2 : v1;
        aVertices.push_back(vertex);
    }
}

static void Render(RwRaster* pRaster, std::vector<RwIm2DVertex>& aVertices)
{
    if (!aVertices.empty())
    {
        Shapes::SetStates(pRaster);
        RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, aVertices.data(), static_cast<int>(aVertices.size()));
        Shapes::ResetStates();
    }
    aVertices.clear();
}

static void DrawName(const std::wstring& name, const CPoster::SParams& params)
{
    static std::vector<RwIm2DVertex> aVertices;
    float width = 0.0f;
    bool isKnown = !name.empty();
    for (wchar_t letter : name)
    {
        const SPosterLetter* pLetter = FindLetter(letter);
        isKnown = isKnown && (pLetter || letter == L' ');
        width += pLetter ? pLetter->advance : LETTERS_SPACE;
    }
    const float centreX = FRAME_X - POSTER_WIDTH * 0.5f;
    const float centreY = FRAME_Y - POSTER_HEIGHT * 0.5f;
    if (!isKnown)
    {
        // a letter which isn't painted, so with the usual ones
        if (CBigFont::Begin())
        {
            const float screen = params.height / POSTER_HEIGHT;
            const float usual = std::max(CBigFont::GetWidth(BIG_FONT_TITLE, name), 1.0f);
            SBigText text;
            text.x = params.x + centreX * screen;
            text.y = params.y + centreY * screen;
            text.scale = std::min(1.2f, FRAME_WIDTH * screen / usual) * params.nameScale;
            text.angle = params.angle;
            CBigFont::Draw(BIG_FONT_TITLE, name, text);
            CBigFont::End();
        }
        return;
    }
    const float scale = std::min(FRAME_WIDTH / std::max(width, 1.0f), TALLEST_LETTER / LETTERS_CAPITAL) * params.nameScale;
    const float base = centreY + LETTERS_CAPITAL * 0.5f * scale;
    const uint32_t color = params.isRed ? D3DCOLOR_ARGB(240, 150, 20, 12) : D3DCOLOR_ARGB(236, 52, 24, 12);
    float x = centreX - width * 0.5f * scale;
    for (wchar_t letter : name)
    {
        const SPosterLetter* pLetter = FindLetter(letter);
        if (pLetter)
        {
            const float u = static_cast<float>(pLetter->x) / LETTERS_WIDTH;
            const float v = static_cast<float>(pLetter->y) / LETTERS_HEIGHT;
            AddQuad(aVertices, params, x + pLetter->left * scale, base + pLetter->top * scale, pLetter->width * scale, pLetter->height * scale, u, v,
                u + static_cast<float>(pLetter->width) / LETTERS_WIDTH, v + static_cast<float>(pLetter->height) / LETTERS_HEIGHT, color);
        }
        x += (pLetter ? pLetter->advance : LETTERS_SPACE) * scale;
    }
    Render(pLetters, aVertices);
}

bool CPoster::Draw(const std::wstring& name, const SParams& params)
{
    if (!Prepare(params.height))
    {
        return false;
    }
    // its shadow on the wall
    SParams shadow = params;
    shadow.x += params.height * 0.014f;
    shadow.y += params.height * 0.018f;
    static std::vector<RwIm2DVertex> aVertices;
    AddQuad(aVertices, shadow, -POSTER_WIDTH * 0.5f, -POSTER_HEIGHT * 0.5f, POSTER_WIDTH, POSTER_HEIGHT, 0.0f, 0.0f, 1.0f, 1.0f,
        D3DCOLOR_ARGB(105, 0, 0, 0));
    AddQuad(aVertices, params, -POSTER_WIDTH * 0.5f, -POSTER_HEIGHT * 0.5f, POSTER_WIDTH, POSTER_HEIGHT, 0.0f, 0.0f, 1.0f, 1.0f,
        D3DCOLOR_ARGB(255, 255, 255, 255));
    Render(pPaper, aVertices);
    DrawName(name.substr(0, MAX_NAME), params);
    return true;
}
