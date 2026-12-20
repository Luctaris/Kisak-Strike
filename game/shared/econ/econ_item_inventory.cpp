//========= Copyright � 1996-2003, Valve LLC, All rights reserved. ============
//
// Purpose: 
//
//=============================================================================

#include "cbase.h"
#include "econ_item_inventory.h"
#include "vgui/ILocalize.h"
#include "tier3/tier3.h"
#include "econ_item_system.h"
#include "econ_item.h"
#include "shareddefs.h"
#include "filesystem.h"
#include "econ/econ_item_view_helpers.h"
#include "cdll_int.h"

#include "cs_econ_item_string_table.h"

#ifdef CLIENT_DLL
#include <igameevents.h>
#include "ienginevgui.h"
#include "clientmode_csnormal.h"
#else
#include "props_shared.h"
#include "basemultiplayerplayer.h"
#endif

#if defined( CSTRIKE15 )
#include "cs_gamerules.h"
#endif

#if defined(TF_CLIENT_DLL) || defined(TF_DLL)
#include "tf_gcmessages.h"
#include "tf_duel_summary.h"
#include "tf_player_info.h"
#include "econ/econ_claimcode.h"
#endif

#if defined(TF_DLL) && defined(GAME_DLL)
#include "tf_gc_api.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef _DEBUG
ConVar item_inventory_debug( "item_inventory_debug", "0", FCVAR_REPLICATED | FCVAR_CHEAT );
#endif

#ifdef CLIENT_DLL
extern ConVar econ_debug_loadout_ui;
#endif

#ifdef USE_DYNAMIC_ASSET_LOADING
//extern ConVar item_dynamicload;
#endif

#ifdef _DEBUG
#ifdef CLIENT_DLL
ConVar item_debug_clientacks( "item_debug_clientacks", "0", FCVAR_CLIENTDLL );
#endif
#endif // _DEBUG

#ifdef CLIENT_DLL

extern char g_szGeneratingTradingIconPath[ MAX_PATH ];
int g_nGeneratingTradingIconSpew = -1;

void CInventoryItemUpdateManager::Update( float frametime )
{
	// Update items that need fixup
	{
		m_fixupListMutex.Lock();

		int32 nTailIdx = m_fixupList.Count() - 1; 
		if ( nTailIdx >= 0 )
		{
			CEconItemView &item = *m_fixupList[nTailIdx];
			item.FinishLoadCachedInventoryImage( item.m_inventoryImageRgba.Base(), item.m_nNumAsyncReadBytes, item.m_asyncStatus );
			m_fixupList.Remove( nTailIdx );
		}

		m_fixupListMutex.Unlock();
	}

	int nTail = m_ManagedItems.Count() - 1;
	if ( nTail < 0 )
	{
		g_nGeneratingTradingIconSpew = -1;
		return;
	}

	CEconItemView *pItemView = m_ManagedItems[ nTail ];

	if ( g_szGeneratingTradingIconPath[ 0 ] )
	{
		const CPaintKit *pPaintKit = pItemView->GetCustomPaintKit();
		if ( pPaintKit )
		{
			if ( g_nGeneratingTradingIconSpew == -1 || g_nGeneratingTradingIconSpew > m_ManagedItems.Count() )
			{
				g_nGeneratingTradingIconSpew = m_ManagedItems.Count();
				DevMsg( "Generating icon [%s]%s, %i remaining!\n", pPaintKit->sName.Get(), pItemView->GetItemDefinition()->GetDefinitionName(), m_ManagedItems.Count() );
			}
		}
	}

	m_ManagedItems.Remove( nTail );

	pItemView->Update();
}

CInventoryItemUpdateManager g_InventoryItemUpdateManager;


#endif // #ifdef CLIENT_DLL

// Inventory Less function.
// Used to sort the inventory items into their positions.
bool CInventoryListLess::Less( CEconItemView* const &src1, CEconItemView *const &src2, void *pCtx )
{
	int iPos1 = src1->GetInventoryPosition();
	int iPos2 = src2->GetInventoryPosition();

	// Context can be specified to point to a func that extracts the position from the backend position.
	// Necessary if your inventory packs a bunch of info into the position instead of using it just as a position.
	if ( pCtx )
	{
		CPlayerInventory *pInv = (CPlayerInventory*)pCtx;
		iPos1 = pInv->ExtractInventorySortPosition( iPos1 );
		iPos2 = pInv->ExtractInventorySortPosition( iPos2 );
	}

	if ( iPos1 < iPos2 )
		return true;

	return false;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
CInventoryManager::CInventoryManager( void )
#ifdef CLIENT_DLL
	: m_mapPredictedFilledSlots( DefLessFunc( uint32 ) )
#endif
{
#ifdef CLIENT_DLL
	m_iPredictedDiscards = 0;
#endif
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::RegisterPlayerInventory( CPlayerInventory *pInventory, const CSteamID &steamIDOwner )
{
	if ( m_pInventories.Find( pInventory ) == m_pInventories.InvalidIndex() )
	{
		m_pInventories.AddToTail( pInventory );
	}

	// Make sure we don't already have somebody else's stuff on hand
	if ( pInventory->m_OwnerID != steamIDOwner )
	{
		pInventory->SOClear();
		pInventory->m_OwnerID = steamIDOwner;
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CPlayerInventory *CInventoryManager::GetInventoryForAccount( uint32 iAccountID )
{
	FOR_EACH_VEC( m_pInventories, i )
	{
		CPlayerInventory* pInventory = m_pInventories[i];
		if ( pInventory->GetOwner().GetAccountID() == iAccountID )
			return pInventory;
	}
	return NULL;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::DeregisterInventory( CPlayerInventory *pInventory )
{
	m_pInventories.FindAndRemove( pInventory );
}


#ifdef CLIENT_DLL

void CInventoryManager::DestroyPlayerInventoryObject( CPlayerInventory *pPlayerInventory ) const
{
	if ( pPlayerInventory )
	{
		pPlayerInventory->Shutdown();
	}

	delete pPlayerInventory;
}

#endif

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CInventoryManager::Init( void )
{
#if defined (CLIENT_DLL)
	// Make sure the cache directory exists
	g_pFullFileSystem->CreateDirHierarchy( ECON_ITEM_GENERATED_ICON_DIR, "DEFAULT_WRITE_PATH" );
#endif

	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::PostInit( void )
{
	// Initialize the item system.
	ItemSystem()->Init();
}

//-----------------------------------------------------------------------------
void CInventoryManager::Shutdown()
{
	int nInventoryCount = m_pInventories.Count();
	for ( int iInventory = 0; iInventory < nInventoryCount; ++iInventory )
	{
		CPlayerInventory *pInventory = m_pInventories[iInventory];
		if ( pInventory )
		{
			pInventory->SOClear();
		}
	}
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::LevelInitPreEntity()
{
	// Throw out any testitem definitions
	for ( int i = 0; i < TESTITEM_DEFINITIONS_COUNT; i++ )
	{
		int iNewDef = TESTITEM_DEFINITIONS_BEGIN_AT + i;
		ItemSystem()->GetItemSchema()->ItemTesting_DiscardTestDefinition( iNewDef );
	}

	// Precache all item models we've got
#ifdef GAME_DLL
	CUtlVector<const char *> vecPrecacheStrings;
#endif // GAME_DLL
	const CEconItemSchema::ItemDefinitionMap_t& mapItemDefs = ItemSystem()->GetItemSchema()->GetItemDefinitionMap();
	FOR_EACH_MAP_FAST( mapItemDefs, i )
	{
		CEconItemDefinition *pData = mapItemDefs[i];

		pData->SetHasBeenLoaded( true );

#ifdef GAME_DLL
		bool bDynamicLoad = false;

#ifdef USE_DYNAMIC_ASSET_LOADING
		bDynamicLoad = true;//item_dynamicload.GetBool();
#endif // USE_DYNAMIC_ASSET_LOADING

		// Robin: Don't precache all assets up front.
		bDynamicLoad = true;

		pData->GeneratePrecacheModelStrings( bDynamicLoad, &vecPrecacheStrings );

		// Precache the models and the gibs for everything the definition requested.
		FOR_EACH_VEC( vecPrecacheStrings, i )
		{
			// Ignore any objects which requested an empty precache string for whatever reason.
			if ( vecPrecacheStrings[i] && vecPrecacheStrings[i][0] )
			{
				int iModelIndex = CBaseEntity::PrecacheModel( vecPrecacheStrings[i] );
				PrecacheGibsForModel( iModelIndex );
			}
		}

		vecPrecacheStrings.RemoveAll();

		pData->GeneratePrecacheSoundStrings( &vecPrecacheStrings );

		// Precache the sounds for everything
		FOR_EACH_VEC( vecPrecacheStrings, i )
		{
			// Ignore any objects which requested an empty precache string for whatever reason.
			if ( vecPrecacheStrings[i] && vecPrecacheStrings[i][0] )
			{
				CBaseEntity::PrecacheScriptSound( vecPrecacheStrings[i] );
			}
		}

		vecPrecacheStrings.RemoveAll();

		pData->GeneratePrecacheEffectStrings( &vecPrecacheStrings );

		// Precache the sounds for everything
		FOR_EACH_VEC( vecPrecacheStrings, i )
		{
			// Ignore any objects which requested an empty precache string for whatever reason.
			if ( vecPrecacheStrings[i] && vecPrecacheStrings[i][0] )
			{
				PrecacheEffect( vecPrecacheStrings[i] );
			}
		}

		vecPrecacheStrings.RemoveAll();
#endif //#ifdef GAME_DLL

#if defined(CSTRIKE15) && ( defined( CLIENT_DLL ) || defined( GAME_DLL ) )
		const char *szSlot = pData->GetRawDefinition()->GetString("item_slot");
		if ( szSlot && (
			!V_stricmp( szSlot, "secondary" ) ||
			!V_stricmp( szSlot, "smg" ) ||
			!V_stricmp( szSlot, "heavy" ) ||
			!V_stricmp( szSlot, "rifle" )
			) )
		{
			extern void GenerateWeaponRecoilPatternForItemDefinition( item_definition_index_t idx );
			GenerateWeaponRecoilPatternForItemDefinition( pData->GetDefinitionIndex() );
		}
#endif
	}

	// We reset the cached attribute class strings, since it's invalidated by level changes
	ItemSystem()->ResetAttribStringCache();

#ifdef GAME_DLL
	ItemSystem()->ReloadWhitelist();
#endif
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::LevelShutdownPostEntity()
{
	// We reset the cached attribute class strings, since it's invalidated by level changes
	ItemSystem()->ResetAttribStringCache();
}

#ifdef CLIENT_DLL

void CInventoryManager::ClearLocalInventoryImages( const CCommand &args )
{
	CPlayerInventory *pInventory = GetLocalInventory();
	if ( !pInventory )
		return;

	for ( int i = 0; i < pInventory->GetItemCount(); i++ )
	{
		CEconItemView *pItem = pInventory->GetItem(i);
		if ( pItem )
		{
			pItem->ClearInventoryImageRgba();
		}
	}
}

void CInventoryManager::InsertMaterialGenerationJob( CEconItemView *pItemView )
{
	g_InventoryItemUpdateManager.AddItemView( pItemView );
}

void CInventoryManager::OnDestroyEconItemView( CEconItemView *pItemView )
{
	g_InventoryItemUpdateManager.RemoveItemView( pItemView );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::DeleteItem( itemid_t iItemID, bool bRecycle )
{
	/** Removed for partner depot **/
}

//-----------------------------------------------------------------------------
// Purpose: Tries to move the specified item into the player's backpack.
//			FAILS if the backpack is full. Returns false in that case.
//-----------------------------------------------------------------------------
bool CInventoryManager::SetItemBackpackPosition( CEconItemView *pItem, uint32 iPosition, bool bForceUnequip, bool bAllowOverflow )
{
	CPlayerInventory *pInventory = GetLocalInventory();
	if ( !pInventory )
		return false;

	const int iMaxItems = pInventory->GetMaxItemCount();
	if ( !iPosition )
	{
		// Build a list of empty slots. We track extra slots beyond the backpack for overflow.
		CUtlVector< bool > bFilledSlots;
		bFilledSlots.SetSize( iMaxItems * 2 );
		for ( int i = 0; i < bFilledSlots.Count(); ++i )
		{
			bFilledSlots[i] = false;
		}
		for ( int i = 0; i < pInventory->GetItemCount(); i++ )
		{
			CEconItemView *pTmpItem = pInventory->GetItem(i);
			// Ignore the item we're moving.
			if ( pTmpItem == pItem )
				continue;

			int iBackpackPos = GetBackpackPositionFromBackend( pTmpItem->GetInventoryPosition() );
			if ( iBackpackPos >= 0 && iBackpackPos < bFilledSlots.Count() )
			{
				bFilledSlots[iBackpackPos] = true;
			}
		}

		// Add predicted filled slots
		for ( int i = m_mapPredictedFilledSlots.FirstInorder(); i != m_mapPredictedFilledSlots.InvalidIndex(); i = m_mapPredictedFilledSlots.NextInorder( i ) )
		{
			uint32 iBackpackPos = m_mapPredictedFilledSlots.Key( i );
			uint64 ullItemID = m_mapPredictedFilledSlots.Element( i );

			if ( ullItemID == pItem->GetItemID() )
			{
				// We already predicted the location of this item.
				return !(iBackpackPos > (uint32)iMaxItems);
			}

			if ( iBackpackPos < (uint32) bFilledSlots.Count() )
			{
				bFilledSlots[iBackpackPos] = true;
			}
		}

		// Now find an empty slot
		for ( int i = 1; i < bFilledSlots.Count(); i++ )
		{
			if ( !bFilledSlots[i] )
			{
				iPosition = i;
				break;
			}
		}

		if ( !iPosition )
			return false;
	}

	if ( !bAllowOverflow && iPosition > (uint32)iMaxItems )
		return false;

	//Warning("Moved item %llu to backpack slot: %d\n", pItem->GetItemID(), iPosition );

	uint32 iBackendPosition = bForceUnequip ? 0 : pItem->GetInventoryPosition();
	SetBackpackPosition( &iBackendPosition, iPosition );
	UpdateInventoryPosition( pInventory, pItem->GetItemID(), iBackendPosition );

	m_mapPredictedFilledSlots.Insert( iPosition, pItem->GetItemID() );
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::MoveItemToBackpackPosition( CEconItemView *pItem, int iBackpackPosition )
{
	CEconItemView *pOldItem = GetItemByBackpackPosition( iBackpackPosition );
	if ( pOldItem )
	{
		// Move the item in the new spot to our current spot
		SetItemBackpackPosition( pOldItem, GetBackpackPositionFromBackend(pItem->GetInventoryPosition()) );

		//Warning("Moved OLD item %llu to backpack slot: %d\n", pOldItem->GetItemID(), GetBackpackPositionFromBackend(iBackendPosition) );
	}

	// Move the item to the new spot
	SetItemBackpackPosition( pItem, iBackpackPosition );

	//Warning("Moved item %llu to backpack slot: %d\n", pItem->GetItemID(), iBackpackPosition );
}

#ifdef TF_DLL
//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
class CWaitForBackpackSortFinishDialog : public CGenericWaitingDialog
{
public:
	CWaitForBackpackSortFinishDialog( vgui::Panel *pParent ) : CGenericWaitingDialog( pParent )
	{
	}

protected:
	virtual void OnTimeout()
	{
		InventoryManager()->SortBackpackFinished();
	}
};
#endif

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::SortBackpackBy( uint32 iSortType )
{
	/** Removed for partner depot **/
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::SortBackpackFinished( void )
{
	m_bInBackpackSort = false;

	GetLocalInventory()->SendInventoryUpdateEvent();
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::UpdateInventoryPosition( CPlayerInventory *pInventory, uint64 ulItemID, uint32 unNewInventoryPos )
{
	/** Removed for partner depot **/
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::UpdateInventoryEquippedState( CPlayerInventory *pInventory, uint64 ulItemID, equipped_class_t unClass, equipped_slot_t unSlot, bool bSwap /*= false*/ )
{
	C_EconItemView *pItem = pInventory->GetInventoryItemByItemID( ulItemID );

	bool bIsBaseItem = false;

	const CEconItemDefinition *pItemDef = NULL;

	// The Item isn't in the inventory, test for base item.
	if ( !pItem )
	{
		//Warning("Attempt to update equipped state failure: %s.\n", "could not find matching item ID");
		if ( !CombinedItemIdIsDefIndexAndPaint( ulItemID ) )
			return;

		pItemDef = GetItemSchema()->GetItemDefinition( CombinedItemIdGetDefIndex( ulItemID ) ) ; 
		if ( !pItemDef )
			return;

		bIsBaseItem = pItemDef->IsBaseItem();
	}

	if ( !bIsBaseItem && !pInventory->GetSOCDataForItem( ulItemID ) )
	{
		//Warning("Attempt to update equipped state failure: %s\n", "could not find SOC data for item");
		return;
	}

#ifdef CLIENT_DLL
	// If this is a set item, other owned items in the set need their descriptions updated

	if ( pItem )
	{
		int nSetIndex = pItem->GetItemSetIndex();
		if ( nSetIndex >= 0 )
		{
			const CEconItemSetDefinition *pItemSetDef = GetItemSchema()->GetItemSetByIndex( nSetIndex );
			if ( pItemSetDef && !pItemSetDef->m_bIsCollection )
			{
				pInventory->MarkSetItemDescriptionsDirty( nSetIndex );
			}
		}
	}
#endif
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CInventoryManager::ShowItemsPickedUp( bool bForce, bool bReturnToGame, bool bNoPanel )
{
	/** Removed for partner depot **/
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CInventoryManager::CheckForRoomAndForceDiscard( void )
{
	/** Removed for partner depot **/
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CEconItemView *CInventoryManager::GetItemByBackpackPosition( int iBackpackPosition )
{
	CPlayerInventory *pInventory = GetLocalInventory();
	if ( !pInventory )
		return NULL;

	// Backpack positions start from 1
	if ( iBackpackPosition <= 0 || iBackpackPosition >= pInventory->GetMaxItemCount() )
	{
		return NULL;
	}

	for ( int i = 0; i < pInventory->GetItemCount(); i++ )
	{
		CEconItemView *pItem = pInventory->GetItem(i);
		if ( GetBackpackPositionFromBackend( pItem->GetInventoryPosition() ) == iBackpackPosition )
			return pItem;
	}

	return NULL;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
bool CInventoryManager::HasBeenAckedByClient( CEconItemView *pItem )
{
	return ( m_rbItemIdsClientAck.Find( pItem->GetItemID() ) != m_rbItemIdsClientAck.InvalidIndex() );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::SetAckedByClient( CEconItemView *pItem )
{
	m_rbItemIdsClientAck.InsertIfNotFound( pItem->GetItemID() );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CInventoryManager::SetAckedByGC( CEconItemView *pItem, bool bSave )
{
	m_rbItemIdsClientAck.Remove( pItem->GetItemID() );
}

bool CInventoryManager::BGetPlayerQuestIdPointsRemaining( uint16 unQuestID, uint32 &numPointsRemaining, uint32 &numPointsUncommitted )
{
	/** Removed for partner depot **/
	return true;
}

CEconItemView* CInventoryManager::CreateReferenceEconItem( item_definition_index_t iDefIndex, int iPaintIndex, uint8 ub1 )
{
	int iNewItem = m_pTempReferenceItems.AddToTail( new CEconItemView );
	CEconItemView *pItemView = m_pTempReferenceItems[ iNewItem ];

	pItemView->Init( iDefIndex, AE_UNIQUE, AE_USE_SCRIPT_VALUE, true );

	static CSchemaItemDefHandle hItemDefSticker( "sticker" );
	static CSchemaItemDefHandle hItemDefSpray( "spray" );
	static CSchemaItemDefHandle hItemDefSprayPaint( "spraypaint" );

	static CSchemaItemDefHandle hItemDefQuest( "quest" );
	static CSchemaAttributeDefHandle pAttr_QuestID( "quest id" );

	static CSchemaItemDefHandle hItemDefMusicKit( "musickit" );
	static CSchemaAttributeDefHandle pAttr_MusicID( "music id" );

	if ( !pItemView->IsValid() )
		return NULL;

	if ( iPaintIndex > 0 )
	{
		if ( ( hItemDefSticker && iDefIndex == hItemDefSticker->GetDefinitionIndex() )
			|| ( hItemDefSpray && iDefIndex == hItemDefSpray->GetDefinitionIndex() )
			|| ( hItemDefSprayPaint && iDefIndex == hItemDefSprayPaint->GetDefinitionIndex() ) )
		{
			float flStickerID = *((float*)&iPaintIndex);
			pItemView->SetOrAddAttributeValueByName( "sticker slot 0 id", flStickerID );

			if ( ub1 )
			{
				uint32 ub1_32 = ub1;
				float flub1_fl = *( ( float* ) &ub1_32 );
				pItemView->SetOrAddAttributeValueByName( "spray tint id", flub1_fl );
			}

			const CEconItemDefinition *pItemDef = GetItemSchema()->GetItemDefinition( iDefIndex );
			const CStickerKit *pStickerKit = GetItemSchema()->GetStickerKitDefinition( iPaintIndex );

			pItemView->SetItemRarityOverride( EconRarity_CombinedItemAndPaintRarity( pItemDef->GetRarity(), pStickerKit->nRarity ) );
		}
		else if ( hItemDefQuest && pAttr_QuestID && iDefIndex == hItemDefQuest->GetDefinitionIndex() )
		{
			int iQuestID = iPaintIndex;

			if ( iQuestID )
			{
				uint32 numPointsRemaining = 0;
				uint32 numPointsUncommitted = 0;
				if ( BGetPlayerQuestIdPointsRemaining( iQuestID, numPointsRemaining, numPointsUncommitted ) && numPointsRemaining )
				{
					float flPointsRemaining = *( ( float* ) &numPointsRemaining );
					pItemView->SetOrAddAttributeValueByName( "quest points remaining", flPointsRemaining );

					float flPointsUncommitted = *( ( float* ) &numPointsUncommitted );
					pItemView->SetOrAddAttributeValueByName( "operation points", flPointsUncommitted );
				}

				float flQuestID = *( ( float* )&iQuestID );
				pItemView->SetOrAddAttributeValueByName( "quest id", flQuestID );

			}


			pItemView->SetItemRarityOverride( 1 ); // TODO: different missions rarity?
		}
		else if ( hItemDefMusicKit && pAttr_MusicID && iDefIndex == hItemDefMusicKit->GetDefinitionIndex() )
		{
			if ( iPaintIndex )
			{
				float flMusicID = *( ( float* )&iPaintIndex );
				pItemView->SetOrAddAttributeValueByName( "music id", flMusicID );

				if ( ub1 )
				{	// This is how StatTrak Music Kits are made
					Assert( ub1 == AE_STRANGE );
					pItemView->SetItemQualityOverride( ub1 );
				}
			}
		}
		else
		{
			pItemView->SetOrAddAttributeValueByName( "set item texture prefab", iPaintIndex );

			const CEconItemDefinition *pItemDef = GetItemSchema()->GetItemDefinition( iDefIndex );

			AssertMsg1( pItemDef, "Failed to get item definition for index: %i\n", iDefIndex );
			if ( !pItemDef )
				return NULL;

			const CPaintKit *pPaintKit = GetItemSchema()->GetPaintKitDefinition( iPaintIndex );

			AssertMsg1( pPaintKit, "Failed to get paintkit definition for index: %i\n", iPaintIndex );
			if ( !pPaintKit )
				return NULL;

			pItemView->SetItemRarityOverride( EconRarity_CombinedItemAndPaintRarity( pItemDef->GetRarity(), pPaintKit->nRarity ) );
		}

#ifdef CLIENT_DLL
		InsertMaterialGenerationJob( pItemView );
#endif // #ifdef CLIENT_DLL
	}
	else
	{
		if ( pItemView->GetItemDefinition() && !pItemView->GetItemDefinition()->IsBaseItem() )
		{
			pItemView->SetItemRarityOverride( pItemView->GetItemDefinition()->GetRarity() );

			// Genuine collectibles will force the item quality
			uint8 unDefinitionQuality = pItemView->GetItemDefinition()->GetQuality();
			if ( unDefinitionQuality == AE_GENUINE )
			{
				pItemView->SetItemQualityOverride( unDefinitionQuality );
			}
		}
		else
		{
			pItemView->SetItemRarityOverride( 0 /* default aka stock */ );
		}
	}

	return pItemView;
}

void CInventoryManager::RemoveReferenceEconItem( item_definition_index_t iDefIndex, int iPaintIndex, uint8 ub1 )
{
	static CSchemaItemDefHandle hItemDefSticker( "sticker" );
	static CSchemaItemDefHandle hItemDefSpray( "spray" );
	static CSchemaItemDefHandle hItemDefSprayPaint( "spraypaint" );
	static CSchemaAttributeDefHandle pAttr_SprayTintID( "spray tint id" );

	static CSchemaItemDefHandle hItemDefQuest( "quest" );
	static CSchemaAttributeDefHandle pAttr_QuestID( "quest id" );

	static CSchemaItemDefHandle hItemDefMusicKit( "musickit" );
	static CSchemaAttributeDefHandle pAttr_MusicID( "music id" );

	static CSchemaItemDefHandle hItemDefWearable( "wearable" );

	FOR_EACH_VEC( m_pTempReferenceItems, i )
	{
		CEconItemView *pItem = m_pTempReferenceItems[ i ];

		if ( pItem->GetItemIndex() == iDefIndex )
		{
			if ( ( hItemDefSticker && iDefIndex == hItemDefSticker->GetDefinitionIndex() )
				|| ( hItemDefSpray && iDefIndex == hItemDefSpray->GetDefinitionIndex() )
				|| ( hItemDefSprayPaint && iDefIndex == hItemDefSprayPaint->GetDefinitionIndex() ) )
			{
				uint32 unTintID = 0;
				if ( ( pItem->GetStickerAttributeBySlotIndexInt( 0, k_EStickerAttribute_ID, 0 ) == uint32( iPaintIndex ) ) &&
					pAttr_SprayTintID && ( pItem->FindAttribute( pAttr_SprayTintID, &unTintID ), ( unTintID == ub1 ) )
					)
				{
					m_pTempReferenceItems.Remove( i );
					return;
				}
			}
			else if ( hItemDefQuest && pAttr_QuestID && iDefIndex == hItemDefQuest->GetDefinitionIndex() )
			{
				uint32 unQuestID = 0;
				if ( pItem->FindAttribute( pAttr_QuestID, &unQuestID ) && ( unQuestID == uint32( iPaintIndex ) ) )
				{
					m_pTempReferenceItems.Remove( i );
					return;
				}
			}
			else if ( hItemDefMusicKit && pAttr_MusicID && iDefIndex == hItemDefMusicKit->GetDefinitionIndex() )
			{
				uint32 unMusicID = 0;
				if ( pItem->FindAttribute( pAttr_MusicID, &unMusicID ) && ( unMusicID == uint32( iPaintIndex ) ) )
				{	// Music Kits can be regular or StatTrak
					int iQualityNeeded = ub1 ? ub1 : AE_UNIQUE;
					if ( iQualityNeeded == pItem->GetQuality() )
					{
						m_pTempReferenceItems.Remove( i );
						return;
					}
				}
			}
			else // code is currently valid for both wearables and weapons with paint kits
			{
				if ( pItem->GetCustomPaintKitIndex() == iPaintIndex )
				{
					m_pTempReferenceItems.Remove( i );
					return;
				}
			}
		}
	}
}

CEconItemView* CInventoryManager::FindReferenceEconItem( item_definition_index_t iDefIndex, int iPaintIndex, uint8 ub1 )
{
	static CSchemaItemDefHandle hItemDefSticker( "sticker" );
	static CSchemaItemDefHandle hItemDefSpray( "spray" );
	static CSchemaItemDefHandle hItemDefSprayPaint( "spraypaint" );
	static CSchemaAttributeDefHandle pAttr_SprayTintID( "spray tint id" );

	static CSchemaItemDefHandle hItemDefQuest( "quest" );
	static CSchemaAttributeDefHandle pAttr_QuestID( "quest id" );

	static CSchemaItemDefHandle hItemDefMusicKit( "musickit" );
	static CSchemaAttributeDefHandle pAttr_MusicID( "music id" );

	FOR_EACH_VEC( m_pTempReferenceItems, i )
	{
		CEconItemView *pItem = m_pTempReferenceItems[ i ];

		if ( pItem->GetItemIndex() == iDefIndex )
		{
			if ( ( hItemDefSticker && iDefIndex == hItemDefSticker->GetDefinitionIndex() )
				|| ( hItemDefSpray && iDefIndex == hItemDefSpray->GetDefinitionIndex() )
				|| ( hItemDefSprayPaint && iDefIndex == hItemDefSprayPaint->GetDefinitionIndex() ) )
			{
				uint32 unTintID = 0;
				if ( ( pItem->GetStickerAttributeBySlotIndexInt( 0, k_EStickerAttribute_ID, 0 ) == uint32( iPaintIndex ) ) &&
					pAttr_SprayTintID && ( pItem->FindAttribute( pAttr_SprayTintID, &unTintID ), ( unTintID == ub1 ) )
					)
				{
					return pItem;
				}
			}
			else if ( hItemDefQuest && pAttr_QuestID && iDefIndex == hItemDefQuest->GetDefinitionIndex() )
			{
				uint32 unQuestID = 0;
				if ( pItem->FindAttribute( pAttr_QuestID, &unQuestID ) && ( unQuestID == uint32( iPaintIndex ) ) )
				{
					// Ensure that the points remaining attribute is correct, just always stomp it
					uint32 numPointsRemaining = 0;
					uint32 numPointsUncommitted = 0;
					if ( BGetPlayerQuestIdPointsRemaining( unQuestID, numPointsRemaining, numPointsUncommitted ) && numPointsRemaining )
					{
						float flPointsRemaining = *( ( float* ) &numPointsRemaining );
						pItem->SetOrAddAttributeValueByName( "quest points remaining", flPointsRemaining );

						float flPointsUncommitted = *( ( float* ) &numPointsUncommitted );
						pItem->SetOrAddAttributeValueByName( "operation points", flPointsUncommitted );
					}
					return pItem;
				}
			}
			else if ( hItemDefMusicKit && pAttr_MusicID && iDefIndex == hItemDefMusicKit->GetDefinitionIndex() )
			{
				uint32 unMusicID = 0;
				if ( pItem->FindAttribute( pAttr_MusicID, &unMusicID ) && ( unMusicID == uint32( iPaintIndex ) ) )
				{	// Music Kits can be regular or StatTrak
					int iQualityNeeded = ub1 ? ub1 : AE_UNIQUE;
					if ( iQualityNeeded == pItem->GetQuality() )
						return pItem;
				}
			}
			else   // code is currently valid for both wearables and weapons with paint kits
			{
				if ( pItem->GetCustomPaintKitIndex() == iPaintIndex )
				{
					return pItem;
				}
			}
		}
	}

	return NULL;
}

CEconItemView* CInventoryManager::FindOrCreateReferenceEconItem( item_definition_index_t iDefIndex, int iPaintIndex, uint8 ub1 )
{
	CEconItemView *pItem = FindReferenceEconItem( iDefIndex, iPaintIndex, ub1 );

	if ( !pItem )
	{
		pItem = CreateReferenceEconItem( iDefIndex, iPaintIndex, ub1 );
	}

	return pItem;
}


CEconItemView* CInventoryManager::FindOrCreateReferenceEconItem( itemid_t ullFauxItemId )
{
	if ( !CombinedItemIdIsDefIndexAndPaint( ullFauxItemId) )
	{
		Assert(0);
		return NULL;
	}

	item_definition_index_t nDefIndex = CombinedItemIdGetDefIndex( ullFauxItemId );
	uint16 nPaintIndex = CombinedItemIdGetPaint( ullFauxItemId );
	uint8 ub1 = CombinedItemIdGetUB1( ullFauxItemId );

	return FindOrCreateReferenceEconItem( nDefIndex, nPaintIndex, ub1 );
}

#endif // CLIENT_DLL


//=======================================================================================================================
// PLAYER INVENTORY
//=======================================================================================================================
//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CPlayerInventory::CPlayerInventory( void )
{
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
CPlayerInventory::~CPlayerInventory()
{
}

void CPlayerInventory::Shutdown()
{
	SOClear();

	InventoryManager()->DeregisterInventory( this );
}


//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CPlayerInventory::SOClear()
{
	m_Items.Purge();
	m_aDefaultEquippedDefinitionItems.PurgeAndDeleteElements();
}


//-----------------------------------------------------------------------------
// Purpose: Helper function to add a new item for a econ item
//-----------------------------------------------------------------------------
bool CPlayerInventory::AddEconItem( CEconItem * pItem, bool bUpdateAckFile, bool bWriteAckFile, bool bCheckForNewItems )
{
	CEconItemView *pNewItem = new CEconItemView;
	if( !FilloutItemFromEconItem( pNewItem, pItem ) )
	{
		return false;
	}

#ifndef CLIENT_DLL
	CEconItemView::s_mapLookupByID.InsertOrReplace( pItem->GetItemID(),
			CombinedItemIdMakeFromDefIndexAndPaint(
				pItem->GetDefinitionIndex(), pItem->GetCustomPaintKitIndex() )
		);
	// Also insert the fact that this account owns an item of this defindex
	CEconItemView::s_mapLookupByID.InsertOrReplace(
			(1ull << 63)
			| ( uint64( GetOwner().GetAccountID() & 0x7FFFFFFF ) << 32 )
			| pItem->GetDefinitionIndex(),
			0ull
		);
#endif

	m_Items.Add( pNewItem );
	ItemHasBeenUpdated( pNewItem, bUpdateAckFile, bWriteAckFile, k_EInventoryItemCreated );

	int nItemSet = pItem->GetItemSetIndex();
	if ( nItemSet )
	{
		const CEconItemSetDefinition *pItemSetDef = GetItemSchema()->GetItemSetByIndex( nItemSet );
		if ( pItemSetDef && pItemSetDef->m_bIsCollection )
		{
			MarkSetItemDescriptionsDirty( nItemSet );
		}
	}

#ifdef CLIENT_DLL
	if ( bCheckForNewItems && InventoryManager()->GetLocalInventory() == this )
	{
		bool bNotify = IsUnacknowledged( pItem->GetInventoryToken() );
		// ignore Halloween drops
		bNotify &= pItem->GetOrigin() != kEconItemOrigin_HalloweenDrop;
		// only notify for specific reasons
		unacknowledged_item_inventory_positions_t reason = GetUnacknowledgedReason( pItem->GetInventoryToken() );
		bNotify &= 
			reason == UNACK_ITEM_DROPPED || reason == UNACK_ITEM_SUPPORT || 
			reason == UNACK_ITEM_EARNED || reason == UNACK_ITEM_REFUNDED || 
			reason == UNACK_ITEM_COLLECTION_REWARD || reason == UNACK_ITEM_TRADED ||
			reason == UNACK_ITEM_RECYCLING || reason == UNACK_ITEM_PURCHASED;
		if ( bNotify )
		{
			OnHasNewItems();
		}		
	}
#endif
	return true;
}

bool CInventoryManager::IsValidPlayerClass( equipped_class_t unClass )
{
	const bool bResult = ItemSystem()->GetItemSchema()->IsValidClass( unClass );
	AssertMsg( bResult, "Invalid player class!" );
	return bResult;
}

bool CInventoryManager::IsValidSlot( equipped_slot_t unSlot )
{
	const bool bResult = ItemSystem()->GetItemSchema()->IsValidItemSlot( unSlot );
	AssertMsg( bResult, "Invalid item slot!" );
	return bResult;
}

//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CPlayerInventory::ItemHasBeenUpdated( CEconItemView *pItem, bool bUpdateAckFile, bool bWriteAckFile, EInventoryItemEvent eEventType )
{
#ifdef CLIENT_DLL
	// Handle the clientside ack file
	if ( bUpdateAckFile && !IsUnacknowledged(pItem->GetInventoryPosition()) )
	{
		if ( InventoryManager()->GetLocalInventory() == this )
		{
			InventoryManager()->SetAckedByGC( pItem, bWriteAckFile );
		}
	}
#endif
}

void CPlayerInventory::MarkSetItemDescriptionsDirty( int nItemSetIndex )
{
	int nInventoryCount = GetItemCount();
	for ( int i = 0; i < nInventoryCount; i++ )
	{
		CEconItemView *pPotentialSetItem = GetItem( i );
		if ( !pPotentialSetItem )
			continue;

		if ( pPotentialSetItem->GetItemSetIndex() == nItemSetIndex )
		{
			pPotentialSetItem->MarkDescriptionDirty();
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: On the client this sends the "inventory_updated" event. On the server
//			it does nothing.
//-----------------------------------------------------------------------------
void CPlayerInventory::SendInventoryUpdateEvent()
{
#ifdef CLIENT_DLL
	IGameEvent *event = gameeventmanager->CreateEvent( "inventory_updated" );
	if ( event )
	{
		gameeventmanager->FireEventClientSide( event );
	}
#endif
}


//-----------------------------------------------------------------------------
// Purpose: Fills out all the fields in the script item based on what's in the
//			econ item
//-----------------------------------------------------------------------------
bool CPlayerInventory::FilloutItemFromEconItem( CEconItemView *pScriptItem, CEconItem *pEconItem )
{
	// We need to detect the case where items have been updated & moved bags / positions.
	uint32 iOldPos = pScriptItem->GetInventoryPosition();
	bool bWasInThisBag = ItemShouldBeIncluded( iOldPos );

	// Ignore items that this inventory doesn't care about
	if ( !ItemShouldBeIncluded( pEconItem->GetInventoryToken() ) )
	{
		// The item has been moved out of this bag. Ensure our derived inventory classes know.
		if ( bWasInThisBag )
		{
			// We need to update it before it's removed.
			ItemHasBeenUpdated( pScriptItem, false, false, k_EInventoryItemDestroyed );

			RemoveItem( pEconItem->GetItemID() );
		}

		return false;
	}

	pScriptItem->Init( pEconItem->GetDefinitionIndex(), pEconItem->GetQuality(), pEconItem->GetItemLevel(), pEconItem->GetAccountID() );
	if ( !pScriptItem->IsValid() )
		return false;

	pScriptItem->SetItemID( pEconItem->GetItemID() );

	pScriptItem->SetInventoryPosition( pEconItem->GetInventoryToken() );
	OnItemChangedPosition( pScriptItem, iOldPos );

	return true;
}


//-----------------------------------------------------------------------------
// Purpose:
//-----------------------------------------------------------------------------
void CPlayerInventory::DumpInventoryToConsole( bool bRoot )
{
	if ( bRoot )
	{
#ifdef CLIENT_DLL
		Msg("(CLIENT) Inventory:\n");
#else
		Msg("(SERVER) Inventory for account (%d):\n", m_OwnerID.GetAccountID() );
#endif
	}

	int iCount = m_Items.GetItemVector().Count();
	Msg("   Num items: %d\n", iCount );
	for ( int i = 0; i < iCount; i++ )
	{
		Msg( "      %s (ID %llu)\n", m_Items.GetItemVector()[ i ]->GetStaticData()->GetDefinitionName(), m_Items.GetItemVector()[ i ]->GetItemID() );
	}

	iCount = m_aDefaultEquippedDefinitionItems.Count();
	Msg("   Default equipped definitions: %d\n", iCount );
	for ( int i = 0; i < iCount; i++ )
	{
		Msg( "      %s (ID %llu)\n", m_aDefaultEquippedDefinitionItems[ i ]->GetStaticData()->GetDefinitionName(), m_Items.GetItemVector()[ i ]->GetItemID() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void CPlayerInventory::RemoveItem( itemid_t iItemID )
{
	CEconItemView *pItem = GetInventoryItemByItemID( iItemID );
	if ( pItem )
	{
		int nItemSet = pItem->GetItemSetIndex();
		if ( nItemSet )
		{
			const CEconItemSetDefinition *pItemSetDef = GetItemSchema()->GetItemSetByIndex( nItemSet );
			if ( pItemSetDef && pItemSetDef->m_bIsCollection )
			{
				MarkSetItemDescriptionsDirty( nItemSet );
			}
		}

		m_Items.Remove( iItemID );

#ifdef _DEBUG
		if ( item_inventory_debug.GetBool() )
		{
			DumpInventoryToConsole( true );
		}
#endif
	}

	// Don't need to resort because items will still be in order
}

//-----------------------------------------------------------------------------
// Purpose: Finds the item in our inventory that matches the specified global index
//-----------------------------------------------------------------------------
CEconItemView *CPlayerInventory::GetInventoryItemByItemID( itemid_t iIndex ) const
{
	// Early out for weapon ID 0
	if ( iIndex == 0 )
		return NULL;

	ItemIdToItemMap_t::IndexType_t idx  = m_Items.GetItemMap().Find( iIndex );
	return m_Items.GetItemMap().IsValidIndex( idx ) ? m_Items.GetItemMap()[ idx ] : NULL;
	/*
	int iCount = m_aInventoryItems.Count();
	for ( int i = 0; i < iCount; i++ )
	{
		if ( m_aInventoryItems[i]->GetItemID() == iIndex )
		{
			if ( pIndex )
			{
				*pIndex = i;
			}

			return m_aInventoryItems[i];
		}
	}

	return NULL;
	*/
}

void CPlayerInventory::FindItemsByType( EItemType eType, CUtlVector< CEconItemView* >& outVec )
{
	for ( int i = 0; i < m_Items.GetItemVector().Count(); ++i )
	{
		if ( m_Items.GetItemVector()[ i ]->GetItemDefinition()->GetItemType() == eType )
		{
			outVec.AddToTail( m_Items.GetItemVector()[ i ] );
		}
	}
}

//-----------------------------------------------------------------------------
// Purpose: Finds the item in our inventory in the specified position
//-----------------------------------------------------------------------------
CEconItemView *CPlayerInventory::GetItemByPosition( int iPosition, int *pIndex )
{
	int iCount = m_Items.GetItemVector().Count();
	for ( int i = 0; i < iCount; i++ )
	{
		if ( m_Items.GetItemVector()[ i ]->GetInventoryPosition() == ( unsigned int ) iPosition )
		{
			if ( pIndex )
			{
				*pIndex = i;
			}

			return m_Items.GetItemVector()[ i ];
		}
	}

	return NULL;
}

//-----------------------------------------------------------------------------
// Purpose: Get the index for the item in our inventory utlvector
//-----------------------------------------------------------------------------
int	CPlayerInventory::GetIndexForItem( CEconItemView *pItem )
{
	int iCount = m_Items.GetItemVector().Count();
	for ( int i = 0; i < iCount; i++ )
	{
		if ( m_Items.GetItemVector()[ i ]->GetItemID() == pItem->GetItemID() )
			return i;
	}

	return -1;
}

//-----------------------------------------------------------------------------
// Purpose: Get the item data for the specified item
//-----------------------------------------------------------------------------
CEconItem *CPlayerInventory::GetSOCDataForItem( itemid_t iItemID ) 
{
	if ( iItemID == 0 )
		return NULL;

	return GetEconItemFromStringTable( iItemID );
}

const CEconItem *CPlayerInventory::GetSOCDataForItem( itemid_t iItemID ) const
{ 
	if ( iItemID == 0 )
		return NULL;

	return GetEconItemFromStringTable( iItemID );
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
uint32 CPlayerInventory::GetItemCount( uint32 unItemDef )
{
	int iOwnedCount = 0;

	int iCount = GetItemCount();
	for ( int i = 0; i < iCount; i++ )
	{
		CEconItemView *pTmp = GetItem( i );
		if ( !pTmp )
			continue;

		if ( pTmp->GetItemDefinition()->GetDefinitionIndex() == unItemDef )
			iOwnedCount++;
	}

	return iOwnedCount;
}

CEconItemView* CPlayerInventory::FindDefaultEquippedDefinitionItemBySlot( int iClass, int iSlot ) const
{
	uint32 nSlotValue = iClass * LOADOUT_POSITION_COUNT + iSlot;

	FOR_EACH_VEC( m_aDefaultEquippedDefinitionItems, i )
	{
		if ( m_aDefaultEquippedDefinitionItems[ i ]->GetInventoryPosition() == nSlotValue )
		{
			return m_aDefaultEquippedDefinitionItems[ i ];
		}
	}

	return NULL;
}

bool CPlayerInventory::GetDefaultEquippedDefinitionItemSlotByDefinitionIndex( item_definition_index_t nDefIndex, int nClass, int &nSlot )
{
	FOR_EACH_VEC( m_aDefaultEquippedDefinitionItems, i )
	{
		if ( m_aDefaultEquippedDefinitionItems[ i ]->GetItemDefinition()->GetDefinitionIndex() == nDefIndex )
		{
			int nClassTemp = m_aDefaultEquippedDefinitionItems[ i ]->GetInventoryPosition() / LOADOUT_POSITION_COUNT;
			if ( nClassTemp == nClass )
			{
				nSlot = m_aDefaultEquippedDefinitionItems[ i ]->GetInventoryPosition() - nClass * LOADOUT_POSITION_COUNT;
				return true;
			}
		}
	}

	return false;
}

void CPlayerInventory::SetDefaultEquippedDefinitionItemBySlot( int iClass, int iSlot, item_definition_index_t iDefIndex )
{
	uint32 nInventoryPosition = iClass * LOADOUT_POSITION_COUNT + iSlot;

	FOR_EACH_VEC( m_aDefaultEquippedDefinitionItems, i )
	{
		CEconItemView *pItemView = m_aDefaultEquippedDefinitionItems[ i ];
		if ( pItemView->GetInventoryPosition() == nInventoryPosition )
		{
			if ( iDefIndex == 0 )
			{
				delete m_aDefaultEquippedDefinitionItems[ i ];
				m_aDefaultEquippedDefinitionItems.Remove( i );
				return;
			}
			else
			{
				pItemView->Init( iDefIndex, AE_UNIQUE, AE_USE_SCRIPT_VALUE, true );
				return;
			}
		}
	}

	if ( iDefIndex == 0 || iSlot == INVALID_EQUIPPED_SLOT )
		return;

	CEconItemView *pNewItem = new CEconItemView;
	pNewItem->Init( iDefIndex, AE_UNIQUE, AE_USE_SCRIPT_VALUE, true );

	if ( !pNewItem->IsValid() )
		return;

	int nIndex = m_aDefaultEquippedDefinitionItems.AddToTail( pNewItem );
	m_aDefaultEquippedDefinitionItems[ nIndex ]->SetInventoryPosition( nInventoryPosition );
}

void CPlayerInventory::CItemContainers::Add( CEconItemView* pItem )
{
	Assert( DbgValidate() );
	m_vecInventoryItems.AddToTail( pItem );
	m_mapItemIDToItemView.Insert( pItem->GetItemID(), pItem );
	Assert( DbgValidate() );
}

void CPlayerInventory::CItemContainers::Remove( itemid_t ullItemID )
{
	Assert( DbgValidate() );
	CUtlVectorFixedGrowable< CEconItemView *, 2 > arrPurgeAndDeleteItems;
	for ( ItemIdToItemMap_t::IndexType_t uiMapIdx = m_mapItemIDToItemView.Find( ullItemID );
		( uiMapIdx != m_mapItemIDToItemView.InvalidIndex() ) &&
		( m_mapItemIDToItemView.Key( uiMapIdx ) == ullItemID );
	)
	{
		arrPurgeAndDeleteItems.AddToTail( m_mapItemIDToItemView.Element( uiMapIdx ) );
		ItemIdToItemMap_t::IndexType_t uiNextMapIdx = m_mapItemIDToItemView.NextInorder( uiMapIdx );
		m_vecInventoryItems.FindAndRemove( m_mapItemIDToItemView.Element( uiMapIdx ) );
		m_mapItemIDToItemView.RemoveAt( uiMapIdx );
		uiMapIdx = uiNextMapIdx;
	}
	arrPurgeAndDeleteItems.PurgeAndDeleteElements();
	Assert( DbgValidate() );
}

void CPlayerInventory::CItemContainers::Purge()
{
	m_mapItemIDToItemView.Purge();
	m_vecInventoryItems.PurgeAndDeleteElements();
}

// Make sure each element in vector can be found in map and the pointers match, vise versa
// If we add more containers this will need to be rewritten to require all are synced.
bool CPlayerInventory::CItemContainers::DbgValidate() const
{
	CUtlRBTree< CEconItemView *, int, CDefLess< CEconItemView * > > rbItems;
	FOR_EACH_VEC( m_vecInventoryItems, i )
	{
		int idx = rbItems.InsertIfNotFound( m_vecInventoryItems[ i ] );
		if ( idx == rbItems.InvalidIndex() )
		{
			DebuggerBreakIfDebugging();
			return false;
		}
	}
	FOR_EACH_MAP( m_mapItemIDToItemView, i )
	{
		CEconItemView *pElem = m_mapItemIDToItemView.Element( i );
		if ( pElem->GetItemID() != m_mapItemIDToItemView.Key( i ) )
		{
			DebuggerBreakIfDebugging();
			return false;
		}
		if ( !rbItems.Remove( pElem ) )
		{
			DebuggerBreakIfDebugging();
			return false;
		}
	}
	if ( rbItems.Count() )
	{
		DebuggerBreakIfDebugging();
		return false;
	}

	return true;
}
