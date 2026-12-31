#include "stdafx.h"
#include "CMapSkin.h"
#include "CModLog.h"
#include "CVenues.h"
#include <CEntryExitManager.h>
#include <CRestart.h>
#include <CTxdStore.h>
#include <fstream>
#include <sstream>

static constexpr const char* MAP_FILE = "CoopAndreas\\mapa\\mapa.img";  // the game only has got place for 39 letters
static constexpr int MAP_IMAGES = 8;
static constexpr int FIRST_TXD = 20000;  // of the models of the streaming
static constexpr uint32_t MAX_PIECES = 200;
static constexpr float INDOORS = 900.0f;  // m, the interiors are higher

struct SIcon
{
    std::string name;  // of the picture
    int sprite = 0;    // of the game, if it isn't one of ours
    RwTexture* pPicture = nullptr;
    CVector position;
};

struct SMapPiece
{
    int slot = 0;
    uint32_t place = 0;
    uint32_t size = 0;
};

static std::vector<SIcon> aIcons;
static std::vector<SMapPiece> aPieces;
static int nImage = -1;

// The pieces of the map. They are read by the game when it needs them, only from another file

static void ReadMap()
{
#pragma pack(push, 1)
    struct SEntry
    {
        uint32_t place;
        uint16_t size;
        uint16_t sizeInFile;
        char name[24];
    };
#pragma pack(pop)
    std::ifstream file(MAP_FILE, std::ios::binary);
    char magic[4]{};
    uint32_t count = 0;
    if (!file.read(magic, sizeof(magic)) || memcmp(magic, "VER2", 4) != 0 || !file.read(reinterpret_cast<char*>(&count), sizeof(count)) || count > MAX_PIECES)
    {
        return;
    }
    std::vector<SEntry> aEntries(count);
    if (!file.read(reinterpret_cast<char*>(aEntries.data()), static_cast<std::streamsize>(count * sizeof(SEntry))))
    {
        return;
    }
    file.close();

    const int image = CStreaming::AddImageToList(MAP_FILE, true);
    if (image <= 0 || image >= MAP_IMAGES || _stricmp(CStreaming::ms_files[image].m_szName, MAP_FILE) != 0 || CStreaming::ms_files[image].m_StreamHandle == 0)
    {
        CModLog::Write("El mapa: el juego no tiene lugar para otro archivo");
        return;
    }
    nImage = image;
    for (SEntry& entry : aEntries)
    {
        entry.name[sizeof(entry.name) - 1] = 0;
        std::string name = entry.name;
        name = name.substr(0, name.find('.'));
        const int slot = name.compare(0, 5, "radar") == 0 ? CTxdStore::FindTxdSlot(name.c_str()) : -1;
        if (slot >= 0)
        {
            aPieces.push_back({slot, entry.place, entry.size});
        }
    }
    CModLog::Write("El mapa: %d pedazos nuevos", static_cast<int>(aPieces.size()));
}

// the game may have read its own list again, when another game is loaded
static void SetMap()
{
    for (const SMapPiece& piece : aPieces)
    {
        CStreamingInfo& info = CStreaming::ms_aInfoForModel[FIRST_TXD + piece.slot];
        if (info.m_nImgId == nImage && info.m_nCdPosn == piece.place)
        {
            continue;
        }
        if (info.m_nLoadState == LOADSTATE_LOADED)
        {
            CStreaming::RemoveModel(FIRST_TXD + piece.slot);  // the old one
        }
        if (info.m_nLoadState != LOADSTATE_NOT_LOADED)
        {
            continue;  // it is just being read, the next time
        }
        info.m_nImgId = static_cast<unsigned char>(nImage);
        info.m_nCdPosn = piece.place;
        info.m_nCdSize = piece.size;
        info.m_nNextIndexOnCd = -1;
    }
}

// The icons

static int FindSprite(const std::string& name)
{
    static const std::pair<const char*, int> aNames[] = {{"policia", RADAR_SPRITE_POLICE}, {"hospital", RADAR_SPRITE_HOSTPITAL},
        {"boliche", RADAR_SPRITE_DATEDISCO}, {"bar", RADAR_SPRITE_DATEDRINK}, {"comida", RADAR_SPRITE_DATEFOOD}, {"peluqueria", RADAR_SPRITE_BARBERS},
        {"pizza", RADAR_SPRITE_PIZZA}, {"aeropuerto", RADAR_SPRITE_AIRYARD}, {"barco", RADAR_SPRITE_BOATYARD}, {"bomberos", RADAR_SPRITE_FIRE},
        {"carrera", RADAR_SPRITE_FLAG}, {"gimnasio", RADAR_SPRITE_GYM}, {"auto", RADAR_SPRITE_IMPOUND}, {"pregunta", RADAR_SPRITE_QMARK}};
    for (const auto& known : aNames)
    {
        if (name == known.first)
        {
            return known.second;
        }
    }
    return -1;
}

static void AddIcon(const std::string& name, const CVector& position)
{
    if (aIcons.size() >= 250)
    {
        return;
    }
    SIcon icon;
    icon.name = name;
    icon.sprite = FindSprite(name);
    icon.position = position;
    if (icon.sprite < 0)
    {
        icon.sprite = RADAR_SPRITE_WAYPOINT;
        icon.pPicture = CVenues::LoadPicture(L"mapa", L"iconos", ("radar_" + name).c_str());
        if (!icon.pPicture)
        {
            return;
        }
    }
    aIcons.push_back(icon);
}

// Lines like "store entrada X7_11S", "train 1434.1 2624.5" or "policia reaparecer"
static void ReadIcons()
{
    std::ifstream file("CoopAndreas\\mapa\\iconos.txt");
    std::string line;
    while (std::getline(file, line))
    {
        std::istringstream words(line);
        std::string name;
        std::string what;
        if (!(words >> name >> what) || name[0] == '#')
        {
            continue;
        }
        if (what == "entrada")
        {
            std::string door;
            words >> door;
            const auto* pPool = CEntryExitManager::mp_poolEntryExits;
            for (int i = 0; pPool && i < pPool->m_nSize; i++)
            {
                const CEntryExit* pEntry = CEntryExitManager::mp_poolEntryExits->GetAt(i);
                if (pEntry && pEntry->m_fEntranceZ < INDOORS && _strnicmp(pEntry->m_szName, door.c_str(), sizeof(pEntry->m_szName)) == 0)
                {
                    AddIcon(name, CVector((pEntry->m_recEntrance.left + pEntry->m_recEntrance.right) * 0.5f,
                                      (pEntry->m_recEntrance.top + pEntry->m_recEntrance.bottom) * 0.5f, pEntry->m_fEntranceZ));
                }
            }
        }
        else if (what == "reaparecer")
        {
            const bool isPolice = name == "policia";
            const int count = std::clamp<int>(isPolice ? CRestart::NumberOfPoliceRestarts : CRestart::NumberOfHospitalRestarts, 0, 10);
            const CVector* pPoints = isPolice ? CRestart::PoliceRestartPoints : CRestart::HospitalRestartPoints;
            for (int i = 0; i < count; i++)
            {
                AddIcon(name, pPoints[i]);
            }
        }
        else
        {
            CVector position(0.0f, 0.0f, 10.0f);
            position.x = strtof(what.c_str(), nullptr);
            if (words >> position.y)
            {
                AddIcon(name, position);
            }
        }
    }
    CModLog::Write("El mapa: %d iconos nuevos", static_cast<int>(aIcons.size()));
}

void CMapSkin::Process()
{
    static constexpr uint32_t LOOK_MS = 4000;
    static bool bMapRead = false;
    static bool bIconsRead = false;
    static uint32_t nSetAt = 0;
    static uint32_t nBeganAt = GetTickCount();
    if (!bMapRead)
    {
        bMapRead = true;
        ReadMap();
    }
    if (nImage > 0 && (nSetAt == 0 || GetTickCount() - nSetAt > LOOK_MS))
    {
        nSetAt = std::max<uint32_t>(GetTickCount(), 1);
        SetMap();
    }
    // the main script has to say first where the hospitals are
    if (!bIconsRead && GetTickCount() - nBeganAt > 5000 && FindPlayerPed(0))
    {
        bIconsRead = true;
        ReadIcons();
    }
}

void CMapSkin::DrawIcon(const CVector& position, int sprite, bool isAlways, RwTexture* pPicture)
{
    CVector2D radar;
    CRadar::TransformRealWorldPointToRadarSpace(radar, CVector2D(position.x, position.y));
    if (isAlways)
    {
        CRadar::LimitRadarPoint(radar);
    }
    else if (!FrontEndMenuManager.m_bDrawRadarOrMap && radar.x * radar.x + radar.y * radar.y > 0.98f)
    {
        return;
    }
    CVector2D screen;
    CRadar::TransformRadarPointToScreenSpace(screen, radar);
    CSprite2d& picture = CRadar::RadarBlipSprites[sprite];
    RwTexture* pBefore = picture.m_pTexture;
    if (pPicture)
    {
        picture.m_pTexture = pPicture;
    }
    CRadar::DrawRadarSprite(static_cast<unsigned short>(sprite), screen.x, screen.y, 255);
    picture.m_pTexture = pBefore;
}

void CMapSkin::Draw()
{
    if (CGame::currArea != 0 && !FrontEndMenuManager.m_bDrawRadarOrMap)
    {
        return;
    }
    for (const SIcon& icon : aIcons)
    {
        DrawIcon(icon.position, icon.sprite, false, icon.pPicture);
    }
}
