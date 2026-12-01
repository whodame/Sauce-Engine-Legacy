//========= Mapbase / Sauce Engine Native x64 VScript Runtime ==================//
//
// Purpose: Hosts the native 64-bit Squirrel 3.1 (_SQ64) VScript VM inside
//          server.dll and client.dll, providing:
//          - Full CBaseEntity proxy API (EHANDLE-backed, dangling-pointer-safe)
//          - Entities singleton (FindByName/Classname/Target/Model/InSphere/Nearest/Within/CreateByClassname)
//          - Convars & Globals singletons
//          - TraceLine & TraceLineEx (table-based trace)
//          - DebugDrawLine / DebugDrawBox / DebugDrawText
//          - EntFire, IncludeScript, DoIncludeScript, RandomInt/Float, SendToConsole
//          - HL2 helpers (MegaPhyscannonActive, GetPlayerHeldEntity, Pickup_ForcePlayerToDropThisObject, ScreenFade)
//          - Mapbase shared & weapon constants and enums (IN, RenderMode, Hitgroup, MapLoad, WeaponSound, DMG_*, FL_*, etc.)
//          - logic_script entity & script / script_execute / script_debug / script_dump_all commands
//
//=============================================================================//

#include "cbase.h"
#include "vscript_runtime.h"
#include "igamesystem.h"
#include "filesystem.h"
#include "tier1/utlbuffer.h"
#include "tier1/utlmap.h"
#include "tier1/fmtstr.h"
#include "vstdlib/random.h"
#include "tier1/mapbase_matchers_base.h"

#ifdef GAME_DLL
#include "eventqueue.h"
#include "entitylist.h"
#include "globalstate.h"
#include "ndebugoverlay.h"
#ifdef HL2_DLL
#include "hl2_gamerules.h"
#include "weapon_physcannon.h"
#include "player_pickup.h"
#endif
#else
#include "icliententitylist.h"
#include "cliententitylist.h"
#include "engine/ivdebugoverlay.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// Pull CScriptManager EXPOSE_SINGLE_INTERFACE from static vscript.lib
extern int vscript_token;
static int s_vscript_token_ref = vscript_token;

extern void RegisterSharedScriptConstants();

IScriptManager *scriptmanager = NULL;
IScriptVM *g_pScriptVM = NULL;
IScriptVM *g_pAngelScriptVM = NULL;
static IScriptVM *s_pSquirrelVM = NULL;
static unsigned int g_nVScriptVMGeneration = 0;

struct CScopedActiveVM
{
	IScriptVM *m_pPrev;
	explicit CScopedActiveVM( IScriptVM *pVM ) : m_pPrev( g_pScriptVM )
	{
		if ( pVM )
			g_pScriptVM = pVM;
	}
	~CScopedActiveVM()
	{
		g_pScriptVM = m_pPrev;
	}
};

static bool IsAngelScriptFilename( const char *pszName )
{
	if ( !pszName || !pszName[0] )
		return false;
	const char *pExt = V_GetFileExtension( pszName );
	return ( pExt && !V_stricmp( pExt, "as" ) );
}

#ifdef GAME_DLL
ConVar sv_script_think_interval( "sv_script_think_interval", "0.1", FCVAR_NONE, "Default interval in seconds for VScript entity think functions." );
#endif

unsigned int VScript_GetVMGeneration()
{
	return g_nVScriptVMGeneration;
}

//-----------------------------------------------------------------------------
// Forward declarations for entity script bridge
//-----------------------------------------------------------------------------
class CScriptEntity;

//-----------------------------------------------------------------------------
// EHANDLE-backed CBaseEntity proxy for VScript (100% dangling-pointer safe)
//-----------------------------------------------------------------------------
class CScriptEntity
{
public:
	explicit CScriptEntity( CBaseEntity *pEnt ) : m_hEntity( pEnt ), m_hScript( NULL ), m_hAngelScript( NULL ) {}

	CBaseEntity *Get() const { return m_hEntity.Get(); }

	bool IsValid() const { return m_hEntity.Get() != NULL; }

	int EntIndex() const
	{
		CBaseEntity *p = Get();
		return p ? p->entindex() : -1;
	}

	const char *GetClassname() const
	{
		CBaseEntity *p = Get();
		return p ? p->GetClassname() : "";
	}

	const char *GetName() const
	{
#ifdef GAME_DLL
		CBaseEntity *p = Get();
		return p ? STRING( p->GetEntityName() ) : "";
#else
		return "";
#endif
	}

	const char *GetModelName() const
	{
		CBaseEntity *p = Get();
		if ( !p )
			return "";
#ifdef GAME_DLL
		return STRING( p->GetModelName() );
#else
		const model_t *mdl = p->GetModel();
		return mdl ? modelinfo->GetModelName( mdl ) : "";
#endif
	}

	bool IsPlayer() const { CBaseEntity *p = Get(); return p ? p->IsPlayer() : false; }
	bool IsNPC() const { CBaseEntity *p = Get(); return p ? p->IsNPC() : false; }
	bool IsAlive() const { CBaseEntity *p = Get(); return p ? p->IsAlive() : false; }

	const Vector &GetOrigin() const
	{
		CBaseEntity *p = Get();
		return p ? p->GetAbsOrigin() : vec3_origin;
	}

	void SetOrigin( const Vector &v )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetAbsOrigin( v );
	}

	const QAngle &GetAngles() const
	{
		CBaseEntity *p = Get();
		return p ? p->GetAbsAngles() : vec3_angle;
	}

	void SetAngles( float pitch, float yaw, float roll )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetAbsAngles( QAngle( pitch, yaw, roll ) );
	}

	void SetAbsAngles( const QAngle &ang )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetAbsAngles( ang );
	}

	Vector GetForwardVector() const
	{
		CBaseEntity *p = Get();
		Vector fwd = vec3_origin;
		if ( p )
			p->GetVectors( &fwd, NULL, NULL );
		return fwd;
	}

	Vector GetRightVector() const
	{
		CBaseEntity *p = Get();
		Vector right = vec3_origin;
		if ( p )
			p->GetVectors( NULL, &right, NULL );
		return right;
	}

	Vector GetUpVector() const
	{
		CBaseEntity *p = Get();
		Vector up = vec3_origin;
		if ( p )
			p->GetVectors( NULL, NULL, &up );
		return up;
	}

	Vector EyePosition() const
	{
		CBaseEntity *p = Get();
		return p ? p->EyePosition() : vec3_origin;
	}

	QAngle EyeAngles() const
	{
		CBaseEntity *p = Get();
		return p ? p->EyeAngles() : vec3_angle;
	}

	Vector GetVelocity() const
	{
		CBaseEntity *p = Get();
		return p ? p->GetAbsVelocity() : vec3_origin;
	}

	void SetVelocity( const Vector &vel )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetAbsVelocity( vel );
	}

	Vector GetBoundingMins() const
	{
		CBaseEntity *p = Get();
		return ( p && p->CollisionProp() ) ? p->CollisionProp()->OBBMins() : vec3_origin;
	}

	Vector GetBoundingMaxs() const
	{
		CBaseEntity *p = Get();
		return ( p && p->CollisionProp() ) ? p->CollisionProp()->OBBMaxs() : vec3_origin;
	}

	Vector GetCenter() const
	{
		CBaseEntity *p = Get();
		return p ? p->WorldSpaceCenter() : vec3_origin;
	}

	int GetHealth() const { CBaseEntity *p = Get(); return p ? p->GetHealth() : 0; }
	int GetMaxHealth() const { CBaseEntity *p = Get(); return p ? p->GetMaxHealth() : 0; }
	int GetTeam() const { CBaseEntity *p = Get(); return p ? p->GetTeamNumber() : 0; }
	int GetFlags() const { CBaseEntity *p = Get(); return p ? p->GetFlags() : 0; }
	int GetSolid() const { CBaseEntity *p = Get(); return p ? (int)p->GetSolid() : 0; }
	int GetMoveType() const { CBaseEntity *p = Get(); return p ? (int)p->GetMoveType() : 0; }
	int GetRenderMode() const { CBaseEntity *p = Get(); return p ? (int)p->GetRenderMode() : 0; }

	void SetRenderMode( int mode )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetRenderMode( (RenderMode_t)mode );
	}

	HSCRIPT GetMoveParent() const { CBaseEntity *p = Get(); return p ? VScript_ToHScript( p->GetMoveParent() ) : NULL; }
	HSCRIPT FirstMoveChild() const { CBaseEntity *p = Get(); return p ? VScript_ToHScript( p->FirstMoveChild() ) : NULL; }
	HSCRIPT NextMovePeer() const { CBaseEntity *p = Get(); return p ? VScript_ToHScript( p->NextMovePeer() ) : NULL; }
	HSCRIPT GetOwner() const { CBaseEntity *p = Get(); return p ? VScript_ToHScript( p->GetOwnerEntity() ) : NULL; }

	void EmitSound( const char *pszSound )
	{
		CBaseEntity *p = Get();
		if ( p && pszSound && pszSound[0] )
			p->EmitSound( pszSound );
	}

	void StopSound( const char *pszSound )
	{
		CBaseEntity *p = Get();
		if ( p && pszSound && pszSound[0] )
			p->StopSound( pszSound );
	}

#ifdef GAME_DLL
	void SetName( const char *pszName )
	{
		CBaseEntity *p = Get();
		if ( p && pszName )
			p->SetName( AllocPooledString( pszName ) );
	}

	void SetHealth( int hp ) { CBaseEntity *p = Get(); if ( p ) p->SetHealth( hp ); }
	void SetMaxHealth( int hp ) { CBaseEntity *p = Get(); if ( p ) p->SetMaxHealth( hp ); }

	void SetRenderColor( int r, int g, int b, int a )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetRenderColor( r, g, b, a );
	}

	void SetModel( const char *pszModel )
	{
		CBaseEntity *p = Get();
		if ( p && pszModel && pszModel[0] )
			p->SetModel( pszModel );
	}

	void SetParent( HSCRIPT hParent, const char *pszAttachment )
	{
		CBaseEntity *p = Get();
		if ( !p )
			return;
		CBaseEntity *pParent = VScript_ToEnt( hParent );
		p->SetParent( pParent );
		if ( pParent && pszAttachment && pszAttachment[0] )
		{
			CBaseAnimating *pAnim = pParent->GetBaseAnimating();
			if ( pAnim )
			{
				int iAttach = pAnim->LookupAttachment( pszAttachment );
				if ( iAttach > 0 )
					p->SetParent( pParent, iAttach );
			}
		}
	}

	void SetOwner( HSCRIPT hOwner )
	{
		CBaseEntity *p = Get();
		if ( p )
			p->SetOwnerEntity( VScript_ToEnt( hOwner ) );
	}

	bool SetKeyValue( const char *pszKey, const char *pszValue )
	{
		CBaseEntity *p = Get();
		return ( p && pszKey && pszValue ) ? p->KeyValue( pszKey, pszValue ) : false;
	}

	const char *GetKeyValue( const char *pszKey )
	{
		static char s_szKV[256];
		s_szKV[0] = '\0';
		CBaseEntity *p = Get();
		if ( p && pszKey )
			p->GetKeyValue( pszKey, s_szKV, sizeof( s_szKV ) );
		return s_szKV;
	}

	void TakeDamage( float flDamage, int iDamageType, HSCRIPT hAttacker )
	{
		CBaseEntity *p = Get();
		if ( !p )
			return;
		CBaseEntity *pAttacker = VScript_ToEnt( hAttacker );
		CTakeDamageInfo info( pAttacker ? pAttacker : p, pAttacker ? pAttacker : p, flDamage, iDamageType );
		p->TakeDamage( info );
	}

	void AcceptInput( const char *pszInput, const char *pszValue, HSCRIPT hActivator, HSCRIPT hCaller )
	{
		CBaseEntity *p = Get();
		if ( !p || !pszInput || !pszInput[0] )
			return;
		variant_t val;
		if ( pszValue && pszValue[0] )
			val.SetString( AllocPooledString( pszValue ) );
		p->AcceptInput( pszInput, VScript_ToEnt( hActivator ), VScript_ToEnt( hCaller ), val, 0 );
	}

	void Destroy()
	{
		CBaseEntity *p = Get();
		if ( p )
			UTIL_Remove( p );
	}
#endif

	bool ValidateScriptScope()
	{
		CBaseEntity *p = Get();
		return p ? ( VScript_GetOrCreateEntityScope( p ) != NULL ) : false;
	}

	HSCRIPT GetScriptScope()
	{
		CBaseEntity *p = Get();
		return p ? VScript_GetEntityScope( p ) : NULL;
	}

	HSCRIPT GetOrCreatePrivateScriptScope()
	{
		CBaseEntity *p = Get();
		return p ? VScript_GetOrCreateEntityScope( p ) : NULL;
	}

	const char *GetScriptId()
	{
		CBaseEntity *p = Get();
		return p ? VScript_GetEntityScriptId( p ) : "";
	}

	bool RunScriptFile( const char *pszScriptFile )
	{
		CBaseEntity *p = Get();
		return ( p && pszScriptFile ) ? VScript_RunScriptFileInScope( p, pszScriptFile ) : false;
	}

	bool RunScriptCode( const char *pszCode )
	{
		CBaseEntity *p = Get();
		return ( p && pszCode ) ? VScript_RunScriptCodeInScope( p, pszCode ) : false;
	}

	bool CallScriptFunction( const char *pszFuncName )
	{
		CBaseEntity *p = Get();
		return ( p && pszFuncName ) ? VScript_CallFunctionInScope( p, pszFuncName ) : false;
	}

	EHANDLE m_hEntity;
	HSCRIPT m_hScript;
	HSCRIPT m_hAngelScript;
};

class CScriptEntityInstanceHelper : public IScriptInstanceHelper
{
public:
	virtual bool ToString( void *p, char *pBuf, int bufSize )
	{
		CScriptEntity *pProxy = (CScriptEntity *)p;
		CBaseEntity *pEnt = pProxy ? pProxy->Get() : NULL;
		if ( !pEnt )
		{
			V_snprintf( pBuf, bufSize, "([invalid] CBaseEntity)" );
			return true;
		}
#ifdef GAME_DLL
		const char *pszName = STRING( pEnt->GetEntityName() );
		if ( pszName && pszName[0] )
			V_snprintf( pBuf, bufSize, "([%d] %s: %s)", pEnt->entindex(), pEnt->GetClassname(), pszName );
		else
			V_snprintf( pBuf, bufSize, "([%d] %s)", pEnt->entindex(), pEnt->GetClassname() );
#else
		V_snprintf( pBuf, bufSize, "([%d] %s)", pEnt->entindex(), pEnt->GetClassname() );
#endif
		return true;
	}
};

static CScriptEntityInstanceHelper g_ScriptEntityInstanceHelper;

BEGIN_SCRIPTDESC_ROOT_NAMED_WITH_HELPER( CScriptEntity, "CBaseEntity", "Root entity wrapper in VScript.", &g_ScriptEntityInstanceHelper )
	DEFINE_SCRIPTFUNC( IsValid, "Returns true if this entity handle is still valid." )
	DEFINE_SCRIPTFUNC_NAMED( EntIndex, "entindex", "Returns the entity index." )
	DEFINE_SCRIPTFUNC( GetClassname, "Returns the entity's classname." )
	DEFINE_SCRIPTFUNC( GetName, "Returns the entity's targetname." )
	DEFINE_SCRIPTFUNC( GetModelName, "Returns the entity's model name." )
	DEFINE_SCRIPTFUNC( IsPlayer, "Returns true if the entity is a player." )
	DEFINE_SCRIPTFUNC( IsNPC, "Returns true if the entity is an NPC." )
	DEFINE_SCRIPTFUNC( IsAlive, "Returns true if the entity is alive." )
	DEFINE_SCRIPTFUNC( GetOrigin, "Returns the entity's world origin." )
	DEFINE_SCRIPTFUNC_NAMED( GetOrigin, "GetAbsOrigin", "Returns the entity's world origin." )
	DEFINE_SCRIPTFUNC( SetOrigin, "Sets the entity's world origin." )
	DEFINE_SCRIPTFUNC_NAMED( SetOrigin, "SetAbsOrigin", "Sets the entity's world origin." )
	DEFINE_SCRIPTFUNC( GetAngles, "Returns the entity's world angles." )
	DEFINE_SCRIPTFUNC_NAMED( GetAngles, "GetAbsAngles", "Returns the entity's world angles." )
	DEFINE_SCRIPTFUNC( SetAngles, "Sets the entity's world angles (pitch, yaw, roll)." )
	DEFINE_SCRIPTFUNC( SetAbsAngles, "Sets the entity's world QAngle." )
	DEFINE_SCRIPTFUNC( GetForwardVector, "Returns the forward unit vector." )
	DEFINE_SCRIPTFUNC( GetRightVector, "Returns the right unit vector." )
	DEFINE_SCRIPTFUNC( GetUpVector, "Returns the up unit vector." )
	DEFINE_SCRIPTFUNC( EyePosition, "Returns the entity's eye position." )
	DEFINE_SCRIPTFUNC( EyeAngles, "Returns the entity's eye angles." )
	DEFINE_SCRIPTFUNC( GetVelocity, "Returns the entity's velocity." )
	DEFINE_SCRIPTFUNC( SetVelocity, "Sets the entity's velocity." )
	DEFINE_SCRIPTFUNC( GetBoundingMins, "Returns local OBB mins." )
	DEFINE_SCRIPTFUNC( GetBoundingMaxs, "Returns local OBB maxs." )
	DEFINE_SCRIPTFUNC( GetCenter, "Returns world-space center." )
	DEFINE_SCRIPTFUNC( GetHealth, "Returns current health." )
	DEFINE_SCRIPTFUNC( GetMaxHealth, "Returns maximum health." )
	DEFINE_SCRIPTFUNC( GetTeam, "Returns team number." )
	DEFINE_SCRIPTFUNC( GetFlags, "Returns entity flags (FL_*)." )
	DEFINE_SCRIPTFUNC( GetSolid, "Returns solid type (SOLID_*)." )
	DEFINE_SCRIPTFUNC( GetMoveType, "Returns move type (MOVETYPE_*)." )
	DEFINE_SCRIPTFUNC( GetRenderMode, "Returns render mode." )
	DEFINE_SCRIPTFUNC( SetRenderMode, "Sets render mode." )
	DEFINE_SCRIPTFUNC( GetMoveParent, "Returns parent entity." )
	DEFINE_SCRIPTFUNC( FirstMoveChild, "Returns first child entity." )
	DEFINE_SCRIPTFUNC( NextMovePeer, "Returns next sibling entity." )
	DEFINE_SCRIPTFUNC( GetOwner, "Returns owner entity." )
	DEFINE_SCRIPTFUNC( EmitSound, "Emits a sound from this entity." )
	DEFINE_SCRIPTFUNC( StopSound, "Stops a sound on this entity." )
#ifdef GAME_DLL
	DEFINE_SCRIPTFUNC( SetName, "Sets the entity's targetname." )
	DEFINE_SCRIPTFUNC( SetHealth, "Sets current health." )
	DEFINE_SCRIPTFUNC( SetMaxHealth, "Sets maximum health." )
	DEFINE_SCRIPTFUNC( SetRenderColor, "Sets RGBA render color." )
	DEFINE_SCRIPTFUNC( SetModel, "Sets the entity's model." )
	DEFINE_SCRIPTFUNC( SetParent, "Parents this entity to another entity (with optional attachment)." )
	DEFINE_SCRIPTFUNC( SetOwner, "Sets owner entity." )
	DEFINE_SCRIPTFUNC( SetKeyValue, "Sets a Hammer keyvalue string." )
	DEFINE_SCRIPTFUNC( GetKeyValue, "Gets a Hammer keyvalue string." )
	DEFINE_SCRIPTFUNC( TakeDamage, "Inflicts damage (amount, dmgType, attacker)." )
	DEFINE_SCRIPTFUNC( AcceptInput, "Fires an entity input directly." )
	DEFINE_SCRIPTFUNC( Destroy, "Removes this entity from the world." )
	DEFINE_SCRIPTFUNC_NAMED( Destroy, "Kill", "Removes this entity from the world." )
#endif
	DEFINE_SCRIPTFUNC( ValidateScriptScope, "Creates the entity's private VScript scope if needed." )
	DEFINE_SCRIPTFUNC( GetScriptScope, "Returns the entity's private VScript scope or null." )
	DEFINE_SCRIPTFUNC( GetOrCreatePrivateScriptScope, "Gets or creates the entity's private VScript scope." )
	DEFINE_SCRIPTFUNC( GetScriptId, "Returns the entity's unique VScript scope identifier." )
	DEFINE_SCRIPTFUNC( RunScriptFile, "Executes a VScript file inside this entity's private scope." )
	DEFINE_SCRIPTFUNC( RunScriptCode, "Executes VScript code inside this entity's private scope." )
	DEFINE_SCRIPTFUNC( CallScriptFunction, "Calls a named function inside this entity's private scope." )
END_SCRIPTDESC();

//-----------------------------------------------------------------------------
// Entity <-> HSCRIPT Side-Table (auto-cleans on entity deletion & level unload)
//-----------------------------------------------------------------------------
#ifdef GAME_DLL
class CScriptEntityTable : public IEntityListener
#else
class CScriptEntityTable : public IClientEntityListener
#endif
{
public:
	struct EntityScriptState_t
	{
		EntityScriptState_t() : m_hScope( NULL ), m_flNextThink( 0.0f ), m_bSpawnScriptsRun( false ) {}
		HSCRIPT m_hScope;
		CUtlString m_sScopeId;
		CUtlString m_sVScripts;
		CUtlString m_sThinkFunc;
		float m_flNextThink;
		bool m_bSpawnScriptsRun;
	};

	CScriptEntityTable()
		: m_Map( DefLessFunc( CBaseEntity * ) )
		, m_States( DefLessFunc( CBaseEntity * ) )
		, m_bListening( false )
		, m_nNextScopeSerial( 1 )
	{
	}

	void Start()
	{
		if ( !m_bListening )
		{
#ifdef GAME_DLL
			gEntList.AddListenerEntity( this );
#else
			ClientEntityList().AddListenerEntity( this );
#endif
			m_bListening = true;
		}
	}

	void Shutdown()
	{
		if ( m_bListening )
		{
#ifdef GAME_DLL
			gEntList.RemoveListenerEntity( this );
#else
			ClientEntityList().RemoveListenerEntity( this );
#endif
			m_bListening = false;
		}
		ClearAll();
	}

	void ClearAll()
	{
		FOR_EACH_MAP_FAST( m_States, i )
		{
			EntityScriptState_t *pState = m_States[i];
			if ( pState )
			{
				if ( pState->m_hScope && s_pSquirrelVM )
				{
					s_pSquirrelVM->ReleaseScope( pState->m_hScope );
					pState->m_hScope = NULL;
				}
				delete pState;
			}
		}
		m_States.RemoveAll();

		FOR_EACH_MAP_FAST( m_Map, i )
		{
			CScriptEntity *pProxy = m_Map[i];
			if ( pProxy )
			{
				if ( pProxy->m_hScript && s_pSquirrelVM )
				{
					s_pSquirrelVM->RemoveInstance( pProxy->m_hScript );
					pProxy->m_hScript = NULL;
				}
				if ( pProxy->m_hAngelScript && g_pAngelScriptVM )
				{
					g_pAngelScriptVM->RemoveInstance( pProxy->m_hAngelScript );
					pProxy->m_hAngelScript = NULL;
				}
				delete pProxy;
			}
		}
		m_Map.RemoveAll();
	}

	HSCRIPT GetOrCreate( CBaseEntity *pEnt )
	{
		if ( !pEnt || !g_pScriptVM )
			return NULL;

		CScriptEntity *pProxy = NULL;
		int idx = m_Map.Find( pEnt );
		if ( idx != m_Map.InvalidIndex() )
		{
			pProxy = m_Map[idx];
		}
		else
		{
			pProxy = new CScriptEntity( pEnt );
			m_Map.Insert( pEnt, pProxy );
		}

		if ( g_pScriptVM == g_pAngelScriptVM )
		{
			if ( !pProxy->m_hAngelScript )
				pProxy->m_hAngelScript = g_pAngelScriptVM->RegisterInstance( pProxy );
			return pProxy->m_hAngelScript;
		}

		if ( !pProxy->m_hScript )
			pProxy->m_hScript = g_pScriptVM->RegisterInstance( pProxy );
		return pProxy->m_hScript;
	}

	EntityScriptState_t *FindState( CBaseEntity *pEnt )
	{
		if ( !pEnt )
			return NULL;
		int idx = m_States.Find( pEnt );
		return ( idx != m_States.InvalidIndex() ) ? m_States[idx] : NULL;
	}

	EntityScriptState_t *GetOrCreateState( CBaseEntity *pEnt )
	{
		if ( !pEnt )
			return NULL;
		int idx = m_States.Find( pEnt );
		if ( idx != m_States.InvalidIndex() )
			return m_States[idx];

		EntityScriptState_t *pState = new EntityScriptState_t();
		m_States.Insert( pEnt, pState );
		return pState;
	}

	HSCRIPT GetOrCreateScope( CBaseEntity *pEnt )
	{
		if ( !pEnt )
			return NULL;
		VScript_EnsureVMStarted();
		if ( !g_pScriptVM )
			return NULL;

		EntityScriptState_t *pState = GetOrCreateState( pEnt );
		if ( pState->m_hScope )
			return pState->m_hScope;

		char szScopeId[128];
		const char *pszBase = pEnt->GetClassname();
#ifdef GAME_DLL
		const char *pszName = STRING( pEnt->GetEntityName() );
		if ( pszName && pszName[0] )
			pszBase = pszName;
#endif
		if ( !pszBase || !pszBase[0] )
			pszBase = "ent";

		V_snprintf( szScopeId, sizeof( szScopeId ), "_%u_%s", m_nNextScopeSerial++, pszBase );
		pState->m_sScopeId = szScopeId;
		pState->m_hScope = g_pScriptVM->CreateScope( szScopeId );
		if ( pState->m_hScope )
		{
			g_pScriptVM->SetValue( pState->m_hScope, "self", GetOrCreate( pEnt ) );
		}
		return pState->m_hScope;
	}

	void RunThinkFunctions()
	{
		if ( !g_pScriptVM )
			return;

		// Snapshot handles so scripts creating/deleting entities during Think don't invalidate iteration.
		CUtlVector< EHANDLE > thinkEnts;
		float flNow = gpGlobals->curtime;
		FOR_EACH_MAP_FAST( m_States, i )
		{
			CBaseEntity *pEnt = m_States.Key( i );
			EntityScriptState_t *pState = m_States[i];
			if ( pEnt && pState && !pState->m_sThinkFunc.IsEmpty() && flNow >= pState->m_flNextThink )
			{
				thinkEnts.AddToTail( EHANDLE( pEnt ) );
			}
		}

		FOR_EACH_VEC( thinkEnts, i )
		{
			CBaseEntity *pEnt = thinkEnts[i].Get();
			if ( !pEnt || !g_pScriptVM )
				continue;

			EntityScriptState_t *pState = FindState( pEnt );
			if ( !pState || pState->m_sThinkFunc.IsEmpty() )
				continue;

			HSCRIPT hScope = GetOrCreateScope( pEnt );
			if ( !hScope )
				continue;

			CUtlString sFunc = pState->m_sThinkFunc;
			HSCRIPT hFunc = g_pScriptVM->LookupFunction( sFunc.Get(), hScope );
			if ( !hFunc )
				continue;

			ScriptVariant_t retVal;
			ScriptStatus_t status = g_pScriptVM->Call( hFunc, hScope, true, &retVal );
			g_pScriptVM->ReleaseFunction( hFunc );

			float flDelay = 0.1f;
#ifdef GAME_DLL
			flDelay = MAX( 0.0f, sv_script_think_interval.GetFloat() );
#endif
			if ( status == SCRIPT_DONE )
			{
				if ( retVal.m_type == FIELD_FLOAT )
					flDelay = MAX( 0.0f, retVal.m_float );
				else if ( retVal.m_type == FIELD_INTEGER )
					flDelay = MAX( 0.0f, (float)retVal.m_int );
			}
			g_pScriptVM->ReleaseValue( retVal );

			// Re-lookup in case entity was deleted inside the think callback
			if ( thinkEnts[i].Get() )
			{
				pState = FindState( pEnt );
				if ( pState )
					pState->m_flNextThink = gpGlobals->curtime + flDelay;
			}
		}
	}

	virtual void OnEntityDeleted( CBaseEntity *pEntity )
	{
		int stateIdx = m_States.Find( pEntity );
		if ( stateIdx != m_States.InvalidIndex() )
		{
			EntityScriptState_t *pState = m_States[stateIdx];
			m_States.RemoveAt( stateIdx );
			if ( pState )
			{
				if ( pState->m_hScope && s_pSquirrelVM )
				{
					s_pSquirrelVM->ReleaseScope( pState->m_hScope );
					pState->m_hScope = NULL;
				}
				delete pState;
			}
		}

		int idx = m_Map.Find( pEntity );
		if ( idx != m_Map.InvalidIndex() )
		{
			CScriptEntity *pProxy = m_Map[idx];
			m_Map.RemoveAt( idx );
			if ( pProxy )
			{
				if ( pProxy->m_hScript && s_pSquirrelVM )
				{
					s_pSquirrelVM->RemoveInstance( pProxy->m_hScript );
					pProxy->m_hScript = NULL;
				}
				if ( pProxy->m_hAngelScript && g_pAngelScriptVM )
				{
					g_pAngelScriptVM->RemoveInstance( pProxy->m_hAngelScript );
					pProxy->m_hAngelScript = NULL;
				}
				delete pProxy;
			}
		}
	}

private:
	CUtlMap< CBaseEntity *, CScriptEntity * > m_Map;
	CUtlMap< CBaseEntity *, EntityScriptState_t * > m_States;
	bool m_bListening;
	unsigned int m_nNextScopeSerial;
};

static CScriptEntityTable g_ScriptEntityTable;

HSCRIPT VScript_ToHScript( CBaseEntity *pEnt )
{
	return g_ScriptEntityTable.GetOrCreate( pEnt );
}

CBaseEntity *VScript_ToEnt( HSCRIPT hEnt )
{
	if ( !hEnt || hEnt == INVALID_HSCRIPT || !g_pScriptVM )
		return NULL;
	CScriptEntity *pProxy = (CScriptEntity *)g_pScriptVM->GetInstanceValue( hEnt, GetScriptDesc( (CScriptEntity *)NULL ) );
	return pProxy ? pProxy->Get() : NULL;
}

HSCRIPT VScript_GetEntityScope( CBaseEntity *pEnt )
{
	CScriptEntityTable::EntityScriptState_t *pState = g_ScriptEntityTable.FindState( pEnt );
	return pState ? pState->m_hScope : NULL;
}

HSCRIPT VScript_GetOrCreateEntityScope( CBaseEntity *pEnt )
{
	return g_ScriptEntityTable.GetOrCreateScope( pEnt );
}

const char *VScript_GetEntityScriptId( CBaseEntity *pEnt )
{
	if ( !pEnt )
		return "";
	VScript_GetOrCreateEntityScope( pEnt );
	CScriptEntityTable::EntityScriptState_t *pState = g_ScriptEntityTable.FindState( pEnt );
	return pState ? pState->m_sScopeId.Get() : "";
}

static void VScript_BindIOVars( HSCRIPT hScope, CBaseEntity *pActivator, CBaseEntity *pCaller )
{
	if ( !g_pScriptVM || !hScope )
		return;
	if ( pActivator )
		g_pScriptVM->SetValue( hScope, "activator", VScript_ToHScript( pActivator ) );
	else
		g_pScriptVM->ClearValue( hScope, "activator" );

	if ( pCaller )
		g_pScriptVM->SetValue( hScope, "caller", VScript_ToHScript( pCaller ) );
	else
		g_pScriptVM->ClearValue( hScope, "caller" );
}

bool VScript_RunScriptFileInScope( CBaseEntity *pEnt, const char *pszScriptFile, CBaseEntity *pActivator, CBaseEntity *pCaller )
{
	if ( !pEnt || !pszScriptFile || !pszScriptFile[0] )
		return false;

	HSCRIPT hScope = VScript_GetOrCreateEntityScope( pEnt );
	if ( !hScope || !g_pScriptVM )
		return false;

	VScript_BindIOVars( hScope, pActivator, pCaller );
	return VScriptRunScript( pszScriptFile, hScope, true );
}

bool VScript_RunScriptCodeInScope( CBaseEntity *pEnt, const char *pszCode, CBaseEntity *pActivator, CBaseEntity *pCaller )
{
	if ( !pEnt || !pszCode || !pszCode[0] )
		return false;

	HSCRIPT hScope = VScript_GetOrCreateEntityScope( pEnt );
	if ( !hScope || !g_pScriptVM )
		return false;

	VScript_BindIOVars( hScope, pActivator, pCaller );
	return g_pScriptVM->Run( pszCode, hScope ) == SCRIPT_DONE;
}

bool VScript_CallFunctionInScope( CBaseEntity *pEnt, const char *pszFuncName, ScriptVariant_t *pRet, ScriptVariant_t *pArgs, int nArgs, CBaseEntity *pActivator, CBaseEntity *pCaller )
{
	if ( !pEnt || !pszFuncName || !pszFuncName[0] )
		return false;

	HSCRIPT hScope = VScript_GetOrCreateEntityScope( pEnt );
	if ( !hScope || !g_pScriptVM )
		return false;

	VScript_BindIOVars( hScope, pActivator, pCaller );
	HSCRIPT hFunc = g_pScriptVM->LookupFunction( pszFuncName, hScope );
	if ( !hFunc )
		return false;

	ScriptStatus_t status = g_pScriptVM->ExecuteFunction( hFunc, pArgs, nArgs, pRet, hScope, true );
	g_pScriptVM->ReleaseFunction( hFunc );
	return status == SCRIPT_DONE;
}

void VScript_SetEntityThink( CBaseEntity *pEnt, const char *pszFuncName )
{
	if ( !pEnt )
		return;

	CScriptEntityTable::EntityScriptState_t *pState = g_ScriptEntityTable.GetOrCreateState( pEnt );
	if ( pszFuncName && pszFuncName[0] )
	{
		pState->m_sThinkFunc = pszFuncName;
		pState->m_flNextThink = gpGlobals->curtime;
	}
	else
	{
		pState->m_sThinkFunc.Clear();
	}
}

static void Script_AddThinkToEnt( HSCRIPT hEnt, const char *pszFuncName )
{
	CBaseEntity *pEnt = VScript_ToEnt( hEnt );
	if ( pEnt )
	{
		VScript_SetEntityThink( pEnt, pszFuncName );
	}
}

#ifdef GAME_DLL
void VScript_EntityKeyValue( CBaseEntity *pEnt, const char *szKeyName, const char *szValue )
{
	if ( !pEnt || !szKeyName || !szValue )
		return;

	if ( FStrEq( szKeyName, "vscripts" ) )
	{
		CScriptEntityTable::EntityScriptState_t *pState = g_ScriptEntityTable.GetOrCreateState( pEnt );
		pState->m_sVScripts = szValue;
	}
	else if ( FStrEq( szKeyName, "thinkfunction" ) )
	{
		VScript_SetEntityThink( pEnt, szValue );
	}
}

void VScript_OnEntitySpawned( CBaseEntity *pEnt )
{
	if ( !pEnt )
		return;

	CScriptEntityTable::EntityScriptState_t *pState = g_ScriptEntityTable.FindState( pEnt );
	if ( !pState || pState->m_bSpawnScriptsRun )
		return;

	pState->m_bSpawnScriptsRun = true;

	if ( !pState->m_sVScripts.IsEmpty() )
	{
		HSCRIPT hScope = VScript_GetOrCreateEntityScope( pEnt );
		if ( hScope && g_pScriptVM )
		{
			CUtlString sCopy = pState->m_sVScripts;
			CUtlStringList scripts;
			Q_SplitString( sCopy.Get(), " ", scripts );
			FOR_EACH_VEC( scripts, i )
			{
				if ( scripts[i] && scripts[i][0] )
					VScriptRunScript( scripts[i], hScope, true );
			}
			scripts.PurgeAndDeleteElements();

			// Invoke OnPostSpawn() if defined in entity's script scope
			VScript_CallFunctionInScope( pEnt, "OnPostSpawn" );
		}
	}
}

bool VScript_EntityAcceptInput( CBaseEntity *pEnt, const char *szInputName, CBaseEntity *pActivator, CBaseEntity *pCaller, const variant_t &Value )
{
	if ( !pEnt || !szInputName || !szInputName[0] )
		return false;

	if ( FStrEq( szInputName, "RunScriptFile" ) )
	{
		VScript_RunScriptFileInScope( pEnt, Value.String(), pActivator, pCaller );
		return true;
	}
	if ( FStrEq( szInputName, "RunScriptCode" ) )
	{
		VScript_RunScriptCodeInScope( pEnt, Value.String(), pActivator, pCaller );
		return true;
	}
	if ( FStrEq( szInputName, "CallScriptFunction" ) )
	{
		VScript_CallFunctionInScope( pEnt, Value.String(), NULL, NULL, 0, pActivator, pCaller );
		return true;
	}
	return false;
}
#endif

//-----------------------------------------------------------------------------
// Entities Singleton (CScriptEntityIterator)
//-----------------------------------------------------------------------------
class CScriptEntityIterator
{
public:
	HSCRIPT GetLocalPlayer()
	{
#ifdef GAME_DLL
		return VScript_ToHScript( UTIL_GetLocalPlayer() );
#else
		return VScript_ToHScript( C_BasePlayer::GetLocalPlayer() );
#endif
	}

	HSCRIPT EntIndexToHScript( int entindex )
	{
#ifdef GAME_DLL
		return VScript_ToHScript( UTIL_EntityByIndex( entindex ) );
#else
		return VScript_ToHScript( ClientEntityList().GetEnt( entindex ) );
#endif
	}

#ifdef GAME_DLL
	HSCRIPT First() { return VScript_ToHScript( gEntList.FirstEnt() ); }
	HSCRIPT Next( HSCRIPT hPrev ) { return VScript_ToHScript( gEntList.NextEnt( VScript_ToEnt( hPrev ) ) ); }
	HSCRIPT CreateByClassname( const char *pszClass ) { return pszClass ? VScript_ToHScript( CreateEntityByName( pszClass ) ) : NULL; }
	void DispatchSpawn( HSCRIPT hEnt ) { CBaseEntity *p = VScript_ToEnt( hEnt ); if ( p ) ::DispatchSpawn( p ); }

	HSCRIPT FindByClassname( HSCRIPT hStart, const char *szName ) { return VScript_ToHScript( gEntList.FindEntityByClassname( VScript_ToEnt( hStart ), szName ) ); }
	HSCRIPT FindByName( HSCRIPT hStart, const char *szName ) { return VScript_ToHScript( gEntList.FindEntityByName( VScript_ToEnt( hStart ), szName ) ); }
	HSCRIPT FindByTarget( HSCRIPT hStart, const char *szName ) { return VScript_ToHScript( gEntList.FindEntityByTarget( VScript_ToEnt( hStart ), szName ) ); }
	HSCRIPT FindByModel( HSCRIPT hStart, const char *szModel ) { return VScript_ToHScript( gEntList.FindEntityByModel( VScript_ToEnt( hStart ), szModel ) ); }
	HSCRIPT FindInSphere( HSCRIPT hStart, const Vector &vecCenter, float flRadius ) { return VScript_ToHScript( gEntList.FindEntityInSphere( VScript_ToEnt( hStart ), vecCenter, flRadius ) ); }
	HSCRIPT FindByClassnameNearest( const char *szName, const Vector &vecSrc, float flRadius ) { return VScript_ToHScript( gEntList.FindEntityByClassnameNearest( szName, vecSrc, flRadius ) ); }
	HSCRIPT FindByNameNearest( const char *szName, const Vector &vecSrc, float flRadius ) { return VScript_ToHScript( gEntList.FindEntityByNameNearest( szName, vecSrc, flRadius ) ); }
	HSCRIPT FindByClassnameWithin( HSCRIPT hStart, const char *szName, const Vector &vecSrc, float flRadius ) { return VScript_ToHScript( gEntList.FindEntityByClassnameWithin( VScript_ToEnt( hStart ), szName, vecSrc, flRadius ) ); }
	HSCRIPT FindByNameWithin( HSCRIPT hStart, const char *szName, const Vector &vecSrc, float flRadius ) { return VScript_ToHScript( gEntList.FindEntityByNameWithin( VScript_ToEnt( hStart ), szName, vecSrc, flRadius ) ); }
#else
	HSCRIPT First() { return Next( NULL ); }
	HSCRIPT Next( HSCRIPT hPrev )
	{
		C_BaseEntity *pPrev = VScript_ToEnt( hPrev );
		ClientEntityHandle_t h = pPrev ? ClientEntityList().NextHandle( pPrev->GetClientHandle() ) : ClientEntityList().FirstHandle();
		while ( h != ClientEntityList().InvalidHandle() )
		{
			IClientUnknown *pUnk = ClientEntityList().GetClientUnknownFromHandle( h );
			C_BaseEntity *pEnt = pUnk ? pUnk->GetBaseEntity() : NULL;
			if ( pEnt )
				return VScript_ToHScript( pEnt );
			h = ClientEntityList().NextHandle( h );
		}
		return NULL;
	}

	HSCRIPT FindByClassname( HSCRIPT hStart, const char *szName )
	{
		if ( !szName )
			return NULL;
		HSCRIPT h = Next( hStart );
		while ( h )
		{
			C_BaseEntity *p = VScript_ToEnt( h );
			if ( p && Matcher_NamesMatch( szName, p->GetClassname() ) )
				return h;
			h = Next( h );
		}
		return NULL;
	}

	HSCRIPT FindInSphere( HSCRIPT hStart, const Vector &vecCenter, float flRadius )
	{
		float flRadSq = flRadius * flRadius;
		HSCRIPT h = Next( hStart );
		while ( h )
		{
			C_BaseEntity *p = VScript_ToEnt( h );
			if ( p && ( p->GetAbsOrigin() - vecCenter ).LengthSqr() <= flRadSq )
				return h;
			h = Next( h );
		}
		return NULL;
	}
#endif
};

static CScriptEntityIterator g_ScriptEntities;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptEntityIterator, "CEntities", SCRIPT_SINGLETON "Entities" )
	DEFINE_SCRIPTFUNC( GetLocalPlayer, "Returns the local player entity." )
	DEFINE_SCRIPTFUNC( EntIndexToHScript, "Gets the entity handle for an entity index." )
	DEFINE_SCRIPTFUNC( First, "Begin iterating all entities." )
	DEFINE_SCRIPTFUNC( Next, "Continue iterating entities." )
	DEFINE_SCRIPTFUNC( FindByClassname, "Find entities by classname (supports wildcards/regex)." )
	DEFINE_SCRIPTFUNC( FindInSphere, "Find entities within a sphere." )
#ifdef GAME_DLL
	DEFINE_SCRIPTFUNC( CreateByClassname, "Creates an entity by classname." )
	DEFINE_SCRIPTFUNC( DispatchSpawn, "Spawns a newly created entity." )
	DEFINE_SCRIPTFUNC( FindByName, "Find entities by targetname (supports Mapbase wildcards/regex)." )
	DEFINE_SCRIPTFUNC( FindByTarget, "Find entities by target." )
	DEFINE_SCRIPTFUNC( FindByModel, "Find entities by model name." )
	DEFINE_SCRIPTFUNC( FindByClassnameNearest, "Find nearest entity by classname." )
	DEFINE_SCRIPTFUNC( FindByNameNearest, "Find nearest entity by targetname." )
	DEFINE_SCRIPTFUNC( FindByClassnameWithin, "Find entities by classname within a radius." )
	DEFINE_SCRIPTFUNC( FindByNameWithin, "Find entities by targetname within a radius." )
#endif
END_SCRIPTDESC();

//-----------------------------------------------------------------------------
// Script compile/run helpers
//-----------------------------------------------------------------------------
static HSCRIPT VScript_CompileFileOnVM( IScriptVM *pVM, const char *pszScriptName, const char *pszDefaultExt, bool bWarnMissing )
{
	if ( !pVM || !pszScriptName || !pszScriptName[0] )
		return NULL;

	char szPath[MAX_PATH];
	if ( Q_stristr( pszScriptName, "scripts/vscripts/" ) || Q_stristr( pszScriptName, "scripts\\vscripts\\" ) )
		Q_strncpy( szPath, pszScriptName, sizeof( szPath ) );
	else
		Q_snprintf( szPath, sizeof( szPath ), "scripts/vscripts/%s", pszScriptName );

	const char *pExt = V_GetFileExtension( szPath );
	if ( !pExt || !pExt[0] )
		Q_strncat( szPath, pszDefaultExt, sizeof( szPath ), COPY_ALL_CHARACTERS );

	CUtlBuffer buf;
	if ( !filesystem->ReadFile( szPath, "GAME", buf ) )
	{
		if ( bWarnMissing )
			Warning( "VScript: Unable to open script file \"%s\"\n", szPath );
		return NULL;
	}

	buf.PutChar( '\0' );
	return pVM->CompileScript( (const char *)buf.Base(), szPath );
}

bool VScriptRunAngelScript( const char *pszScriptName, HSCRIPT hScope, bool bWarnMissing )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
		return false;

	CScopedActiveVM activeScope( g_pAngelScriptVM );
	HSCRIPT hScript = VScript_CompileFileOnVM( g_pAngelScriptVM, pszScriptName, ".as", bWarnMissing );
	if ( !hScript )
		return false;

	ScriptStatus_t status = g_pAngelScriptVM->Run( hScript, hScope );
	g_pAngelScriptVM->ReleaseScript( hScript );
	return ( status != SCRIPT_ERROR );
}

bool VScriptRunScript( const char *pszScriptName, HSCRIPT hScope, bool bWarnMissing )
{
	if ( !pszScriptName || !pszScriptName[0] )
		return false;

	// Auto-detect .as extension (or active AngelScript VM calling IncludeScript without .nut)
	const char *pExt = V_GetFileExtension( pszScriptName );
	bool bIsNut = ( pExt && !V_stricmp( pExt, "nut" ) );
	if ( IsAngelScriptFilename( pszScriptName ) || ( g_pScriptVM == g_pAngelScriptVM && !bIsNut ) )
	{
		return VScriptRunAngelScript( pszScriptName, hScope, bWarnMissing );
	}

	VScript_EnsureVMStarted();
	if ( !s_pSquirrelVM )
		return false;

	CScopedActiveVM activeScope( s_pSquirrelVM );
	HSCRIPT hScript = VScript_CompileFileOnVM( s_pSquirrelVM, pszScriptName, ".nut", bWarnMissing );
	if ( !hScript )
		return false;

	ScriptStatus_t status = s_pSquirrelVM->Run( hScript, hScope );
	s_pSquirrelVM->ReleaseScript( hScript );
	return ( status != SCRIPT_ERROR );
}

bool VScriptDumpAngelScriptAPI( const char *pszFilePath )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
	{
		Warning( "VScript(AngelScript): VM not available.\n" );
		return false;
	}

	char szFullPath[MAX_PATH];
	if ( pszFilePath && pszFilePath[0] )
	{
		V_strncpy( szFullPath, pszFilePath, sizeof( szFullPath ) );
	}
	else
	{
		if ( filesystem )
			filesystem->CreateDirHierarchy( "scripts/vscripts", "MOD" );

		char szModDir[MAX_PATH] = { 0 };
		if ( filesystem )
			filesystem->GetSearchPath( "MOD", false, szModDir, sizeof( szModDir ) );
		char *pSemi = strchr( szModDir, ';' );
		if ( pSemi )
			*pSemi = '\0';
		V_StripTrailingSlash( szModDir );

#ifdef GAME_DLL
		const char *pszDefaultName = "as.predefined";
#else
		const char *pszDefaultName = "as_client.predefined";
#endif
		if ( szModDir[0] )
			V_snprintf( szFullPath, sizeof( szFullPath ), "%s/scripts/vscripts/%s", szModDir, pszDefaultName );
		else
			V_snprintf( szFullPath, sizeof( szFullPath ), "scripts/vscripts/%s", pszDefaultName );
	}

	// Escape backslashes for AngelScript string literal
	char szEscaped[MAX_PATH * 2];
	size_t outIdx = 0;
	for ( const char *p = szFullPath; *p && outIdx + 2 < sizeof( szEscaped ); ++p )
	{
		if ( *p == '\\' )
		{
			szEscaped[outIdx++] = '/';
		}
		else if ( *p == '"' )
		{
			szEscaped[outIdx++] = '\\';
			szEscaped[outIdx++] = '"';
		}
		else
		{
			szEscaped[outIdx++] = *p;
		}
	}
	szEscaped[outIdx] = '\0';

	char szCall[MAX_PATH * 2 + 64];
	V_snprintf( szCall, sizeof( szCall ), "DumpPredefinedAPI(\"%s\");", szEscaped );

	CScopedActiveVM activeScope( g_pAngelScriptVM );
	return g_pAngelScriptVM->Run( szCall ) != SCRIPT_ERROR;
}

//-----------------------------------------------------------------------------
// Core VScript Global Functions
//-----------------------------------------------------------------------------
static float Script_Time() { return gpGlobals->curtime; }
static float Script_FrameTime() { return gpGlobals->frametime; }
static int Script_RandomInt( int iMin, int iMax ) { return RandomInt( iMin, iMax ); }
static float Script_RandomFloat( float flMin, float flMax ) { return RandomFloat( flMin, flMax ); }
static HSCRIPT Script_EntIndexToHScript( int idx ) { return g_ScriptEntities.EntIndexToHScript( idx ); }

static bool Script_IsServer()
{
#ifdef GAME_DLL
	return true;
#else
	return false;
#endif
}

static bool Script_IsClient()
{
#ifdef CLIENT_DLL
	return true;
#else
	return false;
#endif
}

static const char *Script_GetMapName()
{
#ifdef GAME_DLL
	return STRING( gpGlobals->mapname );
#else
	static char s_szMap[MAX_PATH];
	const char *pszLevel = engine ? engine->GetLevelName() : "";
	if ( pszLevel && pszLevel[0] )
		V_FileBase( pszLevel, s_szMap, sizeof( s_szMap ) );
	else
		s_szMap[0] = '\0';
	return s_szMap;
#endif
}

static bool Script_DoIncludeScript( const char *pszScriptName, HSCRIPT hScope )
{
	return VScriptRunScript( pszScriptName, hScope, true );
}

static bool Script_IncludeScript( const char *pszScriptName )
{
	return VScriptRunScript( pszScriptName, NULL, true );
}

static float Script_TraceLine( const Vector &vecStart, const Vector &vecEnd, HSCRIPT hIgnore )
{
	trace_t tr;
	UTIL_TraceLine( vecStart, vecEnd, MASK_SHOT, VScript_ToEnt( hIgnore ), COLLISION_GROUP_NONE, &tr );
	return tr.fraction;
}

static bool Script_TraceLineEx( HSCRIPT hTable )
{
	if ( !g_pScriptVM || !hTable || hTable == INVALID_HSCRIPT )
		return false;

	ScriptVariant_t vStart, vEnd, vMask, vIgnore;
	if ( !g_pScriptVM->GetValue( hTable, "start", &vStart ) || !g_pScriptVM->GetValue( hTable, "end", &vEnd ) )
	{
		g_pScriptVM->ReleaseValue( vStart );
		g_pScriptVM->ReleaseValue( vEnd );
		return false;
	}

	Vector vecStart = ( vStart.m_type == FIELD_VECTOR && vStart.m_pVector ) ? *vStart.m_pVector : vec3_origin;
	Vector vecEnd = ( vEnd.m_type == FIELD_VECTOR && vEnd.m_pVector ) ? *vEnd.m_pVector : vec3_origin;
	int mask = MASK_SHOT;
	if ( g_pScriptVM->GetValue( hTable, "mask", &vMask ) )
		vMask.AssignTo( &mask );
	CBaseEntity *pIgnore = NULL;
	if ( g_pScriptVM->GetValue( hTable, "ignore", &vIgnore ) && vIgnore.m_type == FIELD_HSCRIPT )
		pIgnore = VScript_ToEnt( vIgnore.m_hScript );

	g_pScriptVM->ReleaseValue( vStart );
	g_pScriptVM->ReleaseValue( vEnd );
	g_pScriptVM->ReleaseValue( vMask );
	g_pScriptVM->ReleaseValue( vIgnore );

	trace_t tr;
	UTIL_TraceLine( vecStart, vecEnd, mask, pIgnore, COLLISION_GROUP_NONE, &tr );

	g_pScriptVM->SetValue( hTable, "hit", tr.DidHit() );
	g_pScriptVM->SetValue( hTable, "fraction", tr.fraction );
	g_pScriptVM->SetValue( hTable, "pos", tr.endpos );
	g_pScriptVM->SetValue( hTable, "normal", tr.plane.normal );
	g_pScriptVM->SetValue( hTable, "startsolid", tr.startsolid );
	g_pScriptVM->SetValue( hTable, "hitgroup", tr.hitgroup );
	g_pScriptVM->SetValue( hTable, "surface_name", tr.surface.name ? tr.surface.name : "" );
	if ( tr.m_pEnt )
		g_pScriptVM->SetValue( hTable, "enthit", VScript_ToHScript( tr.m_pEnt ) );

	return true;
}

static void Script_DebugDrawLine( const Vector &start, const Vector &end, int r, int g, int b, bool noDepthTest, float duration )
{
#ifdef GAME_DLL
	NDebugOverlay::Line( start, end, r, g, b, noDepthTest, duration );
#else
	if ( debugoverlay )
		debugoverlay->AddLineOverlay( start, end, r, g, b, noDepthTest, duration );
#endif
}

static void Script_DebugDrawBox( const Vector &origin, const Vector &mins, const Vector &maxs, int r, int g, int b, int a, float duration )
{
#ifdef GAME_DLL
	NDebugOverlay::Box( origin, mins, maxs, r, g, b, a, duration );
#else
	if ( debugoverlay )
		debugoverlay->AddBoxOverlay( origin, mins, maxs, vec3_angle, r, g, b, a, duration );
#endif
}

static void Script_DebugDrawText( const Vector &origin, const char *pszText, bool bViewCheck, float duration )
{
	if ( !pszText )
		return;
#ifdef GAME_DLL
	NDebugOverlay::Text( origin, pszText, bViewCheck, duration );
#else
	if ( debugoverlay )
		debugoverlay->AddTextOverlay( origin, duration, "%s", pszText );
#endif
}

static void Script_SendToConsole( const char *pszCommand )
{
	if ( !pszCommand || !pszCommand[0] )
		return;
#ifdef GAME_DLL
	engine->ServerCommand( CFmtStr( "%s\n", pszCommand ) );
#else
	engine->ClientCmd_Unrestricted( pszCommand );
#endif
}

#ifdef GAME_DLL
static void Script_EntFire( const char *pszTarget, const char *pszAction, const char *pszValue, float flDelay )
{
	if ( !pszTarget || !pszAction )
		return;

	variant_t val;
	if ( pszValue && pszValue[0] )
		val.SetString( AllocPooledString( pszValue ) );

	g_EventQueue.AddEvent( pszTarget, pszAction, val, flDelay, NULL, NULL );
}

static void Script_EntFireByHandle( HSCRIPT hTarget, const char *pszAction, const char *pszValue, float flDelay, HSCRIPT hActivator, HSCRIPT hCaller )
{
	CBaseEntity *pTarget = VScript_ToEnt( hTarget );
	if ( !pTarget || !pszAction )
		return;

	variant_t val;
	if ( pszValue && pszValue[0] )
		val.SetString( AllocPooledString( pszValue ) );

	g_EventQueue.AddEvent( pTarget, pszAction, val, flDelay, VScript_ToEnt( hActivator ), VScript_ToEnt( hCaller ) );
}

static void Script_PrecacheModel( const char *pszModel )
{
	if ( pszModel && pszModel[0] )
		CBaseEntity::PrecacheModel( pszModel );
}

static bool Script_PrecacheSoundScript( const char *pszSound )
{
	if ( pszSound && pszSound[0] )
		return CBaseEntity::PrecacheScriptSound( pszSound ) != 0;
	return false;
}

static void Script_ScreenFade( HSCRIPT hPlayer, int r, int g, int b, int a, float flFadeTime, float flHoldTime, int flags )
{
	CBaseEntity *pEnt = VScript_ToEnt( hPlayer );
	color32 clr = { (byte)r, (byte)g, (byte)b, (byte)a };
	if ( pEnt )
		UTIL_ScreenFade( pEnt, clr, flFadeTime, flHoldTime, flags );
	else
		UTIL_ScreenFadeAll( clr, flFadeTime, flHoldTime, flags );
}

#ifdef HL2_DLL
static bool Script_MegaPhyscannonActive()
{
	return HL2GameRules() ? HL2GameRules()->MegaPhyscannonActive() : false;
}

static HSCRIPT Script_GetPlayerHeldEntity( HSCRIPT hPlayer )
{
	CBasePlayer *pPlayer = ToBasePlayer( VScript_ToEnt( hPlayer ) );
	return pPlayer ? VScript_ToHScript( GetPlayerHeldEntity( pPlayer ) ) : NULL;
}

static void Script_Pickup_ForcePlayerToDropThisObject( HSCRIPT hTarget )
{
	Pickup_ForcePlayerToDropThisObject( VScript_ToEnt( hTarget ) );
}
#endif

// Globals (env_global state) singleton
class CScriptGlobals
{
public:
	int GetState( const char *pszName ) { return pszName ? (int)GlobalEntity_GetState( pszName ) : GLOBAL_OFF; }
	void SetState( const char *pszName, int state ) { if ( pszName ) GlobalEntity_SetState( GlobalEntity_GetIndex( pszName ), (GLOBALESTATE)state ); }
	int GetCounter( const char *pszName ) { return pszName ? GlobalEntity_GetCounter( GlobalEntity_GetIndex( pszName ) ) : 0; }
	void SetCounter( const char *pszName, int val ) { if ( pszName ) GlobalEntity_SetCounter( GlobalEntity_GetIndex( pszName ), val ); }
} g_ScriptGlobals;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptGlobals, "CGlobals", SCRIPT_SINGLETON "Globals" )
	DEFINE_SCRIPTFUNC( GetState, "Gets the state of a global (GLOBAL_OFF/ON/DEAD)." )
	DEFINE_SCRIPTFUNC( SetState, "Sets the state of a global." )
	DEFINE_SCRIPTFUNC( GetCounter, "Gets the counter of a global." )
	DEFINE_SCRIPTFUNC( SetCounter, "Sets the counter of a global." )
END_SCRIPTDESC();
#endif

//-----------------------------------------------------------------------------
// VScript Lifecycle GameSystem
//-----------------------------------------------------------------------------
class CVScriptRuntimeSystem : public CAutoGameSystemPerFrame
{
public:
	CVScriptRuntimeSystem() : CAutoGameSystemPerFrame( "CVScriptRuntimeSystem" ) {}

	virtual bool Init()
	{
		(void)s_vscript_token_ref;
		CreateInterfaceFn fn = Sys_GetFactoryThis();
		if ( fn )
		{
			scriptmanager = (IScriptManager *)fn( VSCRIPT_INTERFACE_VERSION, NULL );
		}
		return true;
	}

	void RegisterAllBindingsOnVM( IScriptVM *pVM, bool bIncludeClientVGUI )
	{
		if ( !pVM )
			return;

		CScopedActiveVM activeScope( pVM );

		// Register CBaseEntity proxy class & core singletons
		pVM->RegisterClass( GetScriptDescForClass( CScriptEntity ) );
		pVM->RegisterInstance( &g_ScriptEntities, "Entities" );
#ifdef GAME_DLL
		pVM->RegisterInstance( &g_ScriptGlobals, "Globals" );
#endif

		// Register all ScriptEnumDesc_t enums (IN, RenderMode, Hitgroup, MapLoad, WeaponSound, ...)
		CUtlVector<ScriptEnumDesc_t *> &enums = ScriptEnumDesc_t::AllEnumsDesc();
		FOR_EACH_VEC( enums, i )
		{
			if ( enums[i] )
			{
				enums[i]->RegisterDesc();
				pVM->RegisterEnum( enums[i] );
			}
		}

		// Register shared & weapon constants (DMG_*, FL_*, SOLID_*, MOVETYPE_*, CLASS_*, etc.)
		RegisterSharedScriptConstants();

		// Register Pack 11 Mapbase singletons & shared functions (NetProps, Localize, GameEvents, FileIO, debugoverlay, Convars, GlowObjectManager, effects, steam, CGameTrace, ...)
		RegisterMapbaseVScriptSingletons();
		RegisterMapbaseVScriptSharedFuncs();
		RegisterMapbaseVScriptHL2Funcs();
#ifdef CLIENT_DLL
		if ( bIncludeClientVGUI )
		{
			RegisterScriptVGUI();
		}
#else
		(void)bIncludeClientVGUI;
#endif

		// Core global functions
		ScriptRegisterFunctionNamed( pVM, Script_AddThinkToEnt, "AddThinkToEnt", "Sets a think function on an entity's VScript scope." );
		ScriptRegisterFunctionNamed( pVM, Script_Time, "Time", "Get the current server/client time." );
		ScriptRegisterFunctionNamed( pVM, Script_FrameTime, "FrameTime", "Get the current frame duration." );
		ScriptRegisterFunctionNamed( pVM, Script_RandomInt, "RandomInt", "Generate a random integer in [min, max]." );
		ScriptRegisterFunctionNamed( pVM, Script_RandomFloat, "RandomFloat", "Generate a random float in [min, max]." );
		ScriptRegisterFunctionNamed( pVM, Script_EntIndexToHScript, "EntIndexToHScript", "Get entity script handle from entity index." );
		ScriptRegisterFunctionNamed( pVM, Script_IsServer, "IsServer", "Returns true if running on the server VM." );
		ScriptRegisterFunctionNamed( pVM, Script_IsClient, "IsClient", "Returns true if running on the client VM." );
		ScriptRegisterFunctionNamed( pVM, Script_GetMapName, "GetMapName", "Returns the current map name." );
		ScriptRegisterFunctionNamed( pVM, Script_IncludeScript, "IncludeScript", "Execute a script in the root scope." );
		ScriptRegisterFunctionNamed( pVM, Script_DoIncludeScript, "DoIncludeScript", "Execute a script in the specified scope." );
		ScriptRegisterFunctionNamed( pVM, Script_TraceLine, "TraceLine", "Trace a line and return hit fraction." );
		ScriptRegisterFunctionNamed( pVM, Script_TraceLineEx, "TraceLineEx", "Table-based line trace." );
		ScriptRegisterFunctionNamed( pVM, Script_DebugDrawLine, "DebugDrawLine", "Draw a debug line." );
		ScriptRegisterFunctionNamed( pVM, Script_DebugDrawBox, "DebugDrawBox", "Draw a debug box." );
		ScriptRegisterFunctionNamed( pVM, Script_DebugDrawText, "DebugDrawText", "Draw 3D debug text." );
		ScriptRegisterFunctionNamed( pVM, Script_SendToConsole, "SendToConsole", "Execute a console command." );

#ifdef GAME_DLL
		ScriptRegisterFunctionNamed( pVM, Script_EntFire, "EntFire", "Fire an entity I/O event." );
		ScriptRegisterFunctionNamed( pVM, Script_EntFire, "DoEntFire", "Fire an entity I/O event." );
		ScriptRegisterFunctionNamed( pVM, Script_EntFireByHandle, "EntFireByHandle", "Fire an entity I/O event on a handle." );
		ScriptRegisterFunctionNamed( pVM, Script_PrecacheModel, "PrecacheModel", "Precache a model." );
		ScriptRegisterFunctionNamed( pVM, Script_PrecacheSoundScript, "PrecacheSoundScript", "Precache a soundscript." );
		ScriptRegisterFunctionNamed( pVM, Script_ScreenFade, "ScreenFade", "Fade player screen." );
#ifdef HL2_DLL
		ScriptRegisterFunctionNamed( pVM, Script_MegaPhyscannonActive, "MegaPhyscannonActive", "Returns true if super gravity gun is active." );
		ScriptRegisterFunctionNamed( pVM, Script_GetPlayerHeldEntity, "GetPlayerHeldEntity", "Gets the entity currently held by the player." );
		ScriptRegisterFunctionNamed( pVM, Script_Pickup_ForcePlayerToDropThisObject, "Pickup_ForcePlayerToDropThisObject", "Forces the player to drop a held object." );
#endif
#endif
	}

	void StartAngelScriptVM()
	{
		if ( g_pAngelScriptVM || !scriptmanager )
			return;

		g_pAngelScriptVM = scriptmanager->CreateVM( SL_ANGELSCRIPT );
		if ( !g_pAngelScriptVM )
			return;

		g_ScriptEntityTable.Start();
		RegisterAllBindingsOnVM( g_pAngelScriptVM, false );
	}

	void StartVM()
	{
		if ( !s_pSquirrelVM && scriptmanager )
		{
			s_pSquirrelVM = scriptmanager->CreateVM( SL_SQUIRREL );
			g_pScriptVM = s_pSquirrelVM;
			if ( s_pSquirrelVM )
			{
				g_nVScriptVMGeneration++;
				g_ScriptEntityTable.Start();
				RegisterAllBindingsOnVM( s_pSquirrelVM, true );
			}
		}

		// Start optional side-by-side AngelScript VM (non-fatal if module absent)
		StartAngelScriptVM();
	}

	void StopVM()
	{
		ShutdownMapbaseVScriptSingletons();
		g_ScriptEntityTable.Shutdown();
		if ( g_pAngelScriptVM && scriptmanager )
		{
			scriptmanager->DestroyVM( g_pAngelScriptVM );
			g_pAngelScriptVM = NULL;
		}
		if ( s_pSquirrelVM && scriptmanager )
		{
			scriptmanager->DestroyVM( s_pSquirrelVM );
			s_pSquirrelVM = NULL;
		}
		g_pScriptVM = NULL;
		g_nVScriptVMGeneration++;
	}

	virtual void LevelInitPreEntity()
	{
		StartVM();
	}

	virtual void LevelShutdownPostEntity()
	{
		StopVM();
	}

	virtual void FrameUpdatePostEntityThink()
	{
		if ( s_pSquirrelVM )
		{
			CScopedActiveVM activeSq( s_pSquirrelVM );
			g_ScriptEntityTable.RunThinkFunctions();
			s_pSquirrelVM->Frame( gpGlobals->frametime );
		}
		if ( g_pAngelScriptVM )
		{
			CScopedActiveVM activeAS( g_pAngelScriptVM );
			g_pAngelScriptVM->Frame( gpGlobals->frametime );
		}
	}

	virtual void Shutdown()
	{
		StopVM();
	}
};

static CVScriptRuntimeSystem g_VScriptRuntimeSystem;

void VScript_EnsureVMStarted()
{
	if ( !s_pSquirrelVM )
		g_VScriptRuntimeSystem.StartVM();
}

void VScript_EnsureAngelScriptVMStarted()
{
	if ( !g_pAngelScriptVM )
		g_VScriptRuntimeSystem.StartAngelScriptVM();
}

//-----------------------------------------------------------------------------
// Server logic_script entity
//-----------------------------------------------------------------------------
#ifdef GAME_DLL
class CLogicScript : public CLogicalEntity
{
	DECLARE_CLASS( CLogicScript, CLogicalEntity );
	DECLARE_DATADESC();

public:
	CLogicScript() : m_iszVScripts( NULL_STRING ) {}

	void Activate()
	{
		BaseClass::Activate();
		if ( m_iszVScripts != NULL_STRING )
		{
			HSCRIPT hScope = VScript_GetOrCreateEntityScope( this );
			if ( hScope )
			{
				CUtlStringList scripts;
				Q_SplitString( STRING( m_iszVScripts ), " ", scripts );
				FOR_EACH_VEC( scripts, i )
				{
					if ( scripts[i] && scripts[i][0] )
						VScriptRunScript( scripts[i], hScope, true );
				}
				scripts.PurgeAndDeleteElements();
				VScript_CallFunctionInScope( this, "OnPostSpawn" );
			}
		}
	}

	void InputRunScriptFile( inputdata_t &inputdata )
	{
		VScript_RunScriptFileInScope( this, inputdata.value.String(), inputdata.pActivator, inputdata.pCaller );
	}

	void InputRunScriptCode( inputdata_t &inputdata )
	{
		VScript_RunScriptCodeInScope( this, inputdata.value.String(), inputdata.pActivator, inputdata.pCaller );
	}

	void InputCallScriptFunction( inputdata_t &inputdata )
	{
		VScript_CallFunctionInScope( this, inputdata.value.String(), NULL, NULL, 0, inputdata.pActivator, inputdata.pCaller );
	}

private:
	string_t m_iszVScripts;
};

LINK_ENTITY_TO_CLASS( logic_script, CLogicScript );

BEGIN_DATADESC( CLogicScript )
	DEFINE_KEYFIELD( m_iszVScripts, FIELD_STRING, "vscripts" ),
	DEFINE_INPUTFUNC( FIELD_STRING, "RunScriptFile", InputRunScriptFile ),
	DEFINE_INPUTFUNC( FIELD_STRING, "RunScriptCode", InputRunScriptCode ),
	DEFINE_INPUTFUNC( FIELD_STRING, "CallScriptFunction", InputCallScriptFunction ),
END_DATADESC()

//-----------------------------------------------------------------------------
// Server VScript Console Commands
//-----------------------------------------------------------------------------
CON_COMMAND_F( script, "Run the text as a Squirrel VScript on the server", FCVAR_CHEAT )
{
	if ( !g_pScriptVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( !g_pScriptVM )
	{
		Warning( "VScript: Server VM not available.\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script <code>\n" );
		return;
	}
	g_pScriptVM->Run( args.ArgS() );
}

CON_COMMAND_F( script_execute, "Run a Squirrel VScript file from scripts/vscripts/", FCVAR_CHEAT )
{
	if ( !g_pScriptVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( !g_pScriptVM )
	{
		Warning( "VScript: Server VM not available.\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_execute <filename>\n" );
		return;
	}
	VScriptRunScript( args[1], NULL, true );
}

CON_COMMAND_F( script_debug, "Connect the server VScript debugger (sqdbg)", FCVAR_CHEAT )
{
	if ( !g_pScriptVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( g_pScriptVM )
	{
		if ( g_pScriptVM->ConnectDebugger() )
			Msg( "VScript: Server debugger connected.\n" );
		else
			Warning( "VScript: Failed to connect server debugger.\n" );
	}
}

CON_COMMAND_F( script_dump_all, "Dump all server VScript VM state", FCVAR_CHEAT )
{
	if ( s_pSquirrelVM )
		s_pSquirrelVM->DumpState();
	if ( g_pAngelScriptVM )
		g_pAngelScriptVM->DumpState();
}

CON_COMMAND_F( script_as, "Run AngelScript code on the side-by-side server AngelScript VM", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
	{
		Warning( "VScript(AngelScript): Server VM not available (check bin/vscript_angelscript).\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_as <code>\n" );
		return;
	}
	CScopedActiveVM activeScope( g_pAngelScriptVM );
	g_pAngelScriptVM->Run( args.ArgS() );
}

CON_COMMAND_F( script_as_execute, "Run an AngelScript (.as) file from scripts/vscripts/ on the server VM", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
	{
		Warning( "VScript(AngelScript): Server VM not available (check bin/vscript_angelscript).\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_as_execute <filename.as>\n" );
		return;
	}
	VScriptRunAngelScript( args[1], NULL, true );
}

CON_COMMAND_F( script_as_dump_api, "Dump server AngelScript API definitions to as.predefined for VS Code LSP", FCVAR_CHEAT )
{
	const char *pszOut = ( args.ArgC() >= 2 ) ? args[1] : NULL;
	VScriptDumpAngelScriptAPI( pszOut );
}

CON_COMMAND_F( script_as_dump_all, "Dump server AngelScript VM summary state", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( g_pAngelScriptVM )
		g_pAngelScriptVM->DumpState();
}

#else // CLIENT_DLL

CON_COMMAND_F( script_client, "Run the text as a Squirrel VScript on the client", FCVAR_CHEAT )
{
	if ( !s_pSquirrelVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( !s_pSquirrelVM )
	{
		Warning( "VScript: Client VM not available.\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_client <code>\n" );
		return;
	}
	CScopedActiveVM activeScope( s_pSquirrelVM );
	s_pSquirrelVM->Run( args.ArgS() );
}

CON_COMMAND_F( script_execute_client, "Run a client Squirrel VScript file from scripts/vscripts/", FCVAR_CHEAT )
{
	if ( !s_pSquirrelVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( !s_pSquirrelVM )
	{
		Warning( "VScript: Client VM not available.\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_execute_client <filename>\n" );
		return;
	}
	VScriptRunScript( args[1], NULL, true );
}

CON_COMMAND_F( script_debug_client, "Connect the client VScript debugger (sqdbg)", FCVAR_CHEAT )
{
	if ( !s_pSquirrelVM )
		g_VScriptRuntimeSystem.StartVM();
	if ( s_pSquirrelVM )
	{
		if ( s_pSquirrelVM->ConnectDebugger() )
			Msg( "VScript: Client debugger connected.\n" );
		else
			Warning( "VScript: Failed to connect client debugger.\n" );
	}
}

CON_COMMAND_F( script_as_client, "Run AngelScript code on the side-by-side client AngelScript VM", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
	{
		Warning( "VScript(AngelScript): Client VM not available (check bin/vscript_angelscript).\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_as_client <code>\n" );
		return;
	}
	CScopedActiveVM activeScope( g_pAngelScriptVM );
	g_pAngelScriptVM->Run( args.ArgS() );
}

CON_COMMAND_F( script_as_execute_client, "Run an AngelScript (.as) file from scripts/vscripts/ on the client VM", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( !g_pAngelScriptVM )
	{
		Warning( "VScript(AngelScript): Client VM not available (check bin/vscript_angelscript).\n" );
		return;
	}
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: script_as_execute_client <filename.as>\n" );
		return;
	}
	VScriptRunAngelScript( args[1], NULL, true );
}

CON_COMMAND_F( script_as_dump_api_client, "Dump client AngelScript API definitions to as_client.predefined for VS Code LSP", FCVAR_CHEAT )
{
	const char *pszOut = ( args.ArgC() >= 2 ) ? args[1] : NULL;
	VScriptDumpAngelScriptAPI( pszOut );
}

CON_COMMAND_F( script_as_dump_all_client, "Dump client AngelScript VM summary state", FCVAR_CHEAT )
{
	VScript_EnsureAngelScriptVMStarted();
	if ( g_pAngelScriptVM )
		g_pAngelScriptVM->DumpState();
}
#endif
