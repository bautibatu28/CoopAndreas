#pragma once

#include <string>

// An old poster from the far west, with a name in its frame
class CPoster
{
public:
    static constexpr float RATIO = 440.0f / 560.0f;  // the width / the height

    struct SParams
    {
        float x = 0.0f;  // the centre
        float y = 0.0f;
        float height = 560.0f;
        float angle = 0.0f;  // rad
        float nameScale = 1.0f;
        bool isRed = false;  // the name
    };

    // false - it wasn't possible
    static bool Draw(const std::wstring& name, const SParams& params);
};
