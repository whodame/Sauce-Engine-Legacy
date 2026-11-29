//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Entity that allows level designer control over post-processing parameters.
//
//=============================================================================//

#include "cbase.h"
#include "postprocesscontroller.h"
#include "entityinput.h"
#include "entityoutput.h"
#include "eventqueue.h"
#include "player.h"
#include "world.h"
#include "ndebugoverlay.h"
#include "triggers.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static CPostProcessSystem s_PostProcessSystem( "PostProcessSystem" );

CPostProcessSystem *PostProcessSystem()
{
	return &s_PostProcessSystem;
}

LINK_ENTITY_TO_CLASS( postprocess_controller, CPostProcessController );

BEGIN_DATADESC( CPostProcessController )
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_FADE_TIME ],					FIELD_FLOAT, "fadetime" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_LOCAL_CONTRAST_STRENGTH ],		FIELD_FLOAT, "localcontraststrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_LOCAL_CONTRAST_EDGE_STRENGTH ],FIELD_FLOAT, "localcontrastedgestrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_VIGNETTE_START ],				FIELD_FLOAT, "vignettestart" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_VIGNETTE_END ],				FIELD_FLOAT, "vignetteend" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_VIGNETTE_BLUR_STRENGTH ],		FIELD_FLOAT, "vignetteblurstrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_FADE_TO_BLACK_STRENGTH ],		FIELD_FLOAT, "fadetoblackstrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_DEPTH_BLUR_FOCAL_DISTANCE ],	FIELD_FLOAT, "depthblurfocaldistance" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_DEPTH_BLUR_STRENGTH ],			FIELD_FLOAT, "depthblurstrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_SCREEN_BLUR_STRENGTH ],		FIELD_FLOAT, "screenblurstrength" ),
	DEFINE_KEYFIELD( m_flPostProcessParameters[ PPPN_FILM_GRAIN_STRENGTH ],			FIELD_FLOAT, "filmgrainstrength" ),

	// Inputs
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFadeTime", InputSetFadeTime ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetLocalContrastStrength", InputSetLocalContrastStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetLocalContrastEdgeStrength", InputSetLocalContrastEdgeStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetVignetteStart", InputSetVignetteStart ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetVignetteEnd", InputSetVignetteEnd ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetVignetteBlurStrength", InputSetVignetteBlurStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFadeToBlackStrength", InputSetFadeToBlackStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetDepthBlurFocalDistance", InputSetDepthBlurFocalDistance ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetDepthBlurStrength", InputSetDepthBlurStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetScreenBlurStrength", InputSetScreenBlurStrength ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFilmGrainStrength", InputSetFilmGrainStrength ),
	DEFINE_INPUTFUNC( FIELD_VOID, "TurnOn", InputTurnOn ),
	DEFINE_INPUTFUNC( FIELD_VOID, "TurnOff", InputTurnOff ),
END_DATADESC()

IMPLEMENT_SERVERCLASS_ST( CPostProcessController, DT_PostProcessController )
	SendPropArray3( SENDINFO_ARRAY3( m_flPostProcessParameters ), SendPropFloat( SENDINFO_ARRAY( m_flPostProcessParameters ) ) ),
	SendPropBool( SENDINFO( m_bMaster ) ),
END_SEND_TABLE()

CPostProcessController::CPostProcessController()
{
	m_bMaster = false;
	for ( int i = 0; i < POST_PROCESS_PARAMETER_COUNT; ++i )
	{
		m_flPostProcessParameters.Set( i, 0.0f );
	}
	m_flPostProcessParameters.Set( PPPN_VIGNETTE_START, 0.8f );
	m_flPostProcessParameters.Set( PPPN_VIGNETTE_END, 1.1f );
}

CPostProcessController::~CPostProcessController()
{
}

void CPostProcessController::Spawn()
{
	BaseClass::Spawn();
	m_bMaster = IsMaster();
}

int CPostProcessController::UpdateTransmitState()
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}

void CPostProcessController::InputSetFadeTime( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_FADE_TIME, inputdata.value.Float() );
}

void CPostProcessController::InputSetLocalContrastStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_LOCAL_CONTRAST_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetLocalContrastEdgeStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_LOCAL_CONTRAST_EDGE_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetVignetteStart( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_VIGNETTE_START, inputdata.value.Float() );
}

void CPostProcessController::InputSetVignetteEnd( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_VIGNETTE_END, inputdata.value.Float() );
}

void CPostProcessController::InputSetVignetteBlurStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_VIGNETTE_BLUR_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetFadeToBlackStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_FADE_TO_BLACK_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetDepthBlurFocalDistance( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_DEPTH_BLUR_FOCAL_DISTANCE, inputdata.value.Float() );
}

void CPostProcessController::InputSetDepthBlurStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_DEPTH_BLUR_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetScreenBlurStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_SCREEN_BLUR_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputSetFilmGrainStrength( inputdata_t &inputdata )
{
	m_flPostProcessParameters.Set( PPPN_FILM_GRAIN_STRENGTH, inputdata.value.Float() );
}

void CPostProcessController::InputTurnOn( inputdata_t &inputdata )
{
	// Accepted for CS:GO / L4D2 / Portal 2 map compatibility
}

void CPostProcessController::InputTurnOff( inputdata_t &inputdata )
{
	// Accepted for CS:GO / L4D2 / Portal 2 map compatibility
}

void CPostProcessSystem::LevelInitPreEntity()
{
	m_hMasterController = NULL;
	ListenForGameEvent( "round_start" );
}

void CPostProcessSystem::InitMasterController()
{
	CPostProcessController *pController = NULL;

	do
	{
		pController = dynamic_cast<CPostProcessController *>( gEntList.FindEntityByClassname( pController, "postprocess_controller" ) );
		if ( pController )
		{
			if ( m_hMasterController.Get() == NULL || pController->IsMaster() )
			{
				m_hMasterController = pController;
			}
		}
	} while ( pController );
}

void CPostProcessSystem::FireGameEvent( IGameEvent *pEvent )
{
	InitMasterController();
}

void CPostProcessSystem::LevelInitPostEntity()
{
	InitMasterController();

	if ( gpGlobals->maxClients == 1 )
	{
		CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
		if ( pPlayer && ( pPlayer->m_hPostProcessCtrl.Get() == NULL ) )
		{
			pPlayer->InitPostProcessController();
		}
	}
}
