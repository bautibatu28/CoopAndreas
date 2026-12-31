#pragma once

// What everybody says during the errand, and in the mission of the president. Each line can have a recording in CoopAndreas\caos, with the name of the list in the
// .cpp; without it only the subtitle of the game is shown
enum eVoice
{
    VOICE_HELLO,          // whoever offers it
    VOICE_OFFER_FIRST,
    VOICE_OFFER_LAST = VOICE_OFFER_FIRST + 4,
    VOICE_AWAKE,          // it is heard everywhere
    VOICE_RETURN_FIRST,
    VOICE_RETURN_LAST = VOICE_RETURN_FIRST + 3,
    VOICE_TASTE,
    VOICE_LAST_WORDS,
    VOICE_WITNESS,
    VOICE_PRIEST,
    VOICE_PRIEST_2,
    VOICE_HIPPIE,
    VOICE_THIEF,
    VOICE_REPORTER_FIRST,
    VOICE_REPORTER_LAST = VOICE_REPORTER_FIRST + 3,
    VOICE_GUARD,
    VOICE_SOY,
    VOICE_SOY_2,
    VOICE_NEWS_FIRST,
    VOICE_NEWS_LAST = VOICE_NEWS_FIRST + 3,
    VOICE_PRESIDENT_1,  // of the other mission, see CGuard
    VOICE_PRESIDENT_LAST = VOICE_PRESIDENT_1 + 12,
    VOICE_KEEPER_1,
    VOICE_KEEPER_LAST = VOICE_KEEPER_1 + 8,
    VOICE_LEADER_1,
    VOICE_LEADER_LAST = VOICE_LEADER_1 + 3,
    VOICE_LAST_NEWS_FIRST,
    VOICE_LAST_NEWS_LAST = VOICE_LAST_NEWS_FIRST + 1,
    VOICE_COUNT
};

class CErrandVoices
{
public:
    static float GetLength(eVoice voice);  // s
    // `pWho`: null - it is heard as if he were next to the player
    static void Say(eVoice voice, CPed* pWho = nullptr);
    static bool IsTalking();
    static void Process();  // it is as loud as he is near
    static void Stop();
};
