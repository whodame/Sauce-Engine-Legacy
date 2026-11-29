//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Color correction entity with simple radial falloff and client-side fading
//
//===========================================================================//

#include "cbase.h"
#include "c_colorcorrection.h"
#include "filesystem.h"
#include "cdll_client_int.h"
#include "colorcorrectionmgr.h"
#include "materialsystem/MaterialSystemUtil.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static ConVar mat_colcorrection_disableentities( "mat_colcorrection_disableentities", "0", FCVAR_NONE, "Disable map color-correction entities" );
static ConVar mat_colcorrection_forceentitiesclientside( "mat_colcorrection_forceentitiesclientside", "0", FCVAR_CHEAT, "Forces color correction entities to be updated on the client" );

IMPLEMENT_CLIENTCLASS_DT( C_ColorCorrection, DT_ColorCorrection, CColorCorrection )
	RecvPropVector( RECVINFO( m_vecOrigin ) ),
	RecvPropFloat( RECVINFO( m_minFalloff ) ),
	RecvPropFloat( RECVINFO( m_maxFalloff ) ),
	RecvPropFloat( RECVINFO( m_flCurWeight ) ),
	RecvPropFloat( RECVINFO( m_flMaxWeight ) ),
	RecvPropFloat( RECVINFO( m_flFadeInDuration ) ),
	RecvPropFloat( RECVINFO( m_flFadeOutDuration ) ),
	RecvPropString( RECVINFO( m_netLookupFilename ) ),
	RecvPropBool( RECVINFO( m_bEnabled ) ),
	RecvPropBool( RECVINFO( m_bMaster ) ),
	RecvPropBool( RECVINFO( m_bClientSide ) ),
	RecvPropBool( RECVINFO( m_bExclusive ) ),
END_RECV_TABLE()

C_ColorCorrection::C_ColorCorrection()
{
	m_vecOrigin.Init();
	m_minFalloff = -1.0f;
	m_maxFalloff = -1.0f;
	m_flFadeInDuration = 0.0f;
	m_flFadeOutDuration = 0.0f;
	m_flCurWeight = 0.0f;
	m_flMaxWeight = 1.0f;
	m_netLookupFilename[0] = '\0';
	m_bEnabled = false;
	m_bMaster = false;
	m_bClientSide = false;
	m_bExclusive = false;
	m_CCHandle = INVALID_CLIENT_CCHANDLE;
	m_bFadingIn = false;
	m_flFadeStartWeight = 0.0f;
	m_flFadeStartTime = 0.0f;
	m_flFadeDuration = 0.0f;
}

C_ColorCorrection::~C_ColorCorrection()
{
	g_pColorCorrectionMgr->RemoveColorCorrectionEntity( this, m_CCHandle );
}

bool C_ColorCorrection::IsClientSide() const
{
	return m_bClientSide || mat_colcorrection_forceentitiesclientside.GetBool();
}

void C_ColorCorrection::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );

	if ( updateType == DATA_UPDATE_CREATED )
	{
		if ( m_CCHandle == INVALID_CLIENT_CCHANDLE && m_netLookupFilename[0] )
		{
			char cleanName[MAX_PATH];
			V_StripExtension( m_netLookupFilename, cleanName, sizeof( cleanName ) );
			char name[MAX_PATH];
			Q_snprintf( name, sizeof( name ), "%s_%d", cleanName, entindex() );

			m_CCHandle = g_pColorCorrectionMgr->AddColorCorrectionEntity( this, name, m_netLookupFilename );
		}
	}
}

bool C_ColorCorrection::ShouldDraw()
{
	return false;
}

void C_ColorCorrection::Update( C_BasePlayer *pPlayer, float ccScale )
{
	if ( m_CCHandle == INVALID_CLIENT_CCHANDLE )
		return;

	if ( mat_colcorrection_disableentities.GetInt() )
	{
		g_pColorCorrectionMgr->SetColorCorrectionWeight( m_CCHandle, 0.0f, m_bExclusive );
		return;
	}

	if ( IsClientSide() )
	{
		m_flCurWeight = Lerp( GetFadeRatio(), m_flFadeStartWeight, m_bFadingIn ? m_flMaxWeight : 0.0f );
	}

	if ( !m_bEnabled && m_flCurWeight == 0.0f )
	{
		g_pColorCorrectionMgr->SetColorCorrectionWeight( m_CCHandle, 0.0f, m_bExclusive );
		return;
	}

	Vector playerOrigin = pPlayer->GetAbsOrigin();

	float weight = 0.0f;
	if ( ( m_minFalloff != -1.0f ) && ( m_maxFalloff != -1.0f ) && m_minFalloff != m_maxFalloff )
	{
		float dist = ( playerOrigin - m_vecOrigin ).Length();
		weight = clamp( ( dist - m_minFalloff ) / ( m_maxFalloff - m_minFalloff ), 0.0f, 1.0f );
	}

	g_pColorCorrectionMgr->SetColorCorrectionWeight( m_CCHandle, m_flCurWeight * ( 1.0f - weight ) * ccScale, m_bExclusive );
}

void C_ColorCorrection::EnableOnClient( bool bEnable, bool bSkipFade )
{
	if ( !IsClientSide() )
		return;

	m_bFadingIn = bEnable;
	m_flFadeStartWeight = m_flCurWeight;

	float flFadeTimeScale = 1.0f;
	if ( m_flMaxWeight != 0.0f )
	{
		flFadeTimeScale = m_flCurWeight / m_flMaxWeight;
	}

	if ( m_bFadingIn )
	{
		flFadeTimeScale = 1.0f - flFadeTimeScale;
	}

	if ( bSkipFade )
	{
		flFadeTimeScale = 0.0f;
	}

	StartFade( flFadeTimeScale * ( m_bFadingIn ? m_flFadeInDuration : m_flFadeOutDuration ) );
	m_flCurWeight = Lerp( GetFadeRatio(), m_flFadeStartWeight, m_bFadingIn ? m_flMaxWeight : 0.0f );
}

Vector C_ColorCorrection::GetOrigin() { return m_vecOrigin; }
float C_ColorCorrection::GetMinFalloff() { return m_minFalloff; }
float C_ColorCorrection::GetMaxFalloff() { return m_maxFalloff; }

void C_ColorCorrection::SetWeight( float fWeight )
{
	g_pColorCorrectionMgr->SetColorCorrectionWeight( m_CCHandle, fWeight, false );
}

void C_ColorCorrection::StartFade( float flDuration )
{
	m_flFadeStartTime = gpGlobals->curtime;
	m_flFadeDuration = MAX( flDuration, 0.0f );
}

float C_ColorCorrection::GetFadeRatio() const
{
	if ( m_flFadeDuration > 0.0f )
	{
		return clamp( ( gpGlobals->curtime - m_flFadeStartTime ) / m_flFadeDuration, 0.0f, 1.0f );
	}
	return 1.0f;
}

bool C_ColorCorrection::IsFadeTimeElapsed() const
{
	return ( ( gpGlobals->curtime - m_flFadeStartTime ) > m_flFadeDuration ) ||
		   ( ( gpGlobals->curtime - m_flFadeStartTime ) < 0.0f );
}

void UpdateColorCorrectionEntities( C_BasePlayer *pPlayer, float ccScale, C_ColorCorrection **pList, int listCount )
{
	for ( int i = 0; i < listCount; ++i )
	{
		if ( pList[i] )
		{
			pList[i]->Update( pPlayer, ccScale );
		}
	}
}
