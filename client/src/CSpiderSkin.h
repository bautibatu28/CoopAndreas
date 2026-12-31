#pragma once

#include "CSpiderWalk.h"
#include <cstdint>

// What it looks like. The file has the skin in the pose in which it was made, and which bones each point follows. It is bent here,
// and also lit, because neither the bones nor the light of the game know about it
class CSpiderSkin
{
public:
    struct SPoint
    {
        SpiderWalk::SVec place;
        uint32_t color = 0;  // ARGB
        float u = 0.0f;
        float v = 0.0f;
    };

    struct SLight
    {
        SpiderWalk::SVec sun{0.4f, -0.3f, 0.85f};  // towards it
        SpiderWalk::SVec sunColor{0.75f, 0.72f, 0.65f};
        SpiderWalk::SVec skyColor{0.42f, 0.45f, 0.5f};
        SpiderWalk::SVec viewer;
        float eyes = 0.0f;  // how much they shine by themselves
    };

    bool Load(const std::vector<uint8_t>& data);
    bool IsLoaded() const { return !m_skin.empty(); }
    const SpiderWalk::SPlan& GetPlan() const { return m_plan; }

    void Bend(const SpiderWalk::CWalker& walker, const SLight& light, bool isHairy);
    const std::vector<SPoint>& GetPoints() const { return m_points; }
    const std::vector<uint16_t>& GetTriangles() const { return m_triangles; }
    // the hair is at the end, nobody sees it from far away
    size_t GetPointCount(bool isHairy) const { return isHairy ? m_skin.size() : m_bodyPoints; }
    size_t GetTriangleCount(bool isHairy) const { return isHairy ? m_triangles.size() / 3 : m_bodyTriangles; }

private:
    enum
    {
        BONE_BODY,
        BONE_ABDOMEN,
        BONE_LEGS,
        BONE_PALPS = BONE_LEGS + SpiderWalk::LEGS * SpiderWalk::SEGMENTS,
        BONE_FANGS = BONE_PALPS + 4,
        BONE_CLAWS = BONE_FANGS + 2,
        BONE_COUNT = BONE_CLAWS + 2
    };

#pragma pack(push, 1)
    struct SSkinPoint
    {
        float place[3];
        float normal[3];
        float u;
        float v;
        uint8_t bones[4];
        uint8_t weights[4];
        uint8_t color[3];
        uint8_t shine;  // 255 - an eye
    };
#pragma pack(pop)

    struct SBone
    {
        float m[3][3]{};
        float t[3]{};
    };

    void SetBone(int index, const SpiderWalk::SFrame& now);

    SpiderWalk::SPlan m_plan;
    std::vector<SSkinPoint> m_skin;
    std::vector<uint16_t> m_triangles;
    std::vector<SPoint> m_points;
    size_t m_bodyPoints = 0;
    size_t m_bodyTriangles = 0;
    SpiderWalk::SFrame m_aRest[BONE_COUNT];
    SBone m_aBones[BONE_COUNT];
};
