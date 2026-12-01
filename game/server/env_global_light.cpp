//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Global dynamic orthographic sunlight entity (env_global_light)
//
//=============================================================================//

#include "cbase.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

class CGlobalLight : public CBaseEntity
{
public:
	DECLARE_CLASS( CGlobalLight, CBaseEntity );

	CGlobalLight();

	void Spawn( void );
	bool KeyValue( const char *szKeyName, const char *szValue );
	virtual bool GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen );
	int UpdateTransmitState();

	// Inputs
	void InputSetAngles( inputdata_t &inputdata );
	void InputEnable( inputdata_t &inputdata );
	void InputDisable( inputdata_t &inputdata );
	void InputSetTexture( inputdata_t &inputdata );
	void InputSetEnableShadows( inputdata_t &inputdata );
	void InputSetLightColor( inputdata_t &inputdata );
	void InputSetBrightness( inputdata_t &inputdata );
	void InputSetColorTransitionTime( inputdata_t &inputdata );
	void InputSetXOffset( inputdata_t &inputdata ) { m_flEastOffset = inputdata.value.Float(); }
	void InputSetYOffset( inputdata_t &inputdata ) { m_flForwardOffset = inputdata.value.Float(); }
	void InputSetOrthoSize( inputdata_t &inputdata ) { m_flOrthoSize = inputdata.value.Float(); }
	void InputSetDistance( inputdata_t &inputdata ) { m_flSunDistance = inputdata.value.Float(); }
	void InputSetFOV( inputdata_t &inputdata ) { m_flFOV = inputdata.value.Float(); }
	void InputSetNearZDistance( inputdata_t &inputdata ) { m_flNearZ = inputdata.value.Float(); }
	void InputSetNorthOffset( inputdata_t &inputdata ) { m_flNorthOffset = inputdata.value.Float(); }

	virtual int ObjectCaps( void ) { return BaseClass::ObjectCaps() & ~FCAP_ACROSS_TRANSITION; }

	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

private:
	CNetworkVector( m_shadowDirection );
	CNetworkVar( bool, m_bEnabled );
	CNetworkString( m_TextureName, MAX_PATH );
	CNetworkVar( int, m_nSpotlightTextureFrame );
	CNetworkColor32( m_LightColor );
	CNetworkVar( float, m_flBrightnessScale );
	CNetworkVar( float, m_flColorTransitionTime );
	CNetworkVar( float, m_flSunDistance );
	CNetworkVar( float, m_flFOV );
	CNetworkVar( float, m_flNearZ );
	CNetworkVar( float, m_flNorthOffset );
	CNetworkVar( float, m_flEastOffset );
	CNetworkVar( float, m_flForwardOffset );
	CNetworkVar( float, m_flOrthoSize );
	CNetworkVar( bool, m_bEnableShadows );
};

LINK_ENTITY_TO_CLASS( env_global_light, CGlobalLight );
LINK_ENTITY_TO_CLASS( env_cascade_light, CGlobalLight );

BEGIN_DATADESC( CGlobalLight )

	DEFINE_KEYFIELD( m_bEnabled,				FIELD_BOOLEAN, "enabled" ),
	DEFINE_AUTO_ARRAY_KEYFIELD( m_TextureName,	FIELD_CHARACTER, "texturename" ),
	DEFINE_KEYFIELD( m_nSpotlightTextureFrame,	FIELD_INTEGER, "textureframe" ),
	DEFINE_KEYFIELD( m_flSunDistance,			FIELD_FLOAT, "distance" ),
	DEFINE_KEYFIELD( m_flFOV,					FIELD_FLOAT, "fov" ),
	DEFINE_KEYFIELD( m_flNearZ,					FIELD_FLOAT, "nearz" ),
	DEFINE_KEYFIELD( m_flNorthOffset,			FIELD_FLOAT, "northoffset" ),
	DEFINE_KEYFIELD( m_flEastOffset,			FIELD_FLOAT, "eastoffset" ),
	DEFINE_KEYFIELD( m_flForwardOffset,			FIELD_FLOAT, "forwardoffset" ),
	DEFINE_KEYFIELD( m_flOrthoSize,				FIELD_FLOAT, "orthosize" ),
	DEFINE_KEYFIELD( m_bEnableShadows,			FIELD_BOOLEAN, "enableshadows" ),
	DEFINE_FIELD( m_LightColor,					FIELD_COLOR32 ),
	DEFINE_KEYFIELD( m_flBrightnessScale,		FIELD_FLOAT, "brightnessscale" ),
	DEFINE_KEYFIELD( m_flColorTransitionTime,	FIELD_FLOAT, "colortransitiontime" ),
	DEFINE_FIELD( m_shadowDirection,			FIELD_VECTOR ),

	// Inputs
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetXOffset", InputSetXOffset ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetYOffset", InputSetYOffset ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetOrthoSize", InputSetOrthoSize ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetDistance", InputSetDistance ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetFOV", InputSetFOV ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetNearZDistance", InputSetNearZDistance ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetNorthOffset", InputSetNorthOffset ),
	DEFINE_INPUTFUNC( FIELD_COLOR32, "LightColor", InputSetLightColor ),
	DEFINE_INPUTFUNC( FIELD_STRING, "SetAngles", InputSetAngles ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Enable", InputEnable ),
	DEFINE_INPUTFUNC( FIELD_VOID, "Disable", InputDisable ),
	DEFINE_INPUTFUNC( FIELD_STRING, "SetTexture", InputSetTexture ),
	DEFINE_INPUTFUNC( FIELD_BOOLEAN, "EnableShadows", InputSetEnableShadows ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetBrightness", InputSetBrightness ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "LightColorScale", InputSetBrightness ),
	DEFINE_INPUTFUNC( FIELD_FLOAT, "SetColorTransitionTime", InputSetColorTransitionTime ),

END_DATADESC()

IMPLEMENT_SERVERCLASS_ST_NOBASE( CGlobalLight, DT_GlobalLight )
	SendPropVector( SENDINFO( m_shadowDirection ), -1, SPROP_NOSCALE ),
	SendPropBool( SENDINFO( m_bEnabled ) ),
	SendPropString( SENDINFO( m_TextureName ) ),
	SendPropInt( SENDINFO( m_nSpotlightTextureFrame ) ),
	SendPropInt( SENDINFO( m_LightColor ), 32, SPROP_UNSIGNED, SendProxy_Color32ToInt ),
	SendPropFloat( SENDINFO( m_flBrightnessScale ) ),
	SendPropFloat( SENDINFO( m_flColorTransitionTime ) ),
	SendPropFloat( SENDINFO( m_flSunDistance ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flFOV ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flNearZ ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flNorthOffset ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flEastOffset ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flForwardOffset ), 0, SPROP_NOSCALE ),
	SendPropFloat( SENDINFO( m_flOrthoSize ), 0, SPROP_NOSCALE ),
	SendPropBool( SENDINFO( m_bEnableShadows ) ),
END_SEND_TABLE()

CGlobalLight::CGlobalLight()
{
	Q_strncpy( m_TextureName.GetForModify(), "effects/flashlight001", MAX_PATH );
	m_shadowDirection.Init( 0.2f, 0.2f, -1.0f );
	m_LightColor.Init( 255, 255, 255, 255 );
	m_flColorTransitionTime = 0.5f;
	m_flSunDistance = 10000.0f;
	m_flFOV = 5.0f;
	m_flNearZ = 4.0f;
	m_flNorthOffset = 0.0f;
	m_flEastOffset = 0.0f;
	m_flForwardOffset = 0.0f;
	m_bEnableShadows = false;
	m_nSpotlightTextureFrame = 0;
	m_flBrightnessScale = 1.0f;
	m_flOrthoSize = 1000.0f;
	m_bEnabled = true;
}

int CGlobalLight::UpdateTransmitState()
{
	return SetTransmitState( FL_EDICT_ALWAYS );
}

bool CGlobalLight::KeyValue( const char *szKeyName, const char *szValue )
{
	if ( FStrEq( szKeyName, "lightcolor" ) || FStrEq( szKeyName, "color" ) )
	{
		float tmp[4] = { 255.0f, 255.0f, 255.0f, 255.0f };
		UTIL_StringToFloatArray( tmp, 4, szValue );

		m_LightColor.SetR( (byte)clamp( (int)tmp[0], 0, 255 ) );
		m_LightColor.SetG( (byte)clamp( (int)tmp[1], 0, 255 ) );
		m_LightColor.SetB( (byte)clamp( (int)tmp[2], 0, 255 ) );
		m_LightColor.SetA( (byte)clamp( (int)tmp[3], 0, 255 ) );
		return true;
	}
	else if ( FStrEq( szKeyName, "angles" ) )
	{
		QAngle angles;
		UTIL_StringToVector( angles.Base(), szValue );
		if ( angles == vec3_angle )
		{
			angles.Init( 80.0f, 30.0f, 0.0f );
		}
		Vector vForward;
		AngleVectors( angles, &vForward );
		m_shadowDirection = vForward;
		return true;
	}
	else if ( FStrEq( szKeyName, "texturename" ) )
	{
		Q_strncpy( m_TextureName.GetForModify(), szValue, MAX_PATH );
		return true;
	}
	else if ( FStrEq( szKeyName, "StartDisabled" ) )
	{
		m_bEnabled.Set( atoi( szValue ) <= 0 );
		return true;
	}
	else if ( FStrEq( szKeyName, "maxshadowdistance" ) )
	{
		float flDist = (float)atof( szValue );
		if ( flDist > 64.0f )
			m_flOrthoSize = flDist;
		return true;
	}
	else if ( FStrEq( szKeyName, "shadowdirection" ) )
	{
		Vector vDir;
		UTIL_StringToVector( vDir.Base(), szValue );
		if ( vDir.LengthSqr() > 1e-4f )
		{
			VectorNormalize( vDir );
			m_shadowDirection = vDir;
		}
		return true;
	}

	return BaseClass::KeyValue( szKeyName, szValue );
}

bool CGlobalLight::GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen )
{
	if ( FStrEq( szKeyName, "color" ) || FStrEq( szKeyName, "lightcolor" ) )
	{
		Q_snprintf( szValue, iMaxLen, "%d %d %d %d", m_LightColor.GetR(), m_LightColor.GetG(), m_LightColor.GetB(), m_LightColor.GetA() );
		return true;
	}
	else if ( FStrEq( szKeyName, "texturename" ) )
	{
		Q_snprintf( szValue, iMaxLen, "%s", m_TextureName.Get() );
		return true;
	}
	else if ( FStrEq( szKeyName, "StartDisabled" ) )
	{
		Q_snprintf( szValue, iMaxLen, "%d", !m_bEnabled.Get() );
		return true;
	}
	return BaseClass::GetKeyValue( szKeyName, szValue, iMaxLen );
}

void CGlobalLight::Spawn( void )
{
	Precache();
	SetSolid( SOLID_NONE );
	if ( ClassMatches( "env_cascade_light" ) )
	{
		m_bEnableShadows = true;
	}
}

void CGlobalLight::InputSetAngles( inputdata_t &inputdata )
{
	QAngle angles;
	UTIL_StringToVector( angles.Base(), inputdata.value.String() );

	Vector vTemp;
	AngleVectors( angles, &vTemp );
	m_shadowDirection = vTemp;
}

void CGlobalLight::InputEnable( inputdata_t &inputdata )
{
	m_bEnabled = true;
}

void CGlobalLight::InputDisable( inputdata_t &inputdata )
{
	m_bEnabled = false;
}

void CGlobalLight::InputSetTexture( inputdata_t &inputdata )
{
	Q_strncpy( m_TextureName.GetForModify(), inputdata.value.String(), MAX_PATH );
}

void CGlobalLight::InputSetEnableShadows( inputdata_t &inputdata )
{
	m_bEnableShadows = inputdata.value.Bool();
}

void CGlobalLight::InputSetLightColor( inputdata_t &inputdata )
{
	m_LightColor = inputdata.value.Color32();
}

void CGlobalLight::InputSetBrightness( inputdata_t &inputdata )
{
	m_flBrightnessScale = inputdata.value.Float();
}

void CGlobalLight::InputSetColorTransitionTime( inputdata_t &inputdata )
{
	m_flColorTransitionTime = inputdata.value.Float();
}
