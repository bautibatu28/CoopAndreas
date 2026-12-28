#pragma once

#include <string>
#include "network/packets/account.h"

// The money and the skills of this player. The server remembers them by his name: they are put on him when he comes in or loads a
// game, and every change is sent back
class CWallet
{
public:
    static void Init();
    static void Reset();  // another server
    static void Process();
    static void HandlePacket(const Packets::Players::PlayerAccount& packet);

    static int GetMoney();
    static void Add(int money);
    static bool Pay(int price);  // false - he hasn't got so much
    static std::wstring GetText(int money);  // $10.000

private:
    static void Apply();
    static void Send(bool isForced);

    using Account = Packets::Players::PlayerAccount;
    static Account ms_account;
    static inline bool ms_bKnown = false;
    static inline bool ms_bWaiting = false;  // it still has to be put on him
    static inline uint32_t ms_nApplyAt = 0;
    static inline uint32_t ms_nLastSentAt = 0;
};
