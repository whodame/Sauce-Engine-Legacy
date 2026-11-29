//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 =================
//
// Purpose: General matching functions for things like wildcards, regex, and operators
//          (!=, >, >=, <, <=). Leak-free, native 64-bit implementation shared between
//          client and server.
//
// $NoKeywords: $
//=============================================================================

#include "cbase.h"

#include "matchers.h"
#include "fmtstr.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

static bool Matcher_CompareInternal( const char *pszQuery, const char *szValue )
{
	if ( !pszQuery )
		return false;

	bool bNotequal = false;
	if ( pszQuery[0] == '!' && pszQuery[1] == '=' )
	{
		bNotequal = true;
		pszQuery += 2;
	}
	else if ( pszQuery[0] == '!' )
	{
		bNotequal = true;
		pszQuery += 1;
	}

	bool bResult = false;
	if ( pszQuery[0] == '>' || pszQuery[0] == '<' )
	{
		bool bGreater = ( pszQuery[0] == '>' );
		bool bEqual = ( pszQuery[1] == '=' );
		const char *pszNum = pszQuery + ( bEqual ? 2 : 1 );

		if ( szValue && AppearsToBeANumber( szValue ) && AppearsToBeANumber( pszNum ) )
		{
			double dVal = atof( szValue );
			double dQuery = atof( pszNum );
			if ( bGreater )
				bResult = bEqual ? ( dVal >= dQuery ) : ( dVal > dQuery );
			else
				bResult = bEqual ? ( dVal <= dQuery ) : ( dVal < dQuery );
		}
	}
	else
	{
		bResult = Matcher_NamesMatch( pszQuery, szValue );
	}

	return bNotequal ? !bResult : bResult;
}

bool Matcher_Match( const char *pszQuery, const char *szValue )
{
	return Matcher_CompareInternal( pszQuery, szValue );
}

bool Matcher_Match( const char *pszQuery, int iValue ) { return Matcher_Match( pszQuery, CNumStr( iValue ) ); }
bool Matcher_Match( const char *pszQuery, float flValue ) { return Matcher_Match( pszQuery, CNumStr( flValue ) ); }
