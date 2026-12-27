#pragma once

#include <cstdint>
#include <vector>

// The game closes itself with a model which isn't what it expects, for example a skin without bones. So they are examined
// before the game sees them. It doesn't know anything about the game
class CSkinFile
{
public:
    // null - all right, otherwise what is wrong
    static const char* CheckModel(const std::vector<uint8_t>& data);
    static const char* CheckTextures(const std::vector<uint8_t>& data);
};
