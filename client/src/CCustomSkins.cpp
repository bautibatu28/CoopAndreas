#include "stdafx.h"
#include "CCustomSkins.h"
#include "CModLog.h"
#include "CSkinFile.h"
#include "CUnicode.h"
#include "UI/CMenuIcons.h"
#include <CPedModelInfo.h>

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#include "images/stb_image.h"

static constexpr int LIKE_MODEL = 7;       // MALE01, the custom ones behave like him
static constexpr int LAST_MODEL = 19999;   // the game has nothing after 18630
static constexpr int FIRST_MODEL = 18700;
static constexpr size_t MAX_SKINS = 64;
static constexpr size_t MAX_HIDDEN = 8;
static constexpr long MAX_FILE = 64 * 1024 * 1024;
static constexpr int FREE_TXD_SLOTS = 16;  // not less, the game needs some of them

struct SCustomSkin
{
    std::wstring name;
    std::wstring path;  // without the extension
    uint32_t hash = 0;
    int model = 0;
    bool isLoaded = false;
    bool hasFailed = false;
    bool isFaceLoaded = false;
    RwRaster* pFace = nullptr;
};

static std::vector<SCustomSkin> aCustomSkins;  // the last ones aren't shown in the menu
static int nHidden = 0;
static int nAliens = 0;  // the first ones of the hidden ones

static std::wstring GetFolder(const wchar_t* folderName)
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    std::wstring folder = path;
    size_t slash = folder.find_last_of(L"\\/");
    return folder.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + L"CoopAndreas\\" + folderName + L"\\";
}

static std::vector<uint8_t> ReadWholeFile(const std::wstring& path)
{
    std::vector<uint8_t> aData;
    FILE* pFile = _wfopen(path.c_str(), L"rb");
    if (!pFile)
    {
        return aData;
    }
    fseek(pFile, 0, SEEK_END);
    const long size = ftell(pFile);
    fseek(pFile, 0, SEEK_SET);
    if (size > 0 && size <= MAX_FILE)
    {
        aData.resize(size);
        aData.resize(fread(aData.data(), 1, size, pFile));
    }
    fclose(pFile);
    return aData;
}

static std::wstring GetLowerCase(std::wstring text)
{
    for (wchar_t& letter : text)
    {
        letter = letter >= L'A' && letter <= L'Z' ? static_cast<wchar_t>(letter + 32) : letter;
    }
    return text;
}

static uint32_t GetNameHash(const std::wstring& name)
{
    uint32_t hash = 2166136261u;
    for (wchar_t letter : GetLowerCase(name))
    {
        hash = (hash ^ (letter & 0xFF)) * 16777619u;
        hash = (hash ^ (letter >> 8 & 0xFF)) * 16777619u;
    }
    return hash != 0 ? hash : 1;
}

// in the order of the names
static void AddFolder(const std::wstring& folder, const wchar_t* pattern, size_t maxCount)
{
    std::vector<SCustomSkin> aFound;
    WIN32_FIND_DATAW found{};
    HANDLE hFind = FindFirstFileW((folder + pattern).c_str(), &found);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        std::wstring file = found.cFileName;
        if ((found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 || file.size() < 5)
        {
            continue;
        }
        SCustomSkin skin;
        skin.name = file.substr(0, file.size() - 4);
        skin.path = folder + skin.name;
        skin.hash = GetNameHash(skin.name);
        aFound.push_back(skin);
    } while (aFound.size() < maxCount && FindNextFileW(hFind, &found));
    FindClose(hFind);

    std::sort(aFound.begin(), aFound.end(),
        [](const SCustomSkin& a, const SCustomSkin& b) { return GetLowerCase(a.name) < GetLowerCase(b.name); });
    aCustomSkins.insert(aCustomSkins.end(), aFound.begin(), aFound.end());
}

void CCustomSkins::Find()
{
    static bool bDone = false;
    if (bDone)
    {
        return;
    }
    bDone = true;

    AddFolder(GetFolder(L"skins"), L"*.dff", MAX_SKINS);
    const size_t visible = aCustomSkins.size();
    // the ones of the laboratory
    AddFolder(GetFolder(L"caos"), L"alien*.dff", MAX_HIDDEN);
    nAliens = static_cast<int>(aCustomSkins.size() - visible);
    // and whoever lives on the mountain
    AddFolder(GetFolder(L"caos"), L"bigfoot.dff", 1);
    AddFolder(GetFolder(L"caos"), L"yeti.dff", 1);
    // the ones of the errand
    AddFolder(GetFolder(L"caos"), L"vagabundo.dff", 1);
    AddFolder(GetFolder(L"caos"), L"muerto*.dff", 4);
    // and of the president
    AddFolder(GetFolder(L"caos"), L"presidente.dff", 1);
    AddFolder(GetFolder(L"caos"), L"secta*.dff", 4);
    nHidden = static_cast<int>(aCustomSkins.size() - visible);

    int model = LAST_MODEL;
    for (size_t i = 0; i < aCustomSkins.size();)
    {
        while (model >= FIRST_MODEL && CModelInfo::ms_modelInfoPtrs[model])
        {
            model--;
        }
        if (model < FIRST_MODEL)
        {
            nHidden = std::max(nHidden - static_cast<int>(aCustomSkins.size() - i), 0);
            nAliens = std::min(nAliens, nHidden);
            aCustomSkins.resize(i);
            break;
        }
        SCustomSkin& skin = aCustomSkins[i++];
        skin.model = model--;
        std::replace(skin.name.begin(), skin.name.end(), L'_', L' ');
        skin.name[0] = static_cast<wchar_t>(skin.name[0] >= L'a' && skin.name[0] <= L'z' ? skin.name[0] - 32 : skin.name[0]);
    }
    CModLog::Write("Skins propias: %d, aliens: %d, otros: %d", GetCount(), nAliens, nHidden - nAliens);
}

int CCustomSkins::GetCount()
{ return static_cast<int>(aCustomSkins.size()) - nHidden; }

int CCustomSkins::FindSuit(int index)
{
    if (index < 0)
    {
        return -1;
    }
    for (int i = 0; i < GetCount(); i++)
    {
        if (_wcsicmp(GetName(i).c_str(), (GetName(index) + L" traje").c_str()) == 0)
        {
            return i;
        }
    }
    return index;
}

int CCustomSkins::GetAlien(int variant)
{ return nAliens > 0 ? GetCount() + variant % nAliens : -1; }

int CCustomSkins::FindHidden(const wchar_t* name)
{
    for (int i = GetCount() + nAliens; i < static_cast<int>(aCustomSkins.size()); i++)
    {
        if (_wcsicmp(aCustomSkins[i].name.c_str(), name) == 0)
        {
            return i;
        }
    }
    return -1;
}

const std::wstring& CCustomSkins::GetName(int index)
{ return aCustomSkins[index].name; }

int CCustomSkins::GetModel(int index)
{ return aCustomSkins[index].model; }

uint32_t CCustomSkins::GetHash(int index)
{ return aCustomSkins[index].hash; }

bool CCustomSkins::HasFailed(int index)
{ return aCustomSkins[index].hasFailed; }

int CCustomSkins::FindByModel(int model)
{
    for (int i = 0; i < static_cast<int>(aCustomSkins.size()); i++)
    {
        if (aCustomSkins[i].model == model)
        {
            return i;
        }
    }
    return -1;
}

int CCustomSkins::FindByHash(uint32_t hash)
{
    for (int i = 0; i < static_cast<int>(aCustomSkins.size()); i++)
    {
        if (aCustomSkins[i].hash == hash)
        {
            return i;
        }
    }
    return -1;
}

static RwStream* OpenStream(std::vector<uint8_t>& aData)
{
    RwMemory memory;
    memory.start = aData.data();
    memory.length = aData.size();
    return RwStreamOpen(rwSTREAMMEMORY, rwSTREAMREAD, &memory);
}

// null - all right
static const char* LoadModel(SCustomSkin& skin)
{
    std::vector<uint8_t> aModel = ReadWholeFile(skin.path + L".dff");
    std::vector<uint8_t> aTextures = ReadWholeFile(skin.path + L".txd");
    if (const char* pProblem = CSkinFile::CheckModel(aModel))
    {
        return pProblem;
    }
    if (const char* pProblem = CSkinFile::CheckTextures(aTextures))
    {
        return pProblem;
    }
    CBaseModelInfo* pLike = CModelInfo::ms_modelInfoPtrs[LIKE_MODEL];
    if (!pLike || CModelInfo::ms_modelInfoPtrs[skin.model] ||
        static_cast<int>(CTxdStore::ms_pTxdPool->GetNoOfFreeSpaces()) < FREE_TXD_SLOTS)
    {
        return "no hay lugar en el juego";
    }

    char slotName[20];
    snprintf(slotName, sizeof(slotName), "coopskin%d", skin.model);
    const int slot = CTxdStore::AddTxdSlot(slotName);
    RwStream* pStream = OpenStream(aTextures);
    const bool hasTextures = pStream && CTxdStore::LoadTxd(slot, pStream);
    if (pStream)
    {
        RwStreamClose(pStream, nullptr);
    }
    if (!hasTextures)
    {
        CTxdStore::RemoveTxdSlot(slot);
        return "el juego no pudo leer el txd";
    }
    CTxdStore::AddRef(slot);  // ours, it is never thrown away

    RpClump* pClump = nullptr;
    pStream = OpenStream(aModel);
    if (pStream)
    {
        CTxdStore::PushCurrentTxd();
        CTxdStore::SetCurrentTxd(slot);
        if (RwStreamFindChunk(pStream, rwID_CLUMP, nullptr, nullptr))
        {
            pClump = RpClumpStreamRead(pStream);
        }
        CTxdStore::PopCurrentTxd();
        RwStreamClose(pStream, nullptr);
    }
    if (!pClump)
    {
        return "el juego no pudo leer el dff";
    }

    // not from the store of the game, there is no room in it
    void* pMemory = operator new(sizeof(CPedModelInfo));
    memcpy(pMemory, static_cast<CPedModelInfo*>(pLike), sizeof(CPedModelInfo));
    CPedModelInfo* pInfo = static_cast<CPedModelInfo*>(pMemory);
    pInfo->m_nKey = skin.hash;
    pInfo->m_nRefCount = 1;  // ours
    pInfo->m_nTxdIndex = static_cast<short>(slot);
    pInfo->m_nNum2dEffects = 0;
    pInfo->bHasBeenPreRendered = false;
    pInfo->m_pRwObject = nullptr;
    pInfo->m_pHitColModel = nullptr;
    CModelInfo::ms_modelInfoPtrs[skin.model] = pInfo;
    plugin::CallMethod<0x4C7340, CPedModelInfo*, RpClump*>(pInfo, pClump);  // CPedModelInfo::SetClump
    return nullptr;
}

bool CCustomSkins::Load(int index)
{
    SCustomSkin& skin = aCustomSkins[index];
    if (skin.isLoaded || skin.hasFailed)
    {
        return skin.isLoaded;
    }
    const uint32_t startedAt = GetTickCount();
    const char* pProblem = LoadModel(skin);
    skin.isLoaded = !pProblem;
    skin.hasFailed = !skin.isLoaded;
    if (pProblem)
    {
        CModLog::Write("La skin \"%s\" no se puede usar: %s", CUnicode::ConvertUtf16ToUtf8(skin.name).c_str(), pProblem);
        CChat::AddMessage("{ff9a9a}La skin " + CUnicode::ConvertUtf16ToUtf8(skin.name) + " no se puede usar, mir\xC3\xA1 CoopAndreas_log.txt");
    }
    else
    {
        CModLog::Write("Skin propia cargada: %s (modelo %d, %u ms)", CUnicode::ConvertUtf16ToUtf8(skin.name).c_str(), skin.model,
            static_cast<unsigned int>(GetTickCount() - startedAt));
    }
    return skin.isLoaded;
}

RwRaster* CCustomSkins::GetFace(int index)
{
    static constexpr int FACE_SIZE = 96;
    SCustomSkin& skin = aCustomSkins[index];
    if (skin.isFaceLoaded)
    {
        return skin.pFace;
    }
    skin.isFaceLoaded = true;
    for (const wchar_t* extension : {L".png", L".jpg"})
    {
        const std::vector<uint8_t> aData = ReadWholeFile(skin.path + extension);
        int width = 0;
        int height = 0;
        int channels = 0;
        if (aData.empty() || !stbi_info_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels) ||
            width < 8 || height < 8 || width > 4096 || height > 4096)
        {
            continue;
        }
        stbi_uc* pPixels = stbi_load_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels, 4);
        if (!pPixels)
        {
            continue;
        }
        const int size = std::min(width, height);
        const int left = (width - size) / 2;
        const int top = (height - size) / 2;
        std::vector<uint32_t> aPixels(static_cast<size_t>(size) * size);
        for (int y = 0; y < size; y++)
        {
            for (int x = 0; x < size; x++)
            {
                const stbi_uc* pPixel = pPixels + (static_cast<size_t>(top + y) * width + left + x) * 4;
                aPixels[static_cast<size_t>(y) * size + x] =
                    static_cast<uint32_t>(pPixel[3]) << 24 | pPixel[0] << 16 | pPixel[1] << 8 | pPixel[2];
            }
        }
        stbi_image_free(pPixels);
        skin.pFace = CMenuIcons::CreateRaster(aPixels.data(), size, size, FACE_SIZE, FACE_SIZE);
        break;
    }
    return skin.pFace;
}
