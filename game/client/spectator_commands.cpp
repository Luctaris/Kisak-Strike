//========= Copyright (c) 1996-2005, Valve Corporation, All rights reserved. ============//
//
// Purpose: Console commands to choose who to watch and how: spec_next, spec_prev,
//			spec_mode, spec_player. In GOTV, live or in a demo, the client moves its
//			own camera. In a normal game the server does it, so they are sent there.
//
//			These used to be in game_controls/SpectatorGUI.cpp, which isn't built.
//
//=============================================================================//

#include "cbase.h"
#include "hltvcamera.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static bool LocalPlayerIsSpectating()
{
	C_BasePlayer *pPlayer = C_BasePlayer::GetLocalPlayer();
	return pPlayer && pPlayer->IsObserver();
}

static void ForwardSpecCmdToServer( const char *pCommand, const char *pParameter = NULL )
{
	// a demo recorded by a player only has what that player saw
	if ( engine->IsPlayingDemo() )
		return;

	if ( !pParameter )
	{
		engine->ServerCmd( pCommand );
		return;
	}

	// no quotes: the server takes everything after the command as the player's name
	char command[256];
	V_sprintf_safe( command, "%s %s", pCommand, pParameter );
	engine->ServerCmd( command );
}

static void SpecNextPlayer( const char *pCommand, bool bReverse )
{
	if ( !LocalPlayerIsSpectating() )
		return;

	if ( !g_bEngineIsHLTV )
	{
		ForwardSpecCmdToServer( pCommand );
		return;
	}

	// with tv_transmitall 0 only the director's view is sent
	if ( HLTVCamera()->IsPVSLocked() )
		return;

	HLTVCamera()->SpecNextPlayer( bReverse );

	// a fixed camera would only turn towards the player, so go to their view
	if ( HLTVCamera()->GetMode() == OBS_MODE_FIXED && ToBasePlayer( HLTVCamera()->GetPrimaryTarget() ) )
	{
		HLTVCamera()->SetMode( OBS_MODE_IN_EYE );
	}
}

CON_COMMAND_F( spec_next, "Spectate next player", FCVAR_CLIENTCMD_CAN_EXECUTE )
{
	SpecNextPlayer( "spec_next", false );
}

CON_COMMAND_F( spec_prev, "Spectate previous player", FCVAR_CLIENTCMD_CAN_EXECUTE )
{
	SpecNextPlayer( "spec_prev", true );
}

CON_COMMAND_F( spec_mode, "Set spectator mode: 4 = first person, 5 = third person, 6 = free camera, nothing = next mode", FCVAR_CLIENTCMD_CAN_EXECUTE )
{
	if ( !LocalPlayerIsSpectating() )
		return;

	if ( !g_bEngineIsHLTV )
	{
		ForwardSpecCmdToServer( "spec_mode", args.ArgC() >= 2 ? args[1] : NULL );
		return;
	}

	if ( HLTVCamera()->IsPVSLocked() )
	{
		// in locked mode we can only switch between first and 3rd person
		HLTVCamera()->ToggleChaseAsFirstPerson();
	}
	else
	{
		int mode = args.ArgC() >= 2 ? V_atoi( args[1] ) : HLTVCamera()->GetMode() + 1;

		if ( mode < OBS_MODE_IN_EYE || mode > LAST_PLAYER_OBSERVERMODE )
			mode = OBS_MODE_IN_EYE;

		HLTVCamera()->SetMode( mode );
	}

	// turn off auto director once user tried to change view settings
	HLTVCamera()->SetAutoDirector( C_HLTVCamera::AUTODIRECTOR_OFF );
}

CON_COMMAND_F( spec_player, "Spectate player by name or player number", FCVAR_CLIENTCMD_CAN_EXECUTE )
{
	if ( !LocalPlayerIsSpectating() )
		return;

	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: spec_player <name or player number>\n" );
		return;
	}

	// a name with spaces works with and without quotes
	const char *pPlayerName = args.ArgC() == 2 ? args[1] : args.ArgS();

	if ( !g_bEngineIsHLTV )
	{
		ForwardSpecCmdToServer( "spec_player", pPlayerName );
		return;
	}

	if ( HLTVCamera()->IsPVSLocked() )
		return;

	// same rule as the server: anything that starts with a number is a player number
	int index = V_atoi( pPlayerName );
	for ( int i = 1; index == 0 && i <= gpGlobals->maxClients; i++ )
	{
		C_BasePlayer *pPlayer = UTIL_PlayerByIndex( i );
		if ( pPlayer && !V_stricmp( pPlayer->GetPlayerName(), pPlayerName ) )
			index = i;
	}

	HLTVCamera()->SpecPlayerByIndex( index );
}
