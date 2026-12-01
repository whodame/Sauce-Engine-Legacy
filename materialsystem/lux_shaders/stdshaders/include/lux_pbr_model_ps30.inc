#pragma once
#include "shaderlib/cshader.h"
class lux_pbr_model_ps30_Static_Index
{
	unsigned int m_nBUMPMAPPED : 2;
	unsigned int m_nMRAOTEXTURE : 2;
	unsigned int m_nEMISSION : 2;
	unsigned int m_nCUBEMAP : 2;
	unsigned int m_nPARALLAX : 2;
#ifdef _DEBUG
	bool m_bBUMPMAPPED : 1;
	bool m_bMRAOTEXTURE : 1;
	bool m_bEMISSION : 1;
	bool m_bCUBEMAP : 1;
	bool m_bPARALLAX : 1;
#endif	// _DEBUG
public:
	void SetBUMPMAPPED( int i )
	{
		Assert( i >= 0 && i <= 1 );
		m_nBUMPMAPPED = i;
#ifdef _DEBUG
		m_bBUMPMAPPED = true;
#endif	// _DEBUG
	}

	void SetMRAOTEXTURE( int i )
	{
		Assert( i >= 0 && i <= 1 );
		m_nMRAOTEXTURE = i;
#ifdef _DEBUG
		m_bMRAOTEXTURE = true;
#endif	// _DEBUG
	}

	void SetEMISSION( int i )
	{
		Assert( i >= 0 && i <= 1 );
		m_nEMISSION = i;
#ifdef _DEBUG
		m_bEMISSION = true;
#endif	// _DEBUG
	}

	void SetCUBEMAP( int i )
	{
		Assert( i >= 0 && i <= 1 );
		m_nCUBEMAP = i;
#ifdef _DEBUG
		m_bCUBEMAP = true;
#endif	// _DEBUG
	}

	void SetPARALLAX( int i )
	{
		Assert( i >= 0 && i <= 1 );
		m_nPARALLAX = i;
#ifdef _DEBUG
		m_bPARALLAX = true;
#endif	// _DEBUG
	}

	lux_pbr_model_ps30_Static_Index(  )
	{
		m_nBUMPMAPPED = 0;
		m_nMRAOTEXTURE = 0;
		m_nEMISSION = 0;
		m_nCUBEMAP = 0;
		m_nPARALLAX = 0;
#ifdef _DEBUG
		m_bBUMPMAPPED = false;
		m_bMRAOTEXTURE = false;
		m_bEMISSION = false;
		m_bCUBEMAP = false;
		m_bPARALLAX = false;
#endif	// _DEBUG
	}

	int GetIndex() const
	{
		Assert( m_bBUMPMAPPED && m_bMRAOTEXTURE && m_bEMISSION && m_bCUBEMAP && m_bPARALLAX );
		return ( 5 * m_nBUMPMAPPED ) + ( 10 * m_nMRAOTEXTURE ) + ( 20 * m_nEMISSION ) + ( 40 * m_nCUBEMAP ) + ( 80 * m_nPARALLAX ) + 0;
	}
};

#define shaderStaticTest_lux_pbr_model_ps30 psh_forgot_to_set_static_BUMPMAPPED + psh_forgot_to_set_static_MRAOTEXTURE + psh_forgot_to_set_static_EMISSION + psh_forgot_to_set_static_CUBEMAP + psh_forgot_to_set_static_PARALLAX


class lux_pbr_model_ps30_Dynamic_Index
{
	unsigned int m_nNUM_LIGHTS : 3;
#ifdef _DEBUG
	bool m_bNUM_LIGHTS : 1;
#endif	// _DEBUG
public:
	void SetNUM_LIGHTS( int i )
	{
		Assert( i >= 0 && i <= 4 );
		m_nNUM_LIGHTS = i;
#ifdef _DEBUG
		m_bNUM_LIGHTS = true;
#endif	// _DEBUG
	}

	lux_pbr_model_ps30_Dynamic_Index(  )
	{
		m_nNUM_LIGHTS = 0;
#ifdef _DEBUG
		m_bNUM_LIGHTS = false;
#endif	// _DEBUG
	}

	int GetIndex() const
	{
		Assert( m_bNUM_LIGHTS );
		return ( 1 * m_nNUM_LIGHTS ) + 0;
	}
};

#define shaderDynamicTest_lux_pbr_model_ps30 psh_forgot_to_set_dynamic_NUM_LIGHTS

