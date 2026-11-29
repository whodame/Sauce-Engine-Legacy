//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: When triggered, attempts to fire each output independently according
//          to its configured probability.
//
//=============================================================================//

#include "cbase.h"
#include "entityinput.h"
#include "entityoutput.h"
#include "eventqueue.h"
#include "soundent.h"
#include "logic_random_outputs.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static const int SF_REMOVE_ON_FIRE			= 0x001;
static const int SF_ALLOW_FAST_RETRIGGER	= 0x002;

LINK_ENTITY_TO_CLASS( logic_random_outputs, CLogicRandomOutputs );

BEGIN_DATADESC( CLogicRandomOutputs )

	DEFINE_FIELD( m_bWaitForRefire, FIELD_BOOLEAN ),
	DEFINE_KEYFIELD( m_bDisabled, FIELD_BOOLEAN, "StartDisabled" ),

	DEFINE_AUTO_ARRAY( m_flOnTriggerChance, FIELD_FLOAT ),

	// Inputs
	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "EnableRefire", InputEnableRefire ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Toggle", InputToggle ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Trigger", InputTrigger ),
	DEFINE_INPUTFUNC( FIELD_VOID, "CancelPending", InputCancelPending ),

	// Outputs
	DEFINE_OUTPUT( m_OnSpawn, "OnSpawn" ),
	DEFINE_OUTPUT( m_Output[0], "OnTrigger1" ),
	DEFINE_OUTPUT( m_Output[1], "OnTrigger2" ),
	DEFINE_OUTPUT( m_Output[2], "OnTrigger3" ),
	DEFINE_OUTPUT( m_Output[3], "OnTrigger4" ),
	DEFINE_OUTPUT( m_Output[4], "OnTrigger5" ),
	DEFINE_OUTPUT( m_Output[5], "OnTrigger6" ),
	DEFINE_OUTPUT( m_Output[6], "OnTrigger7" ),
	DEFINE_OUTPUT( m_Output[7], "OnTrigger8" ),

END_DATADESC()

CLogicRandomOutputs::CLogicRandomOutputs( void )
	: m_bDisabled( false ),
	  m_bWaitForRefire( false )
{
	memset( m_flOnTriggerChance, 0, sizeof( m_flOnTriggerChance ) );
}

bool CLogicRandomOutputs::KeyValue( const char *szKeyName, const char *szValue )
{
	if ( szValue && szValue[0] && !Q_strnicmp( szKeyName, "OnTriggerChance", 15 ) )
	{
		for ( int i = 0; i < NUM_RANDOM_OUTPUTS; i++ )
		{
			char szBuf[32];
			Q_snprintf( szBuf, sizeof( szBuf ), "OnTriggerChance%d", i );
			if ( FStrEq( szKeyName, szBuf ) )
			{
				m_flOnTriggerChance[i] = (float)Q_atof( szValue );
				return true;
			}
		}
	}

	return BaseClass::KeyValue( szKeyName, szValue );
}

bool CLogicRandomOutputs::GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen )
{
	if ( !Q_strnicmp( szKeyName, "OnTriggerChance", 15 ) )
	{
		for ( int i = 0; i < NUM_RANDOM_OUTPUTS; i++ )
		{
			char szBuf[32];
			Q_snprintf( szBuf, sizeof( szBuf ), "OnTriggerChance%d", i );
			if ( FStrEq( szKeyName, szBuf ) )
			{
				Q_snprintf( szValue, iMaxLen, "%f", m_flOnTriggerChance[i] );
				return true;
			}
		}
	}

	return BaseClass::GetKeyValue( szKeyName, szValue, iMaxLen );
}

void CLogicRandomOutputs::Activate()
{
	BaseClass::Activate();

	if ( m_OnSpawn.NumberOfElements() > 0 )
	{
		SetNextThink( gpGlobals->curtime + 0.01f );
	}
}

void CLogicRandomOutputs::Think()
{
	m_OnSpawn.FireOutput( this, this );

	if ( m_spawnflags & SF_REMOVE_ON_FIRE )
	{
		UTIL_Remove( this );
	}
}

void CLogicRandomOutputs::InputEnable( inputdata_t &inputdata )
{
	m_bDisabled = false;
}

void CLogicRandomOutputs::InputEnableRefire( inputdata_t &inputdata )
{
	m_bWaitForRefire = false;
}

void CLogicRandomOutputs::InputCancelPending( inputdata_t &inputdata )
{
	g_EventQueue.CancelEvents( this );
	m_bWaitForRefire = false;
}

void CLogicRandomOutputs::InputDisable( inputdata_t &inputdata )
{
	m_bDisabled = true;
}

void CLogicRandomOutputs::InputToggle( inputdata_t &inputdata )
{
	m_bDisabled = !m_bDisabled;
}

void CLogicRandomOutputs::InputTrigger( inputdata_t &inputdata )
{
	if ( !m_bDisabled && !m_bWaitForRefire )
	{
		for ( int i = 0; i < NUM_RANDOM_OUTPUTS; i++ )
		{
			if ( RandomFloat() <= m_flOnTriggerChance[i] )
			{
				m_Output[i].FireOutput( inputdata.pActivator, this );
			}
		}

		if ( m_spawnflags & SF_REMOVE_ON_FIRE )
		{
			UTIL_Remove( this );
		}
		else if ( !( m_spawnflags & SF_ALLOW_FAST_RETRIGGER ) )
		{
			float fMaxDelay = 0.0f;
			for ( int i = 0; i < NUM_RANDOM_OUTPUTS; i++ )
			{
				fMaxDelay = MAX( fMaxDelay, m_Output[i].GetMaxDelay() );
			}
			if ( fMaxDelay > 0.0f )
			{
				m_bWaitForRefire = true;
				g_EventQueue.AddEvent( this, "EnableRefire", fMaxDelay + 0.001f, this, this );
			}
		}
	}
}
