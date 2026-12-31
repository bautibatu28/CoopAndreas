#pragma once

struct RwTexture;
class CSprite2d;

// The icons of the weapons from CoopAndreas\mapa\armas.txd, if it is there: "arma_30" is the one of the AK-47. The files of the game
// aren't touched
class CWeaponIcons
{
public:
    static void Init();
    static void Process();
    static RwTexture* Get(int weaponType);  // null - the one of the game
    static RwTexture* GetFist() { return Get(0); }
};
