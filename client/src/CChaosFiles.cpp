#include "stdafx.h"
#include "CChaosFiles.h"
#include "CModLog.h"
#include "CRadioProgram.h"
#include "CUnicode.h"
#include "UI/CMenuIcons.h"
#include <atomic>
#include <cwctype>
#include <map>
#include <thread>

#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
#include "images/stb_image.h"

static constexpr const wchar_t* aNames[FILE_COUNT] = {
    L"llamada-racca", L"llamada-gemidos", L"llamada-pizarra", L"llamada-ayudador", L"llamada-banco", L"llamada-premio",
    L"llamada-pizza", L"llamada-mama", L"llamada-ejercito", L"llamada-deuda", L"llamada-elegido", L"elegido-matalo", L"racca",
    L"punal", L"llamada-chicas", L"llamada-fan", L"llamada-encuesta", L"llamada-espera", L"llamada-remis", L"llamada-paquete",
    L"llamada-taller", L"llamada-ovni", L"fan", L"perdiste", L"espera-musica", L"ovni",
    L"bigfoot-habla", L"mono-grunido1", L"mono-grunido2", L"mono-golpe", L"mono-cae", L"mono-rugido", L"mono-lejos", L"yeti-1", L"yeti-2",
    L"yeti-3", L"yeti-4", L"yeti-5", L"yeti-6", L"yeti-7", L"yeti-8", L"llamada-monte",
    L"vagabundo-1", L"vagabundo-2", L"vagabundo-3", L"vagabundo-4", L"vagabundo-5", L"vagabundo-6", L"vagabundo-7", L"vagabundo-8",
    L"vagabundo-9", L"vagabundo-10", L"vagabundo-11", L"vagabundo-12", L"vagabundo-13", L"vecino", L"cura-1", L"cura-2", L"hippie-1",
    L"hippie-2", L"reportero-1", L"reportero-2", L"reportero-3", L"reportero-4", L"guardia", L"soja-1", L"soja-2", L"noticia-1",
    L"noticia-2", L"noticia-3", L"noticia-4", L"presi-1", L"presi-2", L"presi-3", L"presi-4", L"presi-5", L"presi-6", L"presi-7", L"presi-8",
    L"presi-9", L"presi-10", L"presi-11", L"presi-12", L"presi-13", L"presi-14", L"custodio-1", L"custodio-2", L"custodio-3", L"custodio-4", L"custodio-5",
    L"custodio-6", L"custodio-7", L"custodio-8", L"custodio-9", L"secta-1", L"secta-2", L"secta-3", L"secta-4", L"noticia-5",
    L"maldito-fondo", L"maldito-campana", L"maldito-susurro1", L"maldito-susurro2", L"muerto-1", L"muerto-2", L"muerto-3", L"muerto-4",
    L"muerto-cae", L"pala-1", L"pala-2", L"fritura",
    L"arania", L"arania-paso1", L"arania-paso2", L"arania-paso3", L"arania-paso4", L"arania-paso5", L"arania-paso6", L"arania-acecha", L"arania-amenaza",
    L"arania-salto", L"arania-muerde", L"arania-corre", L"arania-fondo", L"arania-cruje", L"arania-grita", L"arania-puerta", L"arania-hola", L"arania-voz1", L"arania-voz2",
    L"arania-voz3", L"arania-voz4",
    L"hl-piso1", L"hl-piso2", L"hl-piso3", L"hl-piso4", L"hl-metal1", L"hl-metal2",
    L"hl-metal3", L"hl-metal4", L"hl-tierra1", L"hl-tierra2", L"hl-tierra3", L"hl-tierra4",
    L"hl-baldosa1", L"hl-baldosa2", L"hl-baldosa3", L"hl-baldosa4", L"hl-rejilla1", L"hl-rejilla2",
    L"hl-rejilla3", L"hl-rejilla4", L"hl-agua1", L"hl-agua2", L"hl-agua3", L"hl-agua4",
    L"hl-dolor1", L"hl-dolor2", L"hl-dolor3", L"hl-dolor4", L"hl-caida", L"hl-cohete"};
static constexpr int PICTURE_SIZE = 512;
static constexpr int BIG_PICTURE_SIZE = 1024;
static constexpr int PICTURE_LEVELS = 4;
static constexpr size_t MAX_CLIP_SECONDS = 180;
static constexpr long MAX_PICTURE_FILE = 20 * 1024 * 1024;

struct SFile
{
    ClipPtr pClip;
    std::vector<SSubtitle> aSubtitles;
    std::map<std::string, std::wstring> aWords;
    std::vector<uint32_t> aPicture;  // BGRA
    int pictureSize = PICTURE_SIZE;
    std::vector<uint8_t> aData;
    RwRaster* apRasters[PICTURE_LEVELS]{};
};

// the ones of the folder
struct SFlash
{
    int width = 0;
    int height = 0;
    std::vector<uint32_t> aPixels;  // BGRA, only until there is a texture
    RwRaster* pRaster = nullptr;
    bool isBroken = false;
};

struct SNoise
{
    std::wstring name;
    ClipPtr pClip;
};

static constexpr size_t MAX_FLASHES = 60;
static constexpr size_t MAX_NOISES = 40;
static constexpr int MAX_FLASH_PIXELS = 512;  // of the bigger side
static constexpr size_t MAX_NOISE_SECONDS = 12;

static std::vector<SFlash> aFlashes;
static std::vector<SNoise> aNoises;

static SFile aFiles[FILE_COUNT];
static std::atomic<bool> bStarted = false;
static std::atomic<bool> bReady = false;

static std::wstring GetFolder()
{
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH - 1);
    std::wstring folder = path;
    size_t slash = folder.find_last_of(L"\\/");
    return folder.substr(0, slash == std::wstring::npos ? 0 : slash + 1) + L"CoopAndreas\\caos\\";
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
    if (size > 0 && size <= MAX_PICTURE_FILE)
    {
        aData.resize(size);
        aData.resize(fread(aData.data(), 1, size, pFile));
    }
    fclose(pFile);
    return aData;
}

// the recordings are very different: some are almost silent, and others are cut by the loudness
static float GetGain(const std::vector<int16_t>& samples)
{
    static constexpr size_t PIECE = 1024;
    static constexpr float WANTED = 0.17f;
    double sum = 0.0;
    size_t count = 0;
    float peak = 0.001f;
    for (size_t i = 0; i + PIECE <= samples.size(); i += PIECE)
    {
        double energy = 0.0;
        for (size_t j = i; j < i + PIECE; j++)
        {
            const float value = samples[j] / 32768.0f;
            energy += value * value;
            peak = std::max(peak, fabsf(value));
        }
        if (energy / PIECE > 0.0002)  // not the pauses
        {
            sum += energy;
            count += PIECE;
        }
    }
    const float loudness = count > 0 ? static_cast<float>(sqrt(sum / count)) : 1.0f;
    return std::min(WANTED / loudness, 1.3f / peak);
}

static ClipPtr LoadClip(const std::wstring& path, size_t maxSeconds = MAX_CLIP_SECONDS)
{
    SRadioTrack track;
    track.path = path;
    CRadioFile file;
    if (!CRadioFile::Examine(track) || track.rate == 0 || !file.Open(track))
    {
        return nullptr;
    }
    auto pClip = std::make_shared<SClip>();
    pClip->rate = track.rate;
    const size_t maxCount = maxSeconds * track.rate;
    std::vector<int16_t> buffer(4096 * 2);
    while (pClip->samples.size() < maxCount)
    {
        const int count = file.Read(buffer.data(), 4096);
        for (int i = 0; i < count; i++)
        {
            pClip->samples.push_back(static_cast<int16_t>((buffer[i * 2] + buffer[i * 2 + 1]) / 2));
        }
        if (count < 4096)
        {
            break;
        }
    }
    if (pClip->samples.size() < 2)
    {
        return nullptr;
    }
    pClip->gain = GetGain(pClip->samples);
    return pClip;
}

// not in the middle of a letter, the ones with an accent take two bytes
static std::string Cut(const std::string& text, size_t longest)
{
    size_t size = std::min(text.size(), longest);
    while (size > 0 && size < text.size() && (static_cast<unsigned char>(text[size]) & 0xC0) == 0x80)
    {
        size--;
    }
    return text.substr(0, size);
}

// each line: when it begins, when it ends, and the text. Or @ with the name of something that the game says, and the text
static std::vector<SSubtitle> LoadSubtitles(const std::wstring& path, std::map<std::string, std::wstring>& aWords)
{
    std::vector<SSubtitle> aSubtitles;
    const std::vector<uint8_t> aData = ReadWholeFile(path);
    std::string text(aData.begin(), aData.end());
    if (text.compare(0, 3, "\xEF\xBB\xBF") == 0)
    {
        text.erase(0, 3);
    }
    std::stringstream lines(text);
    std::string line;
    while (std::getline(lines, line) && aSubtitles.size() < 200)
    {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
        {
            line.pop_back();
        }
        if (!line.empty() && line[0] == '@')
        {
            const size_t space = line.find_first_of(" \t");
            const size_t begin = space == std::string::npos ? space : line.find_first_not_of(" \t", space);
            if (begin != std::string::npos && aWords.size() < 20)
            {
                aWords[line.substr(1, space - 1)] = CUnicode::ConvertUtf8ToUtf16(Cut(line.substr(begin), 600));
            }
            continue;
        }
        char* pEnd = nullptr;
        SSubtitle subtitle;
        subtitle.begin = strtof(line.c_str(), &pEnd);
        const char* pSecond = pEnd;
        subtitle.end = strtof(pSecond, &pEnd);
        if (pEnd == pSecond || subtitle.end <= subtitle.begin)
        {
            continue;
        }
        std::string words = pEnd;
        words.erase(0, words.find_first_not_of(" \t"));
        subtitle.text = CUnicode::ConvertUtf8ToUtf16(Cut(words, 200));
        if (!subtitle.text.empty())
        {
            aSubtitles.push_back(subtitle);
        }
    }
    return aSubtitles;
}

// the middle of it, as a square
static std::vector<uint32_t> LoadPicture(const std::wstring& path, int pictureSize)
{
    std::vector<uint32_t> aPicture;
    const std::vector<uint8_t> aData = ReadWholeFile(path);
    int width = 0;
    int height = 0;
    int channels = 0;
    if (aData.empty() || !stbi_info_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels) ||
        width < 8 || height < 8 || width > 8192 || height > 8192)
    {
        return aPicture;
    }
    stbi_uc* pPixels = stbi_load_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels, 3);
    if (!pPixels)
    {
        return aPicture;
    }
    const int size = std::min(width, height);
    const int left = (width - size) / 2;
    const int top = (height - size) / 2;
    const float step = static_cast<float>(size) / pictureSize;
    const int samples = std::clamp(static_cast<int>(ceilf(step)), 1, 6);
    aPicture.resize(pictureSize * pictureSize);
    for (int y = 0; y < pictureSize; y++)
    {
        for (int x = 0; x < pictureSize; x++)
        {
            int aSum[3]{};
            for (int i = 0; i < samples * samples; i++)
            {
                const int fromX = left + std::min(static_cast<int>((x + (i % samples + 0.5f) / samples) * step), size - 1);
                const int fromY = top + std::min(static_cast<int>((y + (i / samples + 0.5f) / samples) * step), size - 1);
                const stbi_uc* pPixel = pPixels + (static_cast<size_t>(fromY) * width + fromX) * 3;
                for (int c = 0; c < 3; c++)
                {
                    aSum[c] += pPixel[c];
                }
            }
            const int count = samples * samples;
            aPicture[static_cast<size_t>(y) * pictureSize + x] =
                0xFF000000u | (aSum[0] / count) << 16 | (aSum[1] / count) << 8 | (aSum[2] / count);
        }
    }
    stbi_image_free(pPixels);
    return aPicture;
}

static bool HasExtension(const std::wstring& name, std::initializer_list<const wchar_t*> aExtensions)
{
    return std::any_of(aExtensions.begin(), aExtensions.end(),
        [&](const wchar_t* extension)
        {
            const size_t length = wcslen(extension);
            return name.size() > length && _wcsicmp(name.c_str() + name.size() - length, extension) == 0;
        });
}

static void LoadFlash(const std::wstring& path)
{
    const std::vector<uint8_t> aData = ReadWholeFile(path);
    int width = 0;
    int height = 0;
    int channels = 0;
    if (aData.empty() || !stbi_info_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels) ||
        width < 8 || height < 8 || width > 4096 || height > 4096)
    {
        return;
    }
    stbi_uc* pPixels = stbi_load_from_memory(aData.data(), static_cast<int>(aData.size()), &width, &height, &channels, 4);
    if (!pPixels)
    {
        return;
    }
    // the bigger ones would only take memory
    const int step = std::max(std::max(width, height) / (MAX_FLASH_PIXELS * 2), 1);
    SFlash flash;
    flash.width = width / step;
    flash.height = height / step;
    flash.aPixels.resize(static_cast<size_t>(flash.width) * flash.height);
    for (int y = 0; y < flash.height; y++)
    {
        for (int x = 0; x < flash.width; x++)
        {
            const stbi_uc* pPixel = pPixels + (static_cast<size_t>(y * step) * width + x * step) * 4;
            flash.aPixels[static_cast<size_t>(y) * flash.width + x] =
                static_cast<uint32_t>(pPixel[3]) << 24 | pPixel[0] << 16 | pPixel[1] << 8 | pPixel[2];
        }
    }
    stbi_image_free(pPixels);
    aFlashes.push_back(std::move(flash));
}

void CChaosFiles::LoadFolder()
{
    const std::wstring folder = GetFolder() + L"lobotomia\\";
    std::vector<std::wstring> aFound;
    WIN32_FIND_DATAW data{};
    HANDLE hFind = FindFirstFileW((folder + L"*").c_str(), &data);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        if (!(data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && aFound.size() < 500)
        {
            std::wstring name = data.cFileName;
            std::transform(name.begin(), name.end(), name.begin(), [](wchar_t letter) { return static_cast<wchar_t>(towlower(letter)); });
            aFound.push_back(name);
        }
    } while (FindNextFileW(hFind, &data));
    FindClose(hFind);

    // the same order for everybody, so everybody sees the same ones
    std::sort(aFound.begin(), aFound.end());
    for (const std::wstring& name : aFound)
    {
        if (HasExtension(name, {L".jpg", L".jpeg", L".png"}) && aFlashes.size() < MAX_FLASHES)
        {
            LoadFlash(folder + name);
        }
        else if (HasExtension(name, {L".mp3", L".wav", L".ogg"}) && aNoises.size() < MAX_NOISES)
        {
            if (ClipPtr pClip = LoadClip(folder + name, MAX_NOISE_SECONDS))
            {
                aNoises.push_back({name, pClip});
            }
        }
    }
}

static std::wstring MakeLower(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t letter) { return static_cast<wchar_t>(towlower(letter)); });
    return text;
}

static std::map<std::wstring, ClipPtr> aShouts;

static void LoadShouts(const std::wstring& folder)
{
    static constexpr size_t MAX_SHOUTS = 24;
    static const std::wstring PREFIX = L"grito-";
    WIN32_FIND_DATAW data{};
    HANDLE hFind = FindFirstFileW((folder + PREFIX + L"*").c_str(), &data);
    if (hFind == INVALID_HANDLE_VALUE)
    {
        return;
    }
    do
    {
        const std::wstring name = MakeLower(data.cFileName);
        const size_t point = name.rfind(L'.');
        if (!HasExtension(name, {L".mp3", L".wav", L".ogg"}) || point <= PREFIX.size() || aShouts.size() >= MAX_SHOUTS)
        {
            continue;
        }
        if (ClipPtr pClip = LoadClip(folder + name, MAX_NOISE_SECONDS))
        {
            aShouts[name.substr(PREFIX.size(), point - PREFIX.size())] = pClip;
        }
    } while (FindNextFileW(hFind, &data));
    FindClose(hFind);
}

ClipPtr CChaosFiles::GetShout(std::wstring name)
{
    if (!IsReady())
    {
        return nullptr;
    }
    const auto it = aShouts.find(MakeLower(std::move(name)));
    return it != aShouts.end() ? it->second : nullptr;
}

void CChaosFiles::LoadAll()
{
    const std::wstring folder = GetFolder();
    for (int i = 0; i < FILE_COUNT; i++)
    {
        const std::wstring path = folder + aNames[i];
        for (const wchar_t* extension : {L".mp3", L".wav", L".ogg"})
        {
            if (!aFiles[i].pClip)
            {
                aFiles[i].pClip = LoadClip(path + extension);
            }
        }
        if (i != FILE_NEXTBOT_RACCA && i != FILE_NEXTBOT_PUNAL && i != FILE_SPIDER)  // these have got a picture, the others words
        {
            aFiles[i].aSubtitles = LoadSubtitles(path + L".txt", aFiles[i].aWords);
            continue;
        }
        if (i == FILE_SPIDER)
        {
            aFiles[i].pictureSize = BIG_PICTURE_SIZE;
            aFiles[i].aData = ReadWholeFile(path + L".bin");
        }
        for (const wchar_t* extension : {L".jpg", L".png", L".jpeg"})
        {
            if (aFiles[i].aPicture.empty())
            {
                aFiles[i].aPicture = LoadPicture(path + extension, aFiles[i].pictureSize);
            }
        }
    }
    LoadFolder();
    LoadShouts(folder);
    bReady = true;
}

void CChaosFiles::Load()
{
    if (!bStarted.exchange(true))
    {
        std::thread(LoadAll).detach();
    }
}

bool CChaosFiles::IsReady()
{
    static bool bTold = false;
    if (bReady && !bTold)
    {
        bTold = true;
        int sounds = 0;
        int pictures = 0;
        int words = 0;
        for (const SFile& file : aFiles)
        {
            words += static_cast<int>(file.aWords.size());
            sounds += file.pClip != nullptr;
            pictures += !file.aPicture.empty();
        }
        CModLog::Write("Archivos del caos: %d de %d audios y %d de 3 fotos. Lobotomia: %d imagenes y %d sonidos. Textos propios: %d",
            sounds, FILE_COUNT, pictures, static_cast<int>(aFlashes.size()), static_cast<int>(aNoises.size()), words);
    }
    return bReady;
}

ClipPtr CChaosFiles::GetClip(eChaosFile file)
{ return IsReady() ? aFiles[file].pClip : nullptr; }

const std::vector<SSubtitle>& CChaosFiles::GetSubtitles(eChaosFile file)
{
    static const std::vector<SSubtitle> aNone;
    return IsReady() ? aFiles[file].aSubtitles : aNone;
}

std::wstring CChaosFiles::GetWords(eChaosFile file, const char* key)
{
    if (!IsReady())
    {
        return L"";
    }
    const auto it = aFiles[file].aWords.find(key);
    return it == aFiles[file].aWords.end() ? L"" : it->second;
}

static RwRaster* CreatePicture(const std::vector<uint32_t>& aPicture, int pictureSize, int level)
{
    const int size = pictureSize >> level;
    const int step = 1 << level;
    RwRaster* pRaster = RwRasterCreate(size, size, 32, rwRASTERTYPETEXTURE | rwRASTERFORMAT8888);
    RwUInt8* pData = pRaster ? RwRasterLock(pRaster, 0, rwRASTERLOCKWRITE) : nullptr;
    if (!pData)
    {
        if (pRaster)
        {
            RwRasterDestroy(pRaster);
        }
        return nullptr;
    }
    for (int y = 0; y < size; y++)
    {
        uint32_t* pRow = reinterpret_cast<uint32_t*>(pData + static_cast<size_t>(y) * pRaster->stride);
        for (int x = 0; x < size; x++)
        {
            uint32_t aSum[3]{};
            for (int i = 0; i < step * step; i++)
            {
                const uint32_t color = aPicture[static_cast<size_t>(y * step + i / step) * pictureSize + x * step + i % step];
                aSum[0] += color >> 16 & 0xFF;
                aSum[1] += color >> 8 & 0xFF;
                aSum[2] += color & 0xFF;
            }
            const uint32_t count = step * step;
            pRow[x] = 0xFF000000u | aSum[0] / count << 16 | aSum[1] / count << 8 | aSum[2] / count;
        }
    }
    RwRasterUnlock(pRaster);
    return pRaster;
}

RwRaster* CChaosFiles::GetPicture(eChaosFile file, float distance)
{
    if (!IsReady() || aFiles[file].aPicture.empty())
    {
        return nullptr;
    }
    int level = 0;
    while (level + 1 < PICTURE_LEVELS && distance > 9.0f)
    {
        distance *= 0.5f;
        level++;
    }
    RwRaster*& pRaster = aFiles[file].apRasters[level];
    if (!pRaster)
    {
        pRaster = CreatePicture(aFiles[file].aPicture, aFiles[file].pictureSize, level);
    }
    return pRaster;
}

const std::vector<uint8_t>& CChaosFiles::GetData(eChaosFile file)
{
    static const std::vector<uint8_t> aNone;
    return IsReady() ? aFiles[file].aData : aNone;
}

int CChaosFiles::GetFlashCount()
{ return IsReady() ? static_cast<int>(aFlashes.size()) : 0; }

RwRaster* CChaosFiles::GetFlash(int index, float& stretch)
{
    if (index < 0 || index >= GetFlashCount())
    {
        return nullptr;
    }
    SFlash& flash = aFlashes[index];
    stretch = static_cast<float>(flash.width) / flash.height;
    if (!flash.pRaster && !flash.isBroken)
    {
        const float fit = std::min(static_cast<float>(MAX_FLASH_PIXELS) / std::max(flash.width, flash.height), 1.0f);
        const int width = std::max(static_cast<int>(flash.width * fit), 4);
        const int height = std::max(static_cast<int>(flash.height * fit), 4);
        flash.pRaster = CMenuIcons::CreateRaster(flash.aPixels.data(), flash.width, flash.height, width, height);
        flash.isBroken = !flash.pRaster;
        flash.aPixels = std::vector<uint32_t>();
    }
    return flash.pRaster;
}

int CChaosFiles::GetNoiseCount()
{ return IsReady() ? static_cast<int>(aNoises.size()) : 0; }

ClipPtr CChaosFiles::GetNoise(int index)
{ return index >= 0 && index < GetNoiseCount() ? aNoises[index].pClip : nullptr; }

const std::wstring& CChaosFiles::GetNoiseName(int index)
{
    static const std::wstring sNone;
    return index >= 0 && index < GetNoiseCount() ? aNoises[index].name : sNone;
}
