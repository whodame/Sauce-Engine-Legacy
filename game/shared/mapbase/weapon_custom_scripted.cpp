//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: VScript-driven custom weapon class (native 64-bit).
//
//==================================================================================//

#include "cbase.h"
#include "activitylist.h"
#include "tier1/fmtstr.h"
#include "tier1/utlvector.h"
#include "mapbase/weapon_custom_scripted.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

BEGIN_DATADESC( CWeaponCustomScripted )
	DEFINE_AUTO_ARRAY( m_iszClientScripts, FIELD_CHARACTER ),
	DEFINE_AUTO_ARRAY( m_iszWeaponScriptName, FIELD_CHARACTER ),
END_DATADESC()

IMPLEMENT_NETWORKCLASS_ALIASED( WeaponCustomScripted, DT_WeaponCustomScripted )

BEGIN_NETWORK_TABLE( CWeaponCustomScripted, DT_WeaponCustomScripted )
#ifdef CLIENT_DLL
	RecvPropString( RECVINFO( m_iszClientScripts ) ),
	RecvPropString( RECVINFO( m_iszWeaponScriptName ) ),
#else
	SendPropString( SENDINFO( m_iszClientScripts ) ),
	SendPropString( SENDINFO( m_iszWeaponScriptName ) ),
#endif
END_NETWORK_TABLE()

BEGIN_PREDICTION_DATA( CWeaponCustomScripted )
END_PREDICTION_DATA()

LINK_ENTITY_TO_CLASS( weapon_custom_scripted1, CWeaponCustomScripted );

//-----------------------------------------------------------------------------
// Constructor / Destructor
//-----------------------------------------------------------------------------
CWeaponCustomScripted::CWeaponCustomScripted()
	: m_nHookVMGen( 0 )
	, m_bScriptsInitialized( false )
{
	memset( m_hCachedHooks, 0, sizeof( m_hCachedHooks ) );
	memset( m_bHookMissing, 0, sizeof( m_bHookMissing ) );
	m_iszClientScripts.GetForModify()[0] = '\0';
	m_iszWeaponScriptName.GetForModify()[0] = '\0';
}

CWeaponCustomScripted::~CWeaponCustomScripted()
{
	ResetCachedHooks();
}

void CWeaponCustomScripted::ResetCachedHooks()
{
	if ( g_pScriptVM && m_nHookVMGen == VScript_GetVMGeneration() )
	{
		for ( int i = 0; i < WPNHOOK_COUNT; ++i )
		{
			if ( m_hCachedHooks[i] )
			{
				g_pScriptVM->ReleaseFunction( m_hCachedHooks[i] );
			}
		}
	}
	memset( m_hCachedHooks, 0, sizeof( m_hCachedHooks ) );
	memset( m_bHookMissing, 0, sizeof( m_bHookMissing ) );
	m_nHookVMGen = VScript_GetVMGeneration();
}

bool CWeaponCustomScripted::RunWeaponHook( ScriptedWeaponHook_t hookId, const char *pszHookName, ScriptVariant_t *pRetVal, ScriptVariant_t *pArgs, int nArgs )
{
	if ( !g_pScriptVM || hookId < 0 || hookId >= WPNHOOK_COUNT )
		return false;

	unsigned int nGen = VScript_GetVMGeneration();
	if ( m_nHookVMGen != nGen )
	{
		memset( m_hCachedHooks, 0, sizeof( m_hCachedHooks ) );
		memset( m_bHookMissing, 0, sizeof( m_bHookMissing ) );
		m_nHookVMGen = nGen;
	}

	HSCRIPT hScope = VScript_GetEntityScope( this );
	if ( !hScope )
		return false;

	if ( !m_hCachedHooks[hookId] )
	{
		if ( m_bHookMissing[hookId] )
			return false;

		m_hCachedHooks[hookId] = g_pScriptVM->LookupFunction( pszHookName, hScope );
		if ( !m_hCachedHooks[hookId] )
		{
			m_bHookMissing[hookId] = true;
			return false;
		}
	}

	ScriptStatus_t status = g_pScriptVM->ExecuteFunction( m_hCachedHooks[hookId], pArgs, nArgs, pRetVal, hScope, true );
	return ( status == SCRIPT_DONE );
}

//-----------------------------------------------------------------------------
// Spawn / KeyValues
//-----------------------------------------------------------------------------
void CWeaponCustomScripted::Spawn( void )
{
	BaseClass::Spawn();

#ifndef CLIENT_DLL
	RunVScripts();
#endif
}

bool CWeaponCustomScripted::KeyValue( const char *szKeyName, const char *szValue )
{
	if ( FStrEq( szKeyName, "vscripts_client" ) )
	{
		Q_strncpy( m_iszClientScripts.GetForModify(), szValue, 256 );
		return true;
	}
	if ( FStrEq( szKeyName, "weapondatascript_name" ) )
	{
		Q_strncpy( m_iszWeaponScriptName.GetForModify(), szValue, 256 );
		return true;
	}

	return BaseClass::KeyValue( szKeyName, szValue );
}

bool CWeaponCustomScripted::GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen )
{
	if ( FStrEq( szKeyName, "vscripts_client" ) )
	{
		Q_snprintf( szValue, iMaxLen, "%s", m_iszClientScripts.Get() );
		return true;
	}
	if ( FStrEq( szKeyName, "weapondatascript_name" ) )
	{
		Q_snprintf( szValue, iMaxLen, "%s", m_iszWeaponScriptName.Get() );
		return true;
	}

	return BaseClass::GetKeyValue( szKeyName, szValue, iMaxLen );
}

//-----------------------------------------------------------------------------
// Hook override macros (memory-safe, releases ScriptVariant_t allocations)
//-----------------------------------------------------------------------------
#define SIMPLE_VOID_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		bool bCalled = RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ); \
		bool bSkipBase = bCalled && ( retVal.m_type == FIELD_BOOLEAN && retVal.m_bool == false ); \
		if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
		if ( bSkipBase ) return; \
	}

#define SIMPLE_BOOL_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ) ) \
		{ \
			bool bHasBool = ( retVal.m_type == FIELD_BOOLEAN ); \
			bool bResult = retVal.m_bool; \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( bHasBool ) return bResult; \
		} \
	}

#define SIMPLE_FLOAT_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ) ) \
		{ \
			bool bHasFloat = ( retVal.m_type == FIELD_FLOAT || retVal.m_type == FIELD_INTEGER ); \
			float flResult = ( retVal.m_type == FIELD_INTEGER ) ? (float)retVal.m_int : retVal.m_float; \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( bHasFloat ) return flResult; \
		} \
	}

#define SIMPLE_INT_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ) ) \
		{ \
			bool bHasInt = ( retVal.m_type == FIELD_INTEGER ); \
			int iResult = retVal.m_int; \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( bHasInt ) return iResult; \
		} \
	}

#define SIMPLE_VECTOR_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ) ) \
		{ \
			bool bHasVec = ( retVal.m_type == FIELD_VECTOR && retVal.m_pVector != NULL ); \
			Vector vecResult = bHasVec ? *retVal.m_pVector : vec3_origin; \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( bHasVec ) return vecResult; \
		} \
	}

#define SIMPLE_VECTOR_REF_OVERRIDE( name, pArgs, nArgs ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, pArgs, nArgs ) ) \
		{ \
			bool bHasVec = ( retVal.m_type == FIELD_VECTOR && retVal.m_pVector != NULL ); \
			static Vector s_vecResult; \
			if ( bHasVec ) s_vecResult = *retVal.m_pVector; \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( bHasVec ) return s_vecResult; \
		} \
	}

#define ACTIVITY_FUNC_OVERRIDE( name ) \
	{ \
		ScriptVariant_t retVal; \
		if ( RunWeaponHook( WPNHOOK_##name, #name, &retVal, NULL, 0 ) ) \
		{ \
			Activity act = ACT_INVALID; \
			if ( retVal.m_type == FIELD_INTEGER ) \
			{ \
				act = (Activity)retVal.m_int; \
			} \
			else if ( retVal.m_type == FIELD_CSTRING && retVal.m_pszString && retVal.m_pszString[0] ) \
			{ \
				act = (Activity)ActivityList_IndexForName( retVal.m_pszString ); \
			} \
			if ( g_pScriptVM ) g_pScriptVM->ReleaseValue( retVal ); \
			if ( act != ACT_INVALID ) return act; \
		} \
	}

//-----------------------------------------------------------------------------
// Weapon Selection / Lifecycle Hooks
//-----------------------------------------------------------------------------
bool CWeaponCustomScripted::HasAnyAmmo( void )
{
	SIMPLE_BOOL_OVERRIDE( HasAnyAmmo, NULL, 0 );
	return BaseClass::HasAnyAmmo();
}

bool CWeaponCustomScripted::HasPrimaryAmmo( void )
{
	SIMPLE_BOOL_OVERRIDE( HasPrimaryAmmo, NULL, 0 );
	return BaseClass::HasPrimaryAmmo();
}

bool CWeaponCustomScripted::HasSecondaryAmmo( void )
{
	SIMPLE_BOOL_OVERRIDE( HasSecondaryAmmo, NULL, 0 );
	return BaseClass::HasSecondaryAmmo();
}

bool CWeaponCustomScripted::CanHolster( void )
{
	SIMPLE_BOOL_OVERRIDE( CanHolster, NULL, 0 );
	return BaseClass::CanHolster();
}

bool CWeaponCustomScripted::CanDeploy( void )
{
	SIMPLE_BOOL_OVERRIDE( CanDeploy, NULL, 0 );
	return BaseClass::CanDeploy();
}

bool CWeaponCustomScripted::Deploy( void )
{
	SIMPLE_BOOL_OVERRIDE( Deploy, NULL, 0 );
	return BaseClass::Deploy();
}

bool CWeaponCustomScripted::Holster( CBaseCombatWeapon *pSwitchingTo )
{
	ScriptVariant_t args[1] = { ToHScript( pSwitchingTo ) };
	SIMPLE_BOOL_OVERRIDE( Holster, args, 1 );
	return BaseClass::Holster( pSwitchingTo );
}

//-----------------------------------------------------------------------------
// Frame / Idle Hooks
//-----------------------------------------------------------------------------
void CWeaponCustomScripted::ItemPreFrame( void )
{
	SIMPLE_VOID_OVERRIDE( ItemPreFrame, NULL, 0 );
	BaseClass::ItemPreFrame();
}

void CWeaponCustomScripted::ItemPostFrame( void )
{
	SIMPLE_VOID_OVERRIDE( ItemPostFrame, NULL, 0 );
	BaseClass::ItemPostFrame();
}

void CWeaponCustomScripted::ItemBusyFrame( void )
{
	SIMPLE_VOID_OVERRIDE( ItemBusyFrame, NULL, 0 );
	BaseClass::ItemBusyFrame();
}

void CWeaponCustomScripted::ItemHolsterFrame( void )
{
	SIMPLE_VOID_OVERRIDE( ItemHolsterFrame, NULL, 0 );
	BaseClass::ItemHolsterFrame();
}

void CWeaponCustomScripted::WeaponIdle( void )
{
	SIMPLE_VOID_OVERRIDE( WeaponIdle, NULL, 0 );
	BaseClass::WeaponIdle();
}

void CWeaponCustomScripted::HandleFireOnEmpty( void )
{
	SIMPLE_VOID_OVERRIDE( HandleFireOnEmpty, NULL, 0 );
	BaseClass::HandleFireOnEmpty();
}

//-----------------------------------------------------------------------------
// Reloading Hooks
//-----------------------------------------------------------------------------
void CWeaponCustomScripted::CheckReload( void )
{
	SIMPLE_VOID_OVERRIDE( CheckReload, NULL, 0 );
	BaseClass::CheckReload();
}

void CWeaponCustomScripted::FinishReload( void )
{
	SIMPLE_VOID_OVERRIDE( FinishReload, NULL, 0 );
	BaseClass::FinishReload();
}

void CWeaponCustomScripted::AbortReload( void )
{
	SIMPLE_VOID_OVERRIDE( AbortReload, NULL, 0 );
	BaseClass::AbortReload();
}

bool CWeaponCustomScripted::Reload( void )
{
	SIMPLE_BOOL_OVERRIDE( Reload, NULL, 0 );
	return BaseClass::Reload();
}

void CWeaponCustomScripted::Reload_NPC( bool bPlaySound )
{
	ScriptVariant_t args[1] = { bPlaySound };
	SIMPLE_VOID_OVERRIDE( Reload_NPC, args, 1 );
	Reload();
}

//-----------------------------------------------------------------------------
// Attack / Animation Hooks
//-----------------------------------------------------------------------------
void CWeaponCustomScripted::PrimaryAttack( void )
{
	SIMPLE_VOID_OVERRIDE( PrimaryAttack, NULL, 0 );
	BaseClass::PrimaryAttack();
}

void CWeaponCustomScripted::SecondaryAttack( void )
{
	SIMPLE_VOID_OVERRIDE( SecondaryAttack, NULL, 0 );
	BaseClass::SecondaryAttack();
}

Activity CWeaponCustomScripted::GetPrimaryAttackActivity( void )
{
	ACTIVITY_FUNC_OVERRIDE( GetPrimaryAttackActivity );
	return BaseClass::GetPrimaryAttackActivity();
}

Activity CWeaponCustomScripted::GetSecondaryAttackActivity( void )
{
	ACTIVITY_FUNC_OVERRIDE( GetSecondaryAttackActivity );
	return BaseClass::GetSecondaryAttackActivity();
}

Activity CWeaponCustomScripted::GetDrawActivity( void )
{
	ACTIVITY_FUNC_OVERRIDE( GetDrawActivity );
	return BaseClass::GetDrawActivity();
}

float CWeaponCustomScripted::GetDefaultAnimSpeed( void )
{
	SIMPLE_FLOAT_OVERRIDE( GetDefaultAnimSpeed, NULL, 0 );
	return BaseClass::GetDefaultAnimSpeed();
}

//-----------------------------------------------------------------------------
// Ballistics / AI Parameters Hooks
//-----------------------------------------------------------------------------
const Vector &CWeaponCustomScripted::GetBulletSpread( void )
{
	SIMPLE_VECTOR_REF_OVERRIDE( GetBulletSpread, NULL, 0 );
	return CBaseCombatWeapon::GetBulletSpread();
}

Vector CWeaponCustomScripted::GetBulletSpread( WeaponProficiency_t proficiency )
{
	ScriptVariant_t args[1] = { (int)proficiency };
	SIMPLE_VECTOR_OVERRIDE( GetBulletSpreadForProficiency, args, 1 );
	return BaseClass::GetBulletSpread( proficiency );
}

float CWeaponCustomScripted::GetFireRate( void )
{
	SIMPLE_FLOAT_OVERRIDE( GetFireRate, NULL, 0 );
	return BaseClass::GetFireRate();
}

int CWeaponCustomScripted::GetMinBurst( void )
{
	SIMPLE_INT_OVERRIDE( GetMinBurst, NULL, 0 );
	return BaseClass::GetMinBurst();
}

int CWeaponCustomScripted::GetMaxBurst( void )
{
	SIMPLE_INT_OVERRIDE( GetMaxBurst, NULL, 0 );
	return BaseClass::GetMaxBurst();
}

float CWeaponCustomScripted::GetMinRestTime( void )
{
	SIMPLE_FLOAT_OVERRIDE( GetMinRestTime, NULL, 0 );
	return BaseClass::GetMinRestTime();
}

float CWeaponCustomScripted::GetMaxRestTime( void )
{
	SIMPLE_FLOAT_OVERRIDE( GetMaxRestTime, NULL, 0 );
	return BaseClass::GetMaxRestTime();
}

void CWeaponCustomScripted::AddViewKick( void )
{
	SIMPLE_VOID_OVERRIDE( AddViewKick, NULL, 0 );
	BaseClass::AddViewKick();
}

#ifndef CLIENT_DLL
bool CWeaponCustomScripted::WeaponLOSCondition( const Vector &ownerPos, const Vector &targetPos, bool bSetConditions )
{
	ScriptVariant_t args[3] = { ownerPos, targetPos, bSetConditions };
	SIMPLE_BOOL_OVERRIDE( WeaponLOSCondition, args, 3 );
	return BaseClass::WeaponLOSCondition( ownerPos, targetPos, bSetConditions );
}

int CWeaponCustomScripted::WeaponRangeAttack1Condition( float flDot, float flDist )
{
	ScriptVariant_t args[2] = { flDot, flDist };
	SIMPLE_INT_OVERRIDE( WeaponRangeAttack1Condition, args, 2 );
	return BaseClass::WeaponRangeAttack1Condition( flDot, flDist );
}

int CWeaponCustomScripted::WeaponRangeAttack2Condition( float flDot, float flDist )
{
	ScriptVariant_t args[2] = { flDot, flDist };
	SIMPLE_INT_OVERRIDE( WeaponRangeAttack2Condition, args, 2 );
	return BaseClass::WeaponRangeAttack2Condition( flDot, flDist );
}

int CWeaponCustomScripted::WeaponMeleeAttack1Condition( float flDot, float flDist )
{
	ScriptVariant_t args[2] = { flDot, flDist };
	SIMPLE_INT_OVERRIDE( WeaponMeleeAttack1Condition, args, 2 );
	return BaseClass::WeaponMeleeAttack1Condition( flDot, flDist );
}

int CWeaponCustomScripted::WeaponMeleeAttack2Condition( float flDot, float flDist )
{
	ScriptVariant_t args[2] = { flDot, flDist };
	SIMPLE_INT_OVERRIDE( WeaponMeleeAttack2Condition, args, 2 );
	return BaseClass::WeaponMeleeAttack2Condition( flDot, flDist );
}

struct VScriptWeaponCustomData_s
{
	char cScripts[256];

	VScriptWeaponCustomData_s()
	{
		cScripts[0] = '\0';
	}

	bool Parse( KeyValues *pKVWeapon )
	{
		if ( !pKVWeapon )
			return false;
		Q_strncpy( cScripts, pKVWeapon->GetString( "vscript_file", "" ), sizeof( cScripts ) );
		return true;
	}
};

DEFINE_CUSTOM_WEAPON_FACTORY( vscript, CWeaponCustomScripted, VScriptWeaponCustomData_s );

void CWeaponCustomScripted::InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript )
{
	if ( pszWeaponScript && pszWeaponScript[0] )
	{
		if ( Q_strnicmp( pszWeaponScript, "scripts/", 8 ) == 0 || Q_strnicmp( pszWeaponScript, "scripts\\", 8 ) == 0 )
		{
			Q_StripExtension( pszWeaponScript + 8, m_iszWeaponScriptName.GetForModify(), 256 );
			V_FixSlashes( m_iszWeaponScriptName.GetForModify(), '/' );
		}
		else
		{
			Q_FileBase( pszWeaponScript, m_iszWeaponScriptName.GetForModify(), 256 );
		}
	}

	if ( pData )
	{
		Q_strncpy( m_iszClientScripts.GetForModify(), static_cast< const VScriptWeaponCustomData_s * >( pData )->cScripts, 256 );
	}
}
#else
void CWeaponCustomScripted::OnDataChanged( DataUpdateType_t type )
{
	if ( type == DATA_UPDATE_CREATED ||
		( m_iszWeaponScriptName[0] && GetWeaponFileInfoHandle() == GetInvalidWeaponInfoHandle() ) )
	{
		Precache();
	}

	BaseClass::OnDataChanged( type );

	if ( !m_bScriptsInitialized && m_iszClientScripts[0] != '\0' )
	{
		RunVScripts();
	}
}
#endif

//-----------------------------------------------------------------------------
// Script Loading
//-----------------------------------------------------------------------------
void CWeaponCustomScripted::RunVScripts()
{
	if ( m_iszClientScripts[0] == '\0' )
		return;

	VScript_EnsureVMStarted();
	if ( !g_pScriptVM )
		return;

	HSCRIPT hScope = VScript_GetOrCreateEntityScope( this );
	if ( !hScope )
		return;

	m_bScriptsInitialized = true;
	ResetCachedHooks();

	CUtlStringList scripts;
	V_SplitString( m_iszClientScripts.Get(), " ", scripts );
	FOR_EACH_VEC( scripts, i )
	{
		if ( scripts[i] && scripts[i][0] )
		{
			VScriptRunScript( scripts[i], hScope, true );
		}
	}
	scripts.PurgeAndDeleteElements();

	VScript_CallFunctionInScope( this, "OnPostSpawn" );
}
