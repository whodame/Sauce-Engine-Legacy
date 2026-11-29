//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Finds an entity using a specified heuristic and outputs it as !caller
//          with the OnFoundEntity output.
//
//=============================================================================//

#include "cbase.h"
#include "filters.h"

// NOTE: This has to be the last file included!
#include "tier0/memdbgon.h"

enum EntFinderMethod_t
{
	ENT_FIND_METHOD_NEAREST = 0,
	ENT_FIND_METHOD_FARTHEST,
	ENT_FIND_METHOD_RANDOM,
};

class CPointEntityFinder : public CBaseEntity
{
	DECLARE_CLASS( CPointEntityFinder, CBaseEntity );

public:
	CPointEntityFinder()
		: m_iFilterName( NULL_STRING ),
		  m_iRefName( NULL_STRING ),
		  m_FindMethod( ENT_FIND_METHOD_NEAREST )
	{
	}

	virtual void Activate( void );

private:
	bool ShouldSkipEntity( CBaseEntity *pEntity, CBaseFilter *pFilter );
	void FindEntity( void );
	void FindByDistance( void );
	void FindByRandom( void );

	// Input handlers
	void InputFindEntity( inputdata_t &inputdata );

	EHANDLE						m_hEntity;
	string_t					m_iFilterName;
	CHandle<CBaseFilter>		m_hFilter;
	string_t					m_iRefName;
	EHANDLE						m_hReference;

	EntFinderMethod_t			m_FindMethod;

	// Outputs
	COutputEvent m_OnFoundEntity;

	DECLARE_DATADESC();
};

LINK_ENTITY_TO_CLASS( point_entity_finder, CPointEntityFinder );

BEGIN_DATADESC( CPointEntityFinder )

	DEFINE_KEYFIELD(	m_FindMethod,	FIELD_INTEGER,	"method" ),
	DEFINE_KEYFIELD(	m_iFilterName,	FIELD_STRING,	"filtername" ),
	DEFINE_FIELD(		m_hFilter,		FIELD_EHANDLE ),
	DEFINE_KEYFIELD(	m_iRefName,		FIELD_STRING,	"referencename" ),
	DEFINE_FIELD(		m_hReference,	FIELD_EHANDLE ),

	DEFINE_OUTPUT( m_OnFoundEntity, "OnFoundEntity" ),

	DEFINE_INPUTFUNC( FIELD_VOID, "FindEntity", InputFindEntity ),

END_DATADESC()

void CPointEntityFinder::Activate( void )
{
	if ( m_iFilterName != NULL_STRING )
	{
		m_hFilter = dynamic_cast<CBaseFilter *>( gEntList.FindEntityByName( NULL, m_iFilterName ) );
	}

	BaseClass::Activate();
}

bool CPointEntityFinder::ShouldSkipEntity( CBaseEntity *pEntity, CBaseFilter *pFilter )
{
	if ( !pEntity || pEntity == this )
		return true;

	const char *pszClass = STRING( pEntity->m_iClassname );
	if ( FStrEq( pszClass, "worldspawn" )
		|| FStrEq( pszClass, "soundent" )
		|| FStrEq( pszClass, "player_manager" )
		|| FStrEq( pszClass, "bodyque" )
		|| FStrEq( pszClass, "ai_network" ) )
	{
		return true;
	}

	if ( pFilter && !pFilter->PassesFilter( this, pEntity ) )
		return true;

	return false;
}

void CPointEntityFinder::FindEntity( void )
{
	if ( m_iRefName != NULL_STRING )
	{
		m_hReference = gEntList.FindEntityByName( NULL, m_iRefName );
	}
	else
	{
		m_hReference = NULL;
	}

	switch ( m_FindMethod )
	{
	case ENT_FIND_METHOD_NEAREST:
	case ENT_FIND_METHOD_FARTHEST:
		FindByDistance();
		break;
	case ENT_FIND_METHOD_RANDOM:
		FindByRandom();
		break;
	default:
		FindByDistance();
		break;
	}
}

void CPointEntityFinder::FindByDistance( void )
{
	m_hEntity = NULL;
	CBaseFilter *pFilter = m_hFilter.Get();
	const Vector vecStart = m_hReference ? m_hReference->GetAbsOrigin() : GetAbsOrigin();

	float flBestDist = 0.0f;
	for ( CBaseEntity *pEntity = gEntList.FirstEnt(); pEntity != NULL; pEntity = gEntList.NextEnt( pEntity ) )
	{
		if ( ShouldSkipEntity( pEntity, pFilter ) )
			continue;

		float flNewDist = ( pEntity->GetAbsOrigin() - vecStart ).LengthSqr();
		if ( m_hEntity == NULL )
		{
			m_hEntity = pEntity;
			flBestDist = flNewDist;
			continue;
		}

		if ( m_FindMethod == ENT_FIND_METHOD_NEAREST )
		{
			if ( flNewDist < flBestDist )
			{
				m_hEntity = pEntity;
				flBestDist = flNewDist;
			}
		}
		else if ( m_FindMethod == ENT_FIND_METHOD_FARTHEST )
		{
			if ( flNewDist > flBestDist )
			{
				m_hEntity = pEntity;
				flBestDist = flNewDist;
			}
		}
	}
}

void CPointEntityFinder::FindByRandom( void )
{
	m_hEntity = NULL;
	CBaseFilter *pFilter = m_hFilter.Get();
	CUtlVector<CBaseEntity *> validEnts;

	for ( CBaseEntity *pEntity = gEntList.FirstEnt(); pEntity != NULL; pEntity = gEntList.NextEnt( pEntity ) )
	{
		if ( ShouldSkipEntity( pEntity, pFilter ) )
			continue;

		validEnts.AddToTail( pEntity );
	}

	if ( validEnts.Count() > 0 )
	{
		m_hEntity = validEnts[ RandomInt( 0, validEnts.Count() - 1 ) ];
	}
}

void CPointEntityFinder::InputFindEntity( inputdata_t &inputdata )
{
	FindEntity();
	m_OnFoundEntity.FireOutput( inputdata.pActivator, m_hEntity );
}
