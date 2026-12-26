#pragma once

// A frozen game doesn't leave any crash log. When the window hasn't answered for a while, this writes down what the main
// thread is doing, into CoopAndreas_crashes\freeze_*.log
class CFreezeWatch
{
public:
    // must be called from the main thread
    static void Init(HWND window);

private:
    static DWORD WINAPI Watch(LPVOID);
    static void Report(DWORD frozenFor);

    static inline HWND ms_hWindow = nullptr;
    static inline HANDLE ms_hMainThread = nullptr;
};
