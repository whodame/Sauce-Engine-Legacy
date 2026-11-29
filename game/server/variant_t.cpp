//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: variant_t methods and Mapbase variant parsing/comparison utilities.
//
//=============================================================================//

#include "cbase.h"
#include "variant_t.h"
#include "mapbase/variant_tools.h"
#include "mapbase/matchers.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

void variant_t::SetEntity( CBaseEntity *val )
{
	eVal = val;
	fieldType = FIELD_EHANDLE;
}

const char *variant_t::GetDebug( void ) const
{
	const char *fieldtype = "unknown";
	switch ( FieldType() )
	{
	case FIELD_VOID:			fieldtype = "Void"; break;
	case FIELD_FLOAT:			fieldtype = "Float"; break;
	case FIELD_STRING:			fieldtype = "String"; break;
	case FIELD_INTEGER:			fieldtype = "Integer"; break;
	case FIELD_BOOLEAN:			fieldtype = "Boolean"; break;
	case FIELD_EHANDLE:			fieldtype = "Entity"; break;
	case FIELD_CLASSPTR:		fieldtype = "EntityPtr"; break;
	case FIELD_POSITION_VECTOR:
	case FIELD_VECTOR:			fieldtype = "Vector"; break;
	case FIELD_CHARACTER:		fieldtype = "Character"; break;
	case FIELD_SHORT:			fieldtype = "Short"; break;
	case FIELD_COLOR32:			fieldtype = "Color32"; break;
	default:					fieldtype = UTIL_VarArgs( "unknown: %i", FieldType() ); break;
	}
	return UTIL_VarArgs( "%s (%s)", String(), fieldtype );
}

static inline float VariantNumericValue( const variant_t &val )
{
	if ( val.FieldType() == FIELD_FLOAT )
		return val.Float();
	if ( val.FieldType() == FIELD_INTEGER )
		return (float)val.Int();
	return val.Float() != 0.0f ? val.Float() : (float)val.Int();
}

static inline bool IsNumericChar( char c )
{
	return ( c >= '0' && c <= '9' ) || c == '-' || c == '+' || c == '.';
}

//-----------------------------------------------------------------------------
// Purpose: Determines the best variant_t type from a string (Float / Vector / String)
//-----------------------------------------------------------------------------
variant_t Variant_Parse( const char *szValue )
{
	variant_t var;
	if ( !szValue || !szValue[0] )
	{
		var.SetString( NULL_STRING );
		return var;
	}

	bool bHasDigit = false;
	bool bIsNumber = true;
	bool bIsVector = true;
	int nSpaces = 0;

	for ( const char *p = szValue; *p != '\0'; ++p )
	{
		char c = *p;
		if ( c >= '0' && c <= '9' )
		{
			bHasDigit = true;
		}
		else if ( c == ' ' )
		{
			bIsNumber = false;
			++nSpaces;
		}
		else if ( !IsNumericChar( c ) )
		{
			bIsNumber = false;
			bIsVector = false;
			break;
		}
	}

	if ( bIsNumber && bHasDigit )
	{
		var.SetFloat( (float)Q_atof( szValue ) );
	}
	else if ( bIsVector && bHasDigit && nSpaces >= 2 )
	{
		var.SetString( MAKE_STRING( szValue ) );
		if ( !var.Convert( FIELD_VECTOR ) )
		{
			var.SetString( MAKE_STRING( szValue ) );
		}
	}
	else
	{
		var.SetString( MAKE_STRING( szValue ) );
	}

	return var;
}

//-----------------------------------------------------------------------------
// Purpose: Parses an I/O inputdata_t, resolving procedural entities (!activator etc.)
//-----------------------------------------------------------------------------
variant_t Variant_ParseInput( const inputdata_t &inputdata )
{
	if ( inputdata.value.FieldType() != FIELD_STRING )
	{
		return inputdata.value;
	}

	const char *pszVal = inputdata.value.String();
	if ( pszVal && pszVal[0] == '!' )
	{
		CBaseEntity *pFound = gEntList.FindEntityProcedural( pszVal, inputdata.pCaller, inputdata.pActivator, inputdata.pCaller );
		if ( pFound )
		{
			variant_t var;
			var.SetEntity( pFound );
			return var;
		}
	}

	return Variant_Parse( pszVal );
}

//-----------------------------------------------------------------------------
// Purpose: Parses string variants without resolving procedural entities
//-----------------------------------------------------------------------------
variant_t Variant_ParseString( const variant_t &value )
{
	if ( value.FieldType() != FIELD_STRING )
		return value;

	return Variant_Parse( value.String() );
}

//-----------------------------------------------------------------------------
// Purpose: val1 == val2
//-----------------------------------------------------------------------------
bool Variant_Equal( const variant_t &val1, const variant_t &val2, bool bLenAllowed )
{
	switch ( val1.FieldType() )
	{
	case FIELD_INTEGER:
	case FIELD_FLOAT:
		{
			float cmp1 = VariantNumericValue( val1 );
			float cmp2 = ( bLenAllowed && val2.FieldType() == FIELD_STRING )
				? (float)Q_strlen( val2.String() )
				: VariantNumericValue( val2 );
			return cmp1 == cmp2;
		}
	case FIELD_BOOLEAN:
		return val1.Bool() == val2.Bool();
	case FIELD_EHANDLE:
		return val1.Entity() == val2.Entity();
	case FIELD_VECTOR:
	case FIELD_POSITION_VECTOR:
		{
			Vector vec1, vec2;
			val1.Vector3D( vec1 );
			val2.Vector3D( vec2 );
			return vec1 == vec2;
		}
	default:
		return Matcher_NamesMatch_MutualWildcard( val1.String(), val2.String() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: val1 > val2
//-----------------------------------------------------------------------------
bool Variant_Greater( const variant_t &val1, const variant_t &val2, bool bLenAllowed )
{
	switch ( val1.FieldType() )
	{
	case FIELD_INTEGER:
	case FIELD_FLOAT:
		{
			float cmp1 = VariantNumericValue( val1 );
			float cmp2 = ( bLenAllowed && val2.FieldType() == FIELD_STRING )
				? (float)Q_strlen( val2.String() )
				: VariantNumericValue( val2 );
			return cmp1 > cmp2;
		}
	case FIELD_BOOLEAN:
		return val1.Bool() && !val2.Bool();
	case FIELD_VECTOR:
	case FIELD_POSITION_VECTOR:
		{
			Vector vec1, vec2;
			val1.Vector3D( vec1 );
			val2.Vector3D( vec2 );
			return ( vec1.x > vec2.x ) && ( vec1.y > vec2.y ) && ( vec1.z > vec2.z );
		}
	default:
		return Q_strlen( val1.String() ) > Q_strlen( val2.String() );
	}
}

//-----------------------------------------------------------------------------
// Purpose: val1 >= val2
//-----------------------------------------------------------------------------
bool Variant_GreaterOrEqual( const variant_t &val1, const variant_t &val2, bool bLenAllowed )
{
	switch ( val1.FieldType() )
	{
	case FIELD_INTEGER:
	case FIELD_FLOAT:
		{
			float cmp1 = VariantNumericValue( val1 );
			float cmp2 = ( bLenAllowed && val2.FieldType() == FIELD_STRING )
				? (float)Q_strlen( val2.String() )
				: VariantNumericValue( val2 );
			return cmp1 >= cmp2;
		}
	case FIELD_BOOLEAN:
		return val1.Bool() >= val2.Bool();
	case FIELD_VECTOR:
	case FIELD_POSITION_VECTOR:
		{
			Vector vec1, vec2;
			val1.Vector3D( vec1 );
			val2.Vector3D( vec2 );
			return ( vec1.x >= vec2.x ) && ( vec1.y >= vec2.y ) && ( vec1.z >= vec2.z );
		}
	default:
		return Q_strlen( val1.String() ) >= Q_strlen( val2.String() );
	}
}
