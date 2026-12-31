#pragma once

#include <cstdint>
#include <string>

// The skins from CoopAndreas\skins: name.dff + name.txd, and a face in name.png if somebody wants it. They don't replace any
// pedestrian, each one gets a model of its own.
//
// The streaming of the game doesn't know anything about them: they are loaded when somebody chooses them, and they stay.
// The other players are told the hash of the name, because the models may have other numbers there
class CCustomSkins
{
public:
    static void Find();  // reads the names, only once

    static int GetCount();  // without the aliens
    static int FindHidden(const wchar_t* name);  // the others of that folder. -1 - there is none
    static int FindSuit(int index);  // the same person well dressed (name_traje), or the same skin if there isn't any
    static int GetAlien(int variant);  // from CoopAndreas\caos, -1 - there is none
    static const std::wstring& GetName(int index);
    static int GetModel(int index);
    static uint32_t GetHash(int index);
    static RwRaster* GetFace(int index);  // may be null

    static int FindByModel(int model);  // -1 - it isn't one of these
    static int FindByHash(uint32_t hash);

    // true - the model can be used
    static bool Load(int index);
    static bool HasFailed(int index);
};
