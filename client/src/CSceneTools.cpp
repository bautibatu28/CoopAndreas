#include "stdafx.h"
#include "CSceneTools.h"
#include "CChaosTools.h"
#include <CMessages.h>
#include <map>

char* SceneTools::GetGameText(const std::wstring& text)
{
    static std::map<std::wstring, std::string> aTexts;
    static const std::pair<wchar_t, char> aLetters[] = {{0xE1, '\x98'}, {0xE9, '\x9E'}, {0xED, '\xA2'}, {0xF3, '\xA6'}, {0xFA, '\xAA'},
        {0xF1, '\xAE'}, {0xC1, '\x81'}, {0xC9, '\x87'}, {0xCD, '\x8B'}, {0xD3, '\x8F'}, {0xDA, '\x93'}, {0xD1, '\xAD'}, {0xBF, '\xAF'},
        {0xA1, '^'}};
    std::string& result = aTexts[text];
    if (result.empty())
    {
        for (wchar_t letter : text)
        {
            const auto it = std::find_if(std::begin(aLetters), std::end(aLetters), [letter](const auto& pair) { return pair.first == letter; });
            result += it != std::end(aLetters) ? it->second : letter < 128 ? static_cast<char>(letter) : ' ';
        }
    }
    return result.data();
}

void SceneTools::ShowSubtitle(const std::wstring& text, float seconds)
{ CMessages::AddMessageJumpQ(GetGameText(text), static_cast<unsigned int>(std::max(seconds, 0.1f) * 1000.0f), 1, false); }

float SceneTools::Smooth(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

CVector SceneTools::FindFloor(const CVector& place)
{
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(place.x, place.y, place.z + 4.0f, &isFound, nullptr);
    return CVector(place.x, place.y, isFound && std::abs(ground - place.z) < 9.0f ? ground : place.z);
}

CVector SceneTools::GetAround(const CVector& place, float heading, float angle, float distance, float height)
{
    const float a = heading + angle;
    return CVector(place.x - std::sin(a) * distance, place.y + std::cos(a) * distance, place.z + height);
}

void SceneTools::Look(const CVector& from, const CVector& to)
{
    // not from the inside of the mountain
    bool isFound = false;
    const float ground = CWorld::FindGroundZFor3DCoord(from.x, from.y, from.z + 25.0f, &isFound, nullptr);
    const float height = isFound ? std::max(from.z, ground + 0.8f) : from.z;
    Command<Commands::SET_FIXED_CAMERA_POSITION>(from.x, from.y, height, 0.0f, 0.0f, 0.0f);
    Command<Commands::POINT_CAMERA_AT_POINT>(to.x, to.y, to.z, 2);
}

void SceneTools::Begin()
{
    Command<Commands::SET_PLAYER_CONTROL>(0, false);
    Command<Commands::SWITCH_WIDESCREEN>(true);
    ChaosTools::SetInvincible(true);
}

void SceneTools::End()
{
    Command<Commands::SWITCH_WIDESCREEN>(false);
    Command<Commands::RESTORE_CAMERA_JUMPCUT>();
    Command<Commands::SET_CAMERA_BEHIND_PLAYER>();
    Command<Commands::SET_PLAYER_CONTROL>(0, true);
    ChaosTools::SetInvincible(false);
    ChaosTools::ProtectFromFall(3000);
}
