//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Interval parsing and random sampling utilities (Mapbase / SDK 2013)
//
//=============================================================================//

#ifndef INTERVAL_H
#define INTERVAL_H
#ifdef _WIN32
#pragma once
#endif

#include "tier0/basetypes.h"

interval_t ReadInterval( const char *pString );
float RandomInterval( const interval_t &interval );

#endif // INTERVAL_H
