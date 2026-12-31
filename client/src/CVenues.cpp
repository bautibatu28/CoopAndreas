#include "stdafx.h"
#include "CVenues.h"
#include "CChaosActors.h"
#include "CCustomSkins.h"
#include "CModLog.h"
#include "CScriptGuard.h"
#include <CBuilding.h>
#include <CTxdStore.h>
#include <array>
#include <functional>
#include <list>
#include <map>
#include <sstream>

static constexpr long MAX_FILE = 64 * 1024 * 1024;
static constexpr int MAX_MODEL = 19999;
static constexpr int FREE_TXD_SLOTS = 16;  // the game needs some of them
static constexpr uint32_t LOOK_MS = 1500;
static constexpr float NIGHT_STEP = 0.02f;

struct SSwap  // of a texture
{
    std::string from;
    std::string to;
};

struct SLight  // of the vertices with a texture
{
    std::string texture;
    bool isMix = false;  // or at least this one
    int value = 0;
    int part = 0;  // %
    std::array<int, 3> neon{};  // instead of it: another colour at night
    bool isNeon = false;
};

struct SHidden  // vertices which are collapsed into one
{
    int triangles = 0;
    int vertices = 0;
    std::vector<std::pair<int, int>> ranges;
};

struct SChange  // of a model of the game
{
    std::vector<SSwap> swaps;
    std::vector<SLight> lights;
    std::vector<SHidden> hidden;
    RwObject* pSeen = nullptr;
};

struct SDictionary
{
    std::string file;
    int slot = -1;
    bool isTried = false;
};

struct SVenuePiece
{
    std::string file;
    RpClump* pClump = nullptr;
    bool isTried = false;
    CVector centre;
    float radius = 0.0f;
    float shown = -1.0f;  // how dark it is now
};

struct SPlace  // where a piece is, with the building it belongs to
{
    size_t piece = 0;
    CMatrix matrix;
};

struct SOutside
{
    int model = 0;
    float distance = 0.0f;
    SVenuePiece piece;
};

struct SZone  // an interior
{
    int area = 0;
    CVector centre;
    float radius = 0.0f;
    SDictionary dictionary;
    std::map<int, SChange> changes;
    std::vector<SVenuePiece> pieces;
    std::map<int, std::string> sellers;  // the model of the game -> somebody from CoopAndreas\skins
    std::string music;  // a folder of CoopAndreas
    bool isIn = false;
};

struct SOwnModel
{
    SDictionary dictionary;
    SVenuePiece piece;
    std::wstring path;
};

struct SShown
{
    SVenuePiece* pPiece = nullptr;
    CMatrix matrix;
    float light = 1.0f;
    bool isInSky = false;
};

static bool bRead = false;
static bool bHasFiles = false;
static SDictionary outside;
static std::map<int, SChange> aChanges;
static std::vector<SOutside> aOutside;
static std::vector<SPlace> aPlaces;
static uint32_t nLookedAt = 0;
static std::vector<SZone> aZones;
static std::map<int, SVenuePiece> aTrays;
static std::vector<SOwnModel> aModels;
static std::vector<SShown> aShown;
static std::map<std::string, std::string> aTexts;
static std::map<std::string, std::string> aOptions;
static std::vector<std::string> aSilenced;  // audio zones of the game
static std::vector<std::pair<std::string, std::string>> aRenamed;  // in all the texts
static uintptr_t CRenderer__RenderEverythingBarRoads_ptr;

static std::wstring GetFolder(const wchar_t* name)
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    const std::wstring folder = path;
    const size_t slash = folder.find_last_of(L"\\/");
    return folder.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + L"CoopAndreas\\" + name + L"\\";
}

static std::wstring GetWide(const std::string& name)
{ return std::wstring(name.begin(), name.end()); }

static std::vector<uint8_t> ReadWholeFile(const std::wstring& path)
{
    std::vector<uint8_t> aData;
    if (FILE* pFile = _wfopen(path.c_str(), L"rb"))
    {
        fseek(pFile, 0, SEEK_END);
        const long size = ftell(pFile);
        fseek(pFile, 0, SEEK_SET);
        if (size > 0 && size <= MAX_FILE)
        {
            aData.resize(size);
            aData.resize(fread(aData.data(), 1, size, pFile));
        }
        fclose(pFile);
    }
    return aData;
}

// The list

static std::pair<int, int> GetRange(const std::string& text)
{
    const int first = std::atoi(text.c_str());
    const size_t dash = text.find('-');
    return {first, dash == std::string::npos ? first : std::atoi(text.c_str() + dash + 1)};
}

static bool IsFileName(const std::string& name)
{ return !name.empty() && name.size() < 40 && name.find_first_of("\\/:") == std::string::npos; }

static void ReadLine(const std::string& line)
{
    std::istringstream text(line);
    std::string what;
    text >> what;
    int model = 0;
    if (what == "modelo" || what == "zmodelo")
    {
        SSwap swap;
        if (text >> model >> swap.from >> swap.to && model >= 0 && model <= MAX_MODEL && (what == "modelo" || !aZones.empty()))
        {
            (what == "modelo" ? aChanges : aZones.back().changes)[model].swaps.push_back(swap);
        }
    }
    else if (what == "luz")
    {
        SLight light;
        std::string how;
        if (text >> model >> light.texture >> how >> light.value && model >= 0 && model <= MAX_MODEL)
        {
            light.isMix = how == "mezcla";
            text >> light.part;
            light.value = std::clamp(light.value, 0, 255);
            light.part = std::clamp(light.part, 0, 100);
            (aZones.empty() ? aChanges : aZones.back().changes)[model].lights.push_back(light);
        }
    }
    else if (what == "neon")
    {
        SLight light;
        if (text >> model >> light.texture >> light.neon[0] >> light.neon[1] >> light.neon[2] && model >= 0 && model <= MAX_MODEL)
        {
            light.isNeon = true;
            aChanges[model].lights.push_back(light);
        }
    }
    else if (what == "esconder")
    {
        SHidden hidden;
        if (text >> model >> hidden.triangles >> hidden.vertices && model >= 0 && model <= MAX_MODEL)
        {
            std::string range;
            while (text >> range)
            {
                const std::pair<int, int> vertices = GetRange(range);
                if (vertices.first >= 0 && vertices.first <= vertices.second && vertices.second < hidden.vertices)
                {
                    hidden.ranges.push_back(vertices);
                }
            }
            aChanges[model].hidden.push_back(hidden);
        }
    }
    else if (what == "pieza")
    {
        SOutside piece;
        if (text >> piece.model >> piece.piece.file >> piece.distance && IsFileName(piece.piece.file))
        {
            aOutside.push_back(piece);
        }
    }
    else if (what == "zona")
    {
        SZone zone;
        if (text >> zone.area >> zone.centre.x >> zone.centre.y >> zone.centre.z >> zone.radius >> zone.dictionary.file &&
            IsFileName(zone.dictionary.file))
        {
            aZones.push_back(zone);
        }
    }
    else if (what == "zpieza" || what == "bandeja")
    {
        SVenuePiece piece;
        int tray = 0;
        if (what == "bandeja")
        {
            text >> tray;
        }
        if (text >> piece.file && IsFileName(piece.file) && !aZones.empty())
        {
            if (what == "bandeja")
            {
                aTrays[tray] = piece;
            }
            else
            {
                aZones.back().pieces.push_back(piece);
            }
        }
    }
    else if (what == "zvendedor")
    {
        std::string skin;
        if (text >> model && std::getline(text >> std::ws, skin) && !aZones.empty())
        {
            aZones.back().sellers[model] = skin;
        }
    }
    else if (what == "zmusica")
    {
        std::string folder;
        if (text >> folder && IsFileName(folder) && !aZones.empty())
        {
            aZones.back().music = folder;
        }
    }
    else if (what == "silencio")
    {
        std::string zone;
        if (text >> zone && zone.size() < 8)
        {
            aSilenced.push_back(zone);
        }
    }
    else if (what == "renombrar")
    {
        std::string from;
        std::string to;
        if (text >> from && std::getline(text >> std::ws, to) && from.size() > 3)
        {
            aRenamed.emplace_back(from, to);
        }
    }
    else if (what == "opcion")
    {
        std::string key;
        std::string value;
        if (text >> key && std::getline(text >> std::ws, value))
        {
            aOptions[key] = value;
        }
    }
    else if (what == "texto")
    {
        std::string key;
        std::string value;
        if (text >> key && std::getline(text >> std::ws, value) && key.size() < 8 && value.size() < 60)
        {
            aTexts[key] = value;
        }
    }
}

static void ReadList()
{
    if (bRead)
    {
        return;
    }
    bRead = true;
    const std::vector<uint8_t> aData = ReadWholeFile(GetFolder(L"locales") + L"locales.txt");
    std::istringstream file(std::string(aData.begin(), aData.end()));
    std::string line;
    int lines = 0;
    while (std::getline(file, line))
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        {
            line.pop_back();
        }
        if (!line.empty() && line[0] != '#')
        {
            ReadLine(line);
            lines++;
        }
    }
    outside.file = "afuera.txd";
    bHasFiles = lines > 0;
    CModLog::Write("Locales propios: %d lineas, %u modelos, %u piezas, %u interiores", lines, static_cast<unsigned int>(aChanges.size()),
        static_cast<unsigned int>(aOutside.size()), static_cast<unsigned int>(aZones.size()));
}

bool CVenues::HasFiles()
{
    ReadList();
    return bHasFiles;
}

std::string CVenues::GetOption(const std::string& key)
{
    ReadList();
    const auto it = aOptions.find(key);
    return it == aOptions.end() ? std::string() : it->second;
}

bool CVenues::IsIn(int area)
{ return std::any_of(aZones.begin(), aZones.end(), [area](const SZone& zone) { return zone.isIn && zone.area == area; }); }

std::string CVenues::GetMusic(bool& isIn)
{
    std::string name;
    for (const SZone& zone : aZones)
    {
        if (!zone.music.empty() && (name.empty() || zone.isIn))
        {
            name = zone.music;
            isIn = zone.isIn;
        }
    }
    return name;
}

void CVenues::SilenceGame(bool isSilent)
{
    static bool bWasSilent = false;
    if (!isSilent && !bWasSilent)
    {
        return;
    }
    bWasSilent = isSilent;
    for (const std::string& zone : aSilenced)
    {
        plugin::Call<0x508320, const char*, bool>(zone.c_str(), !isSilent);  // CAudioZones::SwitchAudioZone
    }
}

// The textures and the pieces

static RwStream* OpenStream(std::vector<uint8_t>& aData)
{
    RwMemory memory;
    memory.start = aData.data();
    memory.length = aData.size();
    return RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memory);
}

static bool LoadDictionary(SDictionary& dictionary, const std::wstring& path)
{
    if (dictionary.isTried)
    {
        return dictionary.slot >= 0;
    }
    dictionary.isTried = true;
    const uint32_t startedAt = GetTickCount();
    std::vector<uint8_t> aData = ReadWholeFile(path);
    if (aData.size() < 64 || aData[0] != 0x16 || static_cast<int>(CTxdStore::ms_pTxdPool->GetNoOfFreeSpaces()) < FREE_TXD_SLOTS)
    {
        CModLog::Write("Locales propios: no se puede usar %s", dictionary.file.c_str());
        return false;
    }
    static int number = 0;
    char slotName[20];
    snprintf(slotName, sizeof(slotName), "cooplocal%d", number++);
    const int slot = CTxdStore::AddTxdSlot(slotName);
    RwStream* pStream = OpenStream(aData);
    const bool isLoaded = pStream && CTxdStore::LoadTxd(slot, pStream);
    if (pStream)
    {
        RwStreamClose(pStream, nullptr);
    }
    if (!isLoaded)
    {
        CTxdStore::RemoveTxdSlot(slot);
        CModLog::Write("Locales propios: el juego no pudo leer %s", dictionary.file.c_str());
        return false;
    }
    CTxdStore::AddRef(slot);  // ours, it is never thrown away
    dictionary.slot = slot;
    CModLog::Write("Locales propios: %s cargado en %u ms", dictionary.file.c_str(), static_cast<unsigned int>(GetTickCount() - startedAt));
    return true;
}

static RwTexDictionary* GetDictionary(int slot)
{
    TxdDef* pTxd = slot >= 0 ? CTxdStore::ms_pTxdPool->GetAt(slot) : nullptr;
    return pTxd ? pTxd->m_pRwDictionary : nullptr;
}

static bool LoadPiece(SVenuePiece& piece, const SDictionary& dictionary, const std::wstring& path)
{
    if (piece.isTried)
    {
        return piece.pClump != nullptr;
    }
    piece.isTried = true;
    std::vector<uint8_t> aData = ReadWholeFile(path);
    if (aData.size() < 64 || aData[0] != 0x10 || dictionary.slot < 0)
    {
        CModLog::Write("Locales propios: no se puede usar %s", piece.file.c_str());
        return false;
    }
    if (RwStream* pStream = OpenStream(aData))
    {
        CTxdStore::PushCurrentTxd();
        CTxdStore::SetCurrentTxd(dictionary.slot);
        if (RwStreamFindChunk(pStream, rwID_CLUMP, nullptr, nullptr))
        {
            piece.pClump = RpClumpStreamRead(pStream);
        }
        CTxdStore::PopCurrentTxd();
        RwStreamClose(pStream, nullptr);
    }
    if (!piece.pClump)
    {
        CModLog::Write("Locales propios: el juego no pudo leer %s", piece.file.c_str());
        return false;
    }
    RpClumpForAllAtomics(
        piece.pClump,
        [](RpAtomic* pAtomic, void* pData) -> RpAtomic* {
            SVenuePiece& piece = *static_cast<SVenuePiece*>(pData);
            const RwSphere& sphere = pAtomic->geometry->morphTarget[0].boundingSphere;
            piece.centre = CVector(sphere.center.x, sphere.center.y, sphere.center.z);
            piece.radius = std::max(sphere.radius, 0.1f);
            return pAtomic;
        },
        &piece);
    return true;
}

// The models of the game. Each of them is changed when the game has loaded it

static bool IsSameName(const char* a, const std::string& b)
{ return _stricmp(a, b.c_str()) == 0; }

static void ForEachMaterial(RpGeometry* pGeometry, const std::string& texture, const std::function<void(int, RpMaterial*)>& function)
{
    for (int i = 0; i < pGeometry->matList.numMaterials; i++)
    {
        RpMaterial* pMaterial = pGeometry->matList.materials[i];
        if (pMaterial && pMaterial->texture && IsSameName(pMaterial->texture->name, texture))
        {
            function(i, pMaterial);
        }
    }
}

// the game mixes the colours of the day and the ones of the night, and keeps them with the geometry
struct SExtraColours
{
    RwRGBA* pNight;
    RwRGBA* pDay;
    float balance;
};

static SExtraColours* GetExtraColours(RpGeometry* pGeometry)
{
    const int offset = *reinterpret_cast<int*>(0x8D12BC);  // CCustomBuildingDNPipeline::ms_extraVertColourPluginOffset
    return offset > 0 ? reinterpret_cast<SExtraColours*>(reinterpret_cast<uint8_t*>(pGeometry) + offset) : nullptr;
}

static void LightUp(RpGeometry* pGeometry, const SLight& light)
{
    std::vector<bool> aMaterials(pGeometry->matList.numMaterials);
    bool hasAny = false;
    ForEachMaterial(pGeometry, light.texture,
        [&](int index, RpMaterial*)
        {
            aMaterials[index] = true;
            hasAny = true;
        });
    if (!hasAny || !pGeometry->triangles)
    {
        return;
    }
    std::vector<bool> aVertices(pGeometry->numVertices);
    for (int i = 0; i < pGeometry->numTriangles; i++)
    {
        const RpTriangle& triangle = pGeometry->triangles[i];
        if (triangle.matIndex < aMaterials.size() && aMaterials[triangle.matIndex])
        {
            for (int corner = 0; corner < 3; corner++)
            {
                aVertices[triangle.vertIndex[corner]] = true;
            }
        }
    }

    const auto change = [&](RwRGBA* pColours)
    {
        for (int i = 0; pColours && i < pGeometry->numVertices; i++)
        {
            if (!aVertices[i])
            {
                continue;
            }
            for (RwUInt8* pColour : {&pColours[i].red, &pColours[i].green, &pColours[i].blue})
            {
                *pColour = static_cast<RwUInt8>(light.isMix ? (*pColour * (100 - light.part) + light.value * light.part) / 100
                                                            : std::max(static_cast<int>(*pColour), light.value));
            }
        }
    };
    if (light.isNeon)
    {
        SExtraColours* pExtra = GetExtraColours(pGeometry);
        if (!pExtra || !pExtra->pNight)
        {
            return;
        }
        RpGeometryLock(pGeometry, rpGEOMETRYLOCKPRELIGHT);
        for (int i = 0; i < pGeometry->numVertices; i++)
        {
            RwRGBA& colour = pExtra->pNight[i];
            const int brightness = std::max({colour.red, colour.green, colour.blue});
            if (aVertices[i])
            {
                colour.red = static_cast<RwUInt8>(std::clamp(brightness * light.neon[0] / 255, 0, 255));
                colour.green = static_cast<RwUInt8>(std::clamp(brightness * light.neon[1] / 255, 0, 255));
                colour.blue = static_cast<RwUInt8>(std::clamp(brightness * light.neon[2] / 255, 0, 255));
            }
        }
        pExtra->balance = -5.0f;
        RpGeometryUnlock(pGeometry);
        return;
    }
    RpGeometryLock(pGeometry, rpGEOMETRYLOCKPRELIGHT);
    change(pGeometry->preLitLum);
    if (SExtraColours* pExtra = GetExtraColours(pGeometry))
    {
        change(pExtra->pNight);
        change(pExtra->pDay);
        pExtra->balance = -5.0f;  // so the game mixes them again
    }
    RpGeometryUnlock(pGeometry);
}

static void Hide(RpGeometry* pGeometry, const SHidden& hidden)
{
    if (pGeometry->numTriangles != hidden.triangles || pGeometry->numVertices != hidden.vertices || hidden.ranges.empty() ||
        !pGeometry->morphTarget || !pGeometry->morphTarget[0].verts)
    {
        return;
    }
    RpGeometryLock(pGeometry, rpGEOMETRYLOCKVERTICES);
    RwV3d* aVertices = pGeometry->morphTarget[0].verts;
    const RwV3d place = aVertices[hidden.ranges[0].first];
    for (const std::pair<int, int>& range : hidden.ranges)
    {
        for (int i = range.first; i <= range.second; i++)
        {
            aVertices[i] = place;
        }
    }
    RpGeometryUnlock(pGeometry);
}

struct SApplying
{
    const SChange* pChange;
    RwTexDictionary* pDictionary;
    bool isBack;
};

static RpAtomic* ChangeAtomic(RpAtomic* pAtomic, void* pData)
{
    const SApplying& applying = *static_cast<SApplying*>(pData);
    RpGeometry* pGeometry = pAtomic->geometry;
    if (!pGeometry)
    {
        return pAtomic;
    }
    if (applying.isBack)
    {
        for (const SSwap& swap : applying.pChange->swaps)
        {
            RwTexture* pOld = applying.pDictionary ? RwTexDictionaryFindNamedTexture(applying.pDictionary, swap.from.c_str()) : nullptr;
            ForEachMaterial(pGeometry, swap.to,
                [&](int, RpMaterial* pMaterial)
                {
                    if (pOld)
                    {
                        RpMaterialSetTexture(pMaterial, pOld);
                    }
                });
        }
        return pAtomic;
    }

    for (const SHidden& hidden : applying.pChange->hidden)
    {
        Hide(pGeometry, hidden);
    }
    for (const SLight& light : applying.pChange->lights)
    {
        LightUp(pGeometry, light);
    }
    for (const SSwap& swap : applying.pChange->swaps)
    {
        RwTexture* pNew = applying.pDictionary ? RwTexDictionaryFindNamedTexture(applying.pDictionary, swap.to.c_str()) : nullptr;
        if (pNew)
        {
            ForEachMaterial(pGeometry, swap.from, [&](int, RpMaterial* pMaterial) { RpMaterialSetTexture(pMaterial, pNew); });
        }
    }
    return pAtomic;
}

static void ApplyTo(RwObject* pObject, SApplying& applying)
{
    if (pObject->type == rpATOMIC)
    {
        ChangeAtomic(reinterpret_cast<RpAtomic*>(pObject), &applying);
    }
    else if (pObject->type == rpCLUMP)
    {
        RpClumpForAllAtomics(reinterpret_cast<RpClump*>(pObject), ChangeAtomic, &applying);
    }
}

static void ApplyChanges(std::map<int, SChange>& changes, const SDictionary& dictionary)
{
    RwTexDictionary* pDictionary = GetDictionary(dictionary.slot);
    for (auto& [model, change] : changes)
    {
        CBaseModelInfo* pInfo = CModelInfo::ms_modelInfoPtrs[model];
        RwObject* pObject = pInfo ? pInfo->m_pRwObject : nullptr;
        if (pObject == change.pSeen)
        {
            continue;
        }
        change.pSeen = pObject;
        if (pObject)
        {
            SApplying applying{&change, pDictionary, false};
            ApplyTo(pObject, applying);
        }
    }
}

// what is in an interior is in other ones too, so it is put back
static void TakeBack(SZone& zone)
{
    for (auto& [model, change] : zone.changes)
    {
        CBaseModelInfo* pInfo = CModelInfo::ms_modelInfoPtrs[model];
        if (pInfo && pInfo->m_pRwObject && pInfo->m_pRwObject == change.pSeen)
        {
            SApplying applying{&change, GetDictionary(pInfo->m_nTxdIndex), true};
            ApplyTo(pInfo->m_pRwObject, applying);
        }
        change.pSeen = nullptr;
    }
}

static const CVector& GetViewer()
{ return TheCamera.GetPosition(); }

// Two shops can use the same file
static bool LoadZoneDictionary(SZone& zone)
{
    if (!zone.dictionary.isTried)
    {
        const auto isLoaded = [&](const SZone& other) { return other.dictionary.isTried && other.dictionary.file == zone.dictionary.file; };
        const auto it = std::find_if(aZones.begin(), aZones.end(), isLoaded);
        if (it != aZones.end())
        {
            zone.dictionary = it->dictionary;
        }
    }
    return LoadDictionary(zone.dictionary, GetFolder(L"locales") + GetWide(zone.dictionary.file));
}

static int FindSkin(const std::string& name)
{
    for (int i = 0; i < CCustomSkins::GetCount(); i++)
    {
        if (_wcsicmp(CCustomSkins::GetName(i).c_str(), GetWide(name).c_str()) == 0)
        {
            return i;
        }
    }
    return -1;
}

// Each one sees him with that skin on his own computer, nothing is sent
static void DressSellers()
{
    static constexpr uint32_t PAUSE_MS = 300;
    static uint32_t nDressedAt = 0;
    const auto it = std::find_if(aZones.begin(), aZones.end(), [](const SZone& zone) { return zone.isIn && !zone.sellers.empty(); });
    if (it == aZones.end() || GetTickCount() - nDressedAt < PAUSE_MS || !CPools::ms_pPedPool)
    {
        return;
    }
    nDressedAt = GetTickCount();
    for (int i = 0; i < CPools::ms_pPedPool->m_nSize; i++)
    {
        CPed* pPed = CPools::ms_pPedPool->GetAt(i);
        if (!pPed || pPed->IsPlayer() || !pPed->m_matrix || !pPed->m_pIntelligence || (pPed->GetPosition() - it->centre).Magnitude() > it->radius)
        {
            continue;
        }
        const auto seller = it->sellers.find(pPed->m_nModelIndex);
        if (seller != it->sellers.end())
        {
            CChaosActors::Dress(pPed, FindSkin(seller->second));
        }
    }
}

static void ProcessZones()
{
    for (SZone& zone : aZones)
    {
        // when he goes out the game says that he is already in the street, but the shop is still on the screen for a while
        const bool isHere = (GetViewer() - zone.centre).Magnitude() < zone.radius;
        const bool isIn = isHere && (CGame::currArea == zone.area || zone.isIn);
        if (zone.isIn && !isIn)
        {
            TakeBack(zone);
        }
        zone.isIn = isIn;
        if (isIn && LoadZoneDictionary(zone))
        {
            ApplyChanges(zone.changes, zone.dictionary);
        }
    }
}

static void Prepare()
{
    if (!bHasFiles)
    {
        return;
    }
    if (LoadDictionary(outside, GetFolder(L"locales") + GetWide(outside.file)))
    {
        ApplyChanges(aChanges, outside);
    }
    ProcessZones();
}

// The pieces which aren't in the game

static float GetNight()
{ return std::clamp(*reinterpret_cast<float*>(0x8D12C0), 0.0f, 1.0f); }  // CCustomBuildingDNPipeline::m_fDNBalanceParam

static void SetLight(SVenuePiece& piece, float night, float light)
{
    const float wanted = night + light * 10.0f;
    if (std::abs(piece.shown - wanted) < NIGHT_STEP)
    {
        return;
    }
    piece.shown = wanted;
    const std::pair<float, float> how(night, light);
    RpClumpForAllAtomics(
        piece.pClump,
        [](RpAtomic* pAtomic, void* pData) -> RpAtomic* {
            const auto& how = *static_cast<const std::pair<float, float>*>(pData);
            for (int i = 0; i < pAtomic->geometry->matList.numMaterials; i++)
            {
                RpMaterial* pMaterial = pAtomic->geometry->matList.materials[i];
                // how much of its light is left at night is in the file
                const float part = (1.0f - how.first * (1.0f - std::clamp(pMaterial->surfaceProps.ambient, 0.0f, 1.0f))) * how.second;
                const RwUInt8 value = static_cast<RwUInt8>(std::clamp(part, 0.0f, 1.0f) * 255.0f);
                pMaterial->color = {value, value, value, 255};
            }
            return pAtomic;
        },
        const_cast<std::pair<float, float>*>(&how));
}

static void DrawPiece(SVenuePiece& piece, const CMatrix& matrix, float night, float light)
{
    const CVector centre = matrix * piece.centre;
    if (!piece.pClump || !TheCamera.IsSphereVisible(centre, piece.radius * CVector(matrix.right).Magnitude()))
    {
        return;
    }
    RwMatrix place{};
    place.right = {matrix.right.x, matrix.right.y, matrix.right.z};
    place.up = {matrix.up.x, matrix.up.y, matrix.up.z};
    place.at = {matrix.at.x, matrix.at.y, matrix.at.z};
    place.pos = {matrix.pos.x, matrix.pos.y, matrix.pos.z};
    RwMatrixUpdate(&place);
    RwFrameTransform(static_cast<RwFrame*>(piece.pClump->object.parent), &place, rwCOMBINEREPLACE);
    SetLight(piece, night, light);
    RpClumpRender(piece.pClump);
}

static void FindPlaces()
{
    static CVector lookedFrom;
    static int nLookedArea = 0;
    const uint32_t now = GetTickCount();
    const bool isElsewhere = CGame::currArea != nLookedArea || (lookedFrom - GetViewer()).Magnitude() > 60.0f;  // through a door
    if (now - nLookedAt < LOOK_MS && !isElsewhere)
    {
        return;
    }
    nLookedAt = now;
    nLookedArea = CGame::currArea;
    lookedFrom = GetViewer();
    aPlaces.clear();
    if (CGame::currArea != 0 || !CPools::ms_pBuildingPool)
    {
        return;
    }
    for (int i = 0; i < CPools::ms_pBuildingPool->m_nSize; i++)
    {
        CBuilding* pBuilding = CPools::ms_pBuildingPool->GetAt(i);
        if (!pBuilding)
        {
            continue;
        }
        for (size_t piece = 0; piece < aOutside.size(); piece++)
        {
            if (pBuilding->m_nModelIndex != aOutside[piece].model ||
                (pBuilding->GetPosition() - GetViewer()).Magnitude() > aOutside[piece].distance + 150.0f)
            {
                continue;
            }
            SPlace place;
            place.piece = piece;
            if (pBuilding->m_matrix)
            {
                place.matrix = *pBuilding->m_matrix;
            }
            else
            {
                place.matrix.SetRotateZ(pBuilding->m_placement.m_fHeading);
                place.matrix.pos = pBuilding->GetPosition();
            }
            aPlaces.push_back(place);
        }
    }
}

static bool HasAnythingToDraw()
{
    return !aShown.empty() || !aPlaces.empty() ||
           std::any_of(aZones.begin(), aZones.end(), [](const SZone& zone) { return zone.isIn && !zone.pieces.empty(); });
}

static void DrawPieces()
{
    if (bHasFiles)
    {
        FindPlaces();
    }
    if (!HasAnythingToDraw())
    {
        return;
    }
    void* pCull = nullptr;
    RwRenderStateGet(rwRENDERSTATECULLMODE, &pCull);
    RwRenderStateSet(rwRENDERSTATECULLMODE, reinterpret_cast<void*>(rwCULLMODECULLNONE));

    const float night = GetNight();
    for (const SPlace& place : aPlaces)
    {
        SOutside& piece = aOutside[place.piece];
        if (CGame::currArea == 0 && (place.matrix.pos - GetViewer()).Magnitude() < piece.distance &&
            LoadPiece(piece.piece, outside, GetFolder(L"locales") + GetWide(piece.piece.file)))
        {
            DrawPiece(piece.piece, place.matrix, night, 1.0f);
        }
    }
    CMatrix still;
    still.SetUnity();
    for (SZone& zone : aZones)
    {
        for (SVenuePiece& piece : zone.pieces)
        {
            if (zone.isIn && LoadPiece(piece, zone.dictionary, GetFolder(L"locales") + GetWide(piece.file)))
            {
                DrawPiece(piece, still, 0.0f, 1.0f);
            }
        }
    }
    for (const SShown& shown : aShown)
    {
        void* pFog = nullptr;
        if (shown.isInSky)
        {
            RwRenderStateGet(rwRENDERSTATEFOGENABLE, &pFog);
            RwRenderStateSet(rwRENDERSTATEFOGENABLE, reinterpret_cast<void*>(FALSE));
        }
        DrawPiece(*shown.pPiece, shown.matrix, 0.0f, shown.light);
        if (shown.isInSky)
        {
            RwRenderStateSet(rwRENDERSTATEFOGENABLE, pFog);
        }
    }

    RwRenderStateSet(rwRENDERSTATECULLMODE, pCull);
    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
}

void CVenues::ShowTray(int tray, const CMatrix& matrix)
{
    const auto it = aTrays.find(tray);
    if (it == aTrays.end())
    {
        return;
    }
    for (SZone& zone : aZones)
    {
        if (zone.isIn && LoadPiece(it->second, zone.dictionary, GetFolder(L"locales") + GetWide(it->second.file)))
        {
            aShown.push_back({&it->second, matrix, 1.0f, false});
            return;
        }
    }
}

int CVenues::LoadModel(const wchar_t* folder, const wchar_t* name)
{
    if (aModels.capacity() == 0)
    {
        aModels.reserve(16);  // aShown points to them
    }
    const std::wstring path = GetFolder(folder) + name;
    for (size_t i = 0; i < aModels.size(); i++)
    {
        if (aModels[i].path == path)
        {
            return aModels[i].piece.pClump ? static_cast<int>(i) : -1;
        }
    }
    if (aModels.size() >= aModels.capacity())
    {
        return -1;
    }
    SOwnModel model;
    model.path = path;
    model.dictionary.file = model.piece.file = std::string(path.end() - wcslen(name), path.end());
    aModels.push_back(model);
    SOwnModel& added = aModels.back();
    return LoadDictionary(added.dictionary, path + L".txd") && LoadPiece(added.piece, added.dictionary, path + L".dff")
               ? static_cast<int>(aModels.size()) - 1
               : -1;
}

RwTexture* CVenues::LoadPicture(const wchar_t* folder, const wchar_t* file, const char* name)
{
    static std::map<std::wstring, SDictionary> aPictures;
    const std::wstring path = GetFolder(folder) + file + L".txd";
    SDictionary& dictionary = aPictures[path];
    if (dictionary.file.empty())
    {
        dictionary.file = std::string(file, file + wcslen(file));
    }
    RwTexDictionary* pTextures = LoadDictionary(dictionary, path) ? GetDictionary(dictionary.slot) : nullptr;
    return pTextures ? RwTexDictionaryFindNamedTexture(pTextures, name) : nullptr;
}

void CVenues::ShowModel(int model, const CMatrix& matrix, float light, bool isInSky)
{
    if (model >= 0 && model < static_cast<int>(aModels.size()) && aModels[model].piece.pClump)
    {
        aShown.push_back({&aModels[model].piece, matrix, light, isInSky});
    }
}

// The names of what they sell. The game looks for them in a list which is in order

struct SText
{
    char* pText;
    uint32_t hash;
};

struct STextKeys
{
    SText* aKeys;
    uint32_t count;
};

static uint32_t GetTextHash(const std::string& key)
{
    uint32_t hash = 0xFFFFFFFF;
    for (char letter : key)
    {
        hash ^= static_cast<uint8_t>(letter);
        for (int bit = 0; bit < 8; bit++)
        {
            hash = hash & 1 ? hash >> 1 ^ 0xEDB88320 : hash >> 1;
        }
    }
    return hash;
}

// The old name of a shop, wherever it is written
static void Rename(std::vector<SText>& aKeys)
{
    static std::list<std::string> aOwn;  // the game keeps the pointers
    int count = 0;
    for (SText& key : aKeys)
    {
        for (const auto& [from, to] : aRenamed)
        {
            const char* pFound = key.pText ? strstr(key.pText, from.c_str()) : nullptr;
            if (!pFound)
            {
                continue;
            }
            std::string text(key.pText);
            for (size_t place = text.find(from); place != std::string::npos; place = text.find(from, place + to.size()))
            {
                text.replace(place, from.size(), to);
            }
            aOwn.push_back(text);
            key.pText = aOwn.back().data();
            count++;
        }
    }
    CModLog::Write("Locales propios: %d textos con otro nombre", count);
}

static void ChangeTexts()
{
    static uint32_t nCheckedAt = 0;
    static const SText* pChanged = nullptr;
    STextKeys& keys = *reinterpret_cast<STextKeys*>(0xC1B340);  // TheText, the first thing in it is the list
    if (GetTickCount() - nCheckedAt < 1000 || !keys.aKeys || keys.count < 1000 || keys.count > 30000 || keys.aKeys == pChanged)
    {
        return;
    }
    nCheckedAt = GetTickCount();

    std::vector<SText> aNew(keys.aKeys, keys.aKeys + keys.count);
    for (auto& [key, value] : aTexts)
    {
        const uint32_t hash = GetTextHash(key);
        const auto it = std::lower_bound(aNew.begin(), aNew.end(), hash, [](const SText& text, uint32_t hash) { return text.hash < hash; });
        if (it != aNew.end() && it->hash == hash)
        {
            it->pText = value.data();
        }
        else
        {
            aNew.insert(it, {value.data(), hash});
        }
    }
    if (!aRenamed.empty())
    {
        Rename(aNew);
    }
    // the game frees it when it changes the language, so it has to be from its own memory
    SText* aOwn = static_cast<SText*>(plugin::CallAndReturn<void*, 0x82119A, size_t>(aNew.size() * sizeof(SText)));
    if (!aOwn)
    {
        return;
    }
    std::copy(aNew.begin(), aNew.end(), aOwn);
    plugin::Call<0x8213AE, void*>(keys.aKeys);
    keys.aKeys = aOwn;
    keys.count = static_cast<uint32_t>(aNew.size());
    pChanged = aOwn;
    CModLog::Write("Locales propios: %u nombres puestos", static_cast<unsigned int>(aTexts.size()));
}

static void __cdecl CRenderer__RenderEverythingBarRoads_Hook()
{
    CScriptGuard::Draw("los locales", Prepare);
    plugin::CallDyn(CRenderer__RenderEverythingBarRoads_ptr);
    CScriptGuard::Draw("las piezas de los locales", DrawPieces);
}

void CVenues::Init()
{
    ReadList();
    CRenderer__RenderEverythingBarRoads_ptr = injector::GetBranchDestination(0x53DFDD).as_int();
    patch::RedirectCall(0x53DFDD, CRenderer__RenderEverythingBarRoads_Hook);
}

void CVenues::Process()
{
    aShown.clear();
    if (!aTexts.empty() || !aRenamed.empty())
    {
        ChangeTexts();
    }
    CScriptGuard::Draw("los vendedores", DressSellers);
}
