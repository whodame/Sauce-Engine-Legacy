//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: VScript functions for Half-Life 2 (native 64-bit).
//
//=============================================================================//

#include "cbase.h"
#include "mapbase/vscript_runtime.h"

#ifdef HL2_DLL
#include "hl2_gamerules.h"
#include "eventqueue.h"
#include "hl2/weapon_physcannon.h"
#include "player_pickup.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef HL2_DLL
extern CBaseEntity *CreatePlayerLoadSave( Vector vOrigin, float flDuration, float flHoldTime, float flLoadTime );

static HSCRIPT ScriptGameOver( const char *pszMessage, float flDelay, float flFadeTime, float flLoadTime, int r, int g, int b )
{
	CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
	if ( pPlayer )
	{
		if ( pszMessage )
			UTIL_ShowMessage( pszMessage, pPlayer );
		pPlayer->NotifySinglePlayerGameEnding();
	}
	else
	{
		return NULL;
	}

	CBaseEntity *pReload = CreatePlayerLoadSave( vec3_origin, flFadeTime, flLoadTime + 1.0f, flLoadTime );
	if ( pReload )
	{
		pReload->SetRenderColor( r, g, b, 255 );
		g_EventQueue.AddEvent( pReload, "Reload", flDelay, pReload, pReload );
	}

	return ToHScript( pReload );
}

static bool ScriptMegaPhyscannonActive()
{
	return HL2GameRules() ? HL2GameRules()->MegaPhyscannonActive() : false;
}

static void ScriptPickup_ForcePlayerToDropThisObject( HSCRIPT hTarget )
{
	CBaseEntity *pTarget = ToEnt( hTarget );
	if ( pTarget )
	{
		Pickup_ForcePlayerToDropThisObject( pTarget );
	}
}

static float ScriptPlayerPickupGetHeldObjectMass( HSCRIPT hPickupControllerEntity, HSCRIPT hHeldObject )
{
	CBaseEntity *pEnt = ToEnt( hHeldObject );
	IPhysicsObject *pPhysObj = pEnt ? pEnt->VPhysicsGetObject() : NULL;
	if ( !pPhysObj )
	{
		Warning( "PlayerPickupGetHeldObjectMass: Invalid physics object\n" );
		return 0.0f;
	}

	return PlayerPickupGetHeldObjectMass( ToEnt( hPickupControllerEntity ), pPhysObj );
}

static HSCRIPT ScriptGetPlayerHeldEntity( HSCRIPT hPlayer )
{
	CBasePlayer *pPlayer = ToBasePlayer( ToEnt( hPlayer ) );
	if ( !pPlayer )
		return NULL;

	return ToHScript( GetPlayerHeldEntity( pPlayer ) );
}

static HSCRIPT ScriptPhysCannonGetHeldEntity( HSCRIPT hWeapon )
{
	CBaseEntity *pEnt = ToEnt( hWeapon );
	if ( !pEnt )
		return NULL;

	return ToHScript( PhysCannonGetHeldEntity( pEnt->MyCombatWeaponPointer() ) );
}
#endif // HL2_DLL

void RegisterMapbaseVScriptHL2Funcs()
{
#ifdef HL2_DLL
	if ( !g_pScriptVM )
		return;

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptGameOver, "GameOver", "Ends the game and reloads the last save." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptMegaPhyscannonActive, "MegaPhyscannonActive", "Checks if supercharged gravity gun mode is enabled." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptPickup_ForcePlayerToDropThisObject, "Pickup_ForcePlayerToDropThisObject", "If the specified entity is being carried, instantly drops it." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptPlayerPickupGetHeldObjectMass, "PlayerPickupGetHeldObjectMass", "Gets the mass of the specified player_pickup controller and held object." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptGetPlayerHeldEntity, "GetPlayerHeldEntity", "Gets the specified player's currently held entity." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptPhysCannonGetHeldEntity, "PhysCannonGetHeldEntity", "Gets the specified gravity gun's currently held entity." );
#endif
}
