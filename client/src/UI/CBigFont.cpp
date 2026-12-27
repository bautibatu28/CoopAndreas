#include "stdafx.h"
#include "CBigFont.h"
#include "CDXFont.h"
#include "CShapes.h"
#include <map>

#pragma comment(lib, "gdi32")

static constexpr int PAGE_SIZE_PIXELS = 1024;
static constexpr int MAX_PAGES = 4;
static constexpr int DETAIL = 3;  // they are painted so many times bigger, and then made smaller
static constexpr int MAX_BATCH = 120;
static constexpr float MAX_PAINTED_HEIGHT = 110.0f;  // the bigger ones are stretched, otherwise they would take too much memory

struct SGlyph
{
    int page = -1;  // -1 - there is nothing to draw
    int x = 0;      // of the letter. The outline is next to it, in a box of the same size
    int y = 0;
    int width = 0;
    int height = 0;
    float offset = 0.0f;  // from the pen to the box
    float advance = 0.0f;
    uint32_t number = 0;  // on its page
};

struct SPage
{
    std::vector<uint8_t> aAlpha;
    RwRaster* pRaster = nullptr;
    int x = 0;
    int y = 0;
    int rowHeight = 0;
    int dirtyFrom = PAGE_SIZE_PIXELS;
    int dirtyTo = 0;
    uint32_t count = 0;
    uint32_t uploadedCount = 0;
    bool isNeeded = false;  // a letter which isn't uploaded yet is going to be drawn
};

static HDC hContext = nullptr;
static HFONT ahFonts[BIG_FONT_COUNT]{};
static float aHeights[BIG_FONT_COUNT]{};
static float aPainted[BIG_FONT_COUNT]{};  // the height in the texture
static int nScreenHeight = 0;
static std::map<wchar_t, SGlyph> aGlyphs[BIG_FONT_COUNT];
static std::vector<SPage> aPages;
static bool bFull = false;  // no more letters fit, everything is done again in the next frame
static bool bWasFull = false;  // so only the needed ones are painted
static bool bFailed = false;
static bool bDrawing = false;

static RwIm2DVertex aBatch[MAX_BATCH];
static int nBatch = 0;
static int nBatchPage = -1;

// Painting

static void DestroyPages()
{
    for (SPage& page : aPages)
    {
        if (page.pRaster)
        {
            RwRasterDestroy(page.pRaster);
        }
    }
    aPages.clear();
    for (auto& aFontGlyphs : aGlyphs)
    {
        aFontGlyphs.clear();
    }
    bFull = false;
}

static void DestroyFonts()
{
    for (HFONT& hFont : ahFonts)
    {
        if (hFont)
        {
            DeleteObject(hFont);
            hFont = nullptr;
        }
    }
    if (hContext)
    {
        DeleteDC(hContext);
        hContext = nullptr;
    }
    nScreenHeight = 0;
}

static HFONT CreateBigFont(float height, int weight, const wchar_t* face)
{
    return CreateFontW(static_cast<int>(height) * DETAIL, 0, 0, 0, weight, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, VARIABLE_PITCH | FF_SWISS, face);
}

static bool CreateFonts()
{
    // a part of the height of the screen, and what can still be read on a small one
    static constexpr float aSizes[BIG_FONT_COUNT] = {0.026f, 0.035f, 0.050f, 0.100f};
    static constexpr float aMinSizes[BIG_FONT_COUNT] = {17.0f, 23.0f, 32.0f, 56.0f};

    DestroyPages();
    DestroyFonts();
    hContext = CreateCompatibleDC(nullptr);
    if (!hContext)
    {
        return false;
    }
    for (int i = 0; i < BIG_FONT_COUNT; i++)
    {
        aHeights[i] = floorf(std::max(aSizes[i] * RsGlobal.maximumHeight, aMinSizes[i]));
        aPainted[i] = std::min(aHeights[i], MAX_PAINTED_HEIGHT);
        // it has been in Windows since ever, but not in Wine
        ahFonts[i] = CreateBigFont(aPainted[i], FW_NORMAL, L"Impact");
        if (ahFonts[i])
        {
            wchar_t face[LF_FACESIZE]{};
            HGDIOBJ hOld = SelectObject(hContext, ahFonts[i]);
            GetTextFaceW(hContext, LF_FACESIZE, face);
            SelectObject(hContext, hOld);
            if (_wcsicmp(face, L"Impact") != 0)
            {
                DeleteObject(ahFonts[i]);
                ahFonts[i] = CreateBigFont(aPainted[i], FW_HEAVY, L"Arial");
            }
        }
        if (!ahFonts[i])
        {
            return false;
        }
    }
    nScreenHeight = RsGlobal.maximumHeight;
    return true;
}

static bool FindPlace(int width, int height, SGlyph& glyph)
{
    for (size_t i = 0; i <= aPages.size(); i++)
    {
        if (i == aPages.size())
        {
            if (aPages.size() >= MAX_PAGES)
            {
                return false;
            }
            aPages.emplace_back();
            aPages.back().aAlpha.resize(PAGE_SIZE_PIXELS * PAGE_SIZE_PIXELS);
        }
        SPage& page = aPages[i];
        if (page.x + width > PAGE_SIZE_PIXELS)
        {
            page.x = 0;
            page.y += page.rowHeight;
            page.rowHeight = 0;
        }
        if (width > PAGE_SIZE_PIXELS || page.y + height > PAGE_SIZE_PIXELS)
        {
            continue;
        }
        glyph.page = static_cast<int>(i);
        glyph.x = page.x;
        glyph.y = page.y;
        page.x += width;
        page.rowHeight = std::max(page.rowHeight, height);
        page.dirtyFrom = std::min(page.dirtyFrom, glyph.y);
        page.dirtyTo = std::max(page.dirtyTo, glyph.y + height);
        glyph.number = ++page.count;
        return true;
    }
    return false;
}

static SGlyph Paint(eBigFont font, wchar_t letter)
{
    const float thickness = std::max(aPainted[font] * 0.046f, 1.4f);
    const int padding = static_cast<int>(ceilf(thickness)) + 2;

    SGlyph glyph;
    HGDIOBJ hOldFont = SelectObject(hContext, ahFonts[font]);
    SIZE size{};
    GetTextExtentPoint32W(hContext, &letter, 1, &size);
    ABC abc{};
    if (!GetCharABCWidthsW(hContext, letter, letter, &abc))
    {
        abc = ABC();
    }
    glyph.advance = static_cast<float>(size.cx) / DETAIL;
    const int before = std::max(-abc.abcA, 0);
    const int after = std::max(-abc.abcC, 0);
    glyph.width = (size.cx + before + after + DETAIL - 1) / DETAIL + padding * 2;
    glyph.height = static_cast<int>(aPainted[font]) + padding * 2;
    glyph.offset = -static_cast<float>(padding) - static_cast<float>(before) / DETAIL;

    if (letter == L' ' || !FindPlace(glyph.width * 2, glyph.height, glyph))
    {
        bFull = bFull || letter != L' ';
        SelectObject(hContext, hOldFont);
        return glyph;
    }

    const int bigWidth = glyph.width * DETAIL;
    const int bigHeight = glyph.height * DETAIL;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = bigWidth;
    info.bmiHeader.biHeight = -bigHeight;  // the first row is the top one
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pBits = nullptr;
    HBITMAP hBitmap = CreateDIBSection(hContext, &info, DIB_RGB_COLORS, &pBits, nullptr, 0);
    if (!hBitmap || !pBits)
    {
        SelectObject(hContext, hOldFont);
        glyph.page = -1;
        return glyph;
    }
    HGDIOBJ hOldBitmap = SelectObject(hContext, hBitmap);
    memset(pBits, 0, static_cast<size_t>(bigWidth) * bigHeight * 4);
    SetTextColor(hContext, RGB(255, 255, 255));
    SetBkMode(hContext, TRANSPARENT);
    SetTextAlign(hContext, TA_LEFT | TA_TOP);
    TextOutW(hContext, padding * DETAIL + before, padding * DETAIL, &letter, 1);
    GdiFlush();

    SPage& page = aPages[glyph.page];
    auto getPixel = [&](int x, int y) -> uint8_t&
    { return page.aAlpha[static_cast<size_t>(glyph.y + y) * PAGE_SIZE_PIXELS + glyph.x + x]; };

    const uint32_t* pPixels = static_cast<const uint32_t*>(pBits);
    for (int y = 0; y < glyph.height; y++)
    {
        for (int x = 0; x < glyph.width; x++)
        {
            int sum = 0;
            for (int i = 0; i < DETAIL * DETAIL; i++)
            {
                sum += (pPixels[(y * DETAIL + i / DETAIL) * bigWidth + x * DETAIL + i % DETAIL] >> 8) & 0xFF;
            }
            getPixel(x, y) = static_cast<uint8_t>(sum / (DETAIL * DETAIL));
        }
    }
    SelectObject(hContext, hOldBitmap);
    SelectObject(hContext, hOldFont);
    DeleteObject(hBitmap);

    // the outline: the letter, but wider in all the directions
    const int reach = static_cast<int>(ceilf(thickness));
    for (int y = 0; y < glyph.height; y++)
    {
        for (int x = 0; x < glyph.width; x++)
        {
            float best = 0.0f;
            for (int dy = -reach; dy <= reach; dy++)
            {
                for (int dx = -reach; dx <= reach; dx++)
                {
                    if (x + dx < 0 || x + dx >= glyph.width || y + dy < 0 || y + dy >= glyph.height)
                    {
                        continue;
                    }
                    const uint8_t value = getPixel(x + dx, y + dy);
                    if (value > best)
                    {
                        const float distance = sqrtf(static_cast<float>(dx * dx + dy * dy));
                        best = std::max(best, value * std::clamp(thickness + 0.5f - distance, 0.0f, 1.0f));
                    }
                }
            }
            getPixel(glyph.width + x, y) = static_cast<uint8_t>(best);
        }
    }
    return glyph;
}

static const SGlyph& GetGlyph(eBigFont font, wchar_t letter)
{
    auto it = aGlyphs[font].find(letter);
    if (it == aGlyphs[font].end())
    {
        it = aGlyphs[font].emplace(letter, Paint(font, letter)).first;
    }
    return it->second;
}

// Drawing

static bool Upload(SPage& page)
{
    if (!page.pRaster)
    {
        page.pRaster = RwRasterCreate(PAGE_SIZE_PIXELS, PAGE_SIZE_PIXELS, 32, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
        page.dirtyFrom = 0;
        page.dirtyTo = PAGE_SIZE_PIXELS;
    }
    if (page.dirtyFrom >= page.dirtyTo)
    {
        return page.pRaster != nullptr;
    }
    // the rows which aren't written have to stay as they are
    RwUInt8* pData = page.pRaster ? RwRasterLock(page.pRaster, 0, rwRASTERLOCKREADWRITE) : nullptr;
    if (!pData)
    {
        bFailed = true;
        return false;
    }
    for (int y = page.dirtyFrom; y < page.dirtyTo; y++)
    {
        uint32_t* pRow = reinterpret_cast<uint32_t*>(pData + static_cast<size_t>(y) * page.pRaster->stride);
        const uint8_t* pAlpha = &page.aAlpha[static_cast<size_t>(y) * PAGE_SIZE_PIXELS];
        for (int x = 0; x < PAGE_SIZE_PIXELS; x++)
        {
            pRow[x] = static_cast<uint32_t>(pAlpha[x]) << 24 | 0xFFFFFF;
        }
    }
    RwRasterUnlock(page.pRaster);
    page.dirtyFrom = PAGE_SIZE_PIXELS;
    page.dirtyTo = 0;
    page.uploadedCount = page.count;
    page.isNeeded = false;
    return true;
}

static void Flush()
{
    if (nBatch == 0)
    {
        return;
    }
    if (!aPages[nBatchPage].isNeeded || Upload(aPages[nBatchPage]))
    {
        Shapes::SetStates(aPages[nBatchPage].pRaster);
        RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, aBatch, nBatch);
        Shapes::ResetStates();
    }
    nBatch = 0;
}

void CBigFont::Init()
{
    Events::shutdownRwEvent += []
    {
        DestroyPages();
        DestroyFonts();
        bFailed = true;
    };
}

bool CBigFont::IsReady()
{
    if (bFailed)
    {
        return false;
    }
    if (nScreenHeight != RsGlobal.maximumHeight)
    {
        bFailed = !CreateFonts();
    }
    return !bFailed;
}

void CBigFont::Prepare()
{
    static const std::wstring LETTERS = L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789!:.,()$%+-"
                                        L"\u00A1\u00E1\u00E9\u00ED\u00F3\u00FA\u00F1\u00C1\u00C9\u00CD\u00D3\u00DA\u00D1";
    if (!IsReady() || bFull || bWasFull)
    {
        return;
    }
    for (eBigFont font : {BIG_FONT_TITLE, BIG_FONT_NORMAL, BIG_FONT_MEDIUM})
    {
        for (wchar_t letter : LETTERS)
        {
            if (aGlyphs[font].find(letter) == aGlyphs[font].end())
            {
                GetGlyph(font, letter);
                return;
            }
        }
    }
    static uint32_t nLoadedAt = 0;  // in which size
    if (nLoadedAt != static_cast<uint32_t>(nScreenHeight))
    {
        nLoadedAt = nScreenHeight;
        for (SPage& page : aPages)
        {
            Upload(page);
        }
    }
}

float CBigFont::GetHeight(eBigFont font)
{ return aHeights[font]; }

float CBigFont::GetAdvance(eBigFont font, wchar_t letter)
{ return IsReady() ? GetGlyph(font, letter).advance * aHeights[font] / aPainted[font] : 0.0f; }

float CBigFont::GetWidth(eBigFont font, const std::wstring& text)
{
    float width = 0.0f;
    for (wchar_t letter : text)
    {
        width += GetAdvance(font, letter);
    }
    return width;
}

bool CBigFont::Begin()
{
    if (!IsReady())
    {
        return false;
    }
    if (bFull)
    {
        DestroyPages();
        bWasFull = true;
    }
    nBatch = 0;
    bDrawing = true;
    return true;
}

void CBigFont::End()
{
    if (bDrawing)
    {
        Flush();
        bDrawing = false;
    }
}

static void AddQuad(const SGlyph& glyph, bool isOutline, const float (&aX)[4], const float (&aY)[4], RwUInt32 color)
{
    static constexpr float TEXEL = 1.0f / PAGE_SIZE_PIXELS;
    if (nBatchPage != glyph.page || nBatch + 6 > MAX_BATCH)
    {
        Flush();
        nBatchPage = glyph.page;
    }
    SPage& page = aPages[glyph.page];
    page.isNeeded = page.isNeeded || glyph.number > page.uploadedCount;
    const float left = (glyph.x + (isOutline ? glyph.width : 0)) * TEXEL;
    const float top = glyph.y * TEXEL;
    const float aU[4] = {left, left + glyph.width * TEXEL, left + glyph.width * TEXEL, left};
    const float aV[4] = {top, top, top + glyph.height * TEXEL, top + glyph.height * TEXEL};
    for (int i : {0, 1, 2, 0, 2, 3})
    {
        RwIm2DVertex& vertex = aBatch[nBatch++];
        vertex.x = aX[i] - 0.5f;  // so each pixel of the texture is on a pixel of the screen
        vertex.y = aY[i] - 0.5f;
        vertex.z = CSprite2d::NearScreenZ;
        vertex.rhw = CSprite2d::RecipNearClip;
        vertex.emissiveColor = color;
        vertex.u = aU[i];
        vertex.v = aV[i];
    }
}

void CBigFont::Draw(eBigFont font, const std::wstring& text, const SBigText& params)
{
    if (!bDrawing || text.empty() || params.alpha <= 0.004f || params.scale <= 0.01f)
    {
        return;
    }
    const float alpha = std::min(params.alpha, 1.0f);
    const float stretch = aHeights[font] / aPainted[font];
    const float scale = params.scale * stretch;
    const float c = cosf(params.angle) * scale;
    const float s = sinf(params.angle) * scale;
    const bool isStraight = params.angle == 0.0f && scale == 1.0f;
    const float shadow = std::max(aPainted[font] * 0.055f, 1.0f);

    auto drawAll = [&](float shadowOffset, bool isOutline, RwUInt32 color)
    {
        float pen = GetWidth(font, text) / stretch * -0.5f;
        for (wchar_t letter : text)
        {
            const SGlyph& glyph = GetGlyph(font, letter);
            if (glyph.page >= 0)
            {
                const float left = pen + glyph.offset;
                const float top = -0.5f * glyph.height + shadowOffset;
                const float aPlaceX[4] = {left, left + glyph.width, left + glyph.width, left};
                const float aPlaceY[4] = {top, top, top + glyph.height, top + glyph.height};
                float aX[4];
                float aY[4];
                float roundX = 0.0f;
                float roundY = 0.0f;
                for (int i = 0; i < 4; i++)
                {
                    aX[i] = params.x + aPlaceX[i] * c - aPlaceY[i] * s;
                    aY[i] = params.y + aPlaceX[i] * s + aPlaceY[i] * c;
                    if (isStraight && i == 0)
                    {
                        roundX = floorf(aX[0] + 0.5f) - aX[0];
                        roundY = floorf(aY[0] + 0.5f) - aY[0];
                    }
                    aX[i] += roundX;
                    aY[i] += roundY;
                }
                AddQuad(glyph, isOutline, aX, aY, color);
            }
            pen += glyph.advance;
        }
    };

    if (params.layers & SBigText::LAYER_BACK)
    {
        drawAll(shadow, true, D3DCOLOR_ARGB(static_cast<int>(150.0f * alpha), 0, 0, 0));
        drawAll(0.0f, true, D3DCOLOR_ARGB(static_cast<int>(255.0f * alpha), 0, 0, 0));
    }
    if (params.layers & SBigText::LAYER_FRONT)
    {
        drawAll(0.0f, false, D3DCOLOR_ARGB(static_cast<int>(255.0f * alpha), params.red, params.green, params.blue));
    }
}

float CBigFont::GetSegmentsWidth(eBigFont font, const std::wstring& text)
{
    float width = 0.0f;
    for (const CTextSegment& segment : CDXFont::ParseColorSegments(text, 0))
    {
        width += GetWidth(font, segment.text);
    }
    return width;
}

void CBigFont::DrawSegments(eBigFont font, const std::wstring& text, float left, float centreY, float alpha)
{
    const std::vector<CTextSegment> aSegments = CDXFont::ParseColorSegments(text, D3DCOLOR_ARGB(255, 255, 255, 255));
    for (int layer : {SBigText::LAYER_BACK, SBigText::LAYER_FRONT})
    {
        float pen = floorf(left);
        for (const CTextSegment& segment : aSegments)
        {
            const float width = GetWidth(font, segment.text);
            SBigText params;
            params.x = pen + width * 0.5f;
            params.y = centreY;
            params.red = static_cast<uint8_t>(segment.color >> 16);
            params.green = static_cast<uint8_t>(segment.color >> 8);
            params.blue = static_cast<uint8_t>(segment.color);
            params.alpha = alpha;
            params.layers = layer;
            Draw(font, segment.text, params);
            pen += width;
        }
    }
}
