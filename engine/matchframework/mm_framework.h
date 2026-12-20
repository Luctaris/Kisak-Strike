//===== Copyright (c) 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose: The engine's match framework. It delivers events between the engine,
//			the client and the server, requests the Steam stats of the local
//			user and sets up the game types.
//
//===========================================================================//

#ifndef MM_FRAMEWORK_H
#define MM_FRAMEWORK_H
#ifdef _WIN32
#pragma once
#endif

#include "tier1/keyvalues.h"
#include "tier2/tier2.h"
#include "igameevents.h"

#include "matchmaking/imatchframework.h"

class CMatchFramework : public CBaseAppSystem< IMatchFramework >, public IGameEventListener2
{
	// Methods of IAppSystem
public:
	virtual bool Connect( CreateInterfaceFn factory );
	virtual void *QueryInterface( const char *pInterfaceName );
	virtual InitReturnVal_t Init();
	virtual void Shutdown();

	// Methods of IMatchFramework
public:
	virtual void RunFrame();
	virtual IMatchEventsSubscription * GetEventsSubscription();

	// Methods of IGameEventListener2
public:
	virtual void FireGameEvent( IGameEvent *pIGameEvent );
	virtual int	 GetEventDebugID( void ) { return EVENT_DEBUG_ID_INIT; }

	// The framework handles every event before the subscribers do
public:
	void OnEvent( KeyValues *pEvent );
};

// Match framework singleton
extern CMatchFramework *g_pMMF;

#endif // MM_FRAMEWORK_H
