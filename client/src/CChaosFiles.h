#pragma once

#include <string>
#include <vector>
#include "CSoundMixer.h"

enum eChaosFile
{
    FILE_CALL_RACCA,
    FILE_CALL_JOKE,
    FILE_CALL_PIZARRA,
    FILE_CALL_HELPER,
    FILE_NEXTBOT_RACCA,
    FILE_NEXTBOT_PUNAL,
    FILE_COUNT
};

struct SSubtitle
{
    float begin = 0.0f;  // s
    float end = 0.0f;
    std::wstring text;
};

// The pictures and the voices of the chaos mode, from CoopAndreas\caos. They are of the friends of whoever plays, so they
// aren't in the source code. Without them everything works, but there is nothing to see or to hear
class CChaosFiles
{
public:
    static void Load();  // in another thread, only once
    static bool IsReady();

    static ClipPtr GetClip(eChaosFile file);
    static const std::vector<SSubtitle>& GetSubtitles(eChaosFile file);
    // square. `distance` - the smaller ones look better from far away
    static RwRaster* GetPicture(eChaosFile file, float distance);

private:
    static void LoadAll();
};
