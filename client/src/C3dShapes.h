#pragma once

#include <vector>

// What isn't in the game and is drawn in the world by the code: the flying saucer, its light, and the way out of the
// laboratory. They are collected, and drawn together in Flush()
class C3dShapes
{
public:
    struct SColor
    {
        float red = 255.0f;
        float green = 255.0f;
        float blue = 255.0f;
        float alpha = 255.0f;
    };

    // `radius` of the whole thing. `power`: 0 - its lights are off, 1 - all of them
    static void AddSaucer(const CVector& center, float radius, float angle, float tilt, float power, float time);
    // from the top to the bottom, the light goes up inside of it
    static void AddBeam(const CVector& top, const CVector& bottom, float topRadius, float bottomRadius, const SColor& color, float time);
    // a ring that turns, it can be seen from everywhere
    static void AddPortal(const CVector& center, float radius, const SColor& color, float time);
    // something to be seen from far away
    static void AddColumn(const CVector& bottom, float radius, float height, const SColor& color, float time);

    // a soft light which always looks at the camera
    static void AddGlow(const CVector& center, float radius, const SColor& color);

    static void Flush();

private:
    struct SBatch
    {
        std::vector<RwIm3DVertex> aVertices;
        std::vector<RwImVertexIndex> aIndices;
    };

    static void AddQuad(SBatch& batch, const CVector* pPoints, const SColor* pColors);
    static void Draw(SBatch& batch);

    static SBatch ms_solid;
    static SBatch ms_light;  // it is added to what is behind
};
