#pragma once

// The shops of the original game are made for one customer. Here the seller is shared: what he does for one of the players cuts the
// animation that the shop of another one is waiting for, and that shop waits forever with the camera in front of the seller. He may
// also die or disappear in the middle, and then the shop never gives the camera and the control back
class CShopGuard
{
public:
    // each command of each script of this game
    static void BeforeCommand(CRunningScript* pScript);

    // true - it is already done, the game must not do it
    static bool HandleCommand(CRunningScript* pScript, int opcode);

    // `pLastText` - the last text which a script has read
    static void AfterCommand(CRunningScript* pScript, int opcode, const char* pLastText);

    // another player wants something from this pedestrian, but he is attending this one
    static bool IsAttending(CPed* pPed);

    static void Process();

private:
    static void Reset();
    static void Release(const char* reason);
    static void HideTwins();
    static void ShowTwins();

    static inline bool ms_bCondition = false;
    static inline uint16_t ms_nLogicalOp = 0;

    static inline char ms_szScript[8]{};      // the shop
    static inline int ms_nKeeper = -1;        // the seller, a handle
    static inline bool ms_bBuying = false;    // the shop has taken the control away
    static inline bool ms_bHasCamera = false;
    static inline CVector ms_vecCamera{};
    static inline uint32_t ms_nBrokenSince = 0;

    static inline int ms_nSkippedPed = -1;  // his animation is taken for a finished one
    static inline uint32_t ms_nSkippedAt = 0;
};
