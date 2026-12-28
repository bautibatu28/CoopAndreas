#include "stdafx.h"
#include "CCheatGuard.h"

static constexpr int CHEAT_COUNT = 92;
static constexpr int CHEAT_HESOYAM = 3;
static constexpr int CHEAT_JETPACK = 64;
static constexpr uint32_t ARMOUR_PAUSE_MS = 5 * 60 * 1000;

static void __cdecl GiveOnlyArmour()
{
    static uint32_t nGivenAt = 0;
    CPlayerPed* pPed = FindPlayerPed(0);
    if (!pPed || !pPed->IsAlive())
    {
        return;
    }
    const uint32_t passed = GetTickCount() - nGivenAt;
    if (nGivenAt != 0 && passed < ARMOUR_PAUSE_MS)
    {
        CChat::AddMessage("{ffc850}HESOYAM vuelve a andar en %u segundos", (ARMOUR_PAUSE_MS - passed) / 1000 + 1);
        return;
    }
    nGivenAt = std::max<uint32_t>(GetTickCount(), 1);
    pPed->m_fArmour = std::max(pPed->m_fArmour, 100.0f);
    CChat::AddMessage("{9aff9a}Chaleco lleno");
}

void CCheatGuard::Init()
{
    // CCheat::AddToCheatString looks for the sum of the letters in this table
    for (int i = 0; i < CHEAT_COUNT; i++)
    {
        if (i != CHEAT_HESOYAM && i != CHEAT_JETPACK)
        {
            patch::SetUInt(0x8A5CC8 + i * 4, 0);
        }
    }
    patch::SetPointer(0x8A5B58 + CHEAT_HESOYAM * 4, GiveOnlyArmour);
}
