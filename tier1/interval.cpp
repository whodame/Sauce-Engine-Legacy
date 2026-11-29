//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Thread-safe interval parsing and random sampling utilities
//
//=============================================================================//

#include "tier0/platform.h"
#include "tier1/interval.h"
#include "tier1/strtools.h"
#include "vstdlib/random.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

//-----------------------------------------------------------------------------
// Purpose: Parse "min" or "min,max" interval string safely (re-entrant)
//-----------------------------------------------------------------------------
interval_t ReadInterval( const char *pString )
{
	interval_t tmp;
	tmp.start = 0.0f;
	tmp.range = 0.0f;

	if ( !pString || !pString[0] )
		return tmp;

	char tempString[128];
	Q_strncpy( tempString, pString, sizeof( tempString ) );

	char *pComma = strchr( tempString, ',' );
	if ( pComma )
	{
		*pComma = '\0';
		tmp.start = (float)Q_atof( tempString );
		const char *pSecond = pComma + 1;
		if ( pSecond[0] )
		{
			tmp.range = (float)Q_atof( pSecond ) - tmp.start;
		}
	}
	else
	{
		tmp.start = (float)Q_atof( tempString );
	}

	return tmp;
}

//-----------------------------------------------------------------------------
// Purpose: Sample a random value inside [start, start + range]
//-----------------------------------------------------------------------------
float RandomInterval( const interval_t &interval )
{
	float out = interval.start;
	if ( interval.range != 0.0f )
	{
		out += RandomFloat( 0.0f, interval.range );
	}

	return out;
}
