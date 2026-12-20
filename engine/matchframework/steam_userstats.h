//===== Copyright (c) 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose: Requests the stats and achievements of the local user from Steam and
//			tells the game when they have arrived.
//
//===========================================================================//

#ifndef STEAM_USERSTATS_H
#define STEAM_USERSTATS_H
#ifdef _WIN32
#pragma once
#endif

#include "steam/steam_api.h"

class CSteamUserStatsLoader
{
public:
	CSteamUserStatsLoader();

	void Init();
	void Update();
	void Shutdown();

private:
	void OnStatsReady();

#if defined( NO_STEAM )
	bool m_bReady;
#else
	enum RequestState_t
	{
		NOT_REQUESTED,
		REQUESTED_OFFLINE,	// Requested before the user was logged on
		REQUESTED_ONLINE,
	};

	RequestState_t m_eRequestState;
	float m_flRetryTime;	// When to request again after a failure, 0 if the request hasn't failed

	STEAM_CALLBACK_MANUAL( CSteamUserStatsLoader, Steam_OnUserStatsReceived, UserStatsReceived_t, m_CallbackOnUserStatsReceived );
#endif
};

CSteamUserStatsLoader &SteamUserStatsLoader();

#endif // STEAM_USERSTATS_H
