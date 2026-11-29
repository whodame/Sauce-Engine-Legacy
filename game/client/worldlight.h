//========= Copyright (C) 2018, CSProMod Team / Mapbase, All rights reserved. ==//
//
// Purpose: Provide cluster-accelerated world light queries to the client.
//          Supports both HL2 BSP v20 (dworldlight_version0_t) and CS:GO BSP v21
//          (dworldlight_t), LZMA-compressed lumps, and 32-bit indices for large maps.
//
//=============================================================================//

#ifndef WORLDLIGHT_H
#define WORLDLIGHT_H
#ifdef _WIN32
#pragma once
#endif

#include "igamesystem.h"
#include "utlvector.h"

class Vector;
struct dworldlight_t;

class CWorldLights : public CAutoGameSystem
{
public:
	CWorldLights();
	~CWorldLights() { Clear(); }

	// Find the brightest world light source at a given point
	bool GetBrightestLightSource( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness );
	void FindBrightestLightSourceOld( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness, int nCluster );
	void FindBrightestLightSourceNew( const Vector &vecPosition, Vector &vecLightPos, Vector &vecLightBrightness, int nCluster );

	// CAutoGameSystem overrides
	virtual bool Init();
	virtual void LevelInitPreEntity();
	virtual void LevelShutdownPostEntity() { Clear(); }

private:
	void Clear();

	int m_nWorldLights;
	dworldlight_t *m_pWorldLights;
	int m_iSunIndex;

	struct clusterLightList_t
	{
		int lightCount;
		int firstLight;
	};

	CUtlVector<clusterLightList_t>	m_WorldLightsInCluster;
	CUtlVector<int>					m_WorldLightsIndexList;
};

extern CWorldLights *g_pWorldLights;

#endif // WORLDLIGHT_H
