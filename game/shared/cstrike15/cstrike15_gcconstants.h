//====== Copyright (C), Valve Corporation, All rights reserved. =======
//
// Purpose: Constants for the match data in cstrike15_gcmessages.proto
//
//=============================================================================

#ifndef CSTRIKE15_GCCONSTANTS_H
#define CSTRIKE15_GCCONSTANTS_H
#ifdef _WIN32
#pragma once
#endif

//=============================================================================

enum EMsgGCCStrike15_v2_MatchmakingGame_t // & 0xF (values from 1 to 15)
{
	// 1 .. 2 .. 3 are available
	k_EMsgGCCStrike15_v2_MatchmakingGame_ArmsRace			= 4,
	k_EMsgGCCStrike15_v2_MatchmakingGame_Demolition			= 5,
	k_EMsgGCCStrike15_v2_MatchmakingGame_Deathmatch			= 6,
	k_EMsgGCCStrike15_v2_MatchmakingGame_ClassicCasual		= 7,
	k_EMsgGCCStrike15_v2_MatchmakingGame_ClassicCompetitive	= 8, // Used since October 2012
	k_EMsgGCCStrike15_v2_MatchmakingGame_Cooperative		= 9,
	k_EMsgGCCStrike15_v2_MatchmakingGame_ScrimComp2v2		= 10, // Used since April 2017
	k_EMsgGCCStrike15_v2_MatchmakingGame_ScrimComp5v5		= 11, // Used since April 2017
	k_EMsgGCCStrike15_v2_MatchmakingGame_Skirmish			= 12, // Used since April 2017
	// 11 .. 15 are available
};

inline EMsgGCCStrike15_v2_MatchmakingGame_t MatchmakingGameTypeToGame( uint32 uiGameType )
{
	return ( EMsgGCCStrike15_v2_MatchmakingGame_t ) ( ( uiGameType >> 0 ) & 0xF );
}

inline uint32 MatchmakingGameTypeToMapGroup( uint32 uiGameType )
{
	return ( uiGameType >> 8 ) & 0xFFFFFF;
}

inline uint32 MatchmakingGameTypeGameMaxPlayers( EMsgGCCStrike15_v2_MatchmakingGame_t eGame )
{
	switch ( eGame )
	{
	case k_EMsgGCCStrike15_v2_MatchmakingGame_ArmsRace: return 10;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_Demolition: return 10;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_Deathmatch: return 16;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_ClassicCasual: return 20;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_ClassicCompetitive: return 10;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_Cooperative: return 2;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_ScrimComp2v2: return 4;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_ScrimComp5v5: return 10;
	case k_EMsgGCCStrike15_v2_MatchmakingGame_Skirmish: return 16; // $$$REI TODO Decide # of players in skirmish.  Right now using DM as base.
	default: return 10;
	}
}

//=============================================================================

enum EScoreLeaderboardDataEntryTag_t
{
	//
	// WARNING: These constants CANNOT be renumbered as they are stored in SQL!
	//

	k_EScoreLeaderboardDataEntryTag_undefined			= 0,
	k_EScoreLeaderboardDataEntryTag_Kills				= 1,
	k_EScoreLeaderboardDataEntryTag_Assists				= 2,
	k_EScoreLeaderboardDataEntryTag_Deaths				= 3,
	k_EScoreLeaderboardDataEntryTag_Points				= 4,
	k_EScoreLeaderboardDataEntryTag_Headshots			= 5,
	k_EScoreLeaderboardDataEntryTag_ShotsFired			= 6,
	k_EScoreLeaderboardDataEntryTag_ShotsOnTarget		= 7,
	k_EScoreLeaderboardDataEntryTag_HpDmgInflicted		= 8,
	k_EScoreLeaderboardDataEntryTag_HpDmgSuffered		= 9,
	k_EScoreLeaderboardDataEntryTag_TimeElapsed			= 10,
	k_EScoreLeaderboardDataEntryTag_TimeRemaining		= 11,
	k_EScoreLeaderboardDataEntryTag_RoundsPlayed		= 12,
	k_EScoreLeaderboardDataEntryTag_BonusPistolOnly		= 13,
	k_EScoreLeaderboardDataEntryTag_BonusHardMode		= 14,
	k_EScoreLeaderboardDataEntryTag_BonusChallenge		= 15,

	//
	// WARNING: These constants CANNOT be renumbered as they are stored in SQL!
	//
};

//=============================================================================

#endif //CSTRIKE15_GCCONSTANTS_H
