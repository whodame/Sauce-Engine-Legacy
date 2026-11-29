//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: logic_random_outputs entity
//
//=============================================================================//
#ifndef LOGICRANDOMOUTPUTS_H
#define LOGICRANDOMOUTPUTS_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "entityinput.h"
#include "entityoutput.h"
#include "eventqueue.h"

#define NUM_RANDOM_OUTPUTS 8

class CLogicRandomOutputs : public CLogicalEntity
{
public:
	DECLARE_CLASS( CLogicRandomOutputs, CLogicalEntity );

	CLogicRandomOutputs();

	void Activate();
	void Think();
	virtual bool KeyValue( const char *szKeyName, const char *szValue );
	virtual bool GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen );

	// Input handlers
	void InputEnable( inputdata_t &inputdata );
	void InputEnableRefire( inputdata_t &inputdata );
	void InputDisable( inputdata_t &inputdata );
	void InputToggle( inputdata_t &inputdata );
	void InputTrigger( inputdata_t &inputdata );
	void InputCancelPending( inputdata_t &inputdata );

	DECLARE_DATADESC();

	// Outputs
	COutputEvent m_Output[ NUM_RANDOM_OUTPUTS ];
	COutputEvent m_OnSpawn;

	float m_flOnTriggerChance[ NUM_RANDOM_OUTPUTS ];

private:
	bool m_bDisabled;
	bool m_bWaitForRefire;
};

#endif // LOGICRANDOMOUTPUTS_H
