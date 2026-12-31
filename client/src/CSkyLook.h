#pragma once

#include <string>

// The colours of the sky, the light and the haze through the day. Only the ones which are being shown are changed, the tables of the
// game stay as they are because the host sends them to the others
class CSkyLook
{
public:
    static void ChangeColours();                              // after CTimeCycle::Update
    static bool HandleChatMessage(const std::wstring& text);  // /colores, /colores 60
};
