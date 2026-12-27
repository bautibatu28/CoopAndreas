#pragma once

#include <cstdint>
#include <vector>
#include "network/packets/emotes.h"

// The players can look like any pedestrian. The model is changed in the same way as SET_PLAYER_MODEL of the scripts does
// it. The clothes are kept, they are back together with CJ
class CSkinSync
{
public:
    static void Init();
    static void Reset();
    static void Process();
    static void HandlePacket(const Packets::Emotes::PlayerSkin& packet);

    static void Select(int skin);
    static int GetSelected() { return ms_nSkin; }

    // instead of the selected one, it isn't saved
    static constexpr int NO_TEMPORARY_SKIN = -1;
    static void SetTemporary(int skin);

private:
    struct SRemote
    {
        playerid_t playerid{};
        int skin = 0;
    };

    static int GetCurrent() { return ms_nTemporarySkin != NO_TEMPORARY_SKIN ? ms_nTemporarySkin : ms_nSkin; }
    static void Send();
    static void Load();
    static void Save();

    static inline int ms_nSkin = 0;
    static inline int ms_nTemporarySkin = NO_TEMPORARY_SKIN;
    static inline int ms_nSentSkin = 0;
    static inline uint32_t ms_nSelectedAt = 0;
    static inline uint32_t ms_nLastSentAt = 0;
    static inline bool ms_bLoaded = false;

    static std::vector<SRemote> ms_aRemotes;
};
