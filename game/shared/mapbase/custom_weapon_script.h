//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Lightweight shared interface allowing custom weapons to supply their
//          weapon script name to CBaseCombatWeapon::Precache() on both server
//          and client without modifying basecombatweapon_shared.h.
//
//==================================================================================//

#ifndef CUSTOM_WEAPON_SCRIPT_H
#define CUSTOM_WEAPON_SCRIPT_H
#ifdef _WIN32
#pragma once
#endif

class ICustomWeaponScriptName
{
public:
	virtual ~ICustomWeaponScriptName() {}
	virtual const char *GetCustomWeaponScriptName() const = 0;
};

#endif // CUSTOM_WEAPON_SCRIPT_H
