//========= Mapbase / Sauce Engine Native x64 VScript Runtime ==================//
//
// Purpose: Networked client-side equivalent of logic_script (logic_script_client).
//          Transmits vscripts, think settings, and entity name to client.dll so
//          maps can run dedicated per-entity client Squirrel scripts.
//
//=============================================================================//

#include "cbase.h"
#include "vscript_runtime.h"
#include "tier1/fmtstr.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef CLIENT_DLL
#define CLogicScriptClient C_LogicScriptClient
ConVar cl_script_think_interval( "cl_script_think_interval", "0.1", FCVAR_NONE, "Default ClientThink interval for logic_script_client entities." );
#endif

class CLogicScriptClient : public CBaseEntity
{
public:
	DECLARE_CLASS( CLogicScriptClient, CBaseEntity );
	DECLARE_NETWORKCLASS();
#ifdef GAME_DLL
	DECLARE_DATADESC();
#endif

	CLogicScriptClient()
	{
		m_iszClientScripts.GetForModify()[0] = '\0';
		m_bClientThink = false;
		m_flThinkInterval = 0.0f;
		m_hScriptScope = NULL;
#ifdef GAME_DLL
		m_bRunOnServer = false;
#else
		m_bScriptsExecuted = false;
#endif
	}

	virtual ~CLogicScriptClient()
	{
		ReleaseScope();
	}

	void ReleaseScope()
	{
		if ( m_hScriptScope && g_pScriptVM )
		{
			g_pScriptVM->ReleaseScope( m_hScriptScope );
		}
		m_hScriptScope = NULL;
	}

	void EnsureScope()
	{
		if ( !g_pScriptVM )
		{
			VScript_EnsureVMStarted();
		}
		if ( g_pScriptVM && !m_hScriptScope )
		{
#ifdef GAME_DLL
			const char *pszName = STRING( GetEntityName() );
			const char *pszScopeName = ( pszName && pszName[0] ) ? pszName : "logic_script_client";
#else
			char szScopeName[64];
			Q_snprintf( szScopeName, sizeof( szScopeName ), "logic_script_client_%d", entindex() );
			const char *pszScopeName = szScopeName;
#endif
			m_hScriptScope = g_pScriptVM->CreateScope( pszScopeName );
			if ( m_hScriptScope )
			{
				g_pScriptVM->SetValue( m_hScriptScope, "self", VScript_ToHScript( this ) );
			}
		}
	}

	void ExecuteScriptList( const char *pszScriptList )
	{
		if ( !pszScriptList || !pszScriptList[0] )
			return;

		EnsureScope();
		if ( !g_pScriptVM || !m_hScriptScope )
			return;

		CUtlStringList scripts;
		V_SplitString( pszScriptList, " ", scripts );
		FOR_EACH_VEC( scripts, i )
		{
			if ( scripts[i] && scripts[i][0] )
			{
				VScriptRunScript( scripts[i], m_hScriptScope, true );
			}
		}
		scripts.PurgeAndDeleteElements();
	}

#ifdef CLIENT_DLL
	virtual void OnDataChanged( DataUpdateType_t type )
	{
		BaseClass::OnDataChanged( type );

		if ( !m_bScriptsExecuted && m_iszClientScripts.Get()[0] != '\0' )
		{
			m_bScriptsExecuted = true;
			ExecuteScriptList( m_iszClientScripts.Get() );

			// Call OnPostSpawn if defined in script scope
			if ( g_pScriptVM && m_hScriptScope )
			{
				HSCRIPT hPostSpawn = g_pScriptVM->LookupFunction( "OnPostSpawn", m_hScriptScope );
				if ( hPostSpawn )
				{
					g_pScriptVM->Call( hPostSpawn, m_hScriptScope );
					g_pScriptVM->ReleaseFunction( hPostSpawn );
				}
			}

			if ( m_bClientThink )
			{
				SetNextClientThink( CLIENT_THINK_ALWAYS );
			}
		}
	}

	virtual void ClientThink()
	{
		if ( !g_pScriptVM || !m_hScriptScope )
		{
			SetNextClientThink( CLIENT_THINK_NEVER );
			return;
		}

		HSCRIPT hThink = g_pScriptVM->LookupFunction( "ClientThink", m_hScriptScope );
		if ( !hThink )
		{
			SetNextClientThink( CLIENT_THINK_NEVER );
			return;
		}

		ScriptVariant_t retVal;
		g_pScriptVM->Call( hThink, m_hScriptScope, true, &retVal );
		g_pScriptVM->ReleaseFunction( hThink );

		float flNext = 0.0f;
		if ( retVal.m_type == FIELD_FLOAT )
		{
			flNext = retVal.m_float;
		}
		else if ( retVal.m_type == FIELD_INTEGER )
		{
			flNext = (float)retVal.m_int;
		}
		else if ( m_flThinkInterval > 0.0f )
		{
			flNext = m_flThinkInterval;
		}
		else
		{
			flNext = cl_script_think_interval.GetFloat();
		}

		g_pScriptVM->ReleaseValue( retVal );

		if ( flNext < 0.0f )
		{
			SetNextClientThink( CLIENT_THINK_NEVER );
		}
		else if ( flNext == 0.0f )
		{
			SetNextClientThink( CLIENT_THINK_ALWAYS );
		}
		else
		{
			SetNextClientThink( gpGlobals->curtime + flNext );
		}
	}

	virtual void UpdateOnRemove()
	{
		ReleaseScope();
		BaseClass::UpdateOnRemove();
	}

	virtual bool ShouldDraw() { return false; }

#else // GAME_DLL

	virtual int UpdateTransmitState()
	{
		return SetTransmitState( FL_EDICT_ALWAYS );
	}

	virtual bool KeyValue( const char *szKeyName, const char *szValue )
	{
		if ( FStrEq( szKeyName, "vscripts" ) || FStrEq( szKeyName, "clientscripts" ) )
		{
			Q_strncpy( m_iszClientScripts.GetForModify(), szValue, 256 );
			return true;
		}
		return BaseClass::KeyValue( szKeyName, szValue );
	}

	virtual void Activate()
	{
		BaseClass::Activate();

		if ( m_bRunOnServer && m_iszClientScripts.Get()[0] != '\0' )
		{
			ExecuteScriptList( m_iszClientScripts.Get() );
		}
	}

	virtual void UpdateOnRemove()
	{
		ReleaseScope();
		BaseClass::UpdateOnRemove();
	}

	void InputRunScriptFile( inputdata_t &inputdata )
	{
		EnsureScope();
		VScriptRunScript( inputdata.value.String(), m_hScriptScope, true );
	}

	void InputRunScriptCode( inputdata_t &inputdata )
	{
		EnsureScope();
		if ( g_pScriptVM && m_hScriptScope )
			g_pScriptVM->Run( inputdata.value.String(), m_hScriptScope );
	}

	void InputCallScriptFunction( inputdata_t &inputdata )
	{
		EnsureScope();
		if ( g_pScriptVM && m_hScriptScope )
		{
			HSCRIPT hFunc = g_pScriptVM->LookupFunction( inputdata.value.String(), m_hScriptScope );
			if ( hFunc )
			{
				g_pScriptVM->Call( hFunc, m_hScriptScope );
				g_pScriptVM->ReleaseFunction( hFunc );
			}
		}
	}

#endif // CLIENT_DLL

private:
	CNetworkString( m_iszClientScripts, 256 );
	CNetworkVar( bool, m_bClientThink );
	CNetworkVar( float, m_flThinkInterval );

	HSCRIPT m_hScriptScope;
#ifdef GAME_DLL
	bool m_bRunOnServer;
#else
	bool m_bScriptsExecuted;
#endif
};

LINK_ENTITY_TO_CLASS( logic_script_client, CLogicScriptClient );

#ifdef GAME_DLL
BEGIN_DATADESC( CLogicScriptClient )
	DEFINE_KEYFIELD( m_bClientThink, FIELD_BOOLEAN, "ClientThink" ),
	DEFINE_KEYFIELD( m_flThinkInterval, FIELD_FLOAT, "ThinkInterval" ),
	DEFINE_KEYFIELD( m_bRunOnServer, FIELD_BOOLEAN, "RunOnServer" ),
	DEFINE_INPUTFUNC( FIELD_STRING, "RunScriptFile", InputRunScriptFile ),
	DEFINE_INPUTFUNC( FIELD_STRING, "RunScriptCode", InputRunScriptCode ),
	DEFINE_INPUTFUNC( FIELD_STRING, "CallScriptFunction", InputCallScriptFunction ),
END_DATADESC()
#endif

IMPLEMENT_NETWORKCLASS_ALIASED( LogicScriptClient, DT_LogicScriptClient )

BEGIN_NETWORK_TABLE( CLogicScriptClient, DT_LogicScriptClient )
#ifdef CLIENT_DLL
	RecvPropString( RECVINFO( m_iszClientScripts ) ),
	RecvPropBool( RECVINFO( m_bClientThink ) ),
	RecvPropFloat( RECVINFO( m_flThinkInterval ) ),
#else
	SendPropString( SENDINFO( m_iszClientScripts ) ),
	SendPropBool( SENDINFO( m_bClientThink ) ),
	SendPropFloat( SENDINFO( m_flThinkInterval ) ),
#endif
END_NETWORK_TABLE()
