//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Variant datadesc macros and comparison/parsing helpers.
//
//=============================================================================//

#ifndef VARIANT_TOOLS_H
#define VARIANT_TOOLS_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"

// Quick way to define variants in a datadesc.
extern ISaveRestoreOps *variantFuncs;
#define DEFINE_VARIANT(name) { FIELD_CUSTOM, #name, { offsetof(classNameTypedef, name), 0 }, 1, FTYPEDESC_SAVE, NULL, variantFuncs, NULL }
#define DEFINE_KEYVARIANT(name,mapname)	{ FIELD_CUSTOM, #name, { offsetof(classNameTypedef, name), 0 }, 1, FTYPEDESC_SAVE | FTYPEDESC_KEY, mapname, variantFuncs, NULL }

// Creates a variant_t from the given string (Float, Vector, or String).
variant_t Variant_Parse( const char *szValue );

// Converts FIELD_INPUT I/O parameters to float, vector, string, or procedural entity.
variant_t Variant_ParseInput( const inputdata_t &inputdata );

// Simpler version of Variant_ParseInput that does not resolve procedural entities.
variant_t Variant_ParseString( const variant_t &value );

// val1 == val2
bool Variant_Equal( const variant_t &val1, const variant_t &val2, bool bLenAllowed = true );

// val1 > val2
bool Variant_Greater( const variant_t &val1, const variant_t &val2, bool bLenAllowed = true );

// val1 >= val2
bool Variant_GreaterOrEqual( const variant_t &val1, const variant_t &val2, bool bLenAllowed = true );

#endif // VARIANT_TOOLS_H
