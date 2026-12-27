#include "stdafx.h"
#include "CSkinFile.h"
#include <algorithm>
#include <cmath>
#include <cstring>

enum eChunk
{
    CHUNK_STRUCT = 0x01,
    CHUNK_EXTENSION = 0x03,
    CHUNK_FRAME_LIST = 0x0E,
    CHUNK_GEOMETRY = 0x0F,
    CHUNK_CLUMP = 0x10,
    CHUNK_ATOMIC = 0x14,
    CHUNK_TEXTURE = 0x15,
    CHUNK_DICTIONARY = 0x16,
    CHUNK_GEOMETRY_LIST = 0x1A,
    CHUNK_SKIN = 0x116,
    CHUNK_BONES = 0x11E,
};

// a part of the file, everything that is read from it is inside
class CPart
{
public:
    CPart() = default;
    CPart(const uint8_t* pData, size_t size) : m_pData(pData), m_size(size) {}

    template <typename T>
    bool Read(T& value)
    {
        if (m_size - m_place < sizeof(T))
        {
            return false;
        }
        memcpy(&value, m_pData + m_place, sizeof(T));
        m_place += sizeof(T);
        return true;
    }

    bool Skip(size_t size)
    {
        if (m_size - m_place < size)
        {
            return false;
        }
        m_place += size;
        return true;
    }

    bool Next(uint32_t& type, CPart& part)
    {
        uint32_t size = 0;
        uint32_t version = 0;
        if (!Read(type) || !Read(size) || !Read(version) || m_size - m_place < size)
        {
            return false;
        }
        part = CPart(m_pData + m_place, size);
        m_place += size;
        return true;
    }

    // the first one of this type
    bool Find(uint32_t wanted, CPart& part)
    {
        uint32_t type = 0;
        while (Next(type, part))
        {
            if (type == wanted)
            {
                return true;
            }
        }
        return false;
    }

private:
    const uint8_t* m_pData = nullptr;
    size_t m_size = 0;
    size_t m_place = 0;
};

static constexpr uint32_t MAX_BONES = 64;
static constexpr const char* BROKEN = "el archivo esta roto";

// The bones that the game looks for by their number: the body, the arms, the legs and the breath
static constexpr int aNeededBones[] = {0, 1, 2, 3, 4, 5, 21, 22, 23, 24, 25, 31, 32, 33, 34, 35, 41, 42, 43, 44, 51, 52, 53, 54};

static const char* CheckBones(CPart list, uint32_t& bones, uint32_t& frames)
{
    CPart structure;
    if (!list.Find(CHUNK_STRUCT, structure) || !structure.Read(frames) || frames == 0 || frames > 1024)
    {
        return BROKEN;
    }
    for (uint32_t i = 0; i < frames; i++)
    {
        int32_t parent = 0;
        uint32_t flags = 0;
        if (!structure.Skip(48) || !structure.Read(parent) || !structure.Read(flags) || parent >= static_cast<int32_t>(i))
        {
            return BROKEN;
        }
    }

    bones = 0;
    CPart extension;
    while (list.Find(CHUNK_EXTENSION, extension))
    {
        CPart hierarchy;
        uint32_t version = 0;
        int32_t id = 0;
        uint32_t count = 0;
        if (!extension.Find(CHUNK_BONES, hierarchy) || !hierarchy.Read(version) || !hierarchy.Read(id) || !hierarchy.Read(count) || count == 0)
        {
            continue;
        }
        if (bones != 0)
        {
            return "tiene mas de un esqueleto";
        }
        if (count > MAX_BONES || !hierarchy.Skip(8))
        {
            return BROKEN;
        }
        std::vector<int32_t> aIds;
        int depth = 0;
        for (uint32_t i = 0; i < count; i++)
        {
            int32_t bone = 0;
            int32_t index = 0;
            uint32_t flags = 0;
            if (!hierarchy.Read(bone) || !hierarchy.Read(index) || !hierarchy.Read(flags))
            {
                return BROKEN;
            }
            depth += (flags & 2) != 0 ? 1 : 0;
            depth -= (flags & 1) != 0 ? 1 : 0;
            if (depth < (i + 1 == count ? -1 : 0))
            {
                return "el esqueleto esta mal armado";
            }
            aIds.push_back(bone);
        }
        for (int needed : aNeededBones)
        {
            if (std::find(aIds.begin(), aIds.end(), needed) == aIds.end())
            {
                return "al esqueleto le faltan huesos de los peatones del juego";
            }
        }
        bones = count;
    }
    return bones != 0 ? nullptr : "el dff no tiene esqueleto, hay que exportarlo con los huesos";
}

static const char* CheckGeometry(CPart geometry, uint32_t bones)
{
    static constexpr uint32_t MAX_VERTICES = 65535;
    CPart structure;
    uint32_t format = 0;
    uint32_t triangles = 0;
    uint32_t vertices = 0;
    uint32_t targets = 0;
    if (!geometry.Find(CHUNK_STRUCT, structure) || !structure.Read(format) || !structure.Read(triangles) ||
        !structure.Read(vertices) || !structure.Read(targets) || vertices == 0 || triangles == 0 || targets != 1 ||
        (format & 0x01000000) != 0)
    {
        return BROKEN;
    }
    if (vertices > MAX_VERTICES || triangles > MAX_VERTICES)
    {
        return "tiene demasiados poligonos";
    }
    uint32_t textures = format >> 16 & 0xFF;
    if (textures == 0)
    {
        textures = (format & 0x80) != 0 ? 2 : (format & 0x04) != 0 ? 1 : 0;
    }
    if (!structure.Skip(static_cast<size_t>(vertices) * ((format & 0x08) != 0 ? 4 : 0) + static_cast<size_t>(vertices) * 8 * textures))
    {
        return BROKEN;
    }
    for (uint32_t i = 0; i < triangles; i++)
    {
        uint16_t aValues[4]{};
        if (!structure.Read(aValues) || aValues[0] >= vertices || aValues[1] >= vertices || aValues[3] >= vertices)
        {
            return BROKEN;
        }
    }

    CPart extension;
    CPart skin;
    if (!geometry.Find(CHUNK_EXTENSION, extension) || !extension.Find(CHUNK_SKIN, skin))
    {
        return "el dff no tiene los pesos de los huesos (skin)";
    }
    uint8_t aHeader[4]{};
    if (!skin.Read(aHeader) || !skin.Skip(aHeader[1]))
    {
        return BROKEN;
    }
    if (aHeader[0] != bones)
    {
        return "los pesos y el esqueleto no tienen la misma cantidad de huesos";
    }
    for (uint32_t i = 0; i < vertices; i++)
    {
        uint8_t aIndices[4]{};
        if (!skin.Read(aIndices) || std::any_of(std::begin(aIndices), std::end(aIndices), [&](uint8_t index) { return index >= bones; }))
        {
            return BROKEN;
        }
    }
    for (uint32_t i = 0; i < vertices; i++)
    {
        float aWeights[4]{};
        if (!skin.Read(aWeights))
        {
            return BROKEN;
        }
        const float sum = aWeights[0] + aWeights[1] + aWeights[2] + aWeights[3];
        if (!std::isfinite(sum) || sum < 0.01f)
        {
            return "hay partes que no estan atadas a ningun hueso";
        }
    }
    return skin.Skip(static_cast<size_t>(bones) * 64) ? nullptr : BROKEN;
}

const char* CSkinFile::CheckModel(const std::vector<uint8_t>& data)
{
    if (data.empty())
    {
        return "no se pudo leer el dff";
    }
    CPart file(data.data(), data.size());
    CPart clump;
    if (!file.Find(CHUNK_CLUMP, clump))
    {
        return "el dff no es un modelo de GTA San Andreas, o esta protegido";
    }

    uint32_t bones = 0;
    uint32_t frames = 0;
    uint32_t geometries = 0;
    uint32_t atomics = 0;
    uint32_t type = 0;
    CPart part;
    while (clump.Next(type, part))
    {
        if (type == CHUNK_FRAME_LIST)
        {
            if (const char* pProblem = CheckBones(part, bones, frames))
            {
                return pProblem;
            }
        }
        else if (type == CHUNK_GEOMETRY_LIST)
        {
            CPart geometry;
            while (part.Find(CHUNK_GEOMETRY, geometry))
            {
                if (const char* pProblem = CheckGeometry(geometry, bones))
                {
                    return pProblem;
                }
                geometries++;
            }
        }
        else if (type == CHUNK_ATOMIC)
        {
            CPart structure;
            uint32_t frame = 0;
            uint32_t geometry = 0;
            if (!part.Find(CHUNK_STRUCT, structure) || !structure.Read(frame) || !structure.Read(geometry) || frame >= frames ||
                geometry >= geometries)
            {
                return BROKEN;
            }
            atomics++;
        }
    }
    return bones != 0 && geometries != 0 && atomics != 0 ? nullptr : BROKEN;
}

const char* CSkinFile::CheckTextures(const std::vector<uint8_t>& data)
{
    if (data.empty())
    {
        return "falta el txd con el mismo nombre";
    }
    CPart file(data.data(), data.size());
    CPart dictionary;
    CPart structure;
    uint16_t count = 0;
    if (!file.Find(CHUNK_DICTIONARY, dictionary) || !dictionary.Find(CHUNK_STRUCT, structure) || !structure.Read(count))
    {
        return "el txd no es de GTA San Andreas";
    }
    CPart texture;
    int found = 0;
    while (dictionary.Find(CHUNK_TEXTURE, texture))
    {
        CPart native;
        uint32_t platform = 0;
        uint16_t width = 0;
        uint16_t height = 0;
        uint8_t depth = 0;
        uint8_t levels = 0;
        uint32_t rasterFormat = 0;
        if (!texture.Find(CHUNK_STRUCT, native) || !native.Read(platform) || !native.Skip(4 + 64) || !native.Read(rasterFormat) ||
            !native.Skip(4) || !native.Read(width) || !native.Read(height) || !native.Read(depth) || !native.Read(levels) ||
            !native.Skip(2))
        {
            return BROKEN;
        }
        if (platform != 8 && platform != 9)
        {
            return "las texturas no son de la version de PC";
        }
        if (width == 0 || height == 0 || width > 4096 || height > 4096 || levels == 0 || levels > 13)
        {
            return "hay una textura con un tamano imposible";
        }
        if ((rasterFormat & 0x2000) != 0 && !native.Skip(1024))
        {
            return BROKEN;
        }
        if ((rasterFormat & 0x4000) != 0 && !native.Skip(depth == 4 ? 64 : 128))
        {
            return BROKEN;
        }
        for (int i = 0; i < levels; i++)
        {
            uint32_t size = 0;
            if (!native.Read(size) || !native.Skip(size))
            {
                return BROKEN;
            }
        }
        found++;
    }
    return found == count ? nullptr : BROKEN;
}
