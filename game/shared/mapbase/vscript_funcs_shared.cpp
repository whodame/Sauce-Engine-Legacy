//========= Mapbase / Sauce Engine Native x64 VScript Shared Functions ========//
//
// Purpose: Mapbase shared VScript functions and classes (CGameTrace / trace_t,
//          csurface_t, surfacedata_t, TraceLineComplex, TraceHullComplex,
//          EntitiesInBox/Sphere/AtPoint, DecalTrace, DispatchParticleEffect,
//          CreateRope, EmitSoundOn, SpawnEntityFromTable, PrecacheEntityFromTable,
//          Matcher_Match, UniqueString, PredictedPosition, GameOver, etc.).
//
//=============================================================================//

#include "cbase.h"
#include "vscript_runtime.h"
#include "matchers.h"
#include "collisionutils.h"
#include "physics_shared.h"
#include "particle_parse.h"
#include "vphysics_interface.h"
#include "tier1/fmtstr.h"

#ifdef GAME_DLL
#include "eventqueue.h"
#include "entitylist.h"
#include "soundent.h"
#include "rope.h"
#include "ai_basenpc.h"
#include "recipientfilter.h"
#ifdef HL2_DLL
#include "hl2_gamerules.h"
#endif
#else
#include "c_rope.h"
#include "cliententitylist.h"
#include "SoundEmitterSystem/isoundemittersystembase.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// surfacedata_t wrapper
//-----------------------------------------------------------------------------
class CScriptSurfaceData
{
public:
	explicit CScriptSurfaceData( surfacedata_t *pData ) : m_pData( pData ) {}

	float GetFriction() const { return m_pData ? m_pData->physics.friction : 0.0f; }
	float GetThickness() const { return m_pData ? m_pData->physics.thickness : 0.0f; }
	float GetDensity() const { return m_pData ? m_pData->physics.density : 0.0f; }
	float GetElasticity() const { return m_pData ? m_pData->physics.elasticity : 0.0f; }
	float GetJumpFactor() const { return m_pData ? m_pData->game.jumpFactor : 1.0f; }
	int GetMaterialChar() const { return m_pData ? (int)m_pData->game.material : 0; }

	const char *GetSoundString( unsigned short idx ) const
	{
		return ( physprops && idx != 0 ) ? physprops->GetString( idx ) : "";
	}

	const char *GetSoundStepLeft() const { return m_pData ? GetSoundString( m_pData->sounds.stepleft ) : ""; }
	const char *GetSoundStepRight() const { return m_pData ? GetSoundString( m_pData->sounds.stepright ) : ""; }
	const char *GetSoundImpactSoft() const { return m_pData ? GetSoundString( m_pData->sounds.impactSoft ) : ""; }
	const char *GetSoundImpactHard() const { return m_pData ? GetSoundString( m_pData->sounds.impactHard ) : ""; }
	const char *GetSoundScrapeSmooth() const { return m_pData ? GetSoundString( m_pData->sounds.scrapeSmooth ) : ""; }
	const char *GetSoundScrapeRough() const { return m_pData ? GetSoundString( m_pData->sounds.scrapeRough ) : ""; }
	const char *GetSoundBulletImpact() const { return m_pData ? GetSoundString( m_pData->sounds.bulletImpact ) : ""; }
	const char *GetSoundRolling() const { return m_pData ? GetSoundString( m_pData->sounds.rolling ) : ""; }
	const char *GetSoundBreak() const { return m_pData ? GetSoundString( m_pData->sounds.breakSound ) : ""; }
	const char *GetSoundStrain() const { return m_pData ? GetSoundString( m_pData->sounds.strainSound ) : ""; }

private:
	surfacedata_t *m_pData;
};

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptSurfaceData, "surfacedata_t", "Surface physics & audio properties." )
	DEFINE_SCRIPT_REFCOUNTED_INSTANCE()
	DEFINE_SCRIPTFUNC( GetFriction, "Surface friction." )
	DEFINE_SCRIPTFUNC( GetThickness, "Surface thickness." )
	DEFINE_SCRIPTFUNC( GetDensity, "Surface density." )
	DEFINE_SCRIPTFUNC( GetElasticity, "Surface elasticity." )
	DEFINE_SCRIPTFUNC( GetJumpFactor, "Jump multiplier on this surface." )
	DEFINE_SCRIPTFUNC( GetMaterialChar, "Material character code." )
	DEFINE_SCRIPTFUNC( GetSoundStepLeft, "Left footstep sound." )
	DEFINE_SCRIPTFUNC( GetSoundStepRight, "Right footstep sound." )
	DEFINE_SCRIPTFUNC( GetSoundImpactSoft, "Soft impact sound." )
	DEFINE_SCRIPTFUNC( GetSoundImpactHard, "Hard impact sound." )
	DEFINE_SCRIPTFUNC( GetSoundScrapeSmooth, "Smooth scrape sound." )
	DEFINE_SCRIPTFUNC( GetSoundScrapeRough, "Rough scrape sound." )
	DEFINE_SCRIPTFUNC( GetSoundBulletImpact, "Bullet impact sound." )
	DEFINE_SCRIPTFUNC( GetSoundRolling, "Rolling sound." )
	DEFINE_SCRIPTFUNC( GetSoundBreak, "Break sound." )
	DEFINE_SCRIPTFUNC( GetSoundStrain, "Strain sound." )
END_SCRIPTDESC();

//-----------------------------------------------------------------------------
// csurface_t wrapper
//-----------------------------------------------------------------------------
class CScriptSurface
{
public:
	explicit CScriptSurface( const csurface_t &surf ) : m_Surf( surf ) {}

	const char *Name() const { return m_Surf.name ? m_Surf.name : ""; }
	int Flags() const { return (int)m_Surf.flags; }
	int SurfacePropsIndex() const { return (int)m_Surf.surfaceProps; }

	HSCRIPT_RC SurfaceProps() const
	{
		if ( !g_pScriptVM || !physprops )
			return NULL;
		surfacedata_t *pData = physprops->GetSurfaceData( m_Surf.surfaceProps );
		if ( !pData )
			return NULL;
		CScriptSurfaceData *pScriptData = new CScriptSurfaceData( pData );
		return g_pScriptVM->RegisterInstance( pScriptData, true );
	}

private:
	csurface_t m_Surf;
};

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptSurface, "csurface_t", "Trace impact surface descriptor." )
	DEFINE_SCRIPT_REFCOUNTED_INSTANCE()
	DEFINE_SCRIPTFUNC( Name, "Material/texture name of the impacted surface." )
	DEFINE_SCRIPTFUNC( Flags, "Surface flags (SURF_*)." )
	DEFINE_SCRIPTFUNC( SurfacePropsIndex, "Surface property index." )
	DEFINE_SCRIPTFUNC( SurfaceProps, "Returns the surfacedata_t for this surface." )
END_SCRIPTDESC();

//-----------------------------------------------------------------------------
// CGameTrace / trace_t wrapper (refcounted via HSCRIPT_RC)
//-----------------------------------------------------------------------------
class CScriptGameTrace : public CGameTrace
{
public:
	bool ScriptDidHitWorld() const { return DidHitWorld(); }
	bool ScriptDidHitNonWorldEntity() const { return DidHitNonWorldEntity(); }
	int ScriptGetEntityIndex() const { return GetEntityIndex(); }
	bool ScriptDidHit() const { return DidHit(); }

	float FractionLeftSolid() const { return fractionleftsolid; }
	int HitGroup() const { return hitgroup; }
	int PhysicsBone() const { return (int)physicsbone; }
	HSCRIPT Entity() const { return m_pEnt ? VScript_ToHScript( m_pEnt ) : NULL; }
	int HitBox() const { return hitbox; }

	bool IsDispSurface() const { return ( dispFlags & DISPSURF_FLAG_SURFACE ) != 0; }
	bool IsDispSurfaceWalkable() const { return ( dispFlags & DISPSURF_FLAG_WALKABLE ) != 0; }
	bool IsDispSurfaceBuildable() const { return ( dispFlags & DISPSURF_FLAG_BUILDABLE ) != 0; }
	bool IsDispSurfaceProp1() const { return ( dispFlags & DISPSURF_FLAG_SURFPROP1 ) != 0; }
	bool IsDispSurfaceProp2() const { return ( dispFlags & DISPSURF_FLAG_SURFPROP2 ) != 0; }

	const Vector &StartPos() const { return startpos; }
	const Vector &EndPos() const { return endpos; }
	const Vector &PlaneNormal() const { return plane.normal; }
	float PlaneDist() const { return plane.dist; }

	float Fraction() const { return fraction; }
	int Contents() const { return contents; }
	int DispFlags() const { return (int)dispFlags; }

	bool AllSolid() const { return allsolid; }
	bool StartSolid() const { return startsolid; }

	const char *SurfaceName() const { return surface.name ? surface.name : ""; }
	int SurfaceFlags() const { return (int)surface.flags; }

	HSCRIPT_RC Surface() const
	{
		if ( !g_pScriptVM )
			return NULL;
		CScriptSurface *pSurf = new CScriptSurface( surface );
		return g_pScriptVM->RegisterInstance( pSurf, true );
	}

	HSCRIPT_RC Plane() const
	{
		if ( !g_pScriptVM )
			return NULL;
		ScriptVariant_t tbl;
		g_pScriptVM->CreateTable( tbl );
		g_pScriptVM->SetValue( tbl, "normal", plane.normal );
		g_pScriptVM->SetValue( tbl, "dist", plane.dist );
		g_pScriptVM->SetValue( tbl, "type", (int)plane.type );
		return tbl.m_hScript;
	}

	void Destroy() {}
};

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptGameTrace, "CGameTrace", "trace_t" )
	DEFINE_SCRIPT_REFCOUNTED_INSTANCE()
	DEFINE_SCRIPTFUNC_NAMED( ScriptDidHitWorld, "DidHitWorld", "Returns whether the trace hit the world entity." )
	DEFINE_SCRIPTFUNC_NAMED( ScriptDidHitNonWorldEntity, "DidHitNonWorldEntity", "Returns whether the trace hit a non-world entity." )
	DEFINE_SCRIPTFUNC_NAMED( ScriptGetEntityIndex, "GetEntityIndex", "Returns the entity index hit by the trace." )
	DEFINE_SCRIPTFUNC_NAMED( ScriptDidHit, "DidHit", "Returns whether the trace hit anything." )
	DEFINE_SCRIPTFUNC( FractionLeftSolid, "Fraction at which trace exited a solid." )
	DEFINE_SCRIPTFUNC( HitGroup, "Hitgroup struck on entity." )
	DEFINE_SCRIPTFUNC( PhysicsBone, "Physics bone struck on entity." )
	DEFINE_SCRIPTFUNC( Entity, "Entity struck by the trace." )
	DEFINE_SCRIPTFUNC( HitBox, "Hitbox or static prop index struck." )
	DEFINE_SCRIPTFUNC( IsDispSurface, "True if trace hit a displacement." )
	DEFINE_SCRIPTFUNC( IsDispSurfaceWalkable, "True if hit displacement is walkable." )
	DEFINE_SCRIPTFUNC( IsDispSurfaceBuildable, "True if hit displacement is buildable." )
	DEFINE_SCRIPTFUNC( IsDispSurfaceProp1, "True if hit displacement has prop1 flag." )
	DEFINE_SCRIPTFUNC( IsDispSurfaceProp2, "True if hit displacement has prop2 flag." )
	DEFINE_SCRIPTFUNC( StartPos, "Trace start position." )
	DEFINE_SCRIPTFUNC( EndPos, "Trace end position." )
	DEFINE_SCRIPTFUNC( PlaneNormal, "Normal vector of the hit plane." )
	DEFINE_SCRIPTFUNC( PlaneDist, "Plane distance of the hit plane." )
	DEFINE_SCRIPTFUNC( Fraction, "Fraction of trace completed [0..1]." )
	DEFINE_SCRIPTFUNC( Contents, "Contents mask of hit surface." )
	DEFINE_SCRIPTFUNC( DispFlags, "Displacement flags of hit surface." )
	DEFINE_SCRIPTFUNC( AllSolid, "True if trace was entirely inside solid." )
	DEFINE_SCRIPTFUNC( StartSolid, "True if trace started inside solid." )
	DEFINE_SCRIPTFUNC( SurfaceName, "Texture/material name of hit surface." )
	DEFINE_SCRIPTFUNC( SurfaceFlags, "Surface flags (SURF_*) of hit surface." )
	DEFINE_SCRIPTFUNC( Surface, "Returns csurface_t instance for hit surface." )
	DEFINE_SCRIPTFUNC( Plane, "Returns {normal, dist, type} table for hit plane." )
	DEFINE_SCRIPTFUNC( Destroy, SCRIPT_HIDE )
END_SCRIPTDESC();

//-----------------------------------------------------------------------------
// Trace functions
//-----------------------------------------------------------------------------
static HSCRIPT_RC ScriptTraceLineComplex( const Vector &vecStart, const Vector &vecEnd, HSCRIPT entIgnore, int iMask, int iCollisionGroup )
{
	if ( !g_pScriptVM )
		return NULL;
	CScriptGameTrace *tr = new CScriptGameTrace();
	CBaseEntity *pIgnore = VScript_ToEnt( entIgnore );
	UTIL_TraceLine( vecStart, vecEnd, iMask, pIgnore, iCollisionGroup, tr );
	return g_pScriptVM->RegisterInstance( tr, true );
}

static HSCRIPT_RC ScriptTraceHullComplex( const Vector &vecStart, const Vector &vecEnd, const Vector &hullMin, const Vector &hullMax, HSCRIPT entIgnore, int iMask, int iCollisionGroup )
{
	if ( !g_pScriptVM )
		return NULL;
	CScriptGameTrace *tr = new CScriptGameTrace();
	CBaseEntity *pIgnore = VScript_ToEnt( entIgnore );
	UTIL_TraceHull( vecStart, vecEnd, hullMin, hullMax, iMask, pIgnore, iCollisionGroup, tr );
	return g_pScriptVM->RegisterInstance( tr, true );
}

static void ScriptDecalTrace( HSCRIPT hTrace, const char *decalName )
{
	if ( !g_pScriptVM || !hTrace || !decalName || !decalName[0] )
		return;
	CScriptGameTrace *tr = (CScriptGameTrace *)g_pScriptVM->GetInstanceValue( hTrace, GetScriptDescForClass( CScriptGameTrace ) );
	if ( tr )
	{
		UTIL_DecalTrace( tr, decalName );
	}
}

//-----------------------------------------------------------------------------
// Spatial entity queries (bounds-clamped to prevent stack overflow!)
//-----------------------------------------------------------------------------
static void ScriptEntitiesInBox( HSCRIPT hArray, int listMax, const Vector &hullMin, const Vector &hullMax, int iMask )
{
	if ( !g_pScriptVM || !hArray || listMax <= 0 )
		return;

#ifdef GAME_DLL
	CBaseEntity *list[1024];
	int clampedMax = clamp( listMax, 0, (int)ARRAYSIZE( list ) );
	int count = UTIL_EntitiesInBox( list, clampedMax, hullMin, hullMax, iMask );
	for ( int i = 0; i < count; i++ )
	{
		g_pScriptVM->ArrayAppend( hArray, VScript_ToHScript( list[i] ) );
	}
#else
	int appended = 0;
	int maxEnt = ClientEntityList().GetHighestEntityIndex();
	for ( int i = 0; i <= maxEnt && appended < listMax; ++i )
	{
		C_BaseEntity *pEnt = ClientEntityList().GetBaseEntity( i );
		if ( !pEnt )
			continue;
		if ( iMask != 0 && ( pEnt->GetFlags() & iMask ) == 0 )
			continue;
		Vector mins, maxs;
		pEnt->GetRenderBoundsWorldspace( mins, maxs );
		if ( IsBoxIntersectingBox( mins, maxs, hullMin, hullMax ) )
		{
			g_pScriptVM->ArrayAppend( hArray, VScript_ToHScript( pEnt ) );
			++appended;
		}
	}
#endif
}

static void ScriptEntitiesAtPoint( HSCRIPT hArray, int listMax, const Vector &point, int iMask )
{
	ScriptEntitiesInBox( hArray, listMax, point, point, iMask );
}

static void ScriptEntitiesInSphere( HSCRIPT hArray, int listMax, const Vector &center, float radius, int iMask )
{
	if ( !g_pScriptVM || !hArray || listMax <= 0 )
		return;

#ifdef GAME_DLL
	CBaseEntity *list[1024];
	int clampedMax = clamp( listMax, 0, (int)ARRAYSIZE( list ) );
	int count = UTIL_EntitiesInSphere( list, clampedMax, center, radius, iMask );
	for ( int i = 0; i < count; i++ )
	{
		g_pScriptVM->ArrayAppend( hArray, VScript_ToHScript( list[i] ) );
	}
#else
	int appended = 0;
	float radSqr = radius * radius;
	int maxEnt = ClientEntityList().GetHighestEntityIndex();
	for ( int i = 0; i <= maxEnt && appended < listMax; ++i )
	{
		C_BaseEntity *pEnt = ClientEntityList().GetBaseEntity( i );
		if ( !pEnt )
			continue;
		if ( iMask != 0 && ( pEnt->GetFlags() & iMask ) == 0 )
			continue;
		if ( ( pEnt->GetAbsOrigin() - center ).LengthSqr() <= radSqr )
		{
			g_pScriptVM->ArrayAppend( hArray, VScript_ToHScript( pEnt ) );
			++appended;
		}
	}
#endif
}

//-----------------------------------------------------------------------------
// Particles & Ropes
//-----------------------------------------------------------------------------
static void ScriptDispatchParticleEffect( const char *pszParticleName, const Vector &vecOrigin, const Vector &vecAngles )
{
	if ( !pszParticleName || !pszParticleName[0] )
		return;
	QAngle ang( vecAngles.x, vecAngles.y, vecAngles.z );
	DispatchParticleEffect( pszParticleName, vecOrigin, ang );
}

static HSCRIPT ScriptCreateRope( HSCRIPT hStart, HSCRIPT hEnd, int iStartAttachment, int iEndAttachment, float ropeWidth, const char *pMaterialName, int numSegments, int ropeFlags )
{
	const char *pszMat = ( pMaterialName && pMaterialName[0] ) ? pMaterialName : "cable/cable.vmt";
#ifdef CLIENT_DLL
	C_RopeKeyframe *pRope = C_RopeKeyframe::Create( VScript_ToEnt( hStart ), VScript_ToEnt( hEnd ), iStartAttachment, iEndAttachment, ropeWidth, pszMat, numSegments, ropeFlags );
#else
	CRopeKeyframe *pRope = CRopeKeyframe::Create( VScript_ToEnt( hStart ), VScript_ToEnt( hEnd ), iStartAttachment, iEndAttachment, (int)ropeWidth, pszMat, numSegments );
	if ( pRope )
		pRope->m_RopeFlags |= ropeFlags;
#endif
	return VScript_ToHScript( pRope );
}

#ifdef GAME_DLL
static HSCRIPT ScriptCreateRopeWithSecondPointDetached( HSCRIPT hStart, int iStartAttachment, int ropeLength, float ropeWidth, const char *pMaterialName, int numSegments, bool initialHang, int ropeFlags )
{
	const char *pszMat = ( pMaterialName && pMaterialName[0] ) ? pMaterialName : "cable/cable.vmt";
	CRopeKeyframe *pRope = CRopeKeyframe::CreateWithSecondPointDetached( VScript_ToEnt( hStart ), iStartAttachment, ropeLength, (int)ropeWidth, pszMat, numSegments, initialHang );
	if ( pRope )
		pRope->m_RopeFlags |= ropeFlags;
	return VScript_ToHScript( pRope );
}
#endif

//-----------------------------------------------------------------------------
// Server entity creation / audio / HL2 helpers
//-----------------------------------------------------------------------------
#ifdef GAME_DLL
static void ScriptEmitSoundOn( const char *pszSound, HSCRIPT hEnt )
{
	CBaseEntity *pEnt = VScript_ToEnt( hEnt );
	if ( pEnt && pszSound && pszSound[0] )
		pEnt->EmitSound( pszSound );
}

static void ScriptEmitSoundOnClient( const char *pszSound, HSCRIPT hEnt, HSCRIPT hPlayer )
{
	CBaseEntity *pEnt = VScript_ToEnt( hEnt );
	CBasePlayer *pPlayer = ToBasePlayer( VScript_ToEnt( hPlayer ) );
	if ( !pEnt || !pPlayer || !pszSound || !pszSound[0] )
		return;

	CSingleUserRecipientFilter filter( pPlayer );
	EmitSound_t params;
	params.m_pSoundName = pszSound;
	params.m_flSoundTime = 0.0f;
	params.m_pflSoundDuration = NULL;
	params.m_bWarnOnDirectWaveReference = true;
	pEnt->EmitSound( filter, pEnt->entindex(), params );
}

static void ParseScriptTableKeyValues( CBaseEntity *pEntity, HSCRIPT hKV )
{
	if ( !g_pScriptVM || !pEntity || !hKV )
		return;

	int nIterator = -1;
	ScriptVariant_t varKey, varValue;
	while ( ( nIterator = g_pScriptVM->GetKeyValue( hKV, nIterator, &varKey, &varValue ) ) != -1 )
	{
		if ( varKey.m_type == FIELD_CSTRING && varKey.m_pszString )
		{
			switch ( varValue.m_type )
			{
			case FIELD_CSTRING:
				if ( varValue.m_pszString )
					pEntity->KeyValue( varKey.m_pszString, varValue.m_pszString );
				break;
			case FIELD_INTEGER:
				pEntity->KeyValue( varKey.m_pszString, CFmtStr( "%d", varValue.m_int ) );
				break;
			case FIELD_BOOLEAN:
				pEntity->KeyValue( varKey.m_pszString, varValue.m_bool ? "1" : "0" );
				break;
			case FIELD_FLOAT:
				pEntity->KeyValue( varKey.m_pszString, varValue.m_float );
				break;
			case FIELD_VECTOR:
				if ( varValue.m_pVector )
					pEntity->KeyValue( varKey.m_pszString, *varValue.m_pVector );
				break;
			case FIELD_HSCRIPT:
				if ( varValue.m_hScript )
				{
					CBaseEntity *pValEnt = VScript_ToEnt( varValue.m_hScript );
					if ( pValEnt )
						pEntity->KeyValue( varKey.m_pszString, STRING( pValEnt->GetEntityName() ) );
				}
				break;
			}
		}

		g_pScriptVM->ReleaseValue( varKey );
		g_pScriptVM->ReleaseValue( varValue );
	}
}

static void ScriptPrecacheEntityFromTable( const char *pszClassname, HSCRIPT hKV )
{
	if ( !pszClassname || !pszClassname[0] )
		return;
	CBaseEntity *pEntity = CreateEntityByName( pszClassname );
	if ( !pEntity )
		return;
	ParseScriptTableKeyValues( pEntity, hKV );
	pEntity->Precache();
	UTIL_RemoveImmediate( pEntity );
}

static HSCRIPT ScriptSpawnEntityFromTable( const char *pszClassname, HSCRIPT hKV )
{
	if ( !pszClassname || !pszClassname[0] )
		return NULL;
	CBaseEntity *pEntity = CreateEntityByName( pszClassname );
	if ( !pEntity )
		return NULL;

	gEntList.NotifyCreateEntity( pEntity );
	ParseScriptTableKeyValues( pEntity, hKV );
	DispatchSpawn( pEntity );
	pEntity->Activate();
	return VScript_ToHScript( pEntity );
}

static HSCRIPT ScriptSpawnEntityFromKeyValues( const char *pszClassname, HSCRIPT hKV )
{
	if ( !pszClassname || !pszClassname[0] || !scriptmanager || !g_pScriptVM || !hKV )
		return NULL;
	KeyValues *pRoot = scriptmanager->GetKeyValuesFromScriptKV( g_pScriptVM, hKV );
	if ( !pRoot )
		return NULL;

	CBaseEntity *pEntity = CreateEntityByName( pszClassname );
	if ( !pEntity )
		return NULL;

	gEntList.NotifyCreateEntity( pEntity );
	for ( KeyValues *pKV = pRoot->GetFirstSubKey(); pKV != NULL; pKV = pKV->GetNextKey() )
	{
		pEntity->KeyValue( pKV->GetName(), pKV->GetString() );
	}
	DispatchSpawn( pEntity );
	pEntity->Activate();
	return VScript_ToHScript( pEntity );
}

static void ScriptDispatchSpawn( HSCRIPT hEntity )
{
	CBaseEntity *pEntity = VScript_ToEnt( hEntity );
	if ( pEntity )
		DispatchSpawn( pEntity );
}

static void ScriptSaveEntityKVToTable( HSCRIPT hEnt, HSCRIPT hTable )
{
	CBaseEntity *pEnt = VScript_ToEnt( hEnt );
	if ( !pEnt || !hTable || !g_pScriptVM )
		return;

	for ( datamap_t *dmap = pEnt->GetDataDescMap(); dmap != NULL; dmap = dmap->baseMap )
	{
		for ( int i = 0; i < dmap->dataNumFields; ++i )
		{
			const typedescription_t &td = dmap->dataDesc[i];
			if ( !( td.flags & FTYPEDESC_KEY ) || !td.externalName )
				continue;

			byte *pField = reinterpret_cast<byte *>( pEnt ) + td.fieldOffset[TD_OFFSET_NORMAL];
			switch ( td.fieldType )
			{
			case FIELD_FLOAT:
			case FIELD_TIME:
				g_pScriptVM->SetValue( hTable, td.externalName, *(float *)pField );
				break;
			case FIELD_INTEGER:
			case FIELD_TICK:
				g_pScriptVM->SetValue( hTable, td.externalName, *(int *)pField );
				break;
			case FIELD_BOOLEAN:
				g_pScriptVM->SetValue( hTable, td.externalName, *(bool *)pField );
				break;
			case FIELD_STRING:
			case FIELD_MODELNAME:
			case FIELD_SOUNDNAME:
				g_pScriptVM->SetValue( hTable, td.externalName, STRING( *(string_t *)pField ) );
				break;
			case FIELD_VECTOR:
			case FIELD_POSITION_VECTOR:
				g_pScriptVM->SetValue( hTable, td.externalName, *(Vector *)pField );
				break;
			case FIELD_EHANDLE:
				g_pScriptVM->SetValue( hTable, td.externalName, VScript_ToHScript( ( (EHANDLE *)pField )->Get() ) );
				break;
			default:
				break;
			}
		}
	}
}

static void ScriptInsertAISound( int iType, const Vector &vecOrigin, int iVolume, float flDuration, HSCRIPT hOwner, int soundChannelIndex, HSCRIPT hSoundTarget )
{
	CSoundEnt::InsertSound( iType, vecOrigin, iVolume, flDuration, VScript_ToEnt( hOwner ), soundChannelIndex, VScript_ToEnt( hSoundTarget ) );
}

#ifdef HL2_DLL
extern CBaseEntity *CreatePlayerLoadSave( Vector vOrigin, float flDuration, float flHoldTime, float flLoadTime );

static HSCRIPT ScriptGameOver( const char *pszMessage, float flDelay, float flFadeTime, float flLoadTime, int r, int g, int b )
{
	CBasePlayer *pPlayer = ToBasePlayer( AI_GetSinglePlayer() );
	if ( !pPlayer )
		return NULL;

	if ( pszMessage && pszMessage[0] )
		UTIL_ShowMessage( pszMessage, pPlayer );
	pPlayer->NotifySinglePlayerGameEnding();

	CBaseEntity *pReload = CreatePlayerLoadSave( vec3_origin, flFadeTime, flLoadTime + 1.0f, flLoadTime );
	if ( pReload )
	{
		pReload->SetRenderColor( r, g, b, 255 );
		g_EventQueue.AddEvent( pReload, "Reload", flDelay, pReload, pReload );
	}
	return VScript_ToHScript( pReload );
}
#endif // HL2_DLL
#endif // GAME_DLL

//-----------------------------------------------------------------------------
// Matchers, String & Utility functions
//-----------------------------------------------------------------------------
static bool ScriptMatcherMatch( const char *pszQuery, const char *pszValue )
{
	if ( !pszQuery || !pszValue )
		return false;
	return Matcher_Match( pszQuery, pszValue );
}

static bool ScriptMatcherNamesMatch( const char *pszQuery, const char *pszValue )
{
	if ( !pszQuery || !pszValue )
		return false;
	return Matcher_NamesMatch( pszQuery, pszValue );
}

static bool ScriptAppearsToBeANumber( const char *pszValue )
{
	if ( !pszValue || !pszValue[0] )
		return false;
	return AppearsToBeANumber( pszValue );
}

static const char *ScriptUniqueString( const char *pszPrefix )
{
	static uint64 s_nUniqueCounter = 0;
	static char s_szUniqueBuf[128];
	++s_nUniqueCounter;
	Q_snprintf( s_szUniqueBuf, sizeof( s_szUniqueBuf ), "%s_%llu", pszPrefix ? pszPrefix : "", (unsigned long long)s_nUniqueCounter );
	return s_szUniqueBuf;
}

static const Vector &ScriptPredictedPosition( HSCRIPT hTarget, float flTimeDelta )
{
	static Vector s_vecPred;
	s_vecPred = vec3_origin;
	CBaseEntity *pTarget = VScript_ToEnt( hTarget );
	if ( !pTarget )
		return s_vecPred;

#ifdef GAME_DLL
	UTIL_PredictedPosition( pTarget, flTimeDelta, &s_vecPred );
#else
	s_vecPred = pTarget->GetAbsOrigin() + pTarget->GetAbsVelocity() * flTimeDelta;
#endif
	return s_vecPred;
}

static bool ScriptIsDedicatedServer()
{
#ifdef GAME_DLL
	return engine->IsDedicatedServer();
#else
	return false;
#endif
}

static float ScriptIntervalPerTick()
{
	return gpGlobals ? gpGlobals->interval_per_tick : 0.015f;
}

static int ScriptGetFrameCount()
{
	return gpGlobals ? gpGlobals->framecount : 0;
}

static bool ScriptIsWindows()
{
#ifdef _WIN32
	return true;
#else
	return false;
#endif
}

static bool ScriptIsLinux()
{
#ifdef LINUX
	return true;
#else
	return false;
#endif
}

static bool ScriptIsOSX()
{
#ifdef OSX
	return true;
#else
	return false;
#endif
}

static bool ScriptIsPosix()
{
#ifdef POSIX
	return true;
#else
	return false;
#endif
}

//-----------------------------------------------------------------------------
// Registration entry point
//-----------------------------------------------------------------------------
void RegisterMapbaseVScriptSharedFuncs()
{
	if ( !g_pScriptVM )
		return;

	g_pScriptVM->RegisterClass( GetScriptDescForClass( CScriptSurfaceData ) );
	g_pScriptVM->RegisterClass( GetScriptDescForClass( CScriptSurface ) );
	g_pScriptVM->RegisterClass( GetScriptDescForClass( CScriptGameTrace ) );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptTraceLineComplex, "TraceLineComplex", "Traces a line and returns a CGameTrace instance." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptTraceHullComplex, "TraceHullComplex", "Traces a hull and returns a CGameTrace instance." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptDecalTrace, "DecalTrace", "Applies a dynamic decal from a CGameTrace result." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptEntitiesInBox, "EntitiesInBox", "Appends entities inside an AABB to an array." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptEntitiesAtPoint, "EntitiesAtPoint", "Appends entities at a world point to an array." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptEntitiesInSphere, "EntitiesInSphere", "Appends entities within a sphere to an array." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptDispatchParticleEffect, "DispatchParticleEffect", "Dispatches a one-off particle effect at origin/angles." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptCreateRope, "CreateRope", "Creates a rope between two entities." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptMatcherMatch, "Matcher_Match", "Matches a string using Mapbase wildcards, regex, and numeric comparisons." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptMatcherNamesMatch, "Matcher_NamesMatch", "Matches a string using Mapbase wildcard matching." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptAppearsToBeANumber, "AppearsToBeANumber", "Returns true if string parses as a number." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptUniqueString, "UniqueString", "Generates a unique string with an optional prefix." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptPredictedPosition, "PredictedPosition", "Predicts an entity's future position after flTimeDelta seconds." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIsDedicatedServer, "IsDedicatedServer", "Returns true if running on a dedicated server." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIntervalPerTick, "IntervalPerTick", "Returns simulation tick interval in seconds." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptGetFrameCount, "GetFrameCount", "Returns current frame counter." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIsWindows, "IsWindows", "Returns true on Windows." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIsLinux, "IsLinux", "Returns true on Linux." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIsOSX, "IsOSX", "Returns true on macOS." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptIsPosix, "IsPosix", "Returns true on POSIX platforms." );

#ifdef GAME_DLL
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptCreateRopeWithSecondPointDetached, "CreateRopeWithSecondPointDetached", "Creates a hanging rope attached at one end." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptEmitSoundOn, "EmitSoundOn", "Emits a sound on an entity." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptEmitSoundOnClient, "EmitSoundOnClient", "Emits a sound on an entity heard only by a specific player." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptPrecacheEntityFromTable, "PrecacheEntityFromTable", "Precaches an entity configured from a key-value table." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptSpawnEntityFromTable, "SpawnEntityFromTable", "Spawns an entity from a Squirrel key-value table." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptSpawnEntityFromKeyValues, "SpawnEntityFromKeyValues", "Spawns an entity from a CScriptKeyValues object." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptDispatchSpawn, "DispatchSpawn", "Calls DispatchSpawn on an entity." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptSaveEntityKVToTable, "SaveEntityKVToTable", "Copies an entity's datadesc keyfields into a Squirrel table." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptInsertAISound, "InsertAISound", "Inserts an AI sound into the SoundEnt." );
#ifdef HL2_DLL
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptGameOver, "GameOver", "Ends the HL2 game with a message, fade, and reload." );
#endif
#endif
}
