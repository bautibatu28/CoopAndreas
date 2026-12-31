#pragma once

// Another map for the radar and for the menu, and more icons on it. They are in CoopAndreas\mapa, which each one has got on his
// computer: the pieces of the map (mapa.img), the pictures of the icons (iconos.txd) and where they are (iconos.txt). Without
// that folder everything is like in the game
class CMapSkin
{
public:
    static void Process();  // every frame of the game
    static void Draw();     // when the game draws the ones that it has

    // one of the icons of the game, or another picture. On the radar the ones which are too far away are at its edge, or aren't
    // there at all
    static void DrawIcon(const CVector& position, int sprite, bool isAlways, RwTexture* pPicture = nullptr);
};
