#include "stdafx.h"
#include "CShapes.h"

static constexpr int MAX_VERTICES = 120;
static RwIm2DVertex aVertices[MAX_VERTICES];
static int nVertices = 0;

SShapeColor SShapeColor::Mix(const SShapeColor& other, float part) const
{
    return {red + (other.red - red) * part, green + (other.green - green) * part, blue + (other.blue - blue) * part,
        alpha + (other.alpha - alpha) * part};
}

SShapeColor Shapes::FromHue(float hue, float saturation, float value, float alpha)
{
    auto channel = [&](float shift)
    {
        float place = hue + shift;
        place = (place - floorf(place)) * 6.0f;
        float level = std::clamp(fabsf(place - 3.0f) - 1.0f, 0.0f, 1.0f);
        return 255.0f * value * (1.0f + saturation * (level - 1.0f));
    };
    return {channel(0.0f), channel(2.0f / 3.0f), channel(1.0f / 3.0f), alpha};
}

// what the game had before. The first values are the ones of its HUD
static struct
{
    RwRenderState state;
    void* pValue;
} aPrevious[] = {{rwRENDERSTATEALPHATESTFUNCTIONREF, nullptr}, {rwRENDERSTATESHADEMODE, reinterpret_cast<void*>(rwSHADEMODEFLAT)},
    {rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSWRAP)}};

void Shapes::SetStates(RwRaster* pRaster)
{
    for (auto& previous : aPrevious)
    {
        RwRenderStateGet(previous.state, &previous.pValue);
    }
    // the game may be skipping everything that is quite transparent
    RwRenderStateSet(rwRENDERSTATEALPHATESTFUNCTIONREF, reinterpret_cast<void*>(1));
    // the HUD of the game turns off the mixing of the colours of the corners
    RwRenderStateSet(rwRENDERSTATESHADEMODE, reinterpret_cast<void*>(rwSHADEMODEGOURAUD));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, pRaster);
    if (pRaster)
    {
        RwRenderStateSet(rwRENDERSTATETEXTUREFILTER, reinterpret_cast<void*>(rwFILTERLINEAR));
        RwRenderStateSet(rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSCLAMP));
    }
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(TRUE));
    RwRenderStateSet(rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA));
}

void Shapes::ResetStates()
{
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    for (const auto& previous : aPrevious)
    {
        RwRenderStateSet(previous.state, previous.pValue);
    }
}

void Shapes::Flush()
{
    if (nVertices > 0)
    {
        SetStates(nullptr);
        RwIm2DRenderPrimitive(rwPRIMTYPETRILIST, aVertices, nVertices);
        ResetStates();
        nVertices = 0;
    }
}

static void AddVertex(const Shapes::SPoint& point, const SShapeColor& color)
{
    auto limit = [](float value) { return static_cast<int>(std::clamp(value, 0.0f, 255.0f)); };
    RwIm2DVertex& vertex = aVertices[nVertices++];
    vertex.x = point.x;
    vertex.y = point.y;
    vertex.z = CSprite2d::NearScreenZ;
    vertex.rhw = CSprite2d::RecipNearClip;
    vertex.emissiveColor =
        D3DCOLOR_ARGB(limit(color.alpha * 255.0f), limit(color.red), limit(color.green), limit(color.blue));
    vertex.u = 0.0f;
    vertex.v = 0.0f;
}

void Shapes::Quad(const SPoint* pPoints, const SShapeColor* pColors)
{
    if (nVertices + 6 > MAX_VERTICES)
    {
        Flush();
    }
    for (int i : {0, 1, 2, 0, 2, 3})
    {
        AddVertex(pPoints[i], pColors[i]);
    }
}

void Shapes::Box(float left, float top, float width, float height, const SShapeColor& topLeft, const SShapeColor& topRight,
    const SShapeColor& bottomRight, const SShapeColor& bottomLeft)
{
    if (width <= 0.0f || height <= 0.0f)
    {
        return;
    }
    const float right = left + width;
    const float bottom = top + height;
    const SPoint aPoints[4] = {{left, top}, {right, top}, {right, bottom}, {left, bottom}};
    const SShapeColor aColors[4] = {topLeft, topRight, bottomRight, bottomLeft};
    Quad(aPoints, aColors);
}

void Shapes::Box(float left, float top, float width, float height, const SShapeColor& color)
{ Box(left, top, width, height, color, color, color, color); }

// the sides of a leaning shape: at the top, and at the bottom `lean` less
static void AddBand(float left, float right, float top, float bottom, float lean, const SShapeColor& leftColor,
    const SShapeColor& rightColor)
{
    const Shapes::SPoint aPoints[4] = {{left + lean, top}, {right + lean, top}, {right, bottom}, {left, bottom}};
    const SShapeColor aColors[4] = {leftColor, rightColor, rightColor, leftColor};
    Shapes::Quad(aPoints, aColors);
}

void Shapes::Leaning(float left, float top, float width, float height, float lean, const SShapeColor& leftColor,
    const SShapeColor& rightColor)
{
    static constexpr float SOFT = 1.3f;
    if (width <= 0.0f || height <= 0.0f)
    {
        return;
    }
    const float right = left + width;
    const float bottom = top + height;
    AddBand(left, right, top, bottom, lean, leftColor, rightColor);
    AddBand(left - SOFT, left, top, bottom, lean, leftColor.WithAlpha(0.0f), leftColor);
    AddBand(right, right + SOFT, top, bottom, lean, rightColor, rightColor.WithAlpha(0.0f));
}

void Shapes::Turned(float centreX, float centreY, float width, float height, float angle, const SShapeColor& color)
{
    const float c = cosf(angle);
    const float s = sinf(angle);
    const float aSideX[4] = {-0.5f, 0.5f, 0.5f, -0.5f};
    const float aSideY[4] = {-0.5f, -0.5f, 0.5f, 0.5f};
    SPoint aPoints[4];
    for (int i = 0; i < 4; i++)
    {
        const float x = aSideX[i] * width;
        const float y = aSideY[i] * height;
        aPoints[i].x = centreX + x * c - y * s;
        aPoints[i].y = centreY + x * s + y * c;
    }
    const SShapeColor aColors[4] = {color, color, color, color};
    Quad(aPoints, aColors);
}
