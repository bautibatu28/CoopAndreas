#pragma once
class CAimSync
{
public:
	static void ApplyNetworkPlayerContext(CNetworkPlayer* player);
	static void ApplyLocalContext();

	static void ProcessSyncing();

	static inline bool ms_bWatched = false;  // somebody sees what this player sees, so it is sent more often
};

