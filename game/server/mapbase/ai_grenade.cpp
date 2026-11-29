//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Globals and ConVars for AI grenade users (native 64-bit).
//
//==================================================================================//

#include "cbase.h"
#include "mapbase/ai_grenade.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// COMBINE_AE_BEGIN_ALTFIRE and COMBINE_AE_ALTFIRE are defined in hl2/npc_combine.cpp.

ConVar ai_grenade_always_drop( "ai_grenade_always_drop", "0", FCVAR_NONE,
	"Allows non-Combine grenade user NPCs to drop grenades and alt-fire items when not explicitly overridden in Hammer." );
