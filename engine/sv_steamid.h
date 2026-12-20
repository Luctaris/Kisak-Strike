//============ SteamIDs that the server makes up for its players ============//
//
// Purpose: Without Steam nobody vouches for the SteamID of a player, so the
//			server makes one up from the IP address that the player connects from.
//
//===========================================================================//

#ifndef SV_STEAMID_H
#define SV_STEAMID_H
#ifdef _WIN32
#pragma once
#endif

#include "netadr.h"
#include "steam/steamclientpublic.h"

// Returns the same SteamID every time for the same address and index. Players who
// share an address need a different index each.
CSteamID SV_MakeSteamID( const netadr_t &adr, int nIndex );

#endif // SV_STEAMID_H
