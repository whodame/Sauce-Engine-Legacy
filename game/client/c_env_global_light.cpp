//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side global dynamic orthographic sunlight (env_global_light)
//
//=============================================================================//

#include "cbase.h"
#include "c_baseplayer.h"
#include "tier0/vprof.h"
#include "materialsystem/itexture.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

ConVar cl_globallight_freeze( "cl_globallight_freeze", "0" );
ConVar cl_globallight_xoffset( "cl_globallight_xoffset", "0" );
ConVar cl_globallight_yoffset( "cl_globallight_yoffset", "0" );
ConVar r_csm_enabled( "r_csm_enabled", "1", FCVAR_ARCHIVE, "Enable dynamic orthographic sun / env_cascade_light shadows" );
ConVar r_csm_texel_snap( "r_csm_texel_snap", "1", FCVAR_ARCHIVE, "Snap orthographic sun shadow frustum to shadow-map texels to prevent edge swimming" );

static ConVar cl_globallight_slopescaledepthbias_shadowmap( "cl_globallight_slopescaledepthbias_shadowmap", "2.0", FCVAR_CHEAT );
static ConVar cl_globallight_shadowfiltersize( "cl_globallight_shadowfiltersize", "1.0", FCVAR_CHEAT );
static ConVar cl_globallight_depthbias_shadowmap( "cl_globallight_depthbias_shadowmap", "0.00001", FCVAR_CHEAT );
static ConVar cl_globallight_depthres( "cl_globallight_depthres", "2048", FCVAR_CHEAT );

class C_GlobalLight : public C_BaseEntity
{
public:
	DECLARE_CLASS( C_GlobalLight, C_BaseEntity );
	DECLARE_CLIENTCLASS();

	C_GlobalLight();
	virtual ~C_GlobalLight();

	void OnDataChanged( DataUpdateType_t updateType );
	void Spawn();
	bool ShouldDraw();
	void ClientThink();

private:
	Vector m_shadowDirection;
	bool m_bEnabled;
	char m_TextureName[ MAX_PATH ];
	int m_nSpotlightTextureFrame;
	CTextureReference m_SpotlightTexture;
	color32 m_LightColor;
	float m_flBrightnessScale;
	float m_flCurrentBrightnessScale;
	Vector m_CurrentLinearFloatLightColor;
	float m_flCurrentLinearFloatLightAlpha;
	float m_flColorTransitionTime;
	float m_flSunDistance;
	float m_flFOV;
	float m_flNearZ;
	float m_flNorthOffset;
	float m_flEastOffset;
	float m_flForwardOffset;
	float m_flOrthoSize;
	bool m_bEnableShadows;
	bool m_bOldEnableShadows;
	bool m_bWasSuppressingWorldLights;

	static ClientShadowHandle_t m_LocalFlashlightHandle;
};

ClientShadowHandle_t C_GlobalLight::m_LocalFlashlightHandle = CLIENTSHADOW_INVALID_HANDLE;

IMPLEMENT_CLIENTCLASS_DT( C_GlobalLight, DT_GlobalLight, CGlobalLight )
	RecvPropVector( RECVINFO( m_shadowDirection ) ),
	RecvPropBool( RECVINFO( m_bEnabled ) ),
	RecvPropString( RECVINFO( m_TextureName ) ),
	RecvPropInt( RECVINFO( m_nSpotlightTextureFrame ) ),
	RecvPropInt( RECVINFO( m_LightColor ), 0, RecvProxy_IntToColor32 ),
	RecvPropFloat( RECVINFO( m_flBrightnessScale ) ),
	RecvPropFloat( RECVINFO( m_flColorTransitionTime ) ),
	RecvPropFloat( RECVINFO( m_flSunDistance ) ),
	RecvPropFloat( RECVINFO( m_flFOV ) ),
	RecvPropFloat( RECVINFO( m_flNearZ ) ),
	RecvPropFloat( RECVINFO( m_flNorthOffset ) ),
	RecvPropFloat( RECVINFO( m_flEastOffset ) ),
	RecvPropFloat( RECVINFO( m_flForwardOffset ) ),
	RecvPropFloat( RECVINFO( m_flOrthoSize ) ),
	RecvPropBool( RECVINFO( m_bEnableShadows ) ),
END_RECV_TABLE()

C_GlobalLight::C_GlobalLight()
	: m_shadowDirection( 0.2f, 0.2f, -1.0f ),
	  m_bEnabled( false ),
	  m_nSpotlightTextureFrame( 0 ),
	  m_flBrightnessScale( 1.0f ),
	  m_flCurrentBrightnessScale( 1.0f ),
	  m_CurrentLinearFloatLightColor( 255.0f, 255.0f, 255.0f ),
	  m_flCurrentLinearFloatLightAlpha( 255.0f ),
	  m_flColorTransitionTime( 0.5f ),
	  m_flSunDistance( 10000.0f ),
	  m_flFOV( 5.0f ),
	  m_flNearZ( 4.0f ),
	  m_flNorthOffset( 0.0f ),
	  m_flEastOffset( 0.0f ),
	  m_flForwardOffset( 0.0f ),
	  m_flOrthoSize( 1000.0f ),
	  m_bEnableShadows( false ),
	  m_bOldEnableShadows( false ),
	  m_bWasSuppressingWorldLights( false )
{
	m_TextureName[0] = '\0';
	m_LightColor.r = m_LightColor.g = m_LightColor.b = m_LightColor.a = 255;
}

C_GlobalLight::~C_GlobalLight()
{
	if ( m_LocalFlashlightHandle != CLIENTSHADOW_INVALID_HANDLE )
	{
		g_pClientShadowMgr->DestroyFlashlight( m_LocalFlashlightHandle );
		m_LocalFlashlightHandle = CLIENTSHADOW_INVALID_HANDLE;
	}
	if ( m_bWasSuppressingWorldLights )
	{
		g_pClientShadowMgr->SetShadowFromWorldLightsEnabled( true );
		m_bWasSuppressingWorldLights = false;
	}
}

void C_GlobalLight::OnDataChanged( DataUpdateType_t updateType )
{
	if ( updateType == DATA_UPDATE_CREATED )
	{
		if ( m_TextureName[0] )
		{
			m_SpotlightTexture.Init( m_TextureName, TEXTURE_GROUP_OTHER, true );
		}
		m_CurrentLinearFloatLightColor.Init( m_LightColor.r, m_LightColor.g, m_LightColor.b );
		m_flCurrentLinearFloatLightAlpha = m_LightColor.a;
		m_flCurrentBrightnessScale = m_flBrightnessScale;
	}
	else if ( m_TextureName[0] )
	{
		if ( !m_SpotlightTexture.IsValid() || !FStrEq( m_SpotlightTexture->GetName(), m_TextureName ) )
		{
			m_SpotlightTexture.Init( m_TextureName, TEXTURE_GROUP_OTHER, true );
		}
	}

	BaseClass::OnDataChanged( updateType );
}

void C_GlobalLight::Spawn()
{
	BaseClass::Spawn();

	m_bOldEnableShadows = m_bEnableShadows;
	SetNextClientThink( CLIENT_THINK_ALWAYS );
}

bool C_GlobalLight::ShouldDraw()
{
	return false;
}

void C_GlobalLight::ClientThink()
{
	VPROF( "C_GlobalLight::ClientThink" );

	if ( cl_globallight_freeze.GetBool() )
	{
		return;
	}

	bool bSuppressWorldLights = false;

	if ( m_bEnabled && r_csm_enabled.GetBool() )
	{
		C_BasePlayer *pLocalPlayer = C_BasePlayer::GetLocalPlayer();
		if ( !pLocalPlayer )
			return;

		Vector vLinearFloatLightColor( m_LightColor.r, m_LightColor.g, m_LightColor.b );
		float flLinearFloatLightAlpha = m_LightColor.a;

		if ( m_CurrentLinearFloatLightColor != vLinearFloatLightColor ||
			 m_flCurrentLinearFloatLightAlpha != flLinearFloatLightAlpha ||
			 m_flCurrentBrightnessScale != m_flBrightnessScale )
		{
			if ( m_flColorTransitionTime > 0.0f )
			{
				float flColorTransitionSpeed = gpGlobals->frametime * m_flColorTransitionTime * 255.0f;

				m_CurrentLinearFloatLightColor.x = Approach( vLinearFloatLightColor.x, m_CurrentLinearFloatLightColor.x, flColorTransitionSpeed );
				m_CurrentLinearFloatLightColor.y = Approach( vLinearFloatLightColor.y, m_CurrentLinearFloatLightColor.y, flColorTransitionSpeed );
				m_CurrentLinearFloatLightColor.z = Approach( vLinearFloatLightColor.z, m_CurrentLinearFloatLightColor.z, flColorTransitionSpeed );
				m_flCurrentLinearFloatLightAlpha = Approach( flLinearFloatLightAlpha, m_flCurrentLinearFloatLightAlpha, flColorTransitionSpeed );
				m_flCurrentBrightnessScale = Approach( m_flBrightnessScale, m_flCurrentBrightnessScale, flColorTransitionSpeed );
			}
			else
			{
				m_CurrentLinearFloatLightColor = vLinearFloatLightColor;
				m_flCurrentLinearFloatLightAlpha = flLinearFloatLightAlpha;
				m_flCurrentBrightnessScale = m_flBrightnessScale;
			}
		}

		FlashlightState_t state;

		Vector vDirection = m_shadowDirection;
		if ( VectorNormalize( vDirection ) < 1e-4f )
		{
			vDirection.Init( 0.0f, 0.0f, -1.0f );
		}

		Vector vSunDirection2D = vDirection;
		vSunDirection2D.z = 0.0f;

		Vector vPos;
		QAngle EyeAngles;
		float flZNear, flZFar, flFov;
		pLocalPlayer->CalcView( vPos, EyeAngles, flZNear, flZFar, flFov );

		vPos = ( vPos + vSunDirection2D * m_flNorthOffset ) - vDirection * m_flSunDistance;
		vPos += Vector( m_flEastOffset + cl_globallight_xoffset.GetFloat(), m_flForwardOffset + cl_globallight_yoffset.GetFloat(), 0.0f );

		QAngle angAngles;
		VectorAngles( vDirection, angAngles );

		Vector vForward, vRight, vUp;
		AngleVectors( angAngles, &vForward, &vRight, &vUp );

		// Texel-snap orthographic sun shadow frustum to eliminate shadow shimmering on camera movement
		if ( m_flOrthoSize > 0.0f && r_csm_texel_snap.GetBool() )
		{
			float flShadowRes = MAX( cl_globallight_depthres.GetFloat(), 256.0f );
			float flTexelSize = ( m_flOrthoSize * 2.0f ) / flShadowRes;
			if ( flTexelSize > 1e-4f )
			{
				float fR = DotProduct( vPos, vRight );
				float fU = DotProduct( vPos, vUp );
				float fF = DotProduct( vPos, vForward );
				fR = floorf( fR / flTexelSize + 0.5f ) * flTexelSize;
				fU = floorf( fU / flTexelSize + 0.5f ) * flTexelSize;
				vPos = vRight * fR + vUp * fU + vForward * fF;
			}
		}

		state.m_fHorizontalFOVDegrees = m_flFOV;
		state.m_fVerticalFOVDegrees = m_flFOV;
		state.m_vecLightOrigin = vPos;
		BasisToQuaternion( vForward, vRight, vUp, state.m_quatOrientation );

		state.m_fQuadraticAtten = 0.0f;
		state.m_fLinearAtten = m_flSunDistance * 2.0f;
		state.m_fConstantAtten = 0.0f;
		state.m_FarZAtten = m_flSunDistance * 2.0f;

		float flAlpha = m_flCurrentLinearFloatLightAlpha * ( 1.0f / 255.0f );
		state.m_Color[0] = ( m_CurrentLinearFloatLightColor.x * ( 1.0f / 255.0f ) * flAlpha ) * m_flCurrentBrightnessScale;
		state.m_Color[1] = ( m_CurrentLinearFloatLightColor.y * ( 1.0f / 255.0f ) * flAlpha ) * m_flCurrentBrightnessScale;
		state.m_Color[2] = ( m_CurrentLinearFloatLightColor.z * ( 1.0f / 255.0f ) * flAlpha ) * m_flCurrentBrightnessScale;
		state.m_Color[3] = 0.0f;

		state.m_NearZ = MAX( m_flNearZ, 4.0f );
		state.m_FarZ = m_flSunDistance * 2.0f;
		state.m_fBrightnessScale = 2.0f;
		state.m_bGlobalLight = true;

		if ( m_flOrthoSize > 0.0f )
		{
			state.m_bOrtho = true;
			state.m_fOrthoLeft = -m_flOrthoSize;
			state.m_fOrthoTop = -m_flOrthoSize;
			state.m_fOrthoRight = m_flOrthoSize;
			state.m_fOrthoBottom = m_flOrthoSize;
		}
		else
		{
			state.m_bOrtho = false;
		}

		state.m_flShadowMapResolution = cl_globallight_depthres.GetFloat();
		state.m_flShadowFilterSize = cl_globallight_shadowfiltersize.GetFloat();
		state.m_flShadowSlopeScaleDepthBias = cl_globallight_slopescaledepthbias_shadowmap.GetFloat();
		state.m_flShadowDepthBias = cl_globallight_depthbias_shadowmap.GetFloat();
		state.m_bEnableShadows = m_bEnableShadows;
		state.m_pSpotlightTexture = m_SpotlightTexture.IsValid() ? (ITexture *)m_SpotlightTexture : NULL;
		state.m_nSpotlightTextureFrame = m_nSpotlightTextureFrame;
		state.m_nShadowQuality = 1;

		if ( m_bOldEnableShadows != m_bEnableShadows )
		{
			if ( m_LocalFlashlightHandle != CLIENTSHADOW_INVALID_HANDLE )
			{
				g_pClientShadowMgr->DestroyFlashlight( m_LocalFlashlightHandle );
				m_LocalFlashlightHandle = CLIENTSHADOW_INVALID_HANDLE;
			}
			m_bOldEnableShadows = m_bEnableShadows;
		}

		if ( m_LocalFlashlightHandle == CLIENTSHADOW_INVALID_HANDLE )
		{
			m_LocalFlashlightHandle = g_pClientShadowMgr->CreateFlashlight( state );
		}
		else
		{
			g_pClientShadowMgr->UpdateFlashlightState( m_LocalFlashlightHandle, state );
			g_pClientShadowMgr->UpdateProjectedTexture( m_LocalFlashlightHandle, true );
		}

		bSuppressWorldLights = m_bEnableShadows;
	}
	else if ( m_LocalFlashlightHandle != CLIENTSHADOW_INVALID_HANDLE )
	{
		g_pClientShadowMgr->DestroyFlashlight( m_LocalFlashlightHandle );
		m_LocalFlashlightHandle = CLIENTSHADOW_INVALID_HANDLE;
	}

	if ( bSuppressWorldLights != m_bWasSuppressingWorldLights )
	{
		g_pClientShadowMgr->SetShadowFromWorldLightsEnabled( !bSuppressWorldLights );
		m_bWasSuppressingWorldLights = bSuppressWorldLights;
	}

	BaseClass::ClientThink();
}
