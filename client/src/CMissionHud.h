#pragma once

#include <string>

// How the missions of the game tell things: the black box, what has to be done at the bottom, the bars under the money and the
// arrows over the enemies. The ones of this mod look the same
namespace MissionHud
{
void Help(const std::wstring& text);  // the black box. ~k~ and the rest are the ones of the game
void Prompt(const std::wstring& text);  // the same box, while this is asked for in each frame. Empty - it goes away
void Tell(const std::wstring& text, float seconds = 7.0f);  // ~r~ ~g~ ~b~ ~y~ and ~w~ change the color
void Passed(int money);  // 0 - there is no money in it
void Failed(const std::wstring& why);

// Only from what draws the screen, in every frame

// under the money, one under the other. `color` is one of eHudColours
void DrawBar(int line, const std::wstring& name, float part, int color);
void DrawValue(int line, const std::wstring& name, const std::wstring& value, int color);
bool IsHidden();  // there is a menu, a scene or a black screen

// the red arrow over his head and his place on the radar. `id` is another one for each of them, 0..99
void MarkEnemy(int id, CPed* pPed, float higher = 0.0f);
void MarkFriend(int id, CPed* pPed);  // blue
void MarkVehicle(int id, CVehicle* pVehicle, bool isEnemy);
void MarkPlace(int id, const CVector& place, float size);  // the yellow one where they have to go, `size` is of the cylinder
// only what is seen on the radar and on the map. From what draws the map
void DrawDot(const CVector& place, int color);
}  // namespace MissionHud
