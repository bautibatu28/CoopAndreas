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
    FILE_CALL_BANK,
    FILE_CALL_PRIZE,
    FILE_CALL_PIZZA,
    FILE_CALL_MOTHER,
    FILE_CALL_ARMY,
    FILE_CALL_DEBT,
    FILE_CALL_CHOSEN,
    FILE_CHOSEN_KILL,
    FILE_NEXTBOT_RACCA,
    FILE_NEXTBOT_PUNAL,
    FILE_CALL_GIRLS,
    FILE_CALL_FAN,
    FILE_CALL_SURVEY,
    FILE_CALL_HOLD,
    FILE_CALL_DRIVER,
    FILE_CALL_PACKAGE,
    FILE_CALL_GARAGE,
    FILE_CALL_ALIEN,
    FILE_FAN,         // what he says when he comes
    FILE_LOSER,       // somebody has lost
    FILE_HOLD_MUSIC,
    FILE_SAUCER,      // it is heard while it is near
    FILE_BEAST_SPEAKS,
    FILE_BEAST_GRUNT,
    FILE_BEAST_GRUNT_2,
    FILE_BEAST_HIT,
    FILE_BEAST_FALLS,
    FILE_BEAST_ROARS,
    FILE_BEAST_FAR,   // it is heard before he is seen
    FILE_COOK_FIRST,
    FILE_COOK_LAST = FILE_COOK_FIRST + 7,
    FILE_TOLD_YOU,    // somebody who already knew it
    FILE_VOICE_FIRST,  // the lines of the errand, see CErrandVoices
    FILE_VOICE_LAST = FILE_VOICE_FIRST + 56,
    FILE_CURSE,       // what is under everything while it lasts
    FILE_CURSE_BELL,
    FILE_CURSE_WHISPER,
    FILE_CURSE_WHISPER_2,
    FILE_DEAD_1,
    FILE_DEAD_LAST = FILE_DEAD_1 + 3,
    FILE_DEAD_DIES,
    FILE_DIG_1,
    FILE_DIG_2,
    FILE_FRYING,
    FILE_SPIDER,      // its skin
    FILE_SPIDER_STEP_1,
    FILE_SPIDER_STEP_LAST = FILE_SPIDER_STEP_1 + 5,
    FILE_SPIDER_STALK,
    FILE_SPIDER_THREAT,
    FILE_SPIDER_LEAP,
    FILE_SPIDER_BITE,
    FILE_SPIDER_RUN,
    FILE_SPIDER_DARK,  // under everything, while it is near
    FILE_SPIDER_CRACK,
    FILE_SPIDER_SHRIEK,
    FILE_SPIDER_DOOR,   // he is inside, and it isn't
    FILE_SPIDER_HELLO,
    FILE_SPIDER_VOICE,  // what it says when nobody sees it
    FILE_SPIDER_VOICE_LAST = FILE_SPIDER_VOICE + 3,
    FILE_HALF_CONCRETE,  // four of each
    FILE_HALF_METAL = FILE_HALF_CONCRETE + 4,
    FILE_HALF_DIRT = FILE_HALF_METAL + 4,
    FILE_HALF_TILE = FILE_HALF_DIRT + 4,
    FILE_HALF_GRATE = FILE_HALF_TILE + 4,
    FILE_HALF_WATER = FILE_HALF_GRATE + 4,
    FILE_HALF_PAIN = FILE_HALF_WATER + 4,
    FILE_HALF_FALL = FILE_HALF_PAIN + 4,
    FILE_HALF_ROCKET,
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
    // grito-<name of the skin>, what each player shouts when he jumps. Null - he hasn't recorded it
    static ClipPtr GetShout(std::wstring name);
    static const std::vector<SSubtitle>& GetSubtitles(eChaosFile file);
    // what the game says about it, the lines like "@final Te llamo tu tia". Empty - there is no such line
    static std::wstring GetWords(eChaosFile file, const char* key);
    // square. `distance` - the smaller ones look better from far away
    static RwRaster* GetPicture(eChaosFile file, float distance);
    static const std::vector<uint8_t>& GetData(eChaosFile file);  // of a .bin, as it is

    // Whatever there is in CoopAndreas\caos\lobotomia, in the order of the names
    static int GetFlashCount();
    static RwRaster* GetFlash(int index, float& stretch);  // null - it isn't possible
    static int GetNoiseCount();
    static ClipPtr GetNoise(int index);
    static const std::wstring& GetNoiseName(int index);

private:
    static void LoadAll();
    static void LoadFolder();
};
