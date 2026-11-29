//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Mapbase-specific user messages.
//
//=============================================================================//

#include "cbase.h"
#include "usermessages.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

void RegisterMapbaseUserMessages( void )
{
	usermessages->Register( "ScriptMsg", -1 );
	usermessages->Register( "ShowMenuComplex", -1 );
}
