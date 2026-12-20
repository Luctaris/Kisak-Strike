//============ SteamIDs that the server makes up for its players ============//
//
// Purpose: Without Steam nobody vouches for the SteamID of a player, so the
//			server makes one up from the IP address that the player connects from.
//
//===========================================================================//

#include "sv_steamid.h"
#include "filesystem.h"
#include "filesystem_engine.h"
#include "utlbuffer.h"
#include "utlstring.h"

#ifdef Verify
#undef Verify
#endif

#include "hmac.h"
#include "sha.h"
#include "osrng.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// CNetChan::IsValidFileForTransfer() doesn't let clients download this
#define STEAMID_KEY_FILE	"cfg/steamid_hash.key"
#define STEAMID_KEY_BYTES	32

//-----------------------------------------------------------------------------
// Purpose: Returns the secret that goes into the SteamIDs of this server.
//			Everyone on the server can see the SteamIDs. Without the secret, the IP
//			address of a player could be found by trying all of them.
//-----------------------------------------------------------------------------
static const CUtlString &GetSteamIDKey()
{
	static CUtlString s_Key;
	if ( !s_Key.IsEmpty() )
		return s_Key;

	char szKey[ 256 ] = { 0 };
	CUtlBuffer bufRead( 0, 0, CUtlBuffer::TEXT_BUFFER );
	if ( g_pFileSystem->ReadFile( STEAMID_KEY_FILE, "MOD", bufRead ) )
	{
		bufRead.GetString( szKey, sizeof( szKey ) );
	}

	if ( !szKey[ 0 ] )
	{
		unsigned char key[ STEAMID_KEY_BYTES ];
		CryptoPP::OS_GenerateRandomBlock( false, key, sizeof( key ) );
		V_binarytohex( key, sizeof( key ), szKey, sizeof( szKey ) );

		CUtlBuffer bufWrite( 0, 0, CUtlBuffer::TEXT_BUFFER );
		bufWrite.PutString( szKey );
		bufWrite.PutString( "\n" );
		g_pFileSystem->CreateDirHierarchy( "cfg", "MOD" );
		if ( g_pFileSystem->WriteFile( STEAMID_KEY_FILE, "MOD", bufWrite ) )
		{
			Msg( "Created " STEAMID_KEY_FILE ", which the SteamIDs of players are made with. Keep it secret.\n" );
		}
		else
		{
			Warning( "Couldn't write " STEAMID_KEY_FILE ". Players will get another SteamID after a restart.\n" );
		}
	}

	s_Key = szKey;
	return s_Key;
}

CSteamID SV_MakeSteamID( const netadr_t &adr, int nIndex )
{
	// The local player has the same ID no matter how they connect
	unsigned int unIP = ( adr.IsLoopback() || adr.IsLocalhost() ) ? 0x7F000001 : adr.GetIPHostByteOrder();

	unsigned char input[ 8 ];
	for ( int i = 0; i < 4; ++i )
	{
		input[ i ] = ( unIP >> ( 8 * i ) ) & 0xFF;
		input[ 4 + i ] = ( nIndex >> ( 8 * i ) ) & 0xFF;
	}

	const CUtlString &key = GetSteamIDKey();
	unsigned char digest[ CryptoPP::SHA256::DIGESTSIZE ];
	CryptoPP::HMAC< CryptoPP::SHA256 > hmac( (const unsigned char *)key.Get(), key.Length() );
	hmac.CalculateDigest( digest, input, sizeof( input ) );

	uint32 unAccountID = digest[ 0 ] | ( digest[ 1 ] << 8 ) | ( digest[ 2 ] << 16 ) | ( (uint32)digest[ 3 ] << 24 );
	if ( !unAccountID )
		unAccountID = 1;	// 0 isn't a valid account

	return CSteamID( unAccountID, k_EUniversePublic, k_EAccountTypeIndividual );
}
