//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: 
//
//=============================================================================
#include "cbase.h"

extern bool g_bUseCustomAutoExposureMin;
extern bool g_bUseCustomAutoExposureMax;
extern bool g_bUseCustomBloomScale;
extern float g_flCustomAutoExposureMin;
extern float g_flCustomAutoExposureMax;
extern float g_flCustomBloomScale;
extern float g_flCustomBloomScaleMinimum;
extern bool g_bUseCustomTonemapPercentTarget;
extern bool g_bUseCustomTonemapPercentBrightPixels;
extern bool g_bUseCustomTonemapMinAvgLum;
extern bool g_bUseCustomTonemapRate;
extern float g_flCustomTonemapPercentTarget;
extern float g_flCustomTonemapPercentBrightPixels;
extern float g_flCustomTonemapMinAvgLum;
extern float g_flCustomTonemapRate;

EHANDLE g_hTonemapControllerInUse = NULL;

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
class C_EnvTonemapController : public C_BaseEntity
{
	DECLARE_CLASS( C_EnvTonemapController, C_BaseEntity );
public:
	DECLARE_CLIENTCLASS();

	C_EnvTonemapController();
	~C_EnvTonemapController();
	virtual void	OnDataChanged( DataUpdateType_t updateType );

private:
	bool m_bUseCustomAutoExposureMin;
	bool m_bUseCustomAutoExposureMax;
	bool m_bUseCustomBloomScale;
	float m_flCustomAutoExposureMin;
	float m_flCustomAutoExposureMax;
	float m_flCustomBloomScale;
	float m_flCustomBloomScaleMinimum;
	bool m_bUseCustomTonemapPercentTarget;
	bool m_bUseCustomTonemapPercentBrightPixels;
	bool m_bUseCustomTonemapMinAvgLum;
	bool m_bUseCustomTonemapRate;
	float m_flCustomTonemapPercentTarget;
	float m_flCustomTonemapPercentBrightPixels;
	float m_flCustomTonemapMinAvgLum;
	float m_flCustomTonemapRate;
private:
	C_EnvTonemapController( const C_EnvTonemapController & );
};

IMPLEMENT_CLIENTCLASS_DT( C_EnvTonemapController, DT_EnvTonemapController, CEnvTonemapController )
	RecvPropInt( RECVINFO(m_bUseCustomAutoExposureMin) ),
	RecvPropInt( RECVINFO(m_bUseCustomAutoExposureMax) ),
	RecvPropInt( RECVINFO(m_bUseCustomBloomScale) ),
	RecvPropFloat( RECVINFO(m_flCustomAutoExposureMin) ),
	RecvPropFloat( RECVINFO(m_flCustomAutoExposureMax) ),
	RecvPropFloat( RECVINFO(m_flCustomBloomScale) ),
	RecvPropFloat( RECVINFO(m_flCustomBloomScaleMinimum) ),
	RecvPropInt( RECVINFO(m_bUseCustomTonemapPercentTarget) ),
	RecvPropInt( RECVINFO(m_bUseCustomTonemapPercentBrightPixels) ),
	RecvPropInt( RECVINFO(m_bUseCustomTonemapMinAvgLum) ),
	RecvPropInt( RECVINFO(m_bUseCustomTonemapRate) ),
	RecvPropFloat( RECVINFO(m_flCustomTonemapPercentTarget) ),
	RecvPropFloat( RECVINFO(m_flCustomTonemapPercentBrightPixels) ),
	RecvPropFloat( RECVINFO(m_flCustomTonemapMinAvgLum) ),
	RecvPropFloat( RECVINFO(m_flCustomTonemapRate) ),
END_RECV_TABLE()

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
C_EnvTonemapController::C_EnvTonemapController( void )
{
	m_bUseCustomAutoExposureMin = false;
	m_bUseCustomAutoExposureMax = false;
	m_bUseCustomBloomScale = false;
	m_flCustomAutoExposureMin = 0;
	m_flCustomAutoExposureMax = 0;
	m_flCustomBloomScale = 0.0f;
	m_flCustomBloomScaleMinimum = 0.0f;
	m_bUseCustomTonemapPercentTarget = false;
	m_bUseCustomTonemapPercentBrightPixels = false;
	m_bUseCustomTonemapMinAvgLum = false;
	m_bUseCustomTonemapRate = false;
	m_flCustomTonemapPercentTarget = 60.0f;
	m_flCustomTonemapPercentBrightPixels = 2.0f;
	m_flCustomTonemapMinAvgLum = 3.0f;
	m_flCustomTonemapRate = 1.0f;
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
C_EnvTonemapController::~C_EnvTonemapController( void )
{
	if ( g_hTonemapControllerInUse == this )
	{
		g_bUseCustomAutoExposureMin = false;
		g_bUseCustomAutoExposureMax = false;
		g_bUseCustomBloomScale = false;
		g_bUseCustomTonemapPercentTarget = false;
		g_bUseCustomTonemapPercentBrightPixels = false;
		g_bUseCustomTonemapMinAvgLum = false;
		g_bUseCustomTonemapRate = false;
	}
}

//-----------------------------------------------------------------------------
// Purpose: 
//-----------------------------------------------------------------------------
void C_EnvTonemapController::OnDataChanged( DataUpdateType_t updateType )
{
	BaseClass::OnDataChanged(updateType);

	g_bUseCustomAutoExposureMin = m_bUseCustomAutoExposureMin;
	g_bUseCustomAutoExposureMax = m_bUseCustomAutoExposureMax;
	g_bUseCustomBloomScale = m_bUseCustomBloomScale;
	g_flCustomAutoExposureMin = m_flCustomAutoExposureMin;
	g_flCustomAutoExposureMax = m_flCustomAutoExposureMax;
	g_flCustomBloomScale = m_flCustomBloomScale;
	g_flCustomBloomScaleMinimum = m_flCustomBloomScaleMinimum;
	g_bUseCustomTonemapPercentTarget = m_bUseCustomTonemapPercentTarget;
	g_bUseCustomTonemapPercentBrightPixels = m_bUseCustomTonemapPercentBrightPixels;
	g_bUseCustomTonemapMinAvgLum = m_bUseCustomTonemapMinAvgLum;
	g_bUseCustomTonemapRate = m_bUseCustomTonemapRate;
	g_flCustomTonemapPercentTarget = m_flCustomTonemapPercentTarget;
	g_flCustomTonemapPercentBrightPixels = m_flCustomTonemapPercentBrightPixels;
	g_flCustomTonemapMinAvgLum = m_flCustomTonemapMinAvgLum;
	g_flCustomTonemapRate = m_flCustomTonemapRate;

	g_hTonemapControllerInUse = this;
}

