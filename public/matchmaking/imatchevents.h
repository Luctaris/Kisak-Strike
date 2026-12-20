//===== Copyright © 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose: 
//
//===========================================================================//

#ifndef IMATCHEVENTS_H
#define IMATCHEVENTS_H
#ifdef _WIN32
#pragma once
#endif

abstract_class IMatchEventsSink
{
public:
	virtual void OnEvent( KeyValues *pEvent ) {}
	
	//
	// List of events
	//

/*
	"OnSysStorageDevicesChanged"
		Signalled when system storage device change is detected.
	params:
		void

	"OnSysSigninChange"
		Signalled when one or more users sign out.
	params:
		string "action"		- signin change event: "signin", "signout"
		int "numUsers"		- how many users signed in/out (defines valid user0 - userN-1 fields)
		int "mask"			- bitmask of controllers affected
		int	"user%d"		- controller index affected

	"OnSysXUIEvent"
		Signalled when an XUI event occurs.
	params:
		string "action"		- XUI action type: "opening", "closed"

	"OnSysInputDevicesChanged"
		Signalled when input device disconnection is detected.
	params:
		int "mask"			- bitmask of which slot's controller was disconnected [0-1]

	"OnEngineLevelLoadingStarted"
		Signalled when a level starts loading.
	params:
		string "name"		- level name

	"OnEngineLevelLoadingTick"
		Signalled periodically while a level is loading,
		after loading started and before loading finished.
	params:
		void

	"OnEngineLevelLoadingFinished"
		Signalled when a level is finished loading.
	params:
		int "error"			- whether an extended error occurred
		string "reason"		- reason description

	"OnEngineClientSignonStateChange"
		Signalled when client's signon state is changing.
	params:
		int "slot"			- client ss slot
		int "old"			- old state
		int "new"			- new state
		int "count"			- count

	"OnEngineDisconnectReason"
		Signalled before a disconnect is going to occur and a reason
		for disconnect is available.
	params:
		string "reason"		- reason description

	"OnEngineEndGame"
		Signalled before a disconnect is going to occur and notifies the members
		of the game that the game has reached a conclusion or a vote to end the
		game has passed and the game should terminate and return to lobby if possible.
	params:
		string "reason"		- reason description

	"OnProfilesChanged"
		Signalled when new number of game users are set for the game.
	params:
		int "numProfiles"	- number of game users set for the game

	"OnProfileDataLoaded"
		Signalled when the Steam stats of the local user have been received.
	params:
		int "iController"	- index of the controller, always 0

	"OnProfileStorageAvailable"
		Signalled when a user profile storage device is selected.
	params:
		int "iController"	- index of controller whose storage device is now selected

	"OnProfileUnavailable"
		Signalled when a user profile is detected as unavailable.
	params:
		int "iController"	- index of controller whose profile was detected as unavailable

*/

};

abstract_class IMatchEventsSubscription
{
public:
	virtual void Subscribe( IMatchEventsSink *pSink ) = 0;
	virtual void Unsubscribe( IMatchEventsSink *pSink ) = 0;

	virtual void BroadcastEvent( KeyValues *pEvent ) = 0;

	virtual void RegisterEventData( KeyValues *pEventData ) = 0;
	virtual KeyValues * GetEventData( char const *szEventDataKey ) = 0;
};

//
// Renamer for the match events event-handler function
// Usage:
// 	class MyClass : public CMatchEventsSinkFn< MyClass >
// 	{
// 	public:
// 		MyClass() : MatchEventsSinkFnClass( &MyClass::HandleMatchSinkEvent ) {}
// 		void HandleMatchSinkEvent( KeyValues *pEvent );
// 	};
//

template < typename TDerived >
class CMatchEventsSinkFn : public IMatchEventsSink
{
protected:
	typedef TDerived DerivedClass;
	typedef void ( TDerived::*PFnDerivedHandler_t )( KeyValues *pEvent );
	typedef CMatchEventsSinkFn< TDerived > MatchEventsSinkFnClass;

protected:
	explicit CMatchEventsSinkFn( PFnDerivedHandler_t pfn ) : m_pfnDerived( pfn ) {}

public:
	virtual void OnEvent( KeyValues *pEvent )
	{
		( static_cast< TDerived * >( this )->*m_pfnDerived )( pEvent );
	}

private:
	PFnDerivedHandler_t m_pfnDerived;
};

#endif // IMATCHEVENTS_H

