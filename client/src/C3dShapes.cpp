#include "stdafx.h"
#include "C3dShapes.h"
#include "C3dStates.h"
#include "UI/CShapes.h"

static constexpr float FULL_TURN = 6.2831853f;
static constexpr size_t MAX_VERTICES = 6000;

C3dShapes::SBatch C3dShapes::ms_solid;
C3dShapes::SBatch C3dShapes::ms_light;

void C3dShapes::AddQuad(SBatch& batch, const CVector* pPoints, const SColor* pColors)
{
    if (batch.aVertices.size() + 4 > MAX_VERTICES)
    {
        return;
    }
    const RwImVertexIndex first = static_cast<RwImVertexIndex>(batch.aVertices.size());
    for (int i = 0; i < 4; i++)
    {
        RwIm3DVertex vertex{};
        vertex.objVertex.x = pPoints[i].x;
        vertex.objVertex.y = pPoints[i].y;
        vertex.objVertex.z = pPoints[i].z;
        auto limit = [](float value) { return static_cast<int>(std::clamp(value, 0.0f, 255.0f)); };
        vertex.color = D3DCOLOR_ARGB(limit(pColors[i].alpha), limit(pColors[i].red), limit(pColors[i].green), limit(pColors[i].blue));
        batch.aVertices.push_back(vertex);
    }
    for (int i : {0, 1, 2, 0, 2, 3})
    {
        batch.aIndices.push_back(static_cast<RwImVertexIndex>(first + i));
    }
}

static C3dShapes::SColor Shade(const C3dShapes::SColor& color, float light)
{ return {color.red * light, color.green * light, color.blue * light, color.alpha}; }

void C3dShapes::AddSaucer(const CVector& center, float radius, float angle, float tilt, float power, float time)
{
    static constexpr int SEGMENTS = 30;
    static constexpr int LIGHTS = 12;
    struct SRing
    {
        float radius;  // parts of the whole radius
        float height;
        SColor color;
    };
    static const SRing aRings[] = {
        {0.10f, -0.17f, {70.0f, 255.0f, 130.0f}},  // the hole of the light
        {0.24f, -0.19f, {90.0f, 235.0f, 140.0f}},
        {0.27f, -0.18f, {74.0f, 78.0f, 92.0f}},
        {0.62f, -0.11f, {96.0f, 102.0f, 120.0f}},
        {0.97f, -0.02f, {132.0f, 140.0f, 160.0f}},
        {1.00f, 0.02f, {190.0f, 198.0f, 215.0f}},
        {0.96f, 0.05f, {170.0f, 178.0f, 198.0f}},
        {0.55f, 0.15f, {138.0f, 146.0f, 166.0f}},
        {0.40f, 0.19f, {90.0f, 96.0f, 112.0f}},
        {0.37f, 0.24f, {60.0f, 200.0f, 190.0f, 235.0f}},  // the dome
        {0.32f, 0.33f, {90.0f, 235.0f, 215.0f, 225.0f}},
        {0.20f, 0.41f, {150.0f, 250.0f, 235.0f, 225.0f}},
        {0.01f, 0.45f, {215.0f, 255.0f, 250.0f, 225.0f}},
    };
    const float leanX = sinf(tilt) * cosf(time * 0.7f);
    const float leanY = sinf(tilt) * sinf(time * 0.7f);
    auto place = [&](float part, float height, float turn)
    {
        const float x = cosf(turn) * part * radius;
        const float y = sinf(turn) * part * radius;
        return CVector(center.x + x, center.y + y, center.z + height * radius + x * leanX + y * leanY);
    };
    for (size_t ring = 0; ring + 1 < std::size(aRings); ring++)
    {
        const SRing& a = aRings[ring];
        const SRing& b = aRings[ring + 1];
        const float rise = b.radius - a.radius;
        const float run = b.height - a.height;
        const float length = std::max(sqrtf(rise * rise + run * run), 0.001f);
        const bool isGlowing = ring < 1 || ring >= 9;
        for (int i = 0; i < SEGMENTS; i++)
        {
            const float from = angle + FULL_TURN * i / SEGMENTS;
            const float to = angle + FULL_TURN * (i + 1) / SEGMENTS;
            const float middle = (from + to) * 0.5f;
            // the light comes from above and from one side
            const float up = -rise / length;
            const float out = run / length;
            float light = 0.62f + 0.30f * up + 0.24f * out * cosf(middle - 0.9f);
            light *= (i % 5 == 0 && !isGlowing) ? 0.82f : 1.0f;  // the plates
            light = isGlowing ? 0.75f + 0.25f * power : std::clamp(light, 0.25f, 1.15f);
            const CVector aPoints[4] = {place(a.radius, a.height, from), place(a.radius, a.height, to), place(b.radius, b.height, to),
                place(b.radius, b.height, from)};
            const SColor aColors[4] = {Shade(a.color, light), Shade(a.color, light), Shade(b.color, light), Shade(b.color, light)};
            AddQuad(ms_solid, aPoints, aColors);
        }
    }
    // the lights around it, one after another
    for (int i = 0; i < LIGHTS; i++)
    {
        const float turn = angle * 0.4f + FULL_TURN * i / LIGHTS;
        const float wave = 0.5f + 0.5f * sinf(time * 3.2f - i * FULL_TURN / LIGHTS * 2.0f);
        const SShapeColor hue = Shapes::FromHue(static_cast<float>(i) / LIGHTS + time * 0.06f, 0.75f);
        const float size = 0.075f;
        const CVector aPoints[4] = {place(0.80f, -0.055f - 0.02f, turn - size), place(0.80f, -0.055f - 0.02f, turn + size),
            place(0.93f, -0.02f - 0.02f, turn + size * 0.85f), place(0.93f, -0.02f - 0.02f, turn - size * 0.85f)};
        const float alpha = 255.0f * power * (0.35f + 0.65f * wave);
        const SColor color = {hue.red, hue.green, hue.blue, alpha};
        const SColor aColors[4] = {color, color, color, color};
        AddQuad(ms_light, aPoints, aColors);
    }
}

void C3dShapes::AddBeam(const CVector& top, const CVector& bottom, float topRadius, float bottomRadius, const SColor& color, float time)
{
    static constexpr int SEGMENTS = 22;
    static constexpr int WAVES = 4;
    auto ring = [&](float part, float scale, float turn)
    {
        const float radius = (topRadius + (bottomRadius - topRadius) * part) * scale;
        return CVector(top.x + (bottom.x - top.x) * part + cosf(turn) * radius, top.y + (bottom.y - top.y) * part + sinf(turn) * radius,
            top.z + (bottom.z - top.z) * part);
    };
    for (float scale : {1.0f, 0.62f, 0.3f})
    {
        for (int i = 0; i < SEGMENTS; i++)
        {
            const float from = FULL_TURN * i / SEGMENTS + time * 0.5f;
            const float to = FULL_TURN * (i + 1) / SEGMENTS + time * 0.5f;
            const CVector aPoints[4] = {ring(0.0f, scale, from), ring(0.0f, scale, to), ring(1.0f, scale, to), ring(1.0f, scale, from)};
            const float stripe = i % 2 == 0 ? 1.0f : 0.72f;
            const SColor bright = {color.red, color.green, color.blue, color.alpha * 0.30f * stripe};
            const SColor weak = {color.red, color.green, color.blue, color.alpha * 0.10f * stripe};
            const SColor aColors[4] = {bright, bright, weak, weak};
            AddQuad(ms_light, aPoints, aColors);
        }
    }
    for (int wave = 0; wave < WAVES; wave++)
    {
        const float part = 1.0f - fmodf(time * 0.45f + static_cast<float>(wave) / WAVES, 1.0f);
        const float next = std::min(part + 0.035f, 1.0f);
        const float alpha = color.alpha * 0.55f * sinf(part * 3.1416f);
        for (int i = 0; i < SEGMENTS; i++)
        {
            const float from = FULL_TURN * i / SEGMENTS;
            const float to = FULL_TURN * (i + 1) / SEGMENTS;
            const CVector aPoints[4] = {ring(part, 0.95f, from), ring(part, 0.95f, to), ring(next, 0.95f, to), ring(next, 0.95f, from)};
            const SColor bright = {color.red, color.green, color.blue, alpha};
            const SColor none = {color.red, color.green, color.blue, 0.0f};
            const SColor aColors[4] = {none, none, bright, bright};
            AddQuad(ms_light, aPoints, aColors);
        }
    }
}

void C3dShapes::AddPortal(const CVector& center, float radius, const SColor& color, float time)
{
    static constexpr int SEGMENTS = 28;
    const CVector camera = TheCamera.GetPosition();
    CVector side(camera.y - center.y, center.x - camera.x, 0.0f);
    const float length = std::max(sqrtf(side.x * side.x + side.y * side.y), 0.01f);
    side = CVector(side.x / length, side.y / length, 0.0f);
    auto place = [&](float part, float turn)
    {
        const float x = cosf(turn) * radius * part * 0.72f;
        const float z = sinf(turn) * radius * part;
        return CVector(center.x + side.x * x, center.y + side.y * x, center.z + z);
    };
    static constexpr float aParts[] = {0.02f, 0.45f, 0.8f, 0.95f, 1.08f};
    static constexpr float aAlphas[] = {0.95f, 0.45f, 0.65f, 1.0f, 0.0f};
    for (size_t ring = 0; ring + 1 < std::size(aParts); ring++)
    {
        for (int i = 0; i < SEGMENTS; i++)
        {
            // it is wound like a snail
            const float twist = time * 1.8f;
            const float from = FULL_TURN * i / SEGMENTS + twist + aParts[ring] * 2.2f;
            const float to = FULL_TURN * (i + 1) / SEGMENTS + twist + aParts[ring] * 2.2f;
            const float fromOut = FULL_TURN * i / SEGMENTS + twist + aParts[ring + 1] * 2.2f;
            const float toOut = FULL_TURN * (i + 1) / SEGMENTS + twist + aParts[ring + 1] * 2.2f;
            const float arm = 0.45f + 0.55f * fabsf(sinf(FULL_TURN * i / SEGMENTS * 1.5f));
            const CVector aPoints[4] = {place(aParts[ring], from), place(aParts[ring], to), place(aParts[ring + 1], toOut), place(aParts[ring + 1], fromOut)};
            const SColor inner = {color.red, color.green, color.blue, color.alpha * aAlphas[ring] * arm};
            const SColor outer = {color.red, color.green, color.blue, color.alpha * aAlphas[ring + 1] * arm};
            const SColor aColors[4] = {inner, inner, outer, outer};
            AddQuad(ms_light, aPoints, aColors);
        }
    }
}

void C3dShapes::AddColumn(const CVector& bottom, float radius, float height, const SColor& color, float time)
{
    static constexpr int SEGMENTS = 18;
    const float pulse = 0.8f + 0.2f * sinf(time * 4.0f);
    for (int i = 0; i < SEGMENTS; i++)
    {
        const float from = FULL_TURN * i / SEGMENTS + time * 0.4f;
        const float to = FULL_TURN * (i + 1) / SEGMENTS + time * 0.4f;
        const CVector aPoints[4] = {CVector(bottom.x + cosf(from) * radius, bottom.y + sinf(from) * radius, bottom.z - 0.4f),
            CVector(bottom.x + cosf(to) * radius, bottom.y + sinf(to) * radius, bottom.z - 0.4f),
            CVector(bottom.x + cosf(to) * radius, bottom.y + sinf(to) * radius, bottom.z + height),
            CVector(bottom.x + cosf(from) * radius, bottom.y + sinf(from) * radius, bottom.z + height)};
        const SColor bright = {color.red, color.green, color.blue, color.alpha * 0.6f * pulse};
        const SColor none = {color.red, color.green, color.blue, 0.0f};
        const SColor aColors[4] = {bright, bright, none, none};
        AddQuad(ms_light, aPoints, aColors);
    }
}

void C3dShapes::AddGlow(const CVector& center, float radius, const SColor& color)
{
    static constexpr int SEGMENTS = 8;
    const CMatrix& camera = TheCamera.m_mCameraMatrix;
    const auto place = [&](float part, float turn)
    { return center + camera.right * (cosf(turn) * radius * part) + camera.at * (sinf(turn) * radius * part); };
    const SColor middle = {color.red, color.green, color.blue, color.alpha * 0.55f};
    const SColor none = {color.red, color.green, color.blue, 0.0f};
    for (int i = 0; i < SEGMENTS; i++)
    {
        const float from = FULL_TURN * i / SEGMENTS;
        const float to = FULL_TURN * (i + 1) / SEGMENTS;
        const CVector aInner[4] = {center, place(0.4f, from), place(0.4f, to), center};
        const SColor aInnerColors[4] = {color, middle, middle, color};
        AddQuad(ms_light, aInner, aInnerColors);
        const CVector aOuter[4] = {place(0.4f, from), place(0.4f, to), place(1.0f, to), place(1.0f, from)};
        const SColor aOuterColors[4] = {middle, middle, none, none};
        AddQuad(ms_light, aOuter, aOuterColors);
    }
}

void C3dShapes::Draw(SBatch& batch)
{
    if (!batch.aIndices.empty() && RwIm3DTransform(batch.aVertices.data(), static_cast<RwUInt32>(batch.aVertices.size()), nullptr,
                                       rwIM3D_VERTEXXYZ | rwIM3D_VERTEXRGBA))
    {
        RwIm3DRenderIndexedPrimitive(rwPRIMTYPETRILIST, batch.aIndices.data(), static_cast<RwInt32>(batch.aIndices.size()));
        RwIm3DEnd();
    }
    batch.aVertices.clear();
    batch.aIndices.clear();
}

void C3dShapes::Flush()
{
    if (ms_solid.aIndices.empty() && ms_light.aIndices.empty())
    {
        return;
    }
    C3dStates states;
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
    Draw(ms_solid);
    RwRenderStateSet(rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(FALSE));
    RwRenderStateSet(rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDONE));
    Draw(ms_light);
}
