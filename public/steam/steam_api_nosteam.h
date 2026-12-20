//============ NO_STEAM: what is left of the Steam API without its library ============//
//
// Purpose: Steam is never there. The functions that libsteam_api would provide do nothing,
//			so SteamUser() and the like return NULL, as they do when Steam isn't running.
//			Included by steam_api.h and steam_gameserver.h.
//
//=====================================================================================//

#ifndef STEAM_API_NOSTEAM_H
#define STEAM_API_NOSTEAM_H

#if !defined( NO_STEAM )
#error "Only for builds without Steam"
#endif

// steam_api.h
S_API bool S_CALLTYPE SteamAPI_Init() { return false; }
S_API bool S_CALLTYPE SteamAPI_InitSafe() { return false; }
S_API void S_CALLTYPE SteamAPI_Shutdown() {}
S_API bool S_CALLTYPE SteamAPI_RestartAppIfNecessary( uint32 ) { return false; }
S_API void S_CALLTYPE SteamAPI_ReleaseCurrentThreadMemory() {}
S_API void S_CALLTYPE SteamAPI_WriteMiniDump( uint32, void*, uint32 ) {}
S_API void S_CALLTYPE SteamAPI_SetMiniDumpComment( const char * ) {}
S_API void S_CALLTYPE SteamAPI_RunCallbacks() {}
S_API void S_CALLTYPE SteamAPI_RegisterCallback( class CCallbackBase *, int ) {}
S_API void S_CALLTYPE SteamAPI_UnregisterCallback( class CCallbackBase * ) {}
S_API void S_CALLTYPE SteamAPI_RegisterCallResult( class CCallbackBase *, SteamAPICall_t ) {}
S_API void S_CALLTYPE SteamAPI_UnregisterCallResult( class CCallbackBase *, SteamAPICall_t ) {}
S_API bool S_CALLTYPE SteamAPI_IsSteamRunning() { return false; }
S_API void SteamAPI_SetTryCatchCallbacks( bool ) {}
S_API HSteamPipe SteamAPI_GetHSteamPipe() { return 0; }

// steam_api_internal.h
S_API HSteamUser SteamAPI_GetHSteamUser() { return 0; }
S_API void * S_CALLTYPE SteamInternal_CreateInterface( const char * ) { return NULL; }

#endif // STEAM_API_NOSTEAM_H
