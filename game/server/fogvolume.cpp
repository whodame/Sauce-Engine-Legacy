//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Fog / PostProcess / ColorCorrection FX volume entity (fog_volume)
//
//=============================================================================//

#include "cbase.h"
#include "fogvolume.h"
#include "fogcontroller.h"
#include "postprocesscontroller.h"
#include "colorcorrection.h"
#include "collisionutils.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

CUtlVector< CFogVolume * > TheFogVolumes;

ConVar fog_volume_debug( "fog_volume_debug", "0", 0, "If enabled, prints diagnostic information about the current fog volume" );

LINK_ENTITY_TO_CLASS( fog_volume, CFogVolume );

BEGIN_DATADESC( CFogVolume )

	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),

	DEFINE_KEYFIELD( m_fogName, FIELD_STRING, "FogName" ),
	DEFINE_KEYFIELD( m_postProcessName, FIELD_STRING, "PostProcessName" ),
	DEFINE_KEYFIELD( m_colorCorrectionName, FIELD_STRING, "ColorCorrectionName" ),
	DEFINE_KEYFIELD( m_bDisabled, FIELD_BOOLEAN, "StartDisabled" ),

	DEFINE_FIELD( m_hFogController, FIELD_EHANDLE ),
	DEFINE_FIELD( m_hPostProcessController, FIELD_EHANDLE ),
	DEFINE_FIELD( m_hColorCorrectionController, FIELD_EHANDLE ),

END_DATADESC()

CFogVolume *CFogVolume::FindFogVolumeForPosition( const Vector &position )
{
	CFogVolume *fogVolume = NULL;
	for ( int i = 0; i < TheFogVolumes.Count(); ++i )
	{
		fogVolume = TheFogVolumes[i];
		if ( !fogVolume )
			continue;

		Vector vecRelativeCenter;
		fogVolume->CollisionProp()->WorldToCollisionSpace( position, &vecRelativeCenter );
		if ( IsBoxIntersectingSphere( fogVolume->CollisionProp()->OBBMins(), fogVolume->CollisionProp()->OBBMaxs(), vecRelativeCenter, 1.0f ) )
		{
			break;
		}
		fogVolume = NULL;
	}

	if ( fog_volume_debug.GetBool() )
	{
		if ( fogVolume )
		{
			char fogVolumeName[256];
			fogVolumeName[0] = '\0';
			fogVolume->GetKeyValue( "targetname", fogVolumeName, sizeof( fogVolumeName ) );
			engine->Con_NPrintf( 0, "Fog Volume \"%s\" found at position (%f %f %f)", fogVolumeName, position.x, position.y, position.z );
			engine->Con_NPrintf( 1, "Fog: %s, post process: %s, color correct: %s",
				STRING( fogVolume->m_fogName ),
				STRING( fogVolume->m_postProcessName ),
				STRING( fogVolume->m_colorCorrectionName ) );
		}
		else
		{
			engine->Con_NPrintf( 0, "No Fog Volume found at given position (%f %f %f)", position.x, position.y, position.z );
		}
	}

	return fogVolume;
}

CFogVolume::CFogVolume()
	: BaseClass(),
	  m_fogName( NULL_STRING ),
	  m_postProcessName( NULL_STRING ),
	  m_colorCorrectionName( NULL_STRING ),
	  m_bDisabled( false ),
	  m_bInFogVolumesList( false )
{
}

CFogVolume::~CFogVolume()
{
	RemoveFromGlobalList();
}

void CFogVolume::Spawn( void )
{
	BaseClass::Spawn();

	SetSolid( SOLID_BSP );
	SetSolidFlags( FSOLID_NOT_SOLID );
	if ( GetModelName() != NULL_STRING )
	{
		SetModel( STRING( GetModelName() ) );
	}
}

void CFogVolume::AddToGlobalList()
{
	if ( !m_bInFogVolumesList )
	{
		TheFogVolumes.AddToTail( this );
		m_bInFogVolumesList = true;
	}
}

void CFogVolume::RemoveFromGlobalList()
{
	if ( m_bInFogVolumesList )
	{
		TheFogVolumes.FindAndRemove( this );
		m_bInFogVolumesList = false;
	}
}

void CFogVolume::InputEnable( inputdata_t &data )
{
	m_bDisabled = false;
	AddToGlobalList();
}

void CFogVolume::InputDisable( inputdata_t &data )
{
	m_bDisabled = true;
	RemoveFromGlobalList();
}

void CFogVolume::Activate()
{
	BaseClass::Activate();

	m_hFogController = ( m_fogName != NULL_STRING )
		? dynamic_cast< CFogController * >( gEntList.FindEntityByName( NULL, m_fogName ) )
		: NULL;
	m_hPostProcessController = ( m_postProcessName != NULL_STRING )
		? dynamic_cast< CPostProcessController * >( gEntList.FindEntityByName( NULL, m_postProcessName ) )
		: NULL;
	m_hColorCorrectionController = ( m_colorCorrectionName != NULL_STRING )
		? dynamic_cast< CColorCorrection * >( gEntList.FindEntityByName( NULL, m_colorCorrectionName ) )
		: NULL;

	if ( !m_bDisabled )
	{
		AddToGlobalList();
	}
}
