#pragma once

#include <cstdint>

// in the same order as in images/menu_icons.h. The dances have two pictures each, one after another
enum eMenuIcon
{
    ICON_DANCE,
    ICON_GESTURES,
    ICON_VICES,
    ICON_TOGETHER,
    ICON_SKINS,
    ICON_PEDS,
    ICON_CDM,
    ICON_CJ,
    ICON_PREVIOUS,
    ICON_NEXT,
    ICON_PREVIOUS_10,
    ICON_NEXT_10,
    ICON_STOP,
    ICON_BACK,
    ICON_DONE,
    ICON_MORE,
    ICON_DANCE_1A,
    ICON_DANCE_1B,
    ICON_DANCE_2A,
    ICON_DANCE_2B,
    ICON_DANCE_3A,
    ICON_DANCE_3B,
    ICON_DANCE_4A,
    ICON_DANCE_4B,
    ICON_DANCE_5A,
    ICON_DANCE_5B,
    ICON_DANCE_6A,
    ICON_DANCE_6B,
    ICON_DANCE_7A,
    ICON_DANCE_7B,
    ICON_DANCE_8A,
    ICON_DANCE_8B,
    ICON_RAP_1,
    ICON_RAP_2,
    ICON_RAP_3,
    ICON_CLAP,
    ICON_WAVE,
    ICON_LAUGH,
    ICON_CIGARETTE,
    ICON_JOINT,
    ICON_BEER,
    ICON_KISS_1,
    ICON_KISS_2,
    ICON_KISS_3,
    ICON_SHAKE,
    ICON_FIST,
    ICON_HIGH_FIVE,
    ICON_HUG,
    ICON_UNKNOWN,
    ICON_CHAOS_GRAVITY,
    ICON_CHAOS_TIME,
    ICON_CHAOS_CONTROLS,
    ICON_CHAOS_SIZE,
    ICON_CHAOS_CAMERA,
    ICON_CHAOS_SCREEN,
    ICON_CHAOS_VEHICLES,
    ICON_CHAOS_PLACE,
    ICON_CHAOS_SKY,
    ICON_CHAOS_CALL,
    ICON_CHAOS_DEADLY,
    ICON_CHAOS_GOOD,
    ICON_CHAOS_RANDOM,
    ICON_COUNT,
    ICON_NONE = -1
};

// Small pictures for the menus. They are drawn together in Flush(), or when the texture changes
class CMenuIcons
{
public:
    struct SParams
    {
        float x = 0.0f;  // the centre
        float y = 0.0f;
        float size = 32.0f;    // the height
        float stretch = 1.0f;  // the width / the height
        float angle = 0.0f;  // rad
        float alpha = 1.0f;
        float light = 1.0f;  // 0 - black
    };

    static void Draw(int icon, const SParams& params);
    // any picture, for example the face of a skin
    static void DrawPicture(RwRaster* pRaster, const SParams& params);
    static void Flush();

    // BGRA -> a texture of `size` x `size`, without losing the details. null - it wasn't possible
    static RwRaster* CreateRaster(const uint32_t* pPixels, int width, int height, int newWidth, int newHeight);
};
