//===== Copyright c 1996-2009, Valve Corporation, All rights reserved. ======//
//
// Purpose: 
//
// $NoKeywords: $
//===========================================================================//

#ifndef IMATCHFRAMEWORK_H
#define IMATCHFRAMEWORK_H

#ifdef _WIN32
#pragma once
#endif

#include "appframework/iappsystem.h"

#include "tier1/interface.h"
#include "keyvalues.h"

#if !defined( _X360 )
#include "xbox/xboxstubs.h"
#endif

#include "inetchannel.h"

#include "imatchasync.h"
#include "imatchevents.h"

abstract_class IMatchFramework : public IAppSystem
{
public:
	// Run frame of the match framework
	virtual void RunFrame() = 0;

	// Get events container
	virtual IMatchEventsSubscription * GetEventsSubscription() = 0;
};

#define IMATCHFRAMEWORK_VERSION_STRING "MATCHFRAMEWORK_002"

#endif // IMATCHFRAMEWORK_H
