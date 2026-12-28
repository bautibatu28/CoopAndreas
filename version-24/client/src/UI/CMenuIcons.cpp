#include "stdafx.h"
#include "CMenuIcons.h"
#include "CShapes.h"

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#include "../images/stb_image.h"
#include "../images/menu_icons.h"

static constexpr int ROWS = (ICON_COUNT + ICONS_IN_ROW - 1) / ICONS_IN_ROW;
static constexpr int MAX_BATCH = 40 * 6;

static RwRaster* pIcons = nullptr;
static int nIconsHeight = 0;  // of the screen, when they were made
static bool bFailed = false;

static RwIm2DVertex aBatch[MAX_BATCH];
static int nBatch = 0;
static RwRaster* pBatchRaster = nullptr;

RwRaster* CMenuIcons::CreateRaster(const uint32_t* pPixels, int width, int height, int newWidth, int newHeight)
{
    RwRaster* pRaster = RwRasterCreate(newWidth, newHeight, 32, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
    RwUInt8* pData = pRaster ? RwRasterLock(pRaster, 0, rwRASTERLOCKWRITE) : nullptr;
    if (!pData)
    {
        if (pRaster)
        {
            RwRasterDestroy(pRaster);
        }
        return nullptr;
    }
    // each new pixel is the mean of what it covers. The transparent ones don't have a colour
    const float stepX = static_cast<float>(width) / newWidth;
    const float stepY = static_cast<float>(height) / newHeight;
    for (int y = 0; y < newHeight; y++)
    {
        uint32_t* pRow = reinterpret_cast<uint32_t*>(pData + static_cast<size_t>(y) * pRaster->stride);
        const int fromY = std::min(static_cast<int>(y * stepY), height - 1);
        const int toY = std::clamp(static_cast<int>(ceilf((y + 1) * stepY)), fromY + 1, height);
        for (int x = 0; x < newWidth; x++)
        {
            const int fromX = std::min(static_cast<int>(x * stepX), width - 1);
            const int toX = std::clamp(static_cast<int>(ceilf((x + 1) * stepX)), fromX + 1, width);
            float aSum[4]{};
            float whole = 0.0f;
            for (int j = fromY; j < toY; j++)
            {
                const float partY = std::min(static_cast<float>(j + 1), (y + 1) * stepY) - std::max(static_cast<float>(j), y * stepY);
                for (int i = fromX; i < toX; i++)
                {
                    const float partX =
                        std::min(static_cast<float>(i + 1), (x + 1) * stepX) - std::max(static_cast<float>(i), x * stepX);
                    const float weight = std::max(partX * partY, 0.0001f);
                    const uint32_t color = pPixels[static_cast<size_t>(j) * width + i];
                    const float alpha = (color >> 24) * weight;
                    aSum[0] += (color >> 16 & 0xFF) * alpha;
                    aSum[1] += (color >> 8 & 0xFF) * alpha;
                    aSum[2] += (color & 0xFF) * alpha;
                    aSum[3] += alpha;
                    whole += weight;
                }
            }
            const float alpha = std::max(aSum[3], 0.001f);
            auto get = [](float value) { return static_cast<uint32_t>(std::clamp(value + 0.5f, 0.0f, 255.0f)); };
            pRow[x] = get(aSum[3] / whole) << 24 | get(aSum[0] / alpha) << 16 | get(aSum[1] / alpha) << 8 | get(aSum[2] / alpha);
        }
    }
    RwRasterUnlock(pRaster);
    return pRaster;
}

static RwRaster* GetIcons()
{
    if (pIcons && nIconsHeight == RsGlobal.maximumHeight)
    {
        return pIcons;
    }
    if (bFailed)
    {
        return nullptr;
    }
    if (pIcons)
    {
        RwRasterDestroy(pIcons);
        pIcons = nullptr;
    }
    nIconsHeight = RsGlobal.maximumHeight;

    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* pPixels = stbi_load_from_memory(aIconsPng, static_cast<int>(sizeof(aIconsPng)), &width, &height, &channels, 4);
    if (pPixels && width == ICONS_IN_ROW * ICON_PIXELS && height >= ROWS * ICON_PIXELS)
    {
        std::vector<uint32_t> aPixels(static_cast<size_t>(width) * height);
        for (size_t i = 0; i < aPixels.size(); i++)
        {
            const stbi_uc* pPixel = pPixels + i * 4;
            aPixels[i] = static_cast<uint32_t>(pPixel[3]) << 24 | pPixel[0] << 16 | pPixel[1] << 8 | pPixel[2];
        }
        // about the size in which they are drawn
        const int cell = std::clamp(static_cast<int>(nIconsHeight * 0.075f), 28, ICON_PIXELS);
        pIcons = CMenuIcons::CreateRaster(aPixels.data(), width, height, cell * ICONS_IN_ROW, cell * (height / ICON_PIXELS));
    }
    if (pPixels)
    {
        stbi_image_free(pPixels);
    }
    bFailed = !pIcons;
    return pIcons;
}

static void Add(RwRaster* pRaster, const CMenuIcons::SParams& params, float left, float top, float right, float bottom)
{
    if (!pRaster || params.alpha <= 0.0f || params.size <= 0.0f)
    {
        return;
    }
    if (pRaster != pBatchRaster || nBatch + 6 > MAX_BATCH)
    {
        CMenuIcons::Flush();
        pBatchRaster = pRaster;
    }
    const int light = static_cast<int>(std::clamp(params.light, 0.0f, 1.0f) * 255.0f);
    const uint32_t color = D3DCOLOR_ARGB(static_cast<int>(std::clamp(params.alpha, 0.0f, 1.0f) * 255.0f), light, light, light);
    const float c = cosf(params.angle) * params.size * 0.5f;
    const float s = sinf(params.angle) * params.size * 0.5f;
    for (int i : {0, 1, 2, 0, 2, 3})
    {
        const bool isRight = i == 1 || i == 2;
        const bool isBottom = i >= 2;
        const float x = isRight ? params.stretch : -params.stretch;
        const float y = isBottom ? 1.0f : -1.0f;
        RwIm2DVertex& vertex = aBatch[nBatch++];
        vertex.x = params.x + x * c - y * s;
        vertex.y = params.y + x * s + y * c;
        vertex.z = CSprite2d::NearScreenZ;
        vertex.rhw = CSprite2d::RecipNearClip;
        vertex.emissiveColor = color;
        vertex.u = isRight ? right : left;
        vertex.v = isBottom ? bottom : top;
    }
}

void CMenuIcons::Draw(int icon, const SParams& params)
{
    if (icon < 0 || icon >= ICON_COUNT)
    {
        return;
    }
    RwRaster* pRaster = GetIcons();
    if (!pRaster)
    {
        return;
    }
    const float width = 1.0f / ICONS_IN_ROW;
    const float height = 1.0f / (pRaster->height / (pRaster->width / ICONS_IN_ROW));
    const float left = (icon % ICONS_IN_ROW) * width;
    const float top = (icon / ICONS_IN_ROW) * height;
    // half a pixel less, the next one mustn't be seen
    const float edgeX = 0.5f / pRaster->width;
    const float edgeY = 0.5f / pRaster->height;
    Add(pRaster, params, left + edgeX, top + edgeY, left + width - edgeX, top + height - edgeY);
}

void CMenuIcons::DrawPicture(RwRaster* pRaster, const SParams& params)
{ Add(pRaster, params, 0.0f, 0.0f, 1.0f, 1.0f); }

void CMenuIcons::Flush()
{
    if (nBatch > 0)
    {
        Shapes::SetStates(pBatchRaster);
        RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, aBatch, nBatch);
        Shapes::ResetStates();
        nBatch = 0;
    }
    pBatchRaster = nullptr;
}
