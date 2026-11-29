//========= Copyright (C) 2018, CSProMod Team / Mapbase, All rights reserved. ==//
//
// Purpose: Provide cluster-accelerated world light queries to the client.
//          Native x64 safe: supports BSP v20 (version 0) and CS:GO BSP v21
//          (version 1) worldlight lumps, LZMA-compressed lumps, HDR fallback,
//          32-bit cluster/light indices, and full cleanup across map changes.
//
//=============================================================================//

#include "cbase.h"
#include "worldlight.h"
#include "bspfile.h"
#include "filesystem.h"
#include "client_factorylist.h"
#include "eiface.h"
#include "tier1/lzmaDecoder.h"
#include "materialsystem/imaterialsystemhardwareconfig.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static IVEngineServer *g_pEngineServer = NULL;

ConVar cl_worldlight_use_new_method( "cl_worldlight_use_new_method", "1", FCVAR_NONE, "Uses the cluster-accelerated world light iteration method." );

static CWorldLights s_WorldLights;
CWorldLights *g_pWorldLights = &s_WorldLights;

//-----------------------------------------------------------------------------
// Purpose: Calculate intensity ratio for a worldlight by distance
//-----------------------------------------------------------------------------
static float Engine_WorldLightDistanceFalloff( const dworldlight_t *wl, const Vector &delta )
{
	switch ( wl->type )
	{
	case emit_surface:
		if ( wl->radius != 0.0f )
		{
			if ( DotProduct( delta, delta ) > ( wl->radius * wl->radius ) )
				return 0.0f;
		}
		return InvRSquared( delta );

	case emit_skylight:
	case emit_skyambient:
		return 1.0f;

	case emit_quakelight:
		{
			float falloff = wl->linear_attn - FastSqrt( DotProduct( delta, delta ) );
			return ( falloff > 0.0f ) ? falloff : 0.0f;
		}

	case emit_point:
	case emit_spotlight:
		{
			float dist2 = DotProduct( delta, delta );
			float dist = FastSqrt( dist2 );

			if ( wl->radius != 0.0f && dist > wl->radius )
				return 0.0f;

			float denom = wl->constant_attn + wl->linear_attn * dist + wl->quadratic_attn * dist2;
			return ( denom > 1e-6f ) ? ( 1.0f / denom ) : 0.0f;
		}
	}

	return 1.0f;
}

//-----------------------------------------------------------------------------
// Purpose: Constructor / Cleanup
//-----------------------------------------------------------------------------
CWorldLights::CWorldLights()
	: CAutoGameSystem( "World lights" ),
	  m_nWorldLights( 0 ),
	  m_pWorldLights( NULL ),
	  m_iSunIndex( -1 )
{
}

void CWorldLights::Clear()
{
	m_nWorldLights = 0;
	m_iSunIndex = -1;

	if ( m_pWorldLights )
	{
		delete[] m_pWorldLights;
		m_pWorldLights = NULL;
	}

	m_WorldLightsInCluster.Purge();
	m_WorldLightsIndexList.Purge();
}

//-----------------------------------------------------------------------------
// Purpose: Acquire IVEngineServer for cluster/PVS queries
//-----------------------------------------------------------------------------
bool CWorldLights::Init()
{
	factorylist_t factories;
	FactoryList_Retrieve( factories );

	if ( factories.appSystemFactory )
	{
		g_pEngineServer = (IVEngineServer *)factories.appSystemFactory( INTERFACEVERSION_VENGINESERVER, NULL );
	}

	// Never fail client init if IVEngineServer is unavailable (e.g. remote MP client)
	return true;
}

//-----------------------------------------------------------------------------
// Purpose: Load world lights from the active map BSP and build cluster lookup
//-----------------------------------------------------------------------------
void CWorldLights::LevelInitPreEntity()
{
	Clear();

	const model_t *pWorldModel = modelinfo ? modelinfo->GetModel( 1 ) : NULL;
	if ( !pWorldModel )
		return;

	const char *pszMapName = modelinfo->GetModelName( pWorldModel );
	if ( !pszMapName || !pszMapName[0] )
		return;

	FileHandle_t hFile = g_pFullFileSystem->Open( pszMapName, "rb" );
	if ( !hFile )
	{
		DevWarning( "CWorldLights: unable to open map '%s'\n", pszMapName );
		return;
	}

	dheader_t hdr;
	if ( g_pFullFileSystem->Read( &hdr, sizeof( hdr ), hFile ) != sizeof( hdr ) || hdr.ident != IDBSPHEADER )
	{
		g_pFullFileSystem->Close( hFile );
		return;
	}

	// Select HDR lump when HDR is active (or LDR lump is empty), matching engine/modelloader.cpp
	bool bPreferHDR = g_pMaterialSystemHardwareConfig && g_pMaterialSystemHardwareConfig->GetHDREnabled();
	int nLumpIndex = ( bPreferHDR && hdr.lumps[LUMP_WORLDLIGHTS_HDR].filelen > 0 )
		? LUMP_WORLDLIGHTS_HDR
		: LUMP_WORLDLIGHTS;

	if ( hdr.lumps[nLumpIndex].filelen <= 0 )
	{
		nLumpIndex = ( nLumpIndex == LUMP_WORLDLIGHTS ) ? LUMP_WORLDLIGHTS_HDR : LUMP_WORLDLIGHTS;
	}

	const lump_t &lightLump = hdr.lumps[nLumpIndex];
	if ( lightLump.filelen <= 0 || lightLump.fileofs <= 0 )
	{
		g_pFullFileSystem->Close( hFile );
		return;
	}

	// Read raw lump bytes and handle LZMA compression if present
	CUtlVector<byte> rawData;
	rawData.SetCount( lightLump.filelen );
	g_pFullFileSystem->Seek( hFile, lightLump.fileofs, FILESYSTEM_SEEK_HEAD );
	int nBytesRead = g_pFullFileSystem->Read( rawData.Base(), lightLump.filelen, hFile );
	g_pFullFileSystem->Close( hFile );

	if ( nBytesRead != lightLump.filelen )
		return;

	CUtlVector<byte> uncompressedData;
	const byte *pLumpBytes = rawData.Base();
	int nLumpBytes = lightLump.filelen;

	if ( nLumpBytes >= (int)sizeof( lzma_header_t ) && CLZMA::IsCompressed( rawData.Base() ) )
	{
		unsigned int nActualSize = CLZMA::GetActualSize( rawData.Base() );
		if ( nActualSize == 0 || nActualSize > 64u * 1024u * 1024u )
		{
			DevWarning( "CWorldLights: invalid LZMA worldlight lump size (%u)\n", nActualSize );
			return;
		}
		uncompressedData.SetCount( (int)nActualSize );
		unsigned int nOut = CLZMA::Uncompress( rawData.Base(), uncompressedData.Base() );
		if ( nOut != nActualSize )
		{
			DevWarning( "CWorldLights: LZMA decompression failed for worldlights\n" );
			return;
		}
		pLumpBytes = uncompressedData.Base();
		nLumpBytes = (int)nActualSize;
	}

	// Decode version 1 (CS:GO BSP v21, 100 bytes) or version 0 (HL2 BSP v20, 88 bytes)
	if ( lightLump.version == LUMP_WORLDLIGHTS_VERSION && ( nLumpBytes % (int)sizeof( dworldlight_t ) ) == 0 )
	{
		m_nWorldLights = nLumpBytes / (int)sizeof( dworldlight_t );
		m_pWorldLights = new dworldlight_t[m_nWorldLights];
		memcpy( m_pWorldLights, pLumpBytes, (size_t)m_nWorldLights * sizeof( dworldlight_t ) );
	}
	else if ( lightLump.version == 0 && ( nLumpBytes % (int)sizeof( dworldlight_version0_t ) ) == 0 )
	{
		m_nWorldLights = nLumpBytes / (int)sizeof( dworldlight_version0_t );
		m_pWorldLights = new dworldlight_t[m_nWorldLights];
		const dworldlight_version0_t *pOld = reinterpret_cast<const dworldlight_version0_t *>( pLumpBytes );
		for ( int i = 0; i < m_nWorldLights; ++i )
		{
			dworldlight_t &dst = m_pWorldLights[i];
			const dworldlight_version0_t &src = pOld[i];
			dst.origin				= src.origin;
			dst.intensity			= src.intensity;
			dst.normal				= src.normal;
			dst.shadow_cast_offset.Init( 0.0f, 0.0f, 0.0f );
			dst.cluster				= src.cluster;
			dst.type				= src.type;
			dst.style				= src.style;
			dst.stopdot				= src.stopdot;
			dst.stopdot2			= src.stopdot2;
			dst.exponent			= src.exponent;
			dst.radius				= src.radius;
			dst.constant_attn		= src.constant_attn;
			dst.linear_attn			= src.linear_attn;
			dst.quadratic_attn		= src.quadratic_attn;
			dst.flags				= src.flags;
			dst.texinfo				= src.texinfo;
			dst.owner				= src.owner;
		}
	}
	else
	{
		DevWarning( "CWorldLights: unsupported worldlight lump (version %d, %d bytes)\n", lightLump.version, nLumpBytes );
		return;
	}

	DevMsg( "CWorldLights: loaded %d worldlights (lump %d v%d)\n", m_nWorldLights, nLumpIndex, lightLump.version );

	if ( !g_pEngineServer )
		return;

	int clusterCount = g_pEngineServer->GetClusterCount();
	if ( clusterCount <= 0 )
		return;

	CUtlVector<bbox_t> clusterbounds;
	clusterbounds.SetCount( clusterCount );
	g_pEngineServer->GetAllClusterBounds( clusterbounds.Base(), clusterCount );

	m_WorldLightsInCluster.SetCount( clusterCount );
	for ( int i = 0; i < clusterCount; ++i )
	{
		m_WorldLightsInCluster[i].lightCount = 0;
		m_WorldLightsInCluster[i].firstLight = 0;
	}

	const int nMaxPVSBytes = MAX( 16 * 1024, ( clusterCount + 7 ) >> 3 );
	CUtlVector<byte> myPVS;
	myPVS.SetCount( nMaxPVSBytes );

	CUtlVector<int> clusterIndexList;
	CUtlVector<int> lightIndexList;

	for ( int i = 0; i < m_nWorldLights; ++i )
	{
		const dworldlight_t *light = &m_pWorldLights[i];

		if ( light->type == emit_skylight )
		{
			m_iSunIndex = i;
			continue;
		}

		if ( light->type == emit_skyambient )
			continue;

		if ( light->cluster < 0 || light->cluster >= clusterCount )
			continue;

		float radiusSq = light->radius * light->radius;
		if ( radiusSq == 0.0f )
		{
			radiusSq = FLT_MAX;
		}

		int nPvsLen = g_pEngineServer->GetPVSForCluster( light->cluster, nMaxPVSBytes, myPVS.Base() );
		if ( nPvsLen <= 0 )
			continue;

		int maxClustersToCheck = MIN( clusterCount, nPvsLen * 8 );
		for ( int j = 0; j < maxClustersToCheck; ++j )
		{
			if ( myPVS[j >> 3] & ( 1 << ( j & 7 ) ) )
			{
				float distSq = CalcSqrDistanceToAABB( clusterbounds[j].mins, clusterbounds[j].maxs, light->origin );
				if ( distSq < radiusSq )
				{
					m_WorldLightsInCluster[j].lightCount++;
					clusterIndexList.AddToTail( j );
					lightIndexList.AddToTail( i );
				}
			}
		}
	}

	m_WorldLightsIndexList.SetCount( lightIndexList.Count() );

	int firstLight = 0;
	for ( int i = 0; i < clusterCount; ++i )
	{
		m_WorldLightsInCluster[i].firstLight = firstLight;
		firstLight += m_WorldLightsInCluster[i].lightCount;
		m_WorldLightsInCluster[i].lightCount = 0;
	}

	for ( int i = 0; i < lightIndexList.Count(); ++i )
	{
		int cluster = clusterIndexList[i];
		int outIndex = m_WorldLightsInCluster[cluster].firstLight + m_WorldLightsInCluster[cluster].lightCount;
		m_WorldLightsInCluster[cluster].lightCount++;
		m_WorldLightsIndexList[outIndex] = lightIndexList[i];
	}
}

//-----------------------------------------------------------------------------
// Purpose: Find the brightest light source at a point
//-----------------------------------------------------------------------------
bool CWorldLights::GetBrightestLightSource( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness )
{
	if ( !m_nWorldLights || !m_pWorldLights || !g_pEngineServer )
		return false;

	vecLightBrightness.Init();
	vecLightPos.Init();

	int nCluster = g_pEngineServer->GetClusterForOrigin( vecPosition );
	if ( nCluster < 0 )
		return false;

	if ( cl_worldlight_use_new_method.GetBool() && m_WorldLightsInCluster.Count() > 0 )
	{
		FindBrightestLightSourceNew( vecPosition, vecLightPos, vecLightBrightness, nCluster );
	}
	else
	{
		FindBrightestLightSourceOld( vecPosition, vecLightPos, vecLightBrightness, nCluster );
	}

	return !vecLightBrightness.IsZero();
}

void CWorldLights::FindBrightestLightSourceOld( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness, int nCluster )
{
	int nPVSSize = g_pEngineServer->GetPVSForCluster( nCluster, 0, NULL );
	if ( nPVSSize <= 0 )
		return;

	CUtlVector<byte> pvs;
	pvs.SetCount( nPVSSize );
	g_pEngineServer->GetPVSForCluster( nCluster, nPVSSize, pvs.Base() );

	for ( int i = 0; i < m_nWorldLights; ++i )
	{
		const dworldlight_t *light = &m_pWorldLights[i];

		if ( light->type == emit_skyambient )
			continue;

		if ( light->type == emit_skylight )
		{
			Vector vecAbsStart = vecPosition + Vector( 0, 0, 30 );
			Vector vecAbsEnd = vecAbsStart - ( light->normal * MAX_TRACE_LENGTH );

			trace_t tr;
			UTIL_TraceLine( vecPosition, vecAbsEnd, MASK_OPAQUE, NULL, COLLISION_GROUP_NONE, &tr );

			if ( !tr.DidHit() )
				continue;

			if ( !( tr.surface.flags & ( SURF_SKY | SURF_SKY2D ) ) )
				continue;

			// Visible sun supersedes local worldlights -> fall back to default sun direction
			vecLightBrightness.Init();
			return;
		}

		Vector vecDelta = light->origin - vecPosition;
		float flDistSqr = vecDelta.LengthSqr();
		float flRadiusSqr = light->radius * light->radius;

		if ( flRadiusSqr > 0.0f && flDistSqr >= flRadiusSqr )
			continue;

		if ( !g_pEngineServer->CheckOriginInPVS( light->origin, pvs.Base(), nPVSSize ) )
			continue;

		float flRatio = Engine_WorldLightDistanceFalloff( light, vecDelta );
		Vector vecIntensity = light->intensity * flRatio;

		if ( vecIntensity.LengthSqr() <= vecLightBrightness.LengthSqr() )
			continue;

		trace_t tr;
		Vector vecAbsStart = vecPosition + Vector( 0, 0, 30 );
		UTIL_TraceLine( vecAbsStart, light->origin, MASK_OPAQUE, NULL, COLLISION_GROUP_NONE, &tr );
		if ( tr.DidHit() )
			continue;

		vecLightPos = light->origin;
		vecLightBrightness = vecIntensity;
	}
}

void CWorldLights::FindBrightestLightSourceNew( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness, int nCluster )
{
	if ( m_iSunIndex >= 0 && m_iSunIndex < m_nWorldLights )
	{
		const dworldlight_t *light = &m_pWorldLights[m_iSunIndex];

		Vector vecAbsStart = vecPosition + Vector( 0, 0, 30 );
		Vector vecAbsEnd = vecAbsStart - ( light->normal * MAX_TRACE_LENGTH );

		trace_t tr;
		UTIL_TraceLine( vecPosition, vecAbsEnd, MASK_OPAQUE, NULL, COLLISION_GROUP_NONE, &tr );

		if ( tr.DidHit() && ( tr.surface.flags & ( SURF_SKY | SURF_SKY2D ) ) )
		{
			// Visible sun supersedes local worldlights -> use default sun shadow direction
			return;
		}
	}

	if ( nCluster >= 0 && nCluster < m_WorldLightsInCluster.Count() )
	{
		const clusterLightList_t &clusterList = m_WorldLightsInCluster[nCluster];
		for ( int j = 0; j < clusterList.lightCount; ++j )
		{
			int lightIdx = m_WorldLightsIndexList[clusterList.firstLight + j];
			const dworldlight_t *light = &m_pWorldLights[lightIdx];

			Vector vecDelta = light->origin - vecPosition;
			float flDistSqr = vecDelta.LengthSqr();
			float flRadiusSqr = light->radius * light->radius;

			if ( flRadiusSqr > 0.0f && flDistSqr >= flRadiusSqr )
				continue;

			float flRatio = Engine_WorldLightDistanceFalloff( light, vecDelta );
			Vector vecIntensity = light->intensity * flRatio;

			if ( vecIntensity.LengthSqr() <= vecLightBrightness.LengthSqr() )
				continue;

			trace_t tr;
			Vector vecAbsStart = vecPosition + Vector( 0, 0, 30 );
			UTIL_TraceLine( vecAbsStart, light->origin, MASK_OPAQUE, NULL, COLLISION_GROUP_NONE, &tr );
			if ( tr.DidHit() )
				continue;

			vecLightPos = light->origin;
			vecLightBrightness = vecIntensity;
		}
	}
}
