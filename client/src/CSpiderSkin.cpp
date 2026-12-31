#include "stdafx.h"
#include "CSpiderSkin.h"
#include <algorithm>
#include <cmath>
#include <cstring>

using namespace SpiderWalk;

static constexpr uint32_t MAX_POINTS = 60000;
static constexpr uint32_t MAX_TRIANGLES = 60000;

namespace
{
struct SReader
{
    const std::vector<uint8_t>& data;
    size_t at = 0;
    bool isGood = true;

    void Read(void* pTo, size_t size)
    {
        if (!isGood || size > data.size() - at)
        {
            isGood = false;
            return;
        }
        memcpy(pTo, data.data() + at, size);
        at += size;
    }
    float ReadFloat()
    {
        float value = 0.0f;
        Read(&value, sizeof(value));
        isGood = isGood && std::isfinite(value) && std::fabs(value) < 1000.0f;
        return value;
    }
    SVec ReadVec()
    {
        SVec value;
        value.x = ReadFloat();
        value.y = ReadFloat();
        value.z = ReadFloat();
        return value;
    }
};
}  // namespace

bool CSpiderSkin::Load(const std::vector<uint8_t>& data)
{
    static_assert(sizeof(SSkinPoint) == 44, "it is read as it is in the file");
    m_skin.clear();
    SReader reader{data};
    char magic[4]{};
    uint32_t aCounts[5]{};  // points, triangles, the same without the hair, bones
    reader.Read(magic, sizeof(magic));
    reader.Read(aCounts, sizeof(aCounts));
    if (!reader.isGood || memcmp(magic, "ARA1", 4) != 0 || aCounts[0] == 0 || aCounts[0] > MAX_POINTS || aCounts[1] > MAX_TRIANGLES ||
        aCounts[2] > aCounts[0] || aCounts[3] > aCounts[1] || aCounts[4] != BONE_COUNT)
    {
        return false;
    }
    m_plan.height = reader.ReadFloat();
    m_plan.reach = reader.ReadFloat();
    for (SLegPlan& leg : m_plan.legs)
    {
        leg.hip = reader.ReadVec();
        leg.rest = reader.ReadVec();
        for (float& length : leg.aLengths)
        {
            length = reader.ReadFloat();
        }
    }
    m_plan.waist = reader.ReadVec();
    for (int i = 0; i < 2; i++)
    {
        m_plan.palps[i] = reader.ReadVec();
        m_plan.palpLengths = {reader.ReadFloat(), reader.ReadFloat()};
    }
    for (SFrame& rest : m_aRest)
    {
        rest.right = reader.ReadVec();
        rest.front = reader.ReadVec();
        rest.up = reader.ReadVec();
        rest.place = reader.ReadVec();
    }
    std::vector<SSkinPoint> aPoints(aCounts[0]);
    m_triangles.resize(aCounts[1] * 3);
    reader.Read(aPoints.data(), aPoints.size() * sizeof(SSkinPoint));
    reader.Read(m_triangles.data(), m_triangles.size() * sizeof(uint16_t));
    const bool isRight = std::all_of(aPoints.begin(), aPoints.end(),
                             [](const SSkinPoint& point) { return std::all_of(point.bones, point.bones + 4, [](uint8_t bone) { return bone < BONE_COUNT; }); }) &&
                         std::all_of(m_triangles.begin(), m_triangles.end(), [&](uint16_t point) { return point < aCounts[0]; });
    if (!reader.isGood || !isRight)
    {
        return false;
    }
    m_bodyPoints = aCounts[2];
    m_bodyTriangles = aCounts[3];
    m_points.resize(aPoints.size());
    for (size_t i = 0; i < aPoints.size(); i++)
    {
        m_points[i].u = aPoints[i].u;
        m_points[i].v = aPoints[i].v;
    }
    m_skin = std::move(aPoints);
    return true;
}

void CSpiderSkin::SetBone(int index, const SFrame& now)
{
    const SFrame& rest = m_aRest[index];
    const SVec aNow[3] = {now.right, now.front, now.up};
    const SVec aRest[3] = {rest.right, rest.front, rest.up};
    SBone& bone = m_aBones[index];
    const auto get = [](const SVec& vector, int axis) { return axis == 0 ? vector.x : axis == 1 ? vector.y : vector.z; };
    for (int row = 0; row < 3; row++)
    {
        for (int column = 0; column < 3; column++)
        {
            bone.m[row][column] = 0.0f;
            for (int i = 0; i < 3; i++)
            {
                bone.m[row][column] += get(aNow[i], row) * get(aRest[i], column);
            }
        }
        bone.t[row] = get(now.place, row) - bone.m[row][0] * rest.place.x - bone.m[row][1] * rest.place.y - bone.m[row][2] * rest.place.z;
    }
}

static void Rotate(SFrame& frame, const SVec& axis, float angle)
{
    const float c = std::cos(angle);
    const float s = std::sin(angle);
    for (SVec* pVector : {&frame.right, &frame.front, &frame.up})
    {
        *pVector = *pVector * c + Cross(axis, *pVector) * s + axis * (Dot(axis, *pVector) * (1.0f - c));
    }
}

void CSpiderSkin::Bend(const CWalker& walker, const SLight& light, bool isHairy)
{
    const SFrame& body = walker.GetBody();
    SetBone(BONE_BODY, body);
    SFrame abdomen = walker.GetAbdomen();
    abdomen.right *= walker.GetBreath();
    abdomen.up *= walker.GetBreath();
    SetBone(BONE_ABDOMEN, abdomen);
    for (int leg = 0; leg < LEGS; leg++)
    {
        for (int segment = 0; segment < SEGMENTS; segment++)
        {
            SetBone(BONE_LEGS + leg * SEGMENTS + segment, walker.GetSegment(leg, segment));
        }
    }
    for (int side = 0; side < 2; side++)
    {
        SetBone(BONE_PALPS + side * 2, walker.GetPalp(side, 0));
        SetBone(BONE_PALPS + side * 2 + 1, walker.GetPalp(side, 1));

        // the big ones open forwards and to the sides, and their claws come out
        const float open = walker.GetFangs();
        const float outside = side == 0 ? 1.0f : -1.0f;
        const auto place = [&](int bone)
        {
            SFrame frame = m_aRest[bone];
            frame.right = body.Turn(frame.right);
            frame.front = body.Turn(frame.front);
            frame.up = body.Turn(frame.up);
            frame.place = body.ToWorld(frame.place);
            return frame;
        };
        SFrame fang = place(BONE_FANGS + side);
        const SVec axis = fang.right;
        SFrame claw = place(BONE_CLAWS + side);
        SVec arm = claw.place - fang.place;
        const SVec local{Dot(arm, fang.right), Dot(arm, fang.front), Dot(arm, fang.up)};
        Rotate(fang, axis, open * 0.6f);
        Rotate(fang, body.up, open * 0.24f * outside);
        claw.right = fang.right;
        claw.front = fang.front;
        claw.up = fang.up;
        claw.place = fang.ToWorld(local);
        Rotate(claw, claw.right, open * 0.8f);
        SetBone(BONE_FANGS + side, fang);
        SetBone(BONE_CLAWS + side, claw);
    }

    const size_t count = GetPointCount(isHairy);
    for (size_t i = 0; i < count; i++)
    {
        const SSkinPoint& skin = m_skin[i];
        SVec place;
        SVec normal;
        for (int k = 0; k < 4 && skin.weights[k] != 0; k++)
        {
            const SBone& bone = m_aBones[skin.bones[k]];
            const float weight = skin.weights[k] * (1.0f / 255.0f);
            const float* p = skin.place;
            const float* n = skin.normal;
            place.x += (bone.m[0][0] * p[0] + bone.m[0][1] * p[1] + bone.m[0][2] * p[2] + bone.t[0]) * weight;
            place.y += (bone.m[1][0] * p[0] + bone.m[1][1] * p[1] + bone.m[1][2] * p[2] + bone.t[1]) * weight;
            place.z += (bone.m[2][0] * p[0] + bone.m[2][1] * p[1] + bone.m[2][2] * p[2] + bone.t[2]) * weight;
            normal.x += (bone.m[0][0] * n[0] + bone.m[0][1] * n[1] + bone.m[0][2] * n[2]) * weight;
            normal.y += (bone.m[1][0] * n[0] + bone.m[1][1] * n[1] + bone.m[1][2] * n[2]) * weight;
            normal.z += (bone.m[2][0] * n[0] + bone.m[2][1] * n[1] + bone.m[2][2] * n[2]) * weight;
        }
        SPoint& point = m_points[i];
        point.place = place;

        const float sun = std::max(Dot(normal, light.sun), 0.0f);
        const float sky = 0.55f + 0.45f * normal.z;
        SVec color = light.sunColor * sun + light.skyColor * sky;
        color.x *= skin.color[0] * (1.0f / 255.0f);
        color.y *= skin.color[1] * (1.0f / 255.0f);
        color.z *= skin.color[2] * (1.0f / 255.0f);
        if (skin.shine > 0)
        {
            const SVec toViewer = Normal(light.viewer - place, {0.0f, 0.0f, 1.0f});
            const float mirror = std::max(Dot(normal, Normal(toViewer + light.sun, normal)), 0.0f);
            const float power = std::pow(mirror, skin.shine > 200 ? 24.0f : 9.0f) * skin.shine * (1.0f / 255.0f) * 1.4f;
            color += light.sunColor * power;
            if (skin.shine > 200)
            {
                // like the ones of a cat, when they look at you
                const float facing = std::max(Dot(normal, toViewer), 0.0f);
                color += SVec{1.0f, 0.86f, 0.62f} * (light.eyes * facing * facing);
            }
        }
        const auto pack = [](float value) { return static_cast<uint32_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f); };
        point.color = 0xFF000000u | pack(color.x) << 16 | pack(color.y) << 8 | pack(color.z);
    }
}
