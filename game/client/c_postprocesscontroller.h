//====== Copyright Valve Corporation, All rights reserved. ====================//
//
// Purpose: Client-side postprocess_controller entity
//
//=============================================================================//

#ifndef C_POSTPROCESSCONTROLLER_H
#define C_POSTPROCESSCONTROLLER_H
#ifdef _WIN32
#pragma once
#endif

#include "postprocess_shared.h"

class C_PostProcessController : public C_BaseEntity
{
	DECLARE_CLASS( C_PostProcessController, C_BaseEntity );
public:
	DECLARE_CLIENTCLASS();

	C_PostProcessController();
	virtual ~C_PostProcessController();

	virtual void PostDataUpdate( DataUpdateType_t updateType );
	virtual void OnRestore();

	static C_PostProcessController *GetMasterController() { return ms_pMasterController; }

	PostProcessParameters_t m_PostProcessParameters;

private:
	bool m_bMaster;
	static C_PostProcessController *ms_pMasterController;
};

#endif // C_POSTPROCESSCONTROLLER_H
