#pragma once

// Other signs, walls and food for some places of the game. What they are like is in CoopAndreas\locales, which each one
// has got on his computer: textures (txd), new pieces (dff) and a list of what is changed (locales.txt). Without that folder
// everything is like in the game. Nothing of it is sent to the others
class CVenues
{
public:
    static void Init();     // the hooks, before the game loads anything
    static void Process();  // every frame of the game
    static bool HasFiles();

    // what else is written in the list: "opcion <key> <value>". Empty - it isn't there
    static std::string GetOption(const std::string& key);
    static bool IsIn(int area);  // one of the interiors which are changed

    // One of the trays, shown only in this frame. It lies on the xy plane of the matrix
    static void ShowTray(int tray, const CMatrix& matrix);
    // A model of our own from a folder of CoopAndreas: a dff and a txd with the same name. -1 - there isn't any
    static int LoadModel(const wchar_t* folder, const wchar_t* name);
    // only in this frame, light: 0..1. The matrix can make it bigger. In the sky the fog doesn't hide it
    static void ShowModel(int model, const CMatrix& matrix, float light, bool isInSky = false);
};
