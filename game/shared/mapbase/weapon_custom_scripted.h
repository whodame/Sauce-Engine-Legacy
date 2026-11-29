//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: VScript-driven custom weapon class (native 64-bit).
//
//==================================================================================//

#ifndef WEAPON_CUSTOM_SCRIPTED_H
#define WEAPON_CUSTOM_SCRIPTED_H
#ifdef _WIN32
#pragma once
#endif

#include "basecombatweapon_shared.h"
#include "mapbase/custom_weapon_script.h"
#include "mapbase/vscript_runtime.h"

#ifndef CLIENT_DLL
#include "mapbase/custom_weapon_factory.h"
#endif

// Base weapon class is game-specific
#if defined(HL2_DLL) || defined(HL2_CLIENT_DLL)
#include "basehlcombatweapon_shared.h"
#define SCRIPTED_WEAPON_DERIVED_FROM CBaseHLCombatWeapon
#else
#define SCRIPTED_WEAPON_DERIVED_FROM CBaseCombatWeapon
#endif

#ifdef CLIENT_DLL
#define CWeaponCustomScripted C_WeaponCustomScripted
#endif

enum ScriptedWeaponHook_t
{
	WPNHOOK_HasAnyAmmo = 0,
	WPNHOOK_HasPrimaryAmmo,
	WPNHOOK_HasSecondaryAmmo,
	WPNHOOK_CanHolster,
	WPNHOOK_CanDeploy,
	WPNHOOK_Deploy,
	WPNHOOK_Holster,
	WPNHOOK_ItemPreFrame,
	WPNHOOK_ItemPostFrame,
	WPNHOOK_ItemBusyFrame,
	WPNHOOK_ItemHolsterFrame,
	WPNHOOK_WeaponIdle,
	WPNHOOK_HandleFireOnEmpty,
	WPNHOOK_CheckReload,
	WPNHOOK_FinishReload,
	WPNHOOK_AbortReload,
	WPNHOOK_Reload,
	WPNHOOK_Reload_NPC,
	WPNHOOK_PrimaryAttack,
	WPNHOOK_SecondaryAttack,
	WPNHOOK_GetPrimaryAttackActivity,
	WPNHOOK_GetSecondaryAttackActivity,
	WPNHOOK_GetDrawActivity,
	WPNHOOK_GetDefaultAnimSpeed,
	WPNHOOK_GetBulletSpread,
	WPNHOOK_GetBulletSpreadForProficiency,
	WPNHOOK_GetFireRate,
	WPNHOOK_GetMinBurst,
	WPNHOOK_GetMaxBurst,
	WPNHOOK_GetMinRestTime,
	WPNHOOK_GetMaxRestTime,
	WPNHOOK_AddViewKick,
#ifndef CLIENT_DLL
	WPNHOOK_WeaponLOSCondition,
	WPNHOOK_WeaponRangeAttack1Condition,
	WPNHOOK_WeaponRangeAttack2Condition,
	WPNHOOK_WeaponMeleeAttack1Condition,
	WPNHOOK_WeaponMeleeAttack2Condition,
#endif
	WPNHOOK_COUNT
};

class CWeaponCustomScripted
	: public SCRIPTED_WEAPON_DERIVED_FROM
	, public ICustomWeaponScriptName
#ifndef CLIENT_DLL
	, public ICustomWeapon
#endif
{
public:
	DECLARE_CLASS( CWeaponCustomScripted, SCRIPTED_WEAPON_DERIVED_FROM );
	DECLARE_NETWORKCLASS();
	DECLARE_PREDICTABLE();

	CWeaponCustomScripted();
	virtual ~CWeaponCustomScripted();

	bool RunWeaponHook( ScriptedWeaponHook_t hookId, const char *pszHookName, ScriptVariant_t *pRetVal = NULL, ScriptVariant_t *pArgs = NULL, int nArgs = 0 );
	void ResetCachedHooks();

	virtual bool KeyValue( const char *szKeyName, const char *szValue );
	virtual bool GetKeyValue( const char *szKeyName, char *szValue, int iMaxLen );

	void RunVScripts();
	virtual void Spawn( void );

	virtual bool IsPredicted( void ) const { return m_iszClientScripts[0] != '\0'; }

	virtual const char *GetCustomWeaponScriptName() const
	{
		return m_iszWeaponScriptName[0] != '\0' ? m_iszWeaponScriptName : const_cast< CWeaponCustomScripted * >( this )->GetClassname();
	}

	virtual const char *GetName() const
	{
#ifndef CLIENT_DLL
		return m_iszWeaponScriptName[0] != '\0' ? STRING( m_iClassname ) : BaseClass::GetName();
#else
		return BaseClass::GetName();
#endif
	}

	// Weapon selection
	virtual bool HasAnyAmmo( void );
	virtual bool HasPrimaryAmmo( void );
	virtual bool HasSecondaryAmmo( void );

	virtual bool CanHolster( void );
	virtual bool CanDeploy( void );
	virtual bool Deploy( void );
	virtual bool Holster( CBaseCombatWeapon *pSwitchingTo = NULL );

	// Weapon behaviour
	virtual void ItemPreFrame( void );
	virtual void ItemPostFrame( void );
	virtual void ItemBusyFrame( void );
	virtual void ItemHolsterFrame( void );
	virtual void WeaponIdle( void );
	virtual void HandleFireOnEmpty();

	// Reloading
	virtual void CheckReload( void );
	virtual void FinishReload( void );
	virtual void AbortReload( void );
	virtual bool Reload( void );
	virtual void Reload_NPC( bool bPlaySound = true );

	// Weapon firing
	virtual void PrimaryAttack( void );
	virtual void SecondaryAttack( void );

	// Firing animations
	virtual Activity GetPrimaryAttackActivity( void );
	virtual Activity GetSecondaryAttackActivity( void );
	virtual Activity GetDrawActivity( void );
	virtual float GetDefaultAnimSpeed( void );

	// Bullet launch information
	virtual const Vector &GetBulletSpread( void );
	virtual Vector GetBulletSpread( WeaponProficiency_t proficiency );
	virtual float GetFireRate( void );
	virtual int GetMinBurst();
	virtual int GetMaxBurst();
	virtual float GetMinRestTime();
	virtual float GetMaxRestTime();

	virtual void AddViewKick( void );

#ifndef CLIENT_DLL
	virtual bool WeaponLOSCondition( const Vector &ownerPos, const Vector &targetPos, bool bSetConditions );
	virtual int WeaponRangeAttack1Condition( float flDot, float flDist );
	virtual int WeaponRangeAttack2Condition( float flDot, float flDist );
	virtual int WeaponMeleeAttack1Condition( float flDot, float flDist );
	virtual int WeaponMeleeAttack2Condition( float flDot, float flDist );

	virtual void InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript );
#else
	virtual void OnDataChanged( DataUpdateType_t type );
#endif

private:
	HSCRIPT m_hCachedHooks[WPNHOOK_COUNT];
	bool m_bHookMissing[WPNHOOK_COUNT];
	unsigned int m_nHookVMGen;
	bool m_bScriptsInitialized;

	CNetworkString( m_iszClientScripts, 256 );
	CNetworkString( m_iszWeaponScriptName, 256 );

protected:
	DECLARE_DATADESC();
};

#endif // WEAPON_CUSTOM_SCRIPTED_H
