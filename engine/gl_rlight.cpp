//========= Copyright � 1996-2005, Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
// $NoKeywords: $
//
//=============================================================================//
	   

#include "render_pch.h"
#include "client.h"
#include "bitmap/imageformat.h"
#include "bitmap/tgawriter.h"
#include <float.h>
#include "collisionutils.h"
#include "cl_main.h"
#include "tier0/vprof.h"
#include "debugoverlay.h"
#include "enginetrace.h"
#include "icliententity.h"
#include "icliententitylist.h"
#include "gl_matsysiface.h"
#include "tier1/fmtstr.h"
#include "client_class.h"
#include "server.h"
#include "pr_edict.h"
#include "disp.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Forward declarations
//-----------------------------------------------------------------------------
extern ConVar r_avglight;
extern int r_surfacevisframe;
extern ConVar r_unloadlightmaps;
extern ConVar r_keepstyledlightmapsonly;
extern bool g_bHunkAllocLightmaps;

static model_t* s_pLightVecModel = 0;

ConVar r_visualizetraces( "r_visualizetraces", "0", FCVAR_CHEAT );
ConVar r_visualizelighttraces( "r_visualizelighttraces", "0", FCVAR_CHEAT );
ConVar r_visualizelighttracesshowfulltrace( "r_visualizelighttracesshowfulltrace", "0", FCVAR_CHEAT );

//-----------------------------------------------------------------------------
// State associated with R_LightVec
//-----------------------------------------------------------------------------
struct LightVecState_t
{
	LightVecState_t()
	{
	}
	Ray_t	m_Ray;
	float	m_HitFrac;
	float*	m_pTextureS;
	float*	m_pTextureT;
	float*	m_pLightmapS;
	float*	m_pLightmapT;
	Vector2D* m_pLuxel;	// where the closest hit is in its face's lightmap, in luxels; can be NULL
	SurfaceHandle_t m_nSkySurfID;
	bool	m_bUseLightStyles;
	CUtlVector<IDispInfo *>	m_LightTestDisps;
};


//-----------------------------------------------------------------------------
// Globals associated with dynamic lighting
//-----------------------------------------------------------------------------
int	r_dlightchanged;
int	r_dlightactive;


//-----------------------------------------------------------------------------
// Displacements to test against for R_LightVec
//-----------------------------------------------------------------------------


/*
==================
R_AnimateLight
==================
*/
void R_AnimateLight (void)
{
	INetworkStringTable *table = GetBaseLocalClient().m_pLightStyleTable;

	if ( !table )
		return;

	// light animations
	// 'm' is normal light, 'a' is no light, 'z' is double bright
	int i = (int)(GetBaseLocalClient().GetTime()*10);

	for (int j=0 ; j<MAX_LIGHTSTYLES ; j++)
	{
		int length;
		const char * lightstyle = (const char*) table->GetStringUserData( j, &length );
		length--;
		
		if (!lightstyle || !lightstyle[0])
		{
			d_lightstylevalue[j] = 256;
			d_lightstylenumframes[j] = 0;
			continue;
		}
		d_lightstylenumframes[j] = length;
		int k = i % length;
		k = lightstyle[k] - 'a';
		k = k*22;
		if (d_lightstylevalue[j] != k)
		{
			d_lightstylevalue[j] = k;
			d_lightstyleframe[j] = r_framecount;
		}
	}	
}

/*
=============================================================================

DYNAMIC LIGHTS

=============================================================================
*/

// Returns true if the surface has the specified dlight already set on it for this frame.
inline bool R_IsDLightAlreadyMarked( msurfacelighting_t *pLighting, int bit )
{
    // lwss add: hack this so we can restore 32-byte alignment
	//return (pLighting->m_nDLightFrame == r_framecount) && (pLighting->m_fDLightBits & bit);
	return (pLighting->m_wantsDlightThisFrame) && (pLighting->m_fDLightBits & bit);
}

// Mark the surface as changed by the specified dlight (so its texture gets updated when 
// it comes time to render).
inline void R_MarkSurfaceDLight( SurfaceHandle_t surfID, msurfacelighting_t *pLighting, int bit)
{
	//pLighting->m_nDLightFrame = r_framecount;
    // lwss add: hack this so we can restore 32-byte alignment
	pLighting->m_wantsDlightThisFrame = true;
	pLighting->m_fDLightBits |= bit;
	MSurf_Flags( surfID ) |= SURFDRAW_HASDLIGHT;
}

int R_TryLightMarkSurface( dlight_t *light, msurfacelighting_t *pLighting, SurfaceHandle_t surfID, int bit )
{
	// Make sure this light actually intersects the surface cache of the surfaces it hits
	mtexinfo_t	*tex;

	// FIXME: No worky for brush models

	// Find the perpendicular distance to the surface we're lighting
	// NOTE: Allow some stuff that's slightly behind it because view models can get behind walls
	// FIXME: We should figure out a better way to deal with view models
	float perpDistSq = DotProduct (light->origin, MSurf_Plane( surfID ).normal) - MSurf_Plane( surfID ).dist;
	if (perpDistSq < DLIGHT_BEHIND_PLANE_DIST)
		return 0;

	perpDistSq *= perpDistSq;

	float flInPlaneRadiusSq = light->GetRadiusSquared() - perpDistSq;
	if (flInPlaneRadiusSq <= 0)
		return 0;

	tex = MSurf_TexInfo( surfID );

	Vector2D mins, maxs;
	mins.Init( pLighting->m_LightmapMins[0], pLighting->m_LightmapMins[1] ); 
	maxs.Init( mins.x + pLighting->m_LightmapExtents[0], mins.y + pLighting->m_LightmapExtents[1] );

	// Project light center into texture coordinates
	Vector2D vecCircleCenter;
	vecCircleCenter.x = DotProduct (light->origin, tex->lightmapVecsLuxelsPerWorldUnits[0].AsVector3D()) + 
		tex->lightmapVecsLuxelsPerWorldUnits[0][3];
	vecCircleCenter.y = DotProduct (light->origin, tex->lightmapVecsLuxelsPerWorldUnits[1].AsVector3D()) + 
		tex->lightmapVecsLuxelsPerWorldUnits[1][3];

	// convert from world space to luxel space and convert to int
	float flInPlaneLuxelRadius = sqrtf( flInPlaneRadiusSq * tex->luxelsPerWorldUnit * tex->luxelsPerWorldUnit );

	// Does the circle intersect the square?
	if ( !IsCircleIntersectingRectangle( mins, maxs, vecCircleCenter, flInPlaneLuxelRadius ) )
		return 0;

	// Ok, mark the surface as using this light.
	R_MarkSurfaceDLight( surfID, pLighting, bit); 
	return 1;
}

int R_MarkLightsLeaf( dlight_t *light, int bit, mleaf_t *pLeaf )
{
	int countMarked = 0;
	for ( int i = 0; i < pLeaf->dispCount; i++ )
	{
		IDispInfo *pDispInfo = MLeaf_Disaplcement( pLeaf, i );

		SurfaceHandle_t parentSurfID = pDispInfo->GetParent();
		if ( parentSurfID )
		{
			// Don't redo all this work if we already hit this surface and decided it's lit by this light.
			msurfacelighting_t *pLighting = SurfaceLighting( parentSurfID );
			if( !R_IsDLightAlreadyMarked( pLighting, bit) )
			{
				// Do a different test for displacement surfaces.
				Vector bmin, bmax;
				MSurf_DispInfo( parentSurfID )->GetBoundingBox( bmin, bmax );
				if ( IsBoxIntersectingSphere(bmin, bmax, light->origin, light->GetRadius()) )
				{
					R_MarkSurfaceDLight( parentSurfID, pLighting, bit );
					countMarked++;
				}
			}
		}
	}

	SurfaceHandle_t *pHandle = &host_state.worldbrush->marksurfaces[pLeaf->firstmarksurface];
	for ( int i = 0; i < pLeaf->nummarksurfaces; i++ )
	{
		SurfaceHandle_t surfID = pHandle[i];
		ASSERT_SURF_VALID( surfID );
		
		// only process leaf surfaces
		if ( MSurf_Flags( surfID ) & SURFDRAW_NODE )
			continue;

		// Don't redo all this work if we already hit this surface and decided it's lit by this light.
		msurfacelighting_t *pLighting = SurfaceLighting( surfID );
		if(R_IsDLightAlreadyMarked(pLighting, bit))
			continue;

		float dist = DotProduct( light->origin, MSurf_Plane( surfID ).normal) - MSurf_Plane( surfID ).dist;
		
		if ( dist > light->GetRadius() || dist < -light->GetRadius() )
			continue;

		countMarked += R_TryLightMarkSurface( light, pLighting, surfID, bit );
	}
	return countMarked;
}


/*
=============
R_MarkLights
=============
*/
int R_MarkLights (dlight_t *light, int bit, mnode_t *node)
{
	cplane_t	*splitplane;
	float		dist;
	int			i;
	
	if (node->contents >= 0)
	{
		// This is a leaf, so check displacement surfaces and leaf faces
		return R_MarkLightsLeaf( light, bit, (mleaf_t*)node );
	}
	
	splitplane = node->plane;
	dist = DotProduct (light->origin, splitplane->normal) - splitplane->dist;
	
	if (dist > light->GetRadius())
	{
		return R_MarkLights (light, bit, node->children[0]);
	}
	if (dist < -light->GetRadius())
	{
		return R_MarkLights (light, bit, node->children[1]);
	}
		
	// mark the polygons
	int countMarked = 0;
	SurfaceHandle_t surfID = SurfaceHandleFromIndex( node->firstsurface );
	for (i=0 ; i<node->numsurfaces ; i++, surfID++)
	{
		// Don't redo all this work if we already hit this surface and decided it's lit by this light.
		msurfacelighting_t *pLighting = SurfaceLighting( surfID );
		if(R_IsDLightAlreadyMarked( pLighting, bit))
			continue;

		countMarked += R_TryLightMarkSurface( light, pLighting, surfID, bit );
	}

	countMarked += R_MarkLights( light, bit, node->children[0] );
	return countMarked + R_MarkLights( light, bit, node->children[1] );
}


void R_MarkDLightsOnSurface( mnode_t* pNode )
{
	if (!pNode || !g_bActiveDlights)
		return;

	dlight_t	*l = cl_dlights;
	for (int i=0 ; i<MAX_DLIGHTS ; i++, l++)
	{
		if (l->die < GetBaseLocalClient().GetTime() || !l->IsRadiusGreaterThanZero() )
			continue;
		if (l->flags & DLIGHT_NO_WORLD_ILLUMINATION)
			continue;
		
		R_MarkLights ( l, 1<<i, pNode );
	}
}

/*
=============
R_PushDlights
=============
*/
void R_PushDlights (void)
{
	R_MarkDLightsOnSurface( host_state.worldbrush->nodes );
	MarkDLightsOnStaticProps();
}



//-----------------------------------------------------------------------------
// Computes s and t coords of texture at intersection pt
//-----------------------------------------------------------------------------

static void ComputeTextureCoordsAtIntersection( mtexinfo_t* pTex, Vector const& pt, float *textureS, float *textureT )
{
	if( pTex->material && textureS && textureT )
	{
		*textureS = DotProduct( pt, pTex->textureVecsTexelsPerWorldUnits[0].AsVector3D() ) +
			pTex->textureVecsTexelsPerWorldUnits[0][3];
		*textureT = DotProduct( pt, pTex->textureVecsTexelsPerWorldUnits[1].AsVector3D() ) +
			pTex->textureVecsTexelsPerWorldUnits[1][3];
		
		*textureS /= pTex->material->GetMappingWidth();
		*textureT /= pTex->material->GetMappingHeight();
	}
}


//-----------------------------------------------------------------------------
// Computes s and t coords of texture at intersection pt
//-----------------------------------------------------------------------------
static void ComputeLightmapCoordsAtIntersection( msurfacelighting_t *pLighting, float ds, 
								float dt, float *lightmapS, float *lightmapT )
{
	if( lightmapS && lightmapT )
	{
		if( pLighting->m_LightmapExtents[0] != 0 )
			*lightmapS = (ds + 0.5f) / ( float )pLighting->m_LightmapExtents[0];
		else
			*lightmapS = 0.5f;

		if( pLighting->m_LightmapExtents[1] != 0 )
			*lightmapT = (dt + 0.5f) / ( float )pLighting->m_LightmapExtents[1];
		else
			*lightmapT = 0.5f;
	}
}

//-----------------------------------------------------------------------------
// Computes the lightmap color at a particular point
//-----------------------------------------------------------------------------
static void ComputeLightmapColorFromAverage( msurfacelighting_t *pLighting, bool bUseLightStyles, Vector& c )
{
	int nMaxMaps = bUseLightStyles ? MAXLIGHTMAPS : 1; 
	for (int maps = 0 ; maps < nMaxMaps && pLighting->m_nStyles[maps] != 255 ; ++maps)
	{
		float scale = LightStyleValue( pLighting->m_nStyles[maps] );

		ColorRGBExp32* pAvgColor = pLighting->AvgLightColor(maps);
		c[0] += TexLightToLinear( pAvgColor->r, pAvgColor->exponent ) * scale;
		c[1] += TexLightToLinear( pAvgColor->g, pAvgColor->exponent ) * scale;
		c[2] += TexLightToLinear( pAvgColor->b, pAvgColor->exponent ) * scale;
	}
}

//-----------------------------------------------------------------------------
// Whether the faces' luxels are still in memory. Once the lightmaps are in their
// pages, r_unloadlightmaps 1 frees all of them and r_keepstyledlightmapsonly 1
// most. Each face keeps its average colors, one for each style, and its samples
// pointer is left pointing at those, so that can't tell. What r_unloadlightmaps
// did is kept with the map, as the cvar may have changed since it loaded.
//-----------------------------------------------------------------------------
static bool LuxelsInMemory()
{
	if ( host_state.worldbrush && host_state.worldbrush->m_bUnloadedAllLightmaps )
		return false;
	return g_bHunkAllocLightmaps || !r_keepstyledlightmapsonly.GetBool();
}

//-----------------------------------------------------------------------------
// Computes the lightmap color at a particular point
//-----------------------------------------------------------------------------
static void ComputeLightmapColor( SurfaceHandle_t surfID, int ds, int dt, bool bUseLightStyles, Vector& c )
{
	msurfacelighting_t *pLighting = SurfaceLighting( surfID );

	ColorRGBExp32* pLightmap = pLighting->m_pSamples;
	if( !pLightmap )
	{
		static int messagecount = 0;
		if ( ++messagecount < 10 )
		{
			// Stop spamming. I heard you already!!!
			ConMsg( "hit surface has no samples\n" );
		}
		return;
	}


	if ( !LuxelsInMemory() )
	{
		// lightmap data is gone, can only fallback to an apporximate
		ComputeLightmapColorFromAverage( pLighting, bUseLightStyles, c );
		return;
	}

	int smax = ( pLighting->m_LightmapExtents[0] ) + 1;
	int tmax = ( pLighting->m_LightmapExtents[1] ) + 1;
	int offset = smax * tmax;
	if ( SurfHasBumpedLightmaps( surfID ) )
	{
		offset *= ( NUM_BUMP_VECTS + 1 );
	}

	pLightmap += dt * smax + ds;
	int nMaxMaps = bUseLightStyles ? MAXLIGHTMAPS : 1; 
	for (int maps = 0 ; maps < nMaxMaps && pLighting->m_nStyles[maps] != 255 ; ++maps)
	{
		float scale = LightStyleValue( pLighting->m_nStyles[maps] );

		c[0] += TexLightToLinear( pLightmap->r, pLightmap->exponent ) * scale;
		c[1] += TexLightToLinear( pLightmap->g, pLightmap->exponent ) * scale;
		c[2] += TexLightToLinear( pLightmap->b, pLightmap->exponent ) * scale;

		// Check version 32 in source safe for some debugging crap
		pLightmap += offset;
	}
}

//-----------------------------------------------------------------------------
// Tests a particular surface
//-----------------------------------------------------------------------------
static bool FASTCALL FindIntersectionAtSurface( SurfaceHandle_t surfID, float f, 
	Vector& c, LightVecState_t& state )
{
	// no lightmaps on this surface? punt...
	// FIXME: should be water surface?
	if (MSurf_Flags( surfID ) & SURFDRAW_NOLIGHT)
		return false;	

	// Compute the actual point
	Vector pt;
	VectorMA( state.m_Ray.m_Start, f, state.m_Ray.m_Delta, pt );

	mtexinfo_t* pTex = MSurf_TexInfo( surfID );
	
	// See where in lightmap space our intersection point is 
	float s, t;
	s = DotProduct (pt, pTex->lightmapVecsLuxelsPerWorldUnits[0].AsVector3D()) + 
		pTex->lightmapVecsLuxelsPerWorldUnits[0][3];
	t = DotProduct (pt, pTex->lightmapVecsLuxelsPerWorldUnits[1].AsVector3D()) + 
		pTex->lightmapVecsLuxelsPerWorldUnits[1][3];

	// Not in the bounds of our lightmap? punt...
	msurfacelighting_t *pLighting = SurfaceLighting( surfID );
	if( s < pLighting->m_LightmapMins[0] || 
		t < pLighting->m_LightmapMins[1] )
		return false;	
	
	// assuming a square lightmap (FIXME: which ain't always the case),
	// lets see if it lies in that rectangle. If not, punt...
	float ds = s - pLighting->m_LightmapMins[0];
	float dt = t - pLighting->m_LightmapMins[1];
	if ( !pLighting->m_LightmapExtents[0] && !pLighting->m_LightmapExtents[1] )
	{
		worldbrushdata_t *pBrushData = host_state.worldbrush;

		// 
		float	lightMaxs[2];
		lightMaxs[ 0 ] = pLighting->m_LightmapMins[0];
		lightMaxs[ 1 ] = pLighting->m_LightmapMins[1];
		int i;
		for (i=0 ; i<MSurf_VertCount( surfID ); i++)
		{
			int e = pBrushData->vertindices[MSurf_FirstVertIndex( surfID )+i];
			mvertex_t *v = &pBrushData->vertexes[e];
			
			int j;
			for ( j=0 ; j<2 ; j++)
			{
				float sextent, textent;
				sextent = DotProduct (v->position, pTex->lightmapVecsLuxelsPerWorldUnits[0].AsVector3D()) + 
					pTex->lightmapVecsLuxelsPerWorldUnits[0][3] - pLighting->m_LightmapMins[0];
				textent = DotProduct (v->position, pTex->lightmapVecsLuxelsPerWorldUnits[1].AsVector3D()) + 
					pTex->lightmapVecsLuxelsPerWorldUnits[1][3] - pLighting->m_LightmapMins[1];

				if ( sextent > lightMaxs[ 0 ] )
				{
					lightMaxs[ 0 ] = sextent;
				}
				if ( textent > lightMaxs[ 1 ] )
				{
					lightMaxs[ 1 ] = textent;
				}
			}
		}
		if( ds > lightMaxs[0] || dt > lightMaxs[1] )
			return false;	
	}
	else
	{
		if( ds > pLighting->m_LightmapExtents[0] || dt > pLighting->m_LightmapExtents[1] )
			return false;	
	}

	// Store off the hit distance...
	state.m_HitFrac = f;
	if ( state.m_pLuxel )
	{
		state.m_pLuxel->Init( ds, dt );
	}

	// You heard the man!
	ComputeTextureCoordsAtIntersection( pTex, pt, state.m_pTextureS, state.m_pTextureT );

#ifdef USE_CONVARS
	if ( r_avglight.GetInt() )
#else
	if ( 1 )
#endif
	{
		// This is the faster path; it looks slightly different though
		ComputeLightmapColorFromAverage( pLighting, state.m_bUseLightStyles, c );
	}
	else
	{
		// Compute lightmap coords
		ComputeLightmapCoordsAtIntersection( pLighting, ds, dt, state.m_pLightmapS, state.m_pLightmapT );
		
		// Check out the value of the lightmap at the intersection point
		ComputeLightmapColor( surfID, (int)ds, (int)dt, state.m_bUseLightStyles, c );
	}

	return true;
}

//-----------------------------------------------------------------------------
// Tests a particular node
//-----------------------------------------------------------------------------

// returns a surfID
static SurfaceHandle_t FindIntersectionSurfaceAtNode( mnode_t *node, float t, 
	Vector& c, LightVecState_t& state )
{
	SurfaceHandle_t surfID = SurfaceHandleFromIndex( node->firstsurface );
	for (int i=0 ; i<node->numsurfaces ; ++i, ++surfID)
	{
		// Don't immediately return when we hit sky; 
		// we may actually hit another surface
		if (MSurf_Flags( surfID ) & SURFDRAW_SKY)
		{
			state.m_nSkySurfID = surfID;
			continue;
		}

		// Don't let water surfaces affect us
		if (MSurf_Flags( surfID ) & SURFDRAW_WATERSURFACE)
			continue;

		// Check this surface to see if there's an intersection
		if (FindIntersectionAtSurface( surfID, t, c, state ))
		{
			return surfID;
		}
	}

	return SURFACE_HANDLE_INVALID;
}


//-----------------------------------------------------------------------------
// Tests a ray against displacements
//-----------------------------------------------------------------------------

// returns surfID
static SurfaceHandle_t R_LightVecDisplacementChain( LightVecState_t& state, bool bUseLightStyles, Vector& c )
{
	// test the ray against displacements
	SurfaceHandle_t surfID = SURFACE_HANDLE_INVALID;

	for ( int i = 0; i < state.m_LightTestDisps.Count(); i++ )
	{
		float dist;
		Vector2D luv, tuv;
		IDispInfo *pDispInfo = state.m_LightTestDisps[i];
		if (pDispInfo->TestRay( state.m_Ray, 0.0f, state.m_HitFrac, dist, &luv, &tuv ))
		{
			// It hit it, and at a point closer than the previously computed
			// nearest intersection point
			state.m_HitFrac = dist;
			surfID = pDispInfo->GetParent();
			ComputeLightmapColor( surfID, (int)luv.x, (int)luv.y, bUseLightStyles, c );
			if ( state.m_pLuxel )
			{
				*state.m_pLuxel = luv;
			}

			if (state.m_pLightmapS && state.m_pLightmapT)
			{
				ComputeLightmapCoordsAtIntersection( SurfaceLighting(surfID), (int)luv.x, (int)luv.y, state.m_pLightmapS, state.m_pLightmapT );
			}

			if (state.m_pTextureS && state.m_pTextureT)
			{
				*state.m_pTextureS = tuv.x;
				*state.m_pTextureT = tuv.y;
			}
		}
	}

	return surfID;
}


//-----------------------------------------------------------------------------
// Adds displacements in a leaf to a list to be tested against
//-----------------------------------------------------------------------------

static void AddDisplacementsInLeafToTestList( mleaf_t* pLeaf, LightVecState_t& state )
{
	// add displacement surfaces
	for ( int i = 0; i < pLeaf->dispCount; i++ )
	{
		// NOTE: We're not using the displacement's touched method here 
		// because we're just using the parent surface's visframe in the
		// surface add methods below
		IDispInfo *pDispInfo = MLeaf_Disaplcement( pLeaf, i );
		SurfaceHandle_t parentSurfID = pDispInfo->GetParent();

		// already processed this frame? Then don't do it again!
		if (MSurf_VisFrame( parentSurfID ) != r_surfacevisframe)
		{
			MSurf_VisFrame( parentSurfID ) = r_surfacevisframe;
			state.m_LightTestDisps.AddToTail( pDispInfo );
		}
	}
}


//-----------------------------------------------------------------------------
// Tests a particular leaf
//-----------------------------------------------------------------------------

// returns surfID
static SurfaceHandle_t FASTCALL FindIntersectionSurfaceAtLeaf( mleaf_t *pLeaf, 
					float start, float end, Vector& c, LightVecState_t& state )
{
	Vector pt;
	SurfaceHandle_t closestSurfID = SURFACE_HANDLE_INVALID;

	// Adds displacements in the leaf to a list of displacements to test at the end
	AddDisplacementsInLeafToTestList( pLeaf, state );

	// A face may sit on the edge of the leaf, where rounding can leave the leaf's
	// part of the ray a little short of it: allow a hundredth of a unit either way
	float flEdge = 0.01f / MAX( state.m_Ray.m_Delta.Length(), 1.0f );

	// Add non-displacement surfaces
	// Since there's no BSP tree here, we gotta test *all* surfaces! (blech)
	SurfaceHandle_t *pHandle = &host_state.worldbrush->marksurfaces[pLeaf->firstmarksurface];
	// NOTE: Skip all marknodesurfaces, only check detail/leaf faces
	for ( int i = pLeaf->nummarknodesurfaces; i < pLeaf->nummarksurfaces; i++ )
	{
		SurfaceHandle_t surfID = pHandle[i];
		ASSERT_SURF_VALID( surfID );

		// Don't add surfaces that have displacement; they are handled above
		// In fact, don't even set the vis frame; we need it unset for translucent
		// displacement code
		if ( SurfaceHasDispInfo(surfID) )
			continue;
		Assert(!(MSurf_Flags( surfID ) & SURFDRAW_NODE));

		if ( MSurf_Flags( surfID ) & (SURFDRAW_NODE|SURFDRAW_NODRAW | SURFDRAW_WATERSURFACE) )
			continue;

		cplane_t* pPlane = &MSurf_Plane( surfID );

		// Backface cull, and faces the ray runs along
		float deltaDotN = DotProduct( state.m_Ray.m_Delta, pPlane->normal );
		if ( deltaDotN >= 0.f )
			continue;

		// Where along the whole ray it meets the face's plane: in this leaf's part
		// of the ray, and closer than the closest intersection found so far.
		// (This used to compare the fraction of the leaf's part of the ray with the
		// closest intersection's fraction of the whole ray.)
		float startDotN = DotProduct( state.m_Ray.m_Start, pPlane->normal );
		float mid = ( pPlane->dist - startDotN ) / deltaDotN;
		if ( mid < start - flEdge || mid > end + flEdge || mid >= state.m_HitFrac )
			continue;

		// Check this surface to see if there's an intersection
		if (FindIntersectionAtSurface( surfID, mid, c, state ))
		{
			closestSurfID = surfID;
		}
	}

	// Return the closest surface hit
	return closestSurfID;
}

//-----------------------------------------------------------------------------
// LIGHT SAMPLING
//-----------------------------------------------------------------------------

// returns surfID
SurfaceHandle_t RecursiveLightPoint (mnode_t *node, float start, float end,
	Vector& c, LightVecState_t& state )
{
	// didn't hit anything
	if (node->contents >= 0)
	{
		// FIXME: Should we always do this? It could get expensive...
		// Check all the faces at the leaves
		return FindIntersectionSurfaceAtLeaf( (mleaf_t*)node, start, end, c, state );
	}
	
	// Determine which side of the node plane our points are on
	// FIXME: optimize for axial
	cplane_t* plane = node->plane;

	float startDotN = DotProduct( state.m_Ray.m_Start, plane->normal );
	float deltaDotN = DotProduct( state.m_Ray.m_Delta, plane->normal );

	float front = startDotN + start * deltaDotN - plane->dist;
	float back = startDotN + end * deltaDotN - plane->dist;
	int side = front < 0;
	
	// If they're both on the same side of the plane, don't bother to split
	// just check the appropriate child
	SurfaceHandle_t surfID;
	if ( (back < 0) == side )
	{
		surfID = RecursiveLightPoint (node->children[side], start, end, c, state);
		return surfID;
	}
	
	// calculate mid point
	float frac = front / (front-back);
	float mid = start * (1.0f - frac) + end * frac;
	
	// go down front side	
	surfID = RecursiveLightPoint (node->children[side], start, mid, c, state );
	if ( IS_SURF_VALID( surfID ) )
		return surfID;		// hit something
				
	// check for impact on this node
	surfID = FindIntersectionSurfaceAtNode( node, mid, c, state );
	if ( IS_SURF_VALID( surfID ) )
		return surfID;

	// go down back side
	surfID = RecursiveLightPoint (node->children[!side], mid, end, c, state );
	return surfID;
}


//-----------------------------------------------------------------------------
// Allows us to use a different model for R_LightVec
//-----------------------------------------------------------------------------
void R_LightVecUseModel( model_t* pModel )
{
	s_pLightVecModel = pModel;
}


//-----------------------------------------------------------------------------
// returns light in range from 0 to 1.
// lightmapS/T is in [0,1] within the space of the surface.
// returns surfID
//-----------------------------------------------------------------------------
SurfaceHandle_t R_LightVec (const Vector& start, const Vector& end, bool bUseLightStyles, Vector& c, 
		float *textureS, float *textureT, float *lightmapS, float *lightmapT )
{
	VPROF_INCREMENT_COUNTER( "R_LightVec", 1 );

	SurfaceHandle_t retSurfID;
	SurfaceHandle_t dispSurfID;
	
	// We're using the vis frame here for lightvec tests
	// to make sure we test each displacement only once
	++r_surfacevisframe;

	LightVecState_t state;
	state.m_HitFrac = 1.0f;
	state.m_Ray.Init( start, end );
	state.m_pTextureS = textureS;
	state.m_pTextureT = textureT;
	state.m_pLightmapS = lightmapS;
	state.m_pLightmapT = lightmapT;
	state.m_pLuxel = NULL;
	state.m_nSkySurfID = SURFACE_HANDLE_INVALID;
	state.m_bUseLightStyles = bUseLightStyles;

	c[0] = c[1] = c[2] = 0.0f;

	model_t* model = s_pLightVecModel ? s_pLightVecModel : host_state.worldmodel; 
	retSurfID = RecursiveLightPoint(&model->brush.pShared->nodes[model->brush.firstnode],
		0.0f, 1.0f, c, state );

	// While doing recursive light point, we built a list of all
	// displacement surfaces which we need to test, so let's test them
	dispSurfID = R_LightVecDisplacementChain( state, bUseLightStyles, c );

	if( r_visualizelighttraces.GetBool() )
	{
		if( r_visualizelighttracesshowfulltrace.GetBool() )
		{
			CDebugOverlay::AddLineOverlay( start, end, 0, 255, 0, 255, true, -1.0f );
		}
		else
		{
			CDebugOverlay::AddLineOverlay( start, start + ( end - start ) * state.m_HitFrac, 0, 255, 0, 255, true, -1.0f );
		}
	}

	if ( IS_SURF_VALID( dispSurfID ) )
		retSurfID = dispSurfID;

//	ConMsg( "R_LightVec: %f %f %f\n", c[0], c[1], c[2] );

	// If we didn't hit anything else, but we hit a sky surface at
	// some point along the ray cast, return the sky id.
	if ( ( retSurfID == SURFACE_HANDLE_INVALID ) && ( state.m_nSkySurfID != SURFACE_HANDLE_INVALID ) )
		return state.m_nSkySurfID;

	return retSurfID;
}

// returns light in range from 0 to 1.
colorVec R_LightPoint (Vector& p)
{
	SurfaceHandle_t surfID;
	Vector		end;
	colorVec	c;
	Vector		color;
	
	end[0] = p[0];
	end[1] = p[1];
	end[2] = p[2] - 2048;

	surfID = R_LightVec( p, end, true, color );

	if( IS_SURF_VALID( surfID ) )
	{
		c.r = LinearToScreenGamma( color[0] ) * 255;
		c.g = LinearToScreenGamma( color[1] ) * 255;
		c.b = LinearToScreenGamma( color[2] ) * 255;
		c.a = 1;
	}
	else
	{
		c.r = c.g = c.b = c.a = 0;
	}
	return c;
}


//-----------------------------------------------------------------------------
// mat_showlightmapinfo: the lightmap of the brush face under the crosshair
//-----------------------------------------------------------------------------
static ConVar mat_showlightmapinfo( "mat_showlightmapinfo", "0", FCVAR_CHEAT, "Outline the brush face under the crosshair and show its lightmap: what the face is part of, its index, its lightmap page, where it is in the page, its luxel scale, its light styles, and with mat_luxels on too, the luxel under the crosshair" );

bool R_ShowLightmapInfo()
{
	return mat_showlightmapinfo.GetBool();
}

// The closest lightmapped face of a brush model along a ray given in the model's
// own space. Also gives how far along the ray it is (0..1), where the ray meets
// its lightmap, in luxels from the lightmap's corner, and whether the ray met a
// displacement, which uses its base face's lightmap: then that face is returned.
static SurfaceHandle_t LightmapFaceAlongRay( model_t *pModel, const Vector &vecStart, const Vector &vecEnd, float &flFrac, Vector2D &luxel, bool &bDisplacement )
{
	// Marks the displacements tested, as R_LightVec does
	++r_surfacevisframe;

	LightVecState_t state;
	state.m_HitFrac = 1.0f;
	state.m_Ray.Init( vecStart, vecEnd );
	state.m_pTextureS = state.m_pTextureT = NULL;
	state.m_pLightmapS = state.m_pLightmapT = NULL;
	state.m_pLuxel = &luxel;
	state.m_nSkySurfID = SURFACE_HANDLE_INVALID;
	state.m_bUseLightStyles = true;

	// The light the trace adds up on the way isn't used: the caller reads its one luxel
	Vector vecLight( 0.0f, 0.0f, 0.0f );
	SurfaceHandle_t surfID = RecursiveLightPoint( &pModel->brush.pShared->nodes[pModel->brush.firstnode], 0.0f, 1.0f, vecLight, state );
	SurfaceHandle_t dispSurfID = R_LightVecDisplacementChain( state, true, vecLight );
	bDisplacement = IS_SURF_VALID( dispSurfID );
	if ( bDisplacement )
	{
		surfID = dispSurfID;
	}

	flFrac = state.m_HitFrac;
	return surfID;
}

// Skips the local player, which the trace starts inside, and brush entities that
// aren't drawn: they can't hide a face
class CTraceFilterLightmapInfo : public CTraceFilter
{
public:
	CTraceFilterLightmapInfo()
	{
		m_pPlayer = entitylist->GetClientEntity( GetBaseLocalClient().m_nPlayerSlot + 1 );
	}

	virtual bool ShouldHitEntity( IHandleEntity *pHandleEntity, int contentsMask )
	{
		IClientUnknown *pUnknown = static_cast< IClientUnknown * >( pHandleEntity );
		IClientEntity *pEntity = pUnknown ? pUnknown->GetIClientEntity() : NULL;
		if ( !pEntity )
			return true;	// a static prop

		if ( pEntity == m_pPlayer )
			return false;

		const model_t *pModel = pEntity->GetModel();
		return !pModel || pModel->type != mod_brush || pEntity->ShouldDraw();
	}

private:
	IClientEntity *m_pPlayer;
};

static void AddLightmapInfoLine( char (*pszLines)[128], int nMaxLines, int &nLines, PRINTF_FORMAT_STRING const char *pFormat, ... ) FMTFUNCTION( 4, 5 );
static void AddLightmapInfoLine( char (*pszLines)[128], int nMaxLines, int &nLines, const char *pFormat, ... )
{
	if ( nLines >= nMaxLines )
		return;

	va_list args;
	va_start( args, pFormat );
	V_vsnprintf( pszLines[nLines++], sizeof( pszLines[0] ), pFormat, args );
	va_end( args );
}

// The lightmapped face under the crosshair
struct LightmapInfoPick_t
{
	SurfaceHandle_t m_SurfID;		// SURFACE_HANDLE_INVALID when there is none
	model_t *m_pModel;				// the world, or the brush entity's model the face is part of
	matrix3x4_t m_ModelToWorld;
	Vector2D m_Luxel;				// where the crosshair meets the face's lightmap, in luxels from its corner
	bool m_bDisplacement;			// it's on a displacement, and m_SurfID is its base face
	int m_nEntIndex;				// the brush entity the face is part of, 0 for the world
	char m_szClassName[64];			// that brush entity's class
};

// A brush entity's class: the map's name for it, func_door, when the server is
// this game's, else the class it is networked as, CBaseDoor
static void GetBrushEntityClassName( int nEntIndex, IClientEntity *pEntity, char *pszClassName, int nSize )
{
	if ( sv.IsActive() && nEntIndex < sv.num_edicts )
	{
		edict_t *pEdict = EDICT_NUM( nEntIndex );
		if ( pEdict && !pEdict->IsFree() && pEdict->GetClassName() && pEdict->GetClassName()[0] )
		{
			V_strncpy( pszClassName, pEdict->GetClassName(), nSize );
			return;
		}
	}

	IClientNetworkable *pNetworkable = pEntity ? pEntity->GetClientNetworkable() : NULL;
	ClientClass *pClass = pNetworkable ? pNetworkable->GetClientClass() : NULL;
	V_strncpy( pszClassName, ( pClass && pClass->m_pNetworkName ) ? pClass->m_pNetworkName : "unknown class", nSize );
}

// Finds the lightmapped face under the crosshair, once a frame, so the text and
// the highlight agree
static const LightmapInfoPick_t &PickLightmapFace()
{
	static LightmapInfoPick_t s_Pick;
	static int s_nPickFrame = -1;
	if ( s_nPickFrame == host_framecount )
		return s_Pick;

	s_nPickFrame = host_framecount;
	s_Pick.m_SurfID = SURFACE_HANDLE_INVALID;
	s_Pick.m_nEntIndex = 0;
	s_Pick.m_szClassName[0] = '\0';
	if ( !host_state.worldmodel || !entitylist || !GetBaseLocalClient().IsActive() )
		return s_Pick;

	Vector vecStart = MainViewOrigin( 0 ), vecEnd;
	VectorMA( vecStart, MAX_TRACE_LENGTH, MainViewForward( 0 ), vecEnd );

	// First, what blocks the view: the world, brush entities and models alike,
	// whether they have lightmaps or not. Models by their boxes: testing their
	// hitboxes would set up their bones in the middle of painting.
	Ray_t ray;
	ray.Init( vecStart, vecEnd );
	trace_t tr;
	CTraceFilterLightmapInfo filter;
	g_pEngineTraceClient->TraceRay( ray, CONTENTS_SOLID | CONTENTS_MOVEABLE | CONTENTS_MONSTER | CONTENTS_WINDOW | CONTENTS_DEBRIS | CONTENTS_GRATE, &filter, &tr );

	IClientEntity *pBlocker = tr.DidHit() ? reinterpret_cast< IClientEntity * >( tr.m_pEnt ) : NULL;
	bool bBlockedByBrush = false;
	if ( pBlocker == entitylist->GetClientEntity( 0 ) )
	{
		// The world, or a static prop in it: then hitbox is the prop's index + 1
		bBlockedByBrush = ( tr.hitbox == 0 );
	}
	else if ( pBlocker )
	{
		const model_t *pModel = pBlocker->GetModel();
		bBlockedByBrush = pModel && pModel->type == mod_brush;
	}

	// Then the closest lightmapped face up to there. A brush face that blocks the view
	// is the face found here, give or take rounding, so allow a unit past it.
	float flMaxFrac = tr.fraction;
	if ( bBlockedByBrush )
	{
		flMaxFrac = MIN( flMaxFrac + 1.0f / MAX_TRACE_LENGTH, 1.0f );
	}
	Vector vecMaxEnd;
	VectorLerp( vecStart, vecEnd, flMaxFrac, vecMaxEnd );

	Vector2D luxel( 0.0f, 0.0f );
	float flFrac = 1.0f;
	bool bDisplacement = false;
	SurfaceHandle_t surfID = LightmapFaceAlongRay( host_state.worldmodel, vecStart, vecMaxEnd, flFrac, luxel, bDisplacement );
	if ( IS_SURF_VALID( surfID ) )
	{
		s_Pick.m_SurfID = surfID;
		s_Pick.m_pModel = host_state.worldmodel;
		SetIdentityMatrix( s_Pick.m_ModelToWorld );
		s_Pick.m_Luxel = luxel;
		s_Pick.m_bDisplacement = bDisplacement;
		s_Pick.m_nEntIndex = 0;
	}
	else
	{
		flFrac = 1.0f;
	}

	// Brush entities that are drawn, solid or not, in their own space
	for ( int i = 1; i <= entitylist->GetHighestEntityIndex(); ++i )
	{
		IClientEntity *pEntity = entitylist->GetClientEntity( i );
		if ( !pEntity || pEntity->IsDormant() || !pEntity->ShouldDraw() )
			continue;

		model_t *pModel = const_cast< model_t * >( pEntity->GetModel() );
		if ( !pModel || pModel->type != mod_brush || pModel == host_state.worldmodel )
			continue;

		const matrix3x4_t &entityToWorld = pEntity->RenderableToWorldTransform();
		Vector vecLocalStart, vecLocalEnd;
		VectorITransform( vecStart, entityToWorld, vecLocalStart );
		VectorITransform( vecMaxEnd, entityToWorld, vecLocalEnd );

		Vector2D entityLuxel;
		float flEntityFrac;
		bool bEntityDisplacement;
		SurfaceHandle_t entitySurfID = LightmapFaceAlongRay( pModel, vecLocalStart, vecLocalEnd, flEntityFrac, entityLuxel, bEntityDisplacement );
		if ( IS_SURF_VALID( entitySurfID ) && flEntityFrac < flFrac )
		{
			flFrac = flEntityFrac;
			s_Pick.m_SurfID = entitySurfID;
			s_Pick.m_pModel = pModel;
			MatrixCopy( entityToWorld, s_Pick.m_ModelToWorld );
			s_Pick.m_Luxel = entityLuxel;
			s_Pick.m_bDisplacement = bEntityDisplacement;
			s_Pick.m_nEntIndex = i;
		}
	}

	if ( IS_SURF_VALID( s_Pick.m_SurfID ) && s_Pick.m_nEntIndex )
	{
		GetBrushEntityClassName( s_Pick.m_nEntIndex, entitylist->GetClientEntity( s_Pick.m_nEntIndex ), s_Pick.m_szClassName, sizeof( s_Pick.m_szClassName ) );
	}

	return s_Pick;
}

// The luxel nearest the crosshair. Luxel n's value sits at n, where the engine
// shows it unblended, so it is the nearest one from n - 0.5 to n + 0.5.
static void GetPickedLuxel( const LightmapInfoPick_t &pick, int &nLuxelS, int &nLuxelT )
{
	msurfacelighting_t *pLighting = SurfaceLighting( pick.m_SurfID );
	nLuxelS = clamp( (int)floorf( pick.m_Luxel.x + 0.5f ), 0, (int)pLighting->m_LightmapExtents[0] );
	nLuxelT = clamp( (int)floorf( pick.m_Luxel.y + 0.5f ), 0, (int)pLighting->m_LightmapExtents[1] );
}

// A luxel's color, in linear light, with all its styles at their current
// brightness. False when the face has no luxels, or they were freed after
// loading.
static bool GetLuxelColor( SurfaceHandle_t surfID, int nLuxelS, int nLuxelT, Vector &vecColor )
{
	msurfacelighting_t *pLighting = SurfaceLighting( surfID );
	if ( !pLighting->m_pSamples || !LuxelsInMemory() )
		return false;

	vecColor.Init( 0.0f, 0.0f, 0.0f );
	ComputeLightmapColor( surfID, nLuxelS, nLuxelT, true, vecColor );
	return true;
}

// mat_showlightmapinfo's text, one line in each of pszLines. Returns the number of
// lines, 0 when there is nothing to show.
int R_GetLightmapInfo( char (*pszLines)[128], int nMaxLines )
{
	if ( !mat_showlightmapinfo.GetBool() )
		return 0;

	// Nothing to show for sky, models, invisible brushes and faces without a lightmap
	const LightmapInfoPick_t &pick = PickLightmapFace();
	if ( !IS_SURF_VALID( pick.m_SurfID ) )
		return 0;

	int nLines = 0;
	SurfaceHandle_t surfID = pick.m_SurfID;
	msurfacelighting_t *pLighting = SurfaceLighting( surfID );
	int nWidth = pLighting->m_LightmapExtents[0] + 1;
	int nHeight = pLighting->m_LightmapExtents[1] + 1;

	// What the face is part of. func_detail brushes become part of the world, but
	// their faces aren't on the BSP tree's nodes.
	char szEntity[128] = "";
	if ( pick.m_nEntIndex )
	{
		V_snprintf( szEntity, sizeof( szEntity ), "brush entity (%s) #%d, model %s", pick.m_szClassName, pick.m_nEntIndex, pick.m_pModel->szPathName );
	}
	if ( pick.m_bDisplacement )
	{
		AddLightmapInfoLine( pszLines, nMaxLines, nLines, "type     displacement%s%s", szEntity[0] ? " on " : "", szEntity );
		AddLightmapInfoLine( pszLines, nMaxLines, nLines, "face     %d (base face)", MSurf_Index( surfID ) );
	}
	else
	{
		if ( szEntity[0] )
		{
			AddLightmapInfoLine( pszLines, nMaxLines, nLines, "type     %s", szEntity );
		}
		else
		{
			AddLightmapInfoLine( pszLines, nMaxLines, nLines, "type     %s", ( MSurf_Flags( surfID ) & SURFDRAW_NODE ) ? "world" : "world (func_detail)" );
		}
		AddLightmapInfoLine( pszLines, nMaxLines, nLines, "face     %d", MSurf_Index( surfID ) );
	}

	AddLightmapInfoLine( pszLines, nMaxLines, nLines, "page     %d/%d", materialSortInfoArray[MSurf_MaterialSortID( surfID )].lightmapPageID, materials->GetNumLightmapPages() - 1 );
	AddLightmapInfoLine( pszLines, nMaxLines, nLines, "in page  at %d, %d, %d x %d luxels",
		MSurf_OffsetIntoLightmapPage( surfID )[0], MSurf_OffsetIntoLightmapPage( surfID )[1], nWidth, nHeight );

	// Hammer's lightmap scale is the other way up: world units per luxel
	mtexinfo_t *pTexInfo = MSurf_TexInfo( surfID );
	float flLuxelsPerUnitS = pTexInfo->lightmapVecsLuxelsPerWorldUnits[0].AsVector3D().Length();
	float flLuxelsPerUnitT = pTexInfo->lightmapVecsLuxelsPerWorldUnits[1].AsVector3D().Length();
	if ( flLuxelsPerUnitS > 0.0f && flLuxelsPerUnitT > 0.0f )
	{
		if ( fabsf( flLuxelsPerUnitS - flLuxelsPerUnitT ) <= 0.0001f * flLuxelsPerUnitS )
		{
			AddLightmapInfoLine( pszLines, nMaxLines, nLines, "scale    %.4g luxels per unit (lightmap scale %.4g)", flLuxelsPerUnitS, 1.0f / flLuxelsPerUnitS );
		}
		else
		{
			AddLightmapInfoLine( pszLines, nMaxLines, nLines, "scale    %.4g x %.4g luxels per unit (lightmap scale %.4g x %.4g)",
				flLuxelsPerUnitS, flLuxelsPerUnitT, 1.0f / flLuxelsPerUnitS, 1.0f / flLuxelsPerUnitT );
		}
	}

	// 255 marks an unused style
	char szStyles[32] = "";
	for ( int nMap = 0; nMap < MAXLIGHTMAPS && pLighting->m_nStyles[nMap] != 255; ++nMap )
	{
		V_strncat( szStyles, CFmtStr( "%s%d", nMap ? " " : "", pLighting->m_nStyles[nMap] ), sizeof( szStyles ) );
	}
	AddLightmapInfoLine( pszLines, nMaxLines, nLines, "styles   %s", szStyles[0] ? szStyles : "none" );

	// With mat_luxels on too, the luxel under the crosshair
	if ( !mat_luxels.GetBool() )
		return nLines;

	int nLuxelS, nLuxelT;
	GetPickedLuxel( pick, nLuxelS, nLuxelT );
	Vector vecColor;
	if ( GetLuxelColor( surfID, nLuxelS, nLuxelT, vecColor ) )
	{
		AddLightmapInfoLine( pszLines, nMaxLines, nLines, "luxel    %d, %d: rgb %d %d %d, linear %.2f %.2f %.2f", nLuxelS, nLuxelT,
			LinearToTexture( vecColor.x ), LinearToTexture( vecColor.y ), LinearToTexture( vecColor.z ), vecColor.x, vecColor.y, vecColor.z );
	}
	else
	{
		AddLightmapInfoLine( pszLines, nMaxLines, nLines, "luxel    %d, %d (its color is unloaded)", nLuxelS, nLuxelT );
	}

	return nLines;
}

//-----------------------------------------------------------------------------
// The overlays' drawing. Points are pulled toward the camera, which keeps them
// where they are on screen, so that what they are drawn on doesn't hide them.
//-----------------------------------------------------------------------------
static Vector PullTowardEye( const Vector &vecWorld )
{
	Vector vecToEye = MainViewOrigin( 0 ) - vecWorld;
	float flDist = vecToEye.Length();
	float flPull = 0.1f + 0.001f * flDist;
	if ( flDist <= flPull )
		return vecWorld;

	Vector vecPulled;
	VectorMA( vecWorld, flPull / flDist, vecToEye, vecPulled );
	return vecPulled;
}

// Lines, two points each, in batches the dynamic mesh takes
static void DrawOverlayLines( const CUtlVector< Vector > &lines, unsigned char r, unsigned char g, unsigned char b )
{
	const int nBatch = 512;
	int nLines = lines.Count() / 2;
	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( g_pMaterialWireframeVertexColor );
	CMeshBuilder meshBuilder;
	for ( int nFirst = 0; nFirst < nLines; nFirst += nBatch )
	{
		int nCount = MIN( nBatch, nLines - nFirst );
		IMesh *pMesh = pRenderContext->GetDynamicMesh();
		meshBuilder.Begin( pMesh, MATERIAL_LINES, nCount );
		for ( int i = 2 * nFirst; i < 2 * ( nFirst + nCount ); ++i )
		{
			meshBuilder.Position3fv( lines[i].Base() );
			meshBuilder.Color3ub( r, g, b );
			meshBuilder.AdvanceVertex();
		}
		meshBuilder.End();
		pMesh->Draw();
	}
}

// Triangles, three points each, both ways round: one of them faces the camera.
// With bVertexColor, for a material that takes it, in r, g, b.
static void DrawOverlayTriangles( const CUtlVector< Vector > &tris, IMaterial *pMaterial, bool bVertexColor, unsigned char r = 0, unsigned char g = 0, unsigned char b = 0 )
{
	const int nBatch = 256;
	int nTris = tris.Count() / 3;
	CMatRenderContextPtr pRenderContext( materials );
	pRenderContext->Bind( pMaterial );
	CMeshBuilder meshBuilder;
	for ( int nFirst = 0; nFirst < nTris; nFirst += nBatch )
	{
		int nCount = MIN( nBatch, nTris - nFirst );
		IMesh *pMesh = pRenderContext->GetDynamicMesh();
		meshBuilder.Begin( pMesh, MATERIAL_TRIANGLES, 2 * nCount );
		for ( int i = 3 * nFirst; i < 3 * ( nFirst + nCount ); i += 3 )
		{
			for ( int k = 0; k < 6; ++k )
			{
				meshBuilder.Position3fv( tris[i + ( ( k < 3 ) ? k : 5 - k )].Base() );
				if ( bVertexColor )
				{
					meshBuilder.Color3ub( r, g, b );
				}
				meshBuilder.AdvanceVertex();
			}
		}
		meshBuilder.End();
		pMesh->Draw();
	}
}

// A displacement's drawn triangle, as indices into its vertex grid. Where a
// coarser neighbor makes it leave out vertices, the drawn triangles are bigger
// than the grid's squares.
static bool GetDispTriangle( const CDispInfo *pDisp, int iIndex, int iVert[3] )
{
	int nVerts = pDisp->GetSideLength() * pDisp->GetSideLength();
	if ( pDisp->m_Verts.Count() < nVerts )
		return false;

	for ( int k = 0; k < 3; ++k )
	{
		iVert[k] = pDisp->m_Indices[iIndex + k] - pDisp->m_iVertOffset;
		if ( iVert[k] < 0 || iVert[k] >= nVerts )
			return false;
	}
	return true;
}

// Whether the edge between two of a displacement's vertices runs along a side of
// its grid
static bool IsDispSideEdge( int nSide, int a, int b )
{
	int ax = a % nSide, ay = a / nSide, bx = b % nSide, by = b / nSide;
	return ( ax == bx && ( ax == 0 || ax == nSide - 1 ) ) || ( ay == by && ( ay == 0 || ay == nSide - 1 ) );
}

//-----------------------------------------------------------------------------
// Outlines the face under the crosshair; on a displacement, the edge of the
// displaced surface as it is drawn.
//-----------------------------------------------------------------------------
static void DrawPickedFaceOutline( const LightmapInfoPick_t &pick )
{
	SurfaceHandle_t surfID = pick.m_SurfID;
	CUtlVector< Vector > lines;
	if ( pick.m_bDisplacement )
	{
		CDispInfo *pDisp = static_cast< CDispInfo * >( MSurf_DispInfo( surfID ) );
		if ( !pDisp )
			return;

		int nSide = pDisp->GetSideLength();
		for ( int iIndex = 0; iIndex + 2 < pDisp->m_nIndices; iIndex += 3 )
		{
			int iVert[3];
			if ( !GetDispTriangle( pDisp, iIndex, iVert ) )
				continue;

			for ( int k = 0; k < 3; ++k )
			{
				int a = iVert[k], b = iVert[( k + 1 ) % 3];
				if ( IsDispSideEdge( nSide, a, b ) )
				{
					lines.AddToTail( pDisp->m_Verts[a].m_vPos );
					lines.AddToTail( pDisp->m_Verts[b].m_vPos );
				}
			}
		}
	}
	else
	{
		worldbrushdata_t *pBrushData = pick.m_pModel->brush.pShared;
		int nFirstVert = MSurf_FirstVertIndex( surfID );
		int nFaceVerts = MSurf_VertCount( surfID );
		for ( int i = 0; i < nFaceVerts; ++i )
		{
			lines.AddToTail( pBrushData->vertexes[pBrushData->vertindices[nFirstVert + i]].position );
			lines.AddToTail( pBrushData->vertexes[pBrushData->vertindices[nFirstVert + ( i + 1 ) % nFaceVerts]].position );
		}
	}

	for ( int i = 0; i < lines.Count(); ++i )
	{
		Vector vecWorld;
		VectorTransform( lines[i], pick.m_ModelToWorld, vecWorld );
		lines[i] = PullTowardEye( vecWorld );
	}
	DrawOverlayLines( lines, 0, 255, 255 );
}

//-----------------------------------------------------------------------------
// The luxel under the crosshair: the part of the face nearer its point than any
// other luxel's, where it shows more than any other once the lightmap is
// blended. A luxel's point is where its value sits: where mat_luxels' lines
// cross. In lightmap space that part is a square, cut to the face's edges: edge
// luxels reach half a luxel past the face, or more. flHalfSize is half its side,
// in luxels: 0.5 for the luxel's part.
//-----------------------------------------------------------------------------

// On a flat face, the square on the face's plane
static void GetFaceLuxelArea( const LightmapInfoPick_t &pick, int nLuxelS, int nLuxelT, float flHalfSize, CUtlVector< Vector > &tris, CUtlVector< Vector > &lines )
{
	SurfaceHandle_t surfID = pick.m_SurfID;
	int nFaceVerts = MSurf_VertCount( surfID );
	if ( nFaceVerts < 3 )
		return;

	// Lightmap space, in luxels from the lightmap's corner: s = vecS . pos + flS
	msurfacelighting_t *pLighting = SurfaceLighting( surfID );
	mtexinfo_t *pTexInfo = MSurf_TexInfo( surfID );
	const Vector &vecS = pTexInfo->lightmapVecsLuxelsPerWorldUnits[0].AsVector3D();
	const Vector &vecT = pTexInfo->lightmapVecsLuxelsPerWorldUnits[1].AsVector3D();
	float flS = pTexInfo->lightmapVecsLuxelsPerWorldUnits[0][3] - pLighting->m_LightmapMins[0];
	float flT = pTexInfo->lightmapVecsLuxelsPerWorldUnits[1][3] - pLighting->m_LightmapMins[1];

	// And back from there to the face's plane: the point with a given s, t and
	// plane distance, by Cramer's rule
	const cplane_t &plane = MSurf_Plane( surfID );
	Vector vecTxN, vecNxS, vecSxT;
	CrossProduct( vecT, plane.normal, vecTxN );
	CrossProduct( plane.normal, vecS, vecNxS );
	CrossProduct( vecS, vecT, vecSxT );
	float flDet = DotProduct( vecS, vecTxN );
	if ( fabsf( flDet ) < 1e-8f )
		return;

	// The face in lightmap space, and which side of its edges is inside
	worldbrushdata_t *pBrushData = pick.m_pModel->brush.pShared;
	CUtlVector< Vector2D > face;
	face.SetCount( nFaceVerts );
	for ( int i = 0; i < nFaceVerts; ++i )
	{
		const Vector &vecPos = pBrushData->vertexes[pBrushData->vertindices[MSurf_FirstVertIndex( surfID ) + i]].position;
		face[i].Init( DotProduct( vecPos, vecS ) + flS, DotProduct( vecPos, vecT ) + flT );
	}
	float flArea = 0.0f;
	for ( int i = 0; i < nFaceVerts; ++i )
	{
		const Vector2D &a = face[i], &b = face[( i + 1 ) % nFaceVerts];
		flArea += a.x * b.y - b.x * a.y;
	}
	float flInside = ( flArea < 0.0f ) ? -1.0f : 1.0f;

	// The luxel's square, cut down to the face one edge at a time
	CUtlVector< Vector2D > area, clipped;
	area.AddToTail( Vector2D( nLuxelS - flHalfSize, nLuxelT - flHalfSize ) );
	area.AddToTail( Vector2D( nLuxelS + flHalfSize, nLuxelT - flHalfSize ) );
	area.AddToTail( Vector2D( nLuxelS + flHalfSize, nLuxelT + flHalfSize ) );
	area.AddToTail( Vector2D( nLuxelS - flHalfSize, nLuxelT + flHalfSize ) );
	for ( int i = 0; i < nFaceVerts && area.Count() >= 3; ++i )
	{
		const Vector2D &a = face[i];
		Vector2D vecEdge = face[( i + 1 ) % nFaceVerts] - a;
		clipped.RemoveAll();
		for ( int j = 0; j < area.Count(); ++j )
		{
			const Vector2D &p = area[j], &q = area[( j + 1 ) % area.Count()];
			float flP = flInside * ( vecEdge.x * ( p.y - a.y ) - vecEdge.y * ( p.x - a.x ) );
			float flQ = flInside * ( vecEdge.x * ( q.y - a.y ) - vecEdge.y * ( q.x - a.x ) );
			if ( flP >= 0.0f )
			{
				clipped.AddToTail( p );
			}
			if ( ( flP >= 0.0f ) != ( flQ >= 0.0f ) )
			{
				clipped.AddToTail( p + ( q - p ) * ( flP / ( flP - flQ ) ) );
			}
		}
		area.Swap( clipped );
	}
	if ( area.Count() < 3 )
		return;

	// Into the world, lifted off the face toward the camera so the two don't flicker
	Vector vecNormal;
	VectorRotate( plane.normal, pick.m_ModelToWorld, vecNormal );
	CUtlVector< Vector > points;
	points.SetCount( area.Count() );
	Vector vecCenter( 0.0f, 0.0f, 0.0f );
	for ( int i = 0; i < area.Count(); ++i )
	{
		Vector vecLocal = vecTxN * ( area[i].x - flS ) + vecNxS * ( area[i].y - flT ) + vecSxT * plane.dist;
		vecLocal /= flDet;
		VectorTransform( vecLocal, pick.m_ModelToWorld, points[i] );
		vecCenter += points[i];
	}
	vecCenter /= area.Count();
	Vector vecToEye = MainViewOrigin( 0 ) - vecCenter;
	float flLift = 0.1f + 0.001f * vecToEye.Length();
	if ( DotProduct( vecNormal, vecToEye ) < 0.0f )
	{
		flLift = -flLift;
	}
	for ( int i = 0; i < points.Count(); ++i )
	{
		VectorMA( points[i], flLift, vecNormal, points[i] );
	}

	for ( int i = 1; i + 1 < points.Count(); ++i )
	{
		tris.AddToTail( points[0] );
		tris.AddToTail( points[i] );
		tris.AddToTail( points[i + 1] );
	}
	for ( int i = 0; i < points.Count(); ++i )
	{
		lines.AddToTail( points[i] );
		lines.AddToTail( points[( i + 1 ) % points.Count()] );
	}
}

// A corner of a piece of a displacement's triangle, in lightmap space and in the
// world, and whether the piece's edge to the next corner is drawn
struct DispLuxelCorner_t
{
	Vector2D m_vecLuxel;
	Vector m_vecPos;
	bool m_bDrawEdge;
};

// How far inside one side of the luxel's square: s >= min, s <= max, t >= min,
// t <= max, with the bounds in that order
static float InsideLuxelSquareSide( const Vector2D &vecLuxel, int nSquareSide, const float *pBounds )
{
	float flCoord = ( nSquareSide < 2 ) ? vecLuxel.x : vecLuxel.y;
	return ( nSquareSide & 1 ) ? pBounds[nSquareSide] - flCoord : flCoord - pBounds[nSquareSide];
}

// On a displacement, the square bends with the surface. The lightmap is spread
// evenly over the vertex grid, and from there over each drawn triangle, so the
// square is cut out of each of them. Its edges are drawn where they are the
// square's sides or the displacement's.
static void GetDispLuxelArea( const LightmapInfoPick_t &pick, int nLuxelS, int nLuxelT, float flHalfSize, CUtlVector< Vector > &tris, CUtlVector< Vector > &lines )
{
	SurfaceHandle_t surfID = pick.m_SurfID;
	CDispInfo *pDisp = static_cast< CDispInfo * >( MSurf_DispInfo( surfID ) );
	if ( !pDisp )
		return;

	// The vertices' lightmap coordinates are in the page, from 0 to 1: back to
	// luxels from the face's lightmap corner, as ComputeLightmapAndTextureCoordinate
	// does
	int nPageWide, nPageTall;
	materials->GetLightmapPageSize( materialSortInfoArray[MSurf_MaterialSortID( surfID )].lightmapPageID, &nPageWide, &nPageTall );
	float flOffsetS = 0.5f + MSurf_OffsetIntoLightmapPage( surfID )[0];
	float flOffsetT = 0.5f + MSurf_OffsetIntoLightmapPage( surfID )[1];

	const float flBounds[4] = { nLuxelS - flHalfSize, nLuxelS + flHalfSize, nLuxelT - flHalfSize, nLuxelT + flHalfSize };
	int nSide = pDisp->GetSideLength();
	CUtlVector< DispLuxelCorner_t > piece, clipped;
	for ( int iIndex = 0; iIndex + 2 < pDisp->m_nIndices; iIndex += 3 )
	{
		int iVert[3];
		if ( !GetDispTriangle( pDisp, iIndex, iVert ) )
			continue;

		piece.SetCount( 3 );
		for ( int k = 0; k < 3; ++k )
		{
			const CDispRenderVert &vert = pDisp->m_Verts[iVert[k]];
			piece[k].m_vecLuxel.Init( vert.m_LMCoords.x * nPageWide - flOffsetS, vert.m_LMCoords.y * nPageTall - flOffsetT );
			piece[k].m_vecPos = vert.m_vPos;
			piece[k].m_bDrawEdge = IsDispSideEdge( nSide, iVert[k], iVert[( k + 1 ) % 3] );
		}

		for ( int nSquareSide = 0; nSquareSide < 4 && piece.Count() >= 3; ++nSquareSide )
		{
			clipped.RemoveAll();
			for ( int j = 0; j < piece.Count(); ++j )
			{
				const DispLuxelCorner_t &p = piece[j], &q = piece[( j + 1 ) % piece.Count()];
				float flP = InsideLuxelSquareSide( p.m_vecLuxel, nSquareSide, flBounds );
				float flQ = InsideLuxelSquareSide( q.m_vecLuxel, nSquareSide, flBounds );
				if ( flP >= 0.0f )
				{
					clipped.AddToTail( p );
				}
				if ( ( flP >= 0.0f ) != ( flQ >= 0.0f ) )
				{
					float flFrac = flP / ( flP - flQ );
					DispLuxelCorner_t &corner = clipped[clipped.AddToTail()];
					corner.m_vecLuxel = p.m_vecLuxel + ( q.m_vecLuxel - p.m_vecLuxel ) * flFrac;
					corner.m_vecPos = p.m_vecPos + ( q.m_vecPos - p.m_vecPos ) * flFrac;
					// Going out, the edge from here runs along the square's side;
					// coming back in, along p's
					corner.m_bDrawEdge = ( flP >= 0.0f ) ? true : p.m_bDrawEdge;
				}
			}
			piece.Swap( clipped );
		}
		if ( piece.Count() < 3 )
			continue;

		for ( int i = 0; i < piece.Count(); ++i )
		{
			Vector vecWorld;
			VectorTransform( piece[i].m_vecPos, pick.m_ModelToWorld, vecWorld );
			piece[i].m_vecPos = PullTowardEye( vecWorld );
		}
		for ( int i = 1; i + 1 < piece.Count(); ++i )
		{
			tris.AddToTail( piece[0].m_vecPos );
			tris.AddToTail( piece[i].m_vecPos );
			tris.AddToTail( piece[i + 1].m_vecPos );
		}
		for ( int i = 0; i < piece.Count(); ++i )
		{
			if ( piece[i].m_bDrawEdge )
			{
				lines.AddToTail( piece[i].m_vecPos );
				lines.AddToTail( piece[( i + 1 ) % piece.Count()].m_vecPos );
			}
		}
	}
}

static void GetLuxelArea( const LightmapInfoPick_t &pick, int nLuxelS, int nLuxelT, float flHalfSize, CUtlVector< Vector > &tris, CUtlVector< Vector > &lines )
{
	if ( pick.m_bDisplacement )
	{
		GetDispLuxelArea( pick, nLuxelS, nLuxelT, flHalfSize, tris, lines );
	}
	else
	{
		GetFaceLuxelArea( pick, nLuxelS, nLuxelT, flHalfSize, tris, lines );
	}
}

// The luxel's part, see-through yellow, and on its point a dot of its color, as
// the text gives it, edged in black so it shows on a color like its own
static void DrawPickedLuxel( const LightmapInfoPick_t &pick )
{
	int nLuxelS, nLuxelT;
	GetPickedLuxel( pick, nLuxelS, nLuxelT );

	CUtlVector< Vector > tris, lines;
	GetLuxelArea( pick, nLuxelS, nLuxelT, 0.5f, tris, lines );
	g_materialTranslucentSingleColor->ColorModulate( 1.0f, 0.75f, 0.0f );
	g_materialTranslucentSingleColor->AlphaModulate( 0.3f );
	DrawOverlayTriangles( tris, g_materialTranslucentSingleColor, false );
	DrawOverlayLines( lines, 255, 192, 0 );

	Vector vecColor;
	if ( !GetLuxelColor( pick.m_SurfID, nLuxelS, nLuxelT, vecColor ) )
		return;

	tris.RemoveAll();
	lines.RemoveAll();
	GetLuxelArea( pick, nLuxelS, nLuxelT, 0.15f, tris, lines );

	// Without the view's HDR exposure, which would brighten or darken it
	CMatRenderContextPtr pRenderContext( materials );
	Vector vecToneMapScale = pRenderContext->GetToneMappingScaleLinear();
	pRenderContext->SetToneMappingScaleLinear( Vector( 1.0f, 1.0f, 1.0f ) );
	DrawOverlayTriangles( tris, g_pMaterialDebugFlat, true, LinearToTexture( vecColor.x ), LinearToTexture( vecColor.y ), LinearToTexture( vecColor.z ) );
	pRenderContext->SetToneMappingScaleLinear( vecToneMapScale );
	DrawOverlayLines( lines, 0, 0, 0 );
}

//-----------------------------------------------------------------------------
// mat_showlightmapinfo's drawing in the world: the face under the crosshair's
// outline, and with mat_luxels on too, the luxel under it
//-----------------------------------------------------------------------------
void R_DrawLightmapInfoOverlays()
{
	if ( !mat_showlightmapinfo.GetBool() )
		return;

	const LightmapInfoPick_t &pick = PickLightmapFace();
	if ( !IS_SURF_VALID( pick.m_SurfID ) )
		return;

	if ( mat_luxels.GetBool() )
	{
		DrawPickedLuxel( pick );
	}
	DrawPickedFaceOutline( pick );
}
