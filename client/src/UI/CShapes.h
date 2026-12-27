#pragma once

#include <cstdint>

struct SShapeColor
{
    float red = 255.0f;
    float green = 255.0f;
    float blue = 255.0f;
    float alpha = 1.0f;  // 0 - 1

    SShapeColor WithAlpha(float newAlpha) const { return {red, green, blue, newAlpha}; }
    SShapeColor Mix(const SShapeColor& other, float part) const;
    SShapeColor Darker(float part) const { return {red * part, green * part, blue * part, alpha}; }
};

// Flat shapes on the screen, with a different colour in each corner. The ones with leaning sides have soft edges.
//
// They are collected and drawn together in Flush()
namespace Shapes
{
SShapeColor FromHue(float hue, float saturation = 1.0f, float value = 1.0f, float alpha = 1.0f);  // hue: 0 - 1, and again

struct SPoint
{
    float x;
    float y;
};

// four of each, around it
void Quad(const SPoint* pPoints, const SShapeColor* pColors);
void Box(float left, float top, float width, float height, const SShapeColor& topLeft, const SShapeColor& topRight,
    const SShapeColor& bottomRight, const SShapeColor& bottomLeft);
void Box(float left, float top, float width, float height, const SShapeColor& color);
// the top is moved to the right by `lean`
void Leaning(float left, float top, float width, float height, float lean, const SShapeColor& leftColor,
    const SShapeColor& rightColor);
void Turned(float centreX, float centreY, float width, float height, float angle, const SShapeColor& color);
void Flush();

// everything that is drawn on the screen needs the same states. `pRaster`: null - without a texture
void SetStates(RwRaster* pRaster);
void ResetStates();
}  // namespace Shapes
