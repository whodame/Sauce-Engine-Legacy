//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Client-side color correction entity with radial falloff and
//          exclusive / client-side fade support.
//
//=============================================================================//

#ifndef C_COLORCORRECTION_H
#define C_COLORCORRECTION_H
#ifdef _WIN32
#pragma once
#endif

#include "colorcorrectionmgr.h"

class C_ColorCorrection : public C_BaseEntity
{
public:
	DECLARE_CLASS( C_ColorCorrection, C_BaseEntity );
	DECLARE_CLIENTCLASS();

	C_ColorCorrection();
	virtual ~C_ColorCorrection();

	void OnDataChanged( DataUpdateType_t updateType );
	bool ShouldDraw();

	virtual void Update( C_BasePlayer *pPlayer, float ccScale );

	bool IsMaster() const { return m_bMaster; }
	bool IsClientSide() const;
	bool IsExclusive() const { return m_bExclusive; }

	void EnableOnClient( bool bEnable, bool bSkipFade = false );

	Vector GetOrigin();
	float GetMinFalloff();
	float GetMaxFalloff();

	void SetWeight( float fWeight );

protected:
	void StartFade( float flDuration );
	float GetFadeRatio() const;
	bool IsFadeTimeElapsed() const;

	Vector m_vecOrigin;

	float m_minFalloff;
	float m_maxFalloff;
	float m_flCurWeight;
	char m_netLookupFilename[MAX_PATH];

	bool m_bEnabled;

	float m_flFadeInDuration;
	float m_flFadeOutDuration;
	float m_flMaxWeight;

	bool m_bMaster;
	bool m_bClientSide;
	bool m_bExclusive;

	bool m_bFadingIn;
	float m_flFadeStartWeight;
	float m_flFadeStartTime;
	float m_flFadeDuration;

	ClientCCHandle_t m_CCHandle;
};

#endif // C_COLORCORRECTION_H
