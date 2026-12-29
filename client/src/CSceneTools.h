#pragma once

#include <string>

// What the encounters have in common: the subtitles of the game itself, and a camera which looks at somebody while the player
// waits
namespace SceneTools
{
// in the letters of the game, it keeps the pointer
char* GetGameText(const std::wstring& text);
void ShowSubtitle(const std::wstring& text, float seconds);

float Smooth(float t);  // 0..1
// the ground near this height, or the same place
CVector FindFloor(const CVector& place);
// a place in front of somebody who looks to `heading`. `angle`: 0 - right before him
CVector GetAround(const CVector& place, float heading, float angle, float distance, float height);

void Begin();
void End();
void Look(const CVector& from, const CVector& to);
}  // namespace SceneTools
