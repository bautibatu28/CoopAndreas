#pragma once

// In the original game everybody always has at least one task (standing, walking, driving), so many functions don't check it.
// Here a player may be left without any for a moment, when a vehicle disappears with him inside for example, and the first
// function which asks what he is doing, the camera in most cases, crashes the game
class CTaskGuard
{
public:
    static void Init();

    // gives the normal task back
    static void Process();
};
