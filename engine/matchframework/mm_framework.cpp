//===== Copyright (c) 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose:
//
//===========================================================================//

#include "mm_framework.h"
#include "mm_events.h"

#ifndef DEDICATED
#include "steam_userstats.h"
#endif

#include "gametypes/igametypes.h"
#include "GameEventManager.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern IGameTypes *g_pGameTypes;

static CMatchFramework g_MatchFramework;
CMatchFramework *g_pMMF = &g_MatchFramework;
EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CMatchFramework, IMatchFramework,
								   IMATCHFRAMEWORK_VERSION_STRING, g_MatchFramework );

//
// IAppSystem implementation
//

bool CMatchFramework::Connect( CreateInterfaceFn factory )
{
#ifndef DEDICATED
	SteamUserStatsLoader().Init();
#endif

	return true;
}

void * CMatchFramework::QueryInterface( const char *pInterfaceName )
{
	if ( !Q_stricmp( pInterfaceName, IMATCHFRAMEWORK_VERSION_STRING ) )
		return static_cast< IMatchFramework* >( this );

	return NULL;
}

InitReturnVal_t CMatchFramework::Init()
{
	g_pGameTypes->Initialize();

	// The app system group calls this before Host_Init does, at which point the
	// game events are not loaded yet
	if ( g_GameEventManager.GetEventDescriptor( "server_pre_shutdown" ) )
	{
		g_GameEventManager.AddListener( this, "server_pre_shutdown", false );
	}

	return INIT_OK;
}

void CMatchFramework::Shutdown()
{
#ifndef DEDICATED
	SteamUserStatsLoader().Shutdown();
#endif

	g_GameEventManager.RemoveListener( this );

	// Stop delivering events
	g_pMatchEventsSubscription->Shutdown();
}

//
// IMatchFramework implementation
//

void CMatchFramework::RunFrame()
{
#ifndef DEDICATED
	SteamUserStatsLoader().Update();
#endif
}

IMatchEventsSubscription * CMatchFramework::GetEventsSubscription()
{
	return g_pMatchEventsSubscription;
}

//
// Event handling
//

void CMatchFramework::OnEvent( KeyValues *pEvent )
{
	if ( !Q_stricmp( "Client::CmdKeyValues", pEvent->GetName() ) )
	{
		KeyValues *pCmd = pEvent->GetFirstTrueSubKey();
		if ( pCmd && !Q_stricmp( "ExtendedServerInfo", pCmd->GetName() ) )
		{
			KeyValuesDumpAsDevMsg( pCmd, 2, 1 );
			g_pGameTypes->SetAndParseExtendedServerInfo( pCmd );
		}
	}
}

void CMatchFramework::FireGameEvent( IGameEvent *pIGameEvent )
{
	// Tell the player why the game is about to end when the server quits
	if ( !Q_stricmp( "server_pre_shutdown", pIGameEvent->GetName() ) &&
		 !Q_stricmp( "quit", pIGameEvent->GetString( "reason", "quit" ) ) )
	{
		DevMsg( "Received server_pre_shutdown notification - server is shutting down...\n" );

		g_pMatchEventsSubscription->BroadcastEvent( new KeyValues(
			"OnEngineDisconnectReason", "reason", "Server shutting down" ) );
	}
}
