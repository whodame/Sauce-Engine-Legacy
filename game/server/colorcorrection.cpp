//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Color correction entity and master controller system.
//
//===========================================================================//

#include "cbase.h"
#include "colorcorrection.h"
#include "player.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define COLOR_CORRECTION_ENT_THINK_RATE TICK_INTERVAL

static const char *s_pFadeInContextThink = "ColorCorrectionFadeInThink";
static const char *s_pFadeOutContextThink = "ColorCorrectionFadeOutThink";

LINK_ENTITY_TO_CLASS( color_correction, CColorCorrection );

BEGIN_DATADESC( CColorCorrection )

	DEFINE_THINKFUNC( FadeInThink ),
	DEFINE_THINKFUNC( FadeOutThink ),

	DEFINE_FIELD( m_flCurWeight,			FIELD_FLOAT ),
	DEFINE_FIELD( m_flTimeStartFadeIn,		FIELD_FLOAT ),
	DEFINE_FIELD( m_flTimeStartFadeOut,		FIELD_FLOAT ),
	DEFINE_FIELD( m_flStartFadeInWeight,	FIELD_FLOAT ),
	DEFINE_FIELD( m_flStartFadeOutWeight,	FIELD_FLOAT ),

	DEFINE_KEYFIELD( m_MinFalloff,			FIELD_FLOAT,	"minfalloff" ),
	DEFINE_KEYFIELD( m_MaxFalloff,			FIELD_FLOAT,	"maxfalloff" ),
	DEFINE_KEYFIELD( m_flMaxWeight,			FIELD_FLOAT,	"maxweight" ),
	DEFINE_KEYFIELD( m_flFadeInDuration,	FIELD_FLOAT,	"fadeInDuration" ),
	DEFINE_KEYFIELD( m_flFadeOutDuration,	FIELD_FLOAT,	"fadeOutDuration" ),
	DEFINE_KEYFIELD( m_lookupFilename,		FIELD_STRING,	"filename" ),

	DEFINE_KEYFIELD( m_bEnabled,			FIELD_BOOLEAN,	"enabled" ),
	DEFINE_KEYFIELD( m_bStartDisabled,		FIELD_BOOLEAN,	"StartDisabled" ),
	DEFINE_KEYFIELD( m_bExclusive,			FIELD_BOOLEAN,	"exclusive" ),

	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFadeInDuration", InputSetFadeInDuration ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFadeOutDuration", InputSetFadeOutDuration ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetMinFalloff", InputSetMinFalloff ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetMaxFalloff", InputSetMaxFalloff ),

END_DATADESC()

extern void SendProxy_Origin( const SendProp *pProp, const void *pStruct, const void *pData, DVariant *pOut, int iElement, int objectID );
IMPLEMENT_SERVERCLASS_ST_NOBASE( CColorCorrection, DT_ColorCorrection )
	SendPropVector( SENDINFO( m_vecOrigin ), -1, SPROP_NOSCALE, 0.0f, HIGH_DEFAULT, SendProxy_Origin ),
	SendPropFloat( SENDINFO( m_MinFalloff ) ),
	SendPropFloat( SENDINFO( m_MaxFalloff ) ),
	SendPropFloat( SENDINFO( m_flCurWeight ) ),
	SendPropFloat( SENDINFO( m_flMaxWeight ) ),
	SendPropFloat( SENDINFO( m_flFadeInDuration ) ),
	SendPropFloat( SENDINFO( m_flFadeOutDuration ) ),
	SendPropString( SENDINFO( m_netlookupFilename ) ),
	SendPropBool( SENDINFO( m_bEnabled ) ),
	SendPropBool( SENDINFO( m_bMaster ) ),
	SendPropBool( SENDINFO( m_bClientSide ) ),
	SendPropBool( SENDINFO( m_bExclusive ) ),
END_SEND_TABLE()

CColorCorrection::CColorCorrection() : BaseClass()
{
	m_bEnabled = true;
	m_bStartDisabled = false;
	m_MinFalloff = 0.0f;
	m_MaxFalloff = 1000.0f;
	m_flMaxWeight = 1.0f;
	m_flCurWeight.Set( 0.0f );
	m_flFadeInDuration = 0.0f;
	m_flFadeOutDuration = 0.0f;
	m_flStartFadeInWeight = 0.0f;
	m_flStartFadeOutWeight = 0.0f;
	m_flTimeStartFadeIn = 0.0f;
	m_flTimeStartFadeOut = 0.0f;
	m_netlookupFilename.GetForModify()[0] = 0;
	m_lookupFilename = NULL_STRING;
	m_bMaster = false;
	m_bClientSide = false;
	m_bExclusive = false;
}

int CColorCorrection::UpdateTransmitState()
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}

void CColorCorrection::Spawn( void )
{
	AddEFlags( EFL_FORCE_CHECK_TRANSMIT | EFL_DIRTY_ABSTRANSFORM );
	Precache();
	SetSolid( SOLID_NONE );

	SetContextThink( &CColorCorrection::FadeInThink, TICK_NEVER_THINK, s_pFadeInContextThink );
	SetContextThink( &CColorCorrection::FadeOutThink, TICK_NEVER_THINK, s_pFadeOutContextThink );

	if ( m_bStartDisabled )
	{
		m_bEnabled = false;
		m_flCurWeight.Set( 0.0f );
	}
	else
	{
		m_bEnabled = true;
		m_flCurWeight.Set( m_flMaxWeight.Get() );
	}

	BaseClass::Spawn();
}

void CColorCorrection::Activate( void )
{
	BaseClass::Activate();

	m_bMaster = IsMaster();
	m_bClientSide = IsClientSide();
	Q_strncpy( m_netlookupFilename.GetForModify(), STRING( m_lookupFilename ), MAX_PATH );
}

void CColorCorrection::FadeIn( void )
{
	if ( m_bClientSide || ( m_bEnabled && m_flCurWeight >= m_flMaxWeight ) )
		return;

	m_bEnabled = true;
	m_flTimeStartFadeIn = gpGlobals->curtime;
	m_flStartFadeInWeight = m_flCurWeight;
	SetNextThink( gpGlobals->curtime + COLOR_CORRECTION_ENT_THINK_RATE, s_pFadeInContextThink );
}

void CColorCorrection::FadeOut( void )
{
	if ( m_bClientSide || ( !m_bEnabled && m_flCurWeight <= 0.0f ) )
		return;

	m_bEnabled = false;
	m_flTimeStartFadeOut = gpGlobals->curtime;
	m_flStartFadeOutWeight = m_flCurWeight;
	SetNextThink( gpGlobals->curtime + COLOR_CORRECTION_ENT_THINK_RATE, s_pFadeOutContextThink );
}

void CColorCorrection::FadeInThink( void )
{
	if ( m_flFadeInDuration <= 0.0f ||
		 m_flCurWeight >= m_flMaxWeight ||
		 !m_bEnabled ||
		 m_flMaxWeight == 0.0f ||
		 m_flStartFadeInWeight >= m_flMaxWeight )
	{
		SetNextThink( TICK_NEVER_THINK, s_pFadeInContextThink );
		return;
	}

	float flTimeToFade = m_flFadeInDuration;
	if ( m_flStartFadeInWeight > 0.0f )
	{
		float flWeightRatio = clamp( m_flStartFadeInWeight / m_flMaxWeight, 0.0f, 0.99f );
		flTimeToFade = m_flFadeInDuration * ( 1.0f - flWeightRatio );
	}

	Assert( flTimeToFade > 0.0f );
	float flFadeRatio = clamp( ( gpGlobals->curtime - m_flTimeStartFadeIn ) / flTimeToFade, 0.0f, 1.0f );
	m_flStartFadeInWeight = clamp( m_flStartFadeInWeight, 0.0f, 1.0f );

	m_flCurWeight = Lerp( flFadeRatio, m_flStartFadeInWeight, m_flMaxWeight.Get() );

	SetNextThink( gpGlobals->curtime + COLOR_CORRECTION_ENT_THINK_RATE, s_pFadeInContextThink );
}

void CColorCorrection::FadeOutThink( void )
{
	if ( m_flFadeOutDuration <= 0.0f ||
		 m_flCurWeight <= 0.0f ||
		 m_bEnabled ||
		 m_flMaxWeight == 0.0f ||
		 m_flStartFadeOutWeight <= 0.0f )
	{
		SetNextThink( TICK_NEVER_THINK, s_pFadeOutContextThink );
		return;
	}

	float flTimeToFade = m_flFadeOutDuration;
	if ( m_flStartFadeOutWeight < m_flMaxWeight )
	{
		float flWeightRatio = clamp( m_flStartFadeOutWeight / m_flMaxWeight, 0.01f, 1.0f );
		flTimeToFade = m_flFadeOutDuration * flWeightRatio;
	}

	Assert( flTimeToFade > 0.0f );
	float flFadeRatio = clamp( ( gpGlobals->curtime - m_flTimeStartFadeOut ) / flTimeToFade, 0.0f, 1.0f );
	m_flStartFadeOutWeight = clamp( m_flStartFadeOutWeight, 0.0f, 1.0f );

	m_flCurWeight = Lerp( 1.0f - flFadeRatio, 0.0f, m_flStartFadeOutWeight );

	SetNextThink( gpGlobals->curtime + COLOR_CORRECTION_ENT_THINK_RATE, s_pFadeOutContextThink );
}

void CColorCorrection::InputEnable( inputdata_t &inputdata )
{
	m_bEnabled = true;

	if ( m_flFadeInDuration > 0.0f )
	{
		FadeIn();
	}
	else
	{
		m_flCurWeight = m_flMaxWeight;
	}
}

void CColorCorrection::InputDisable( inputdata_t &inputdata )
{
	m_bEnabled = false;

	if ( m_flFadeOutDuration > 0.0f )
	{
		FadeOut();
	}
	else
	{
		m_flCurWeight = 0.0f;
	}
}

void CColorCorrection::InputSetFadeInDuration( inputdata_t &inputdata )
{
	m_flFadeInDuration = inputdata.value.Float();
}

void CColorCorrection::InputSetFadeOutDuration( inputdata_t &inputdata )
{
	m_flFadeOutDuration = inputdata.value.Float();
}

void CColorCorrection::InputSetMinFalloff( inputdata_t &inputdata )
{
	m_MinFalloff = inputdata.value.Float();
}

void CColorCorrection::InputSetMaxFalloff( inputdata_t &inputdata )
{
	m_MaxFalloff = inputdata.value.Float();
}

static CColorCorrectionSystem s_ColorCorrectionSystem( "ColorCorrectionSystem" );

CColorCorrectionSystem *ColorCorrectionSystem( void )
{
	return &s_ColorCorrectionSystem;
}

void CColorCorrectionSystem::LevelInitPreEntity( void )
{
	m_hMasterController = NULL;
	ListenForGameEvent( "round_start" );
}

void CColorCorrectionSystem::InitMasterController( void )
{
	CColorCorrection *pColorCorrection = NULL;
	do
	{
		pColorCorrection = static_cast<CColorCorrection *>( gEntList.FindEntityByClassname( pColorCorrection, "color_correction" ) );
		if ( pColorCorrection )
		{
			if ( m_hMasterController.Get() == NULL || pColorCorrection->IsMaster() )
			{
				m_hMasterController = pColorCorrection;
			}
		}
	} while ( pColorCorrection );
}

void CColorCorrectionSystem::FireGameEvent( IGameEvent *pEvent )
{
	InitMasterController();
}

void CColorCorrectionSystem::LevelInitPostEntity( void )
{
	InitMasterController();

	if ( gpGlobals->maxClients == 1 )
	{
		CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
		if ( pPlayer && ( pPlayer->m_hColorCorrectionCtrl.Get() == NULL ) )
		{
			pPlayer->InitColorCorrectionController();
		}
	}
}
