//===== Copyright (c) 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose:
//
//===========================================================================//

#include "steam_userstats.h"
#include "mm_events.h"

#include "cdll_int.h"
#include "cl_steamauth.h"
#include "GameEventManager.h"
#include "tier0/icommandline.h"
#include "tier1/convar.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern IVEngineClient *engineClient;

CSteamUserStatsLoader &SteamUserStatsLoader()
{
	static CSteamUserStatsLoader s_SteamUserStatsLoader;
	return s_SteamUserStatsLoader;
}

#if defined( NO_STEAM )

// There are no stats to wait for, but the config of the player is only loaded
// (and saved later) once everyone was told that they are there.

CSteamUserStatsLoader::CSteamUserStatsLoader() :
	m_bReady( false )
{
}

void CSteamUserStatsLoader::Init()
{
	m_bReady = false;
}

void CSteamUserStatsLoader::Update()
{
	if ( m_bReady )
		return;

	m_bReady = true;
	OnStatsReady();
}

void CSteamUserStatsLoader::Shutdown()
{
}

#else // NO_STEAM

#define STEAM_STATS_RETRY_INTERVAL 10.0f

CSteamUserStatsLoader::CSteamUserStatsLoader() :
	m_eRequestState( NOT_REQUESTED ),
	m_flRetryTime( 0 )
{
}

void CSteamUserStatsLoader::Init()
{
	m_eRequestState = NOT_REQUESTED;
	m_flRetryTime = 0;

	// Request the stats right away
	Update();
}

void CSteamUserStatsLoader::Update()
{
	if ( m_flRetryTime )
	{
		if ( Plat_FloatTime() < m_flRetryTime )
			return;
	}
	else if ( m_eRequestState == REQUESTED_ONLINE )
	{
		return;
	}

	if ( !Steam3Client().SteamUserStats() )
		return;

	// Stats that were requested offline are requested again once the user is logged on
	bool bLoggedOn = Steam3Client().SteamUser() && Steam3Client().SteamUser()->BLoggedOn();
	if ( !m_flRetryTime && !bLoggedOn && ( m_eRequestState == REQUESTED_OFFLINE ) )
		return;

	if ( m_eRequestState == NOT_REQUESTED )
	{
		m_CallbackOnUserStatsReceived.Register( this, &CSteamUserStatsLoader::Steam_OnUserStatsReceived );
	}

	m_eRequestState = bLoggedOn ? REQUESTED_ONLINE : REQUESTED_OFFLINE;
	m_flRetryTime = 0;

	DevMsg( "Requesting Steam stats...\n" );
	Steam3Client().SteamUserStats()->RequestCurrentStats();
}

void CSteamUserStatsLoader::Shutdown()
{
	m_CallbackOnUserStatsReceived.Unregister();
}

void CSteamUserStatsLoader::Steam_OnUserStatsReceived( UserStatsReceived_t *pParam )
{
	if ( pParam->m_eResult != k_EResultOK )
	{
		DevWarning( "Failed to retrieve Steam stats (error %d)\n", pParam->m_eResult );
		m_flRetryTime = Plat_FloatTime() + STEAM_STATS_RETRY_INTERVAL;
		return;
	}

	DevMsg( "Steam stats retrieved.\n" );
	m_flRetryTime = 0;
	OnStatsReady();
}

#endif // NO_STEAM

void CSteamUserStatsLoader::OnStatsReady()
{
	// Tell everyone who needs the stats
	if ( IGameEvent *event = g_GameEventManager.CreateEvent( "user_data_downloaded" ) )
	{
		g_GameEventManager.FireEventClientSide( event );
	}

	g_pMatchEventsSubscription->BroadcastEvent( new KeyValues( "OnProfileDataLoaded", "iController", 0 ) );
}

CON_COMMAND_F( ms_player_unaward, "UnAwards the current player an award", FCVAR_DEVELOPMENTONLY )
{
	if ( !CommandLine()->FindParm( "+ms_player_unaward" ) )
	{
		Warning( "Error: You must pass +ms_player_unaward from command line!\n" );
		return;
	}

	if ( !args.FindArg( "unaward" ) )
	{
		Warning( "Syntax: +ms_player_unaward unaward ACHIEVEMENT|everything\n" );
		return;
	}

	ISteamUserStats *pSteamUserStats = Steam3Client().SteamUserStats();
	ISteamRemoteStorage *pSteamRemoteStorage = Steam3Client().SteamRemoteStorage();
	if ( !pSteamUserStats || !pSteamRemoteStorage )
	{
		Warning( "Error: Steam is not available!\n" );
		return;
	}

	if ( !V_stricmp( "everything", args.FindArg( "unaward" ) ) )
	{
		pSteamUserStats->ResetAllStats( false );
		pSteamUserStats->ResetAllStats( true );
		while ( pSteamRemoteStorage->GetFileCount() > 0 )
		{
			int nUnused;
			pSteamRemoteStorage->FileDelete( pSteamRemoteStorage->GetFileNameAndSize( 0, &nUnused ) );
		}
		pSteamUserStats->StoreStats();
		Msg( "Everything was reset!\n" );
		engineClient->ExecuteClientCmd( "exec config_default.cfg; exec joy_preset_1.cfg; host_writeconfig;" );
		return;
	}

	if ( pSteamUserStats->ClearAchievement( args.FindArg( "unaward" ) ) )
	{
		pSteamUserStats->StoreStats();
		Msg( "%s unawarded!\n", args.FindArg( "unaward" ) );
	}
	else
	{
		Warning( "%s failed\n", args.FindArg( "unaward" ) );
	}
}
