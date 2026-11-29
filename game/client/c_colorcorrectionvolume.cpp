//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side color correction volume entity.
//
//===========================================================================//

#include "cbase.h"
#include "filesystem.h"
#include "cdll_client_int.h"
#include "materialsystem/MaterialSystemUtil.h"
#include "colorcorrectionmgr.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

class C_ColorCorrectionVolume : public C_BaseEntity
{
public:
	DECLARE_CLASS( C_ColorCorrectionVolume, C_BaseEntity );
	DECLARE_CLIENTCLASS();
	DECLARE_PREDICTABLE();

	C_ColorCorrectionVolume();
	virtual ~C_ColorCorrectionVolume();

	void OnDataChanged( DataUpdateType_t updateType );
	bool ShouldDraw();

	void Update( C_BasePlayer *pPlayer, float ccScale );
	void StartTouch( C_BaseEntity *pOther );
	void EndTouch( C_BaseEntity *pOther );

private:
	float m_LastEnterWeight;
	float m_LastEnterTime;
	float m_LastExitWeight;
	float m_LastExitTime;

	bool m_bEnabled;
	float m_MaxWeight;
	float m_FadeDuration;
	float m_Weight;
	char m_lookupFilename[MAX_PATH];

	ClientCCHandle_t m_CCHandle;
};

IMPLEMENT_CLIENTCLASS_DT( C_ColorCorrectionVolume, DT_ColorCorrectionVolume, CColorCorrectionVolume )
	RecvPropBool( RECVINFO( m_bEnabled ) ),
	RecvPropFloat( RECVINFO( m_MaxWeight ) ),
	RecvPropFloat( RECVINFO( m_FadeDuration ) ),
	RecvPropFloat( RECVINFO( m_Weight ) ),
	RecvPropString( RECVINFO( m_lookupFilename ) ),
END_RECV_TABLE()

BEGIN_PREDICTION_DATA( C_ColorCorrectionVolume )
	DEFINE_PRED_FIELD( m_Weight, FIELD_FLOAT, FTYPEDESC_INSENDTABLE ),
END_PREDICTION_DATA()

C_ColorCorrectionVolume::C_ColorCorrectionVolume()
	: m_LastEnterWeight( 0.0f ),
	  m_LastEnterTime( 0.0f ),
	  m_LastExitWeight( 0.0f ),
	  m_LastExitTime( 0.0f ),
	  m_bEnabled( false ),
	  m_MaxWeight( 1.0f ),
	  m_FadeDuration( 0.0f ),
	  m_Weight( 0.0f ),
	  m_CCHandle( INVALID_CLIENT_CCHANDLE )
{
	m_lookupFilename[0] = '\0';
}

C_ColorCorrectionVolume::~C_ColorCorrectionVolume()
{
	g_pColorCorrectionMgr->RemoveColorCorrectionVolume( this, m_CCHandle );
}

void C_ColorCorrectionVolume::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged( updateType );

	if ( updateType == DATA_UPDATE_CREATED )
	{
		if ( m_CCHandle == INVALID_CLIENT_CCHANDLE && m_lookupFilename[0] )
		{
			char cleanName[MAX_PATH];
			V_StripExtension( m_lookupFilename, cleanName, sizeof( cleanName ) );
			char name[MAX_PATH];
			Q_snprintf( name, sizeof( name ), "%s_%d", cleanName, entindex() );

			m_CCHandle = g_pColorCorrectionMgr->AddColorCorrectionVolume( this, name, m_lookupFilename );
		}
	}
}

bool C_ColorCorrectionVolume::ShouldDraw()
{
	return false;
}

void C_ColorCorrectionVolume::StartTouch( C_BaseEntity *pEntity )
{
	m_LastEnterTime = gpGlobals->curtime;
	m_LastEnterWeight = m_Weight;
}

void C_ColorCorrectionVolume::EndTouch( C_BaseEntity *pEntity )
{
	m_LastExitTime = gpGlobals->curtime;
	m_LastExitWeight = m_Weight;
}

void C_ColorCorrectionVolume::Update( C_BasePlayer *pPlayer, float ccScale )
{
	if ( m_CCHandle == INVALID_CLIENT_CCHANDLE )
		return;

	if ( pPlayer )
	{
		bool isTouching = CollisionProp()->IsPointInBounds( pPlayer->EyePosition() );
		bool wasTouching = m_LastEnterTime > m_LastExitTime;

		if ( isTouching && !wasTouching )
		{
			StartTouch( pPlayer );
		}
		else if ( !isTouching && wasTouching )
		{
			EndTouch( pPlayer );
		}
	}

	if ( !m_bEnabled )
	{
		m_Weight = 0.0f;
	}
	else if ( m_LastEnterTime > m_LastExitTime )
	{
		if ( m_Weight < m_MaxWeight )
		{
			float denom = ( 1.0f - m_LastEnterWeight ) * m_FadeDuration;
			if ( denom > 1e-5f )
			{
				float dt = gpGlobals->curtime - m_LastEnterTime;
				m_Weight = clamp( m_LastEnterWeight + dt / denom, 0.0f, m_MaxWeight );
			}
			else
			{
				m_Weight = m_MaxWeight;
			}
		}
	}
	else
	{
		if ( m_Weight > 0.0f )
		{
			float denom = m_LastExitWeight * m_FadeDuration;
			if ( denom > 1e-5f )
			{
				float dt = gpGlobals->curtime - m_LastExitTime;
				float weight = clamp( ( 1.0f - m_LastExitWeight ) + dt / denom, 0.0f, 1.0f );
				m_Weight = 1.0f - weight;
			}
			else
			{
				m_Weight = 0.0f;
			}
		}
	}

	g_pColorCorrectionMgr->SetColorCorrectionWeight( m_CCHandle, m_Weight * ccScale );
}

void UpdateColorCorrectionVolumes( C_BasePlayer *pPlayer, float ccScale, C_ColorCorrectionVolume **pList, int listCount )
{
	for ( int i = 0; i < listCount; ++i )
	{
		if ( pList[i] )
		{
			pList[i]->Update( pPlayer, ccScale );
		}
	}
}
