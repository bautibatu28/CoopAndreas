#include "stdafx.h"
#include "PlayerHooks.h"
#include "VehicleHooks.h"
#include "TaskHooks.h"
#include "WorldHooks.h"
#include "PedHooks.h"
#include "GameHooks.h"
#include "StatsHooks.h"
#include "CrashfixHooks.h"
#include "MissionAudioHooks.h"
#include "RadioHooks.h"
#include "../CFirstPerson.h"
#include <CChaosEffects.h>
#include "../CIntoxication.h"
#include "../CSkinSync.h"
#include "../CChaosSync.h"
#include "../CScriptGuard.h"
#include "../CCheatGuard.h"
#include "../CWallet.h"
#include "../CVenues.h"
#include "../CBakery.h"
#include "../CRainbomizerFix.h"
#include "Commands/CommandHooks.h"
#include "SaveLoadHooks.h"
#include "CRadarSync.h"
#include "CSoundWatch.h"
#include "COnscreenTimerSync.h"
#include "ProjectileHooks.h"
#include "DamageHooks.h"
#include "ShadowHooks.h"
#include "CCarPedGenHooks.h"
#include "CTaskGuard.h"
#include "CFxGuard.h"
#include "CPickupGuard.h"
#include "CCutsceneSkipVote.h"

void CHook::Init()
{
    CDriveBy::InitHooks();
    VehicleHooks::InjectHooks();
    PlayerHooks::InjectHooks();
    TaskHooks::InjectHooks();
    WorldHooks::InjectHooks();
    PedHooks::InjectHooks();
    GameHooks::InjectHooks();
    StatsHooks::InjectHooks();
    CommandHooks::InjectHooks();
    CrashfixHooks::InjectHooks();
    MissionAudioHooks::InjectHooks();
    RadioHooks::InjectHooks();
    CFirstPerson::Init();
    CChaosEffects::Init();
    CIntoxication::Init();
    CSkinSync::Init();
    CChaosSync::Init();
    CScriptGuard::Init();
    CWallet::Init();
    CVenues::Init();
    CBakery::Init();
    CCheatGuard::Init();
    CTaskGuard::Init();
    CFxGuard::Init();
    CPickupGuard::Init();
    SaveLoadHooks::InjectHooks();
    CRadarSync::InjectHooks();
    COnscreenTimerSync::InjectHooks();
    CSoundWatch::InjectHooks();
    ProjectileHooks::InjectHooks();
    DamageHooks::InjectHooks();
    ShadowHooks::InjectHooks();
    CCarPedGenHooks::InjectHooks();
    CCutsceneSkipVote::InjectHooks();
    CRainbomizerFix::Init();  // it wraps the ones above
}