//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Custom weapon classes for Half-Life 2 based weapons (native 64-bit).
//
// Author: Peter Covington (petercov@outlook.com)
//
//==================================================================================//

#include "cbase.h"
#include "mapbase/custom_weapon_factory.h"
#include "mapbase/custom_weapon_script.h"
#include "basebludgeonweapon.h"
#include "ai_basenpc.h"
#include "player.h"
#include "npcevent.h"
#include "in_buttons.h"
#include "interval.h"
#include "soundent.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

// Exported HL2 weapon acttables
extern acttable_t *GetSMG1Acttable();
extern int GetSMG1ActtableCount();
extern acttable_t *GetPistolActtable();
extern int GetPistolActtableCount();
extern acttable_t *GetShotgunActtable();
extern int GetShotgunActtableCount();
extern acttable_t *GetAR2Acttable();
extern int GetAR2ActtableCount();
extern acttable_t *GetAnnabelleActtable();
extern int GetAnnabelleActtableCount();

// Dedicated fallback acttables for 357 and Crossbow (not present in vanilla HL2 weapon files)
static acttable_t s_357Acttable[] =
{
	{ ACT_IDLE,						ACT_IDLE_PISTOL,				true },
	{ ACT_IDLE_ANGRY,				ACT_IDLE_ANGRY_PISTOL,			true },
	{ ACT_RANGE_ATTACK1,			ACT_RANGE_ATTACK_PISTOL,		true },
	{ ACT_RELOAD,					ACT_RELOAD_PISTOL,				true },
	{ ACT_WALK_AIM,					ACT_WALK_AIM_PISTOL,			true },
	{ ACT_RUN_AIM,					ACT_RUN_AIM_PISTOL,				true },
	{ ACT_GESTURE_RANGE_ATTACK1,	ACT_GESTURE_RANGE_ATTACK_PISTOL,true },
	{ ACT_RELOAD_LOW,				ACT_RELOAD_PISTOL_LOW,			false },
	{ ACT_RANGE_ATTACK1_LOW,		ACT_RANGE_ATTACK_PISTOL_LOW,	false },
	{ ACT_COVER_LOW,				ACT_COVER_PISTOL_LOW,			false },
	{ ACT_RANGE_AIM_LOW,			ACT_RANGE_AIM_PISTOL_LOW,		false },
	{ ACT_GESTURE_RELOAD,			ACT_GESTURE_RELOAD_PISTOL,		false },
	{ ACT_WALK,						ACT_WALK_PISTOL,				false },
	{ ACT_RUN,						ACT_RUN_PISTOL,					false },

	// HL2:DM activities (third-person animations in SP)
	{ ACT_HL2MP_IDLE,					ACT_HL2MP_IDLE_PISTOL,					false },
	{ ACT_HL2MP_RUN,					ACT_HL2MP_RUN_PISTOL,					false },
	{ ACT_HL2MP_IDLE_CROUCH,			ACT_HL2MP_IDLE_CROUCH_PISTOL,			false },
	{ ACT_HL2MP_WALK_CROUCH,			ACT_HL2MP_WALK_CROUCH_PISTOL,			false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK,	ACT_HL2MP_GESTURE_RANGE_ATTACK_PISTOL,	false },
	{ ACT_HL2MP_GESTURE_RELOAD,			ACT_HL2MP_GESTURE_RELOAD_PISTOL,		false },
	{ ACT_HL2MP_JUMP,					ACT_HL2MP_JUMP_PISTOL,					false },
};

static acttable_t s_CrossbowActtable[] =
{
	{ ACT_RANGE_ATTACK1,			ACT_RANGE_ATTACK_SMG1,			true },
	{ ACT_RELOAD,					ACT_RELOAD_SMG1,				true },
	{ ACT_IDLE,						ACT_IDLE_SMG1,					true },
	{ ACT_IDLE_ANGRY,				ACT_IDLE_ANGRY_SMG1,			true },
	{ ACT_WALK,						ACT_WALK_RIFLE,					true },
	{ ACT_WALK_AIM,					ACT_WALK_AIM_RIFLE,				true },

	{ ACT_IDLE_RELAXED,				ACT_IDLE_SMG1_RELAXED,			false },
	{ ACT_IDLE_STIMULATED,			ACT_IDLE_SMG1_STIMULATED,		false },
	{ ACT_IDLE_AGITATED,			ACT_IDLE_ANGRY_SMG1,			false },

	{ ACT_WALK_RELAXED,				ACT_WALK_RIFLE_RELAXED,			false },
	{ ACT_WALK_STIMULATED,			ACT_WALK_RIFLE_STIMULATED,		false },
	{ ACT_WALK_AGITATED,			ACT_WALK_AIM_RIFLE,				false },

	{ ACT_RUN_RELAXED,				ACT_RUN_RIFLE_RELAXED,			false },
	{ ACT_RUN_STIMULATED,			ACT_RUN_RIFLE_STIMULATED,		false },
	{ ACT_RUN_AGITATED,				ACT_RUN_AIM_RIFLE,				false },

	{ ACT_IDLE_AIM_RELAXED,			ACT_IDLE_SMG1_RELAXED,			false },
	{ ACT_IDLE_AIM_STIMULATED,		ACT_IDLE_AIM_RIFLE_STIMULATED,	false },
	{ ACT_IDLE_AIM_AGITATED,		ACT_IDLE_ANGRY_SMG1,			false },

	{ ACT_WALK_AIM_RELAXED,			ACT_WALK_RIFLE_RELAXED,			false },
	{ ACT_WALK_AIM_STIMULATED,		ACT_WALK_AIM_RIFLE_STIMULATED,	false },
	{ ACT_WALK_AIM_AGITATED,		ACT_WALK_AIM_RIFLE,				false },

	{ ACT_RUN_AIM_RELAXED,			ACT_RUN_RIFLE_RELAXED,			false },
	{ ACT_RUN_AIM_STIMULATED,		ACT_RUN_AIM_RIFLE_STIMULATED,	false },
	{ ACT_RUN_AIM_AGITATED,			ACT_RUN_AIM_RIFLE,				false },

	{ ACT_WALK_CROUCH,				ACT_WALK_CROUCH_RIFLE,			true },
	{ ACT_WALK_CROUCH_AIM,			ACT_WALK_CROUCH_AIM_RIFLE,		true },
	{ ACT_RUN,						ACT_RUN_RIFLE,					true },
	{ ACT_RUN_AIM,					ACT_RUN_AIM_RIFLE,				true },
	{ ACT_RUN_CROUCH,				ACT_RUN_CROUCH_RIFLE,			true },
	{ ACT_RUN_CROUCH_AIM,			ACT_RUN_CROUCH_AIM_RIFLE,		true },
	{ ACT_GESTURE_RANGE_ATTACK1,	ACT_GESTURE_RANGE_ATTACK_SMG1,	true },
	{ ACT_RANGE_ATTACK1_LOW,		ACT_RANGE_ATTACK_SMG1_LOW,		true },
	{ ACT_COVER_LOW,				ACT_COVER_SMG1_LOW,				false },
	{ ACT_RANGE_AIM_LOW,			ACT_RANGE_AIM_SMG1_LOW,			false },
	{ ACT_RELOAD_LOW,				ACT_RELOAD_SMG1_LOW,			false },
	{ ACT_GESTURE_RELOAD,			ACT_GESTURE_RELOAD_SMG1,		true },

	// HL2:DM activities (third-person animations in SP)
	{ ACT_HL2MP_IDLE,					ACT_HL2MP_IDLE_CROSSBOW,					false },
	{ ACT_HL2MP_RUN,					ACT_HL2MP_RUN_CROSSBOW,						false },
	{ ACT_HL2MP_IDLE_CROUCH,			ACT_HL2MP_IDLE_CROUCH_CROSSBOW,				false },
	{ ACT_HL2MP_WALK_CROUCH,			ACT_HL2MP_WALK_CROUCH_CROSSBOW,				false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK,	ACT_HL2MP_GESTURE_RANGE_ATTACK_CROSSBOW,	false },
	{ ACT_HL2MP_GESTURE_RELOAD,			ACT_HL2MP_GESTURE_RELOAD_CROSSBOW,			false },
	{ ACT_HL2MP_JUMP,					ACT_HL2MP_JUMP_CROSSBOW,					false },
};

static void ExtractWeaponScriptName( const char *pszWeaponScript, char *pszOut, int nOutSize )
{
	if ( !pszOut || nOutSize <= 0 )
		return;

	pszOut[0] = '\0';
	if ( !pszWeaponScript || !pszWeaponScript[0] )
		return;

	if ( Q_strnicmp( pszWeaponScript, "scripts/", 8 ) == 0 || Q_strnicmp( pszWeaponScript, "scripts\\", 8 ) == 0 )
	{
		Q_StripExtension( pszWeaponScript + 8, pszOut, nOutSize );
		V_FixSlashes( pszOut, '/' );
	}
	else
	{
		Q_FileBase( pszWeaponScript, pszOut, nOutSize );
	}
}

static Vector MakeSpreadConeFromDegrees( float flDegrees )
{
	float flSin = sinf( DEG2RAD( flDegrees * 0.5f ) );
	return Vector( flSin, flSin, flSin );
}

//--------------------------------------------------------------------------
//
//	Custom melee weapon (factory: hl2_melee)
//
//--------------------------------------------------------------------------

static const char *g_ppszDamageClasses[] = {
	"BLUNT",
	"SLASH",
	"STUN",
	"BURN",
};

static const int g_nDamageClassTypeBits[ARRAYSIZE( g_ppszDamageClasses )] = {
	DMG_CLUB,
	DMG_SLASH,
	DMG_CLUB | DMG_SHOCK,
	DMG_CLUB | DMG_BURN,
};

typedef struct HL2CustomMeleeData_s
{
	float m_flMeleeRange;
	float m_flRefireRate;
	float m_flDamage;
	float m_flNPCDamage;
	float m_flHitDelay;
	byte m_nDamageClass;
	bool m_bHitUsesMissAnim;

	HL2CustomMeleeData_s()
		: m_flMeleeRange( 70.0f )
		, m_flRefireRate( 0.7f )
		, m_flDamage( 0.0f )
		, m_flNPCDamage( 0.0f )
		, m_flHitDelay( 0.0f )
		, m_nDamageClass( 0 )
		, m_bHitUsesMissAnim( false )
	{
	}

	bool Parse( KeyValues *pKVWeapon );
} HL2CustomMeleeData_t;

class CHLCustomWeaponMelee : public CBaseHLBludgeonWeapon, public ICustomWeapon, public ICustomWeaponScriptName
{
public:
	DECLARE_CLASS( CHLCustomWeaponMelee, CBaseHLBludgeonWeapon );

	DECLARE_SERVERCLASS();
	DECLARE_ACTTABLE();

	CHLCustomWeaponMelee();

	virtual float		GetRange( void ) { return m_CustomData.m_flMeleeRange; }
	virtual float		GetFireRate( void ) { return m_CustomData.m_flRefireRate; }
	virtual float		GetHitDelay() { return m_CustomData.m_flHitDelay; }

	virtual void		AddViewKick( void );
	virtual float		GetDamageForActivity( Activity hitActivity );

	virtual int			WeaponMeleeAttack1Condition( float flDot, float flDist );
	virtual void		SecondaryAttack( void ) { return; }

	// Animation event
	virtual void		Operator_HandleAnimEvent( animevent_t *pEvent, CBaseCombatCharacter *pOperator );

	// Functions to select animation sequences
	virtual Activity	GetPrimaryAttackActivity( void ) { return m_CustomData.m_bHitUsesMissAnim ? ACT_VM_MISSCENTER : BaseClass::GetPrimaryAttackActivity(); }

	virtual const char	*GetCustomWeaponScriptName() const { return m_iszWeaponScriptName.Get(); }
	virtual const char	*GetName( void ) const { return STRING( m_iClassname ); }
	virtual int			GetDamageType()
	{
		byte nClass = m_CustomData.m_nDamageClass;
		return ( nClass < ARRAYSIZE( g_nDamageClassTypeBits ) ) ? g_nDamageClassTypeBits[nClass] : DMG_CLUB;
	}

	virtual void		InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript );

private:
	void HandleAnimEventMeleeHit( animevent_t *pEvent, CBaseCombatCharacter *pOperator );

private:
	HL2CustomMeleeData_t m_CustomData;

	CNetworkString( m_iszWeaponScriptName, 128 );
};

IMPLEMENT_SERVERCLASS_ST( CHLCustomWeaponMelee, DT_HLCustomWeaponMelee )
	SendPropString( SENDINFO( m_iszWeaponScriptName ) ),
END_SEND_TABLE()

DEFINE_CUSTOM_WEAPON_FACTORY( hl2_melee, CHLCustomWeaponMelee, HL2CustomMeleeData_t );

bool HL2CustomMeleeData_s::Parse( KeyValues *pKVWeapon )
{
	KeyValues *pkvData = pKVWeapon ? pKVWeapon->FindKey( "CustomData" ) : nullptr;
	if ( !pkvData )
		return false;

	m_flDamage = pkvData->GetFloat( "damage", 0.0f );
	m_flNPCDamage = pkvData->GetFloat( "damage_npc", m_flDamage );
	m_flMeleeRange = pkvData->GetFloat( "range", 70.0f );
	m_flRefireRate = pkvData->GetFloat( "rate", 0.7f );
	m_flHitDelay = pkvData->GetFloat( "hitdelay", 0.0f );
	m_bHitUsesMissAnim = pkvData->GetBool( "hit_uses_miss_anim", false );
	m_nDamageClass = 0;

	const char *pszDamageClass = pkvData->GetString( "damage_type", nullptr );
	if ( pszDamageClass && pszDamageClass[0] )
	{
		for ( byte i = 0; i < ARRAYSIZE( g_ppszDamageClasses ); i++ )
		{
			if ( V_stricmp( pszDamageClass, g_ppszDamageClasses[i] ) == 0 )
			{
				m_nDamageClass = i;
				break;
			}
		}
	}

	return true;
}

void CHLCustomWeaponMelee::InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript )
{
	ExtractWeaponScriptName( pszWeaponScript, m_iszWeaponScriptName.GetForModify(), 128 );
	if ( pData )
	{
		V_memcpy( &m_CustomData, pData, sizeof( HL2CustomMeleeData_t ) );
	}
}

acttable_t CHLCustomWeaponMelee::m_acttable[] =
{
	{ ACT_MELEE_ATTACK1,				ACT_MELEE_ATTACK_SWING,				true },
	{ ACT_GESTURE_MELEE_ATTACK1,		ACT_GESTURE_MELEE_ATTACK_SWING,		false },
	{ ACT_IDLE_ANGRY,					ACT_IDLE_ANGRY_MELEE,				false },
	{ ACT_IDLE,							ACT_IDLE_ANGRY_MELEE,				false },

	// HL2:DM activities (third-person animations in SP)
	{ ACT_RANGE_ATTACK1,				ACT_RANGE_ATTACK_SLAM,				true },
	{ ACT_HL2MP_IDLE,					ACT_HL2MP_IDLE_MELEE,				false },
	{ ACT_HL2MP_RUN,					ACT_HL2MP_RUN_MELEE,				false },
	{ ACT_HL2MP_IDLE_CROUCH,			ACT_HL2MP_IDLE_CROUCH_MELEE,		false },
	{ ACT_HL2MP_WALK_CROUCH,			ACT_HL2MP_WALK_CROUCH_MELEE,		false },
	{ ACT_HL2MP_GESTURE_RANGE_ATTACK,	ACT_HL2MP_GESTURE_RANGE_ATTACK_MELEE, false },
	{ ACT_HL2MP_GESTURE_RELOAD,			ACT_HL2MP_GESTURE_RELOAD_MELEE,		false },
	{ ACT_HL2MP_JUMP,					ACT_HL2MP_JUMP_MELEE,				false },
};

IMPLEMENT_ACTTABLE( CHLCustomWeaponMelee );

CHLCustomWeaponMelee::CHLCustomWeaponMelee()
{
	m_iszWeaponScriptName.GetForModify()[0] = '\0';
}

float CHLCustomWeaponMelee::GetDamageForActivity( Activity hitActivity )
{
	if ( ( GetOwner() != NULL ) && ( GetOwner()->IsPlayer() ) )
		return m_CustomData.m_flDamage;

	return m_CustomData.m_flNPCDamage;
}

void CHLCustomWeaponMelee::AddViewKick( void )
{
	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	if ( pPlayer == NULL )
		return;

	QAngle punchAng;
	punchAng.x = random->RandomFloat( 1.0f, 2.0f );
	punchAng.y = random->RandomFloat( -2.0f, -1.0f );
	punchAng.z = 0.0f;

	pPlayer->ViewPunch( punchAng );
}

extern ConVar sk_crowbar_lead_time;

int CHLCustomWeaponMelee::WeaponMeleeAttack1Condition( float flDot, float flDist )
{
	CAI_BaseNPC *pNPC = GetOwner() ? GetOwner()->MyNPCPointer() : NULL;
	if ( !pNPC )
		return COND_NONE;

	CBaseEntity *pEnemy = pNPC->GetEnemy();
	if ( !pEnemy )
		return COND_NONE;

	Vector vecVelocity = pEnemy->GetSmoothedVelocity();

	float dt = sk_crowbar_lead_time.GetFloat();
	dt += random->RandomFloat( -0.3f, 0.2f );
	if ( dt < 0.0f )
		dt = 0.0f;

	Vector vecExtrapolatedPos;
	VectorMA( pEnemy->WorldSpaceCenter(), dt, vecVelocity, vecExtrapolatedPos );

	Vector vecDelta;
	VectorSubtract( vecExtrapolatedPos, pNPC->WorldSpaceCenter(), vecDelta );

	if ( fabs( vecDelta.z ) > 70.0f )
	{
		return COND_TOO_FAR_TO_ATTACK;
	}

	Vector vecForward = pNPC->BodyDirection2D();
	vecDelta.z = 0.0f;
	float flExtrapolatedDist = Vector2DNormalize( vecDelta.AsVector2D() );
	if ( ( flDist > 64.0f ) && ( flExtrapolatedDist > 64.0f ) )
	{
		return COND_TOO_FAR_TO_ATTACK;
	}

	float flExtrapolatedDot = DotProduct2D( vecDelta.AsVector2D(), vecForward.AsVector2D() );
	if ( ( flDot < 0.7f ) && ( flExtrapolatedDot < 0.7f ) )
	{
		return COND_NOT_FACING_ATTACK;
	}

	return COND_CAN_MELEE_ATTACK1;
}

void CHLCustomWeaponMelee::HandleAnimEventMeleeHit( animevent_t *pEvent, CBaseCombatCharacter *pOperator )
{
	if ( !pOperator )
		return;

	Vector vecDirection;
	AngleVectors( GetAbsAngles(), &vecDirection );

	CBaseEntity *pEnemy = pOperator->MyNPCPointer() ? pOperator->MyNPCPointer()->GetEnemy() : NULL;
	if ( pEnemy )
	{
		Vector vecDelta;
		VectorSubtract( pEnemy->WorldSpaceCenter(), pOperator->Weapon_ShootPosition(), vecDelta );
		VectorNormalize( vecDelta );

		Vector2D vecDelta2D = vecDelta.AsVector2D();
		Vector2DNormalize( vecDelta2D );
		if ( DotProduct2D( vecDelta2D, vecDirection.AsVector2D() ) > 0.8f )
		{
			vecDirection = vecDelta;
		}
	}

	Vector vecEnd;
	VectorMA( pOperator->Weapon_ShootPosition(), 50.0f, vecDirection, vecEnd );
	CBaseEntity *pHurt = pOperator->CheckTraceHullAttack( pOperator->Weapon_ShootPosition(), vecEnd,
		Vector( -16, -16, -16 ), Vector( 36, 36, 36 ), m_CustomData.m_flNPCDamage, GetDamageType(), 0.75f );

	if ( pHurt )
	{
		WeaponSound( MELEE_HIT );

		trace_t traceHit;
		UTIL_TraceLine( pOperator->Weapon_ShootPosition(), pHurt->GetAbsOrigin(), MASK_SHOT_HULL, pOperator, COLLISION_GROUP_NONE, &traceHit );
		ImpactEffect( traceHit );
	}
	else
	{
		WeaponSound( MELEE_MISS );
	}
}

void CHLCustomWeaponMelee::Operator_HandleAnimEvent( animevent_t *pEvent, CBaseCombatCharacter *pOperator )
{
	switch ( pEvent->event )
	{
	case EVENT_WEAPON_MELEE_HIT:
		HandleAnimEventMeleeHit( pEvent, pOperator );
		break;

	default:
		BaseClass::Operator_HandleAnimEvent( pEvent, pOperator );
		break;
	}
}

//--------------------------------------------------------------------------
//
//	Custom ranged weapon (factory: hl2_gun)
//
//--------------------------------------------------------------------------

class CHLCustomWeaponGun : public CBaseHLCombatWeapon, public ICustomWeapon, public ICustomWeaponScriptName
{
public:
	DECLARE_CLASS( CHLCustomWeaponGun, CBaseHLCombatWeapon );
	DECLARE_SERVERCLASS();
	DECLARE_DATADESC();

	CHLCustomWeaponGun();
	virtual void InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript );
	virtual const char *GetCustomWeaponScriptName() const { return m_iszWeaponScriptName.Get(); }
	virtual const char *GetName( void ) const { return STRING( m_iClassname ); }

	// Weapon behaviour
	virtual void			ItemPostFrame( void );
	virtual void			ItemBusyFrame( void );
	virtual bool			ReloadOrSwitchWeapons( void );
	virtual bool			Holster( CBaseCombatWeapon *pSwitchingTo = NULL );

	// Bullet launch information
	virtual const Vector	&GetBulletSpread( void );
	virtual float			GetFireRate( void ) { return m_CustomData.m_flFireRate; }
	virtual int				GetMinBurst() { return m_CustomData.m_nMinBurst; }
	virtual int				GetMaxBurst() { return m_CustomData.m_nMaxBurst; }
	virtual float			GetMinRestTime() { return m_CustomData.m_RestInterval.start; }
	virtual float			GetMaxRestTime() { return m_CustomData.m_RestInterval.start + m_CustomData.m_RestInterval.range; }

	// Autoaim
	virtual float			GetMaxAutoAimDeflection() { return 0.99f; }
	virtual float			WeaponAutoAimScale() { return m_CustomData.m_flAutoAimScale; }

	virtual void			AddViewKick( void );
	int						WeaponSoundRealtime( WeaponSound_t shoot_type );

	bool					StartReload( void );
	virtual bool			Reload( void );
	void					FillClip( void );
	virtual void			FinishReload( void );
	void					Pump( void );

	virtual void			PrimaryAttack();

	void					FireNPCPrimaryAttack( CBaseCombatCharacter *pOperator, bool bUseWeaponAngles );
	void					FireNPCSecondaryAttack( CBaseCombatCharacter *pOperator, bool bUseWeaponAngles );
	virtual void			Operator_ForceNPCFire( CBaseCombatCharacter *pOperator, bool bSecondary );
	virtual void			Operator_HandleAnimEvent( animevent_t *pEvent, CBaseCombatCharacter *pOperator );
	virtual int				CapabilitiesGet( void ) { return bits_CAP_WEAPON_RANGE_ATTACK1; }

	virtual Activity		GetPrimaryAttackActivity( void );

	virtual acttable_t		*ActivityList( void );
	virtual int				ActivityListCount( void );

private:
	void	CheckZoomToggle( void );
	void	ToggleZoom( void );

public:
	enum WeaponActTable_e
	{
		ACTTABLE_SMG1 = 0,
		ACTTABLE_PISTOL,
		ACTTABLE_REVOLVER,
		ACTTABLE_SHOTGUN,
		ACTTABLE_AR2,
		ACTTABLE_CROSSBOW,
		ACTTABLE_ANNABELLE,

		NUM_GUN_ACT_TABLES
	};

	typedef struct Data_s
	{
		float m_flFireRate;
		int m_nMinBurst;
		int m_nMaxBurst;
		interval_t m_RestInterval;

		float m_flAutoAimScale;

		Vector m_vPlayerSpread;
		Vector m_vAllySpread;
		Vector m_vNPCSpread;
		int m_nBulletsPerShot;

		// Viewkick
		float m_flMaxVerticalKick;
		float m_flSlideLimit;
		interval_t m_VerticalPunchRange;

		int m_nActTableIndex;

		bool m_bUseRecoilAnims;
		bool m_bFullAuto;
		bool m_bNextAttackFromSequence;
		bool m_bUsePumpAnimation;
		bool m_bHasSecondaryFire;
		bool m_bHasZoom;
		bool m_bZoomDuringReload;

		Data_s()
			: m_flFireRate( 0.5f )
			, m_nMinBurst( 1 )
			, m_nMaxBurst( 1 )
			, m_flAutoAimScale( 1.0f )
			, m_vPlayerSpread( VECTOR_CONE_5DEGREES )
			, m_vAllySpread( VECTOR_CONE_5DEGREES )
			, m_vNPCSpread( VECTOR_CONE_5DEGREES )
			, m_nBulletsPerShot( 1 )
			, m_flMaxVerticalKick( 1.0f )
			, m_flSlideLimit( 0.6f )
			, m_nActTableIndex( ACTTABLE_SMG1 )
			, m_bUseRecoilAnims( true )
			, m_bFullAuto( false )
			, m_bNextAttackFromSequence( false )
			, m_bUsePumpAnimation( false )
			, m_bHasSecondaryFire( false )
			, m_bHasZoom( false )
			, m_bZoomDuringReload( false )
		{
			m_RestInterval.start = 0.3f;
			m_RestInterval.range = 0.3f;
			m_VerticalPunchRange.start = 0.25f;
			m_VerticalPunchRange.range = 0.25f;
		}
	} Data_t;

	struct Cache_s : public Data_s
	{
		bool m_bFiresUnderwater;
		bool m_bAltFiresUnderwater;
		float m_fMinRange1;
		float m_fMinRange2;
		float m_fMaxRange1;
		float m_fMaxRange2;
		bool m_bReloadsSingly;

		Cache_s()
			: m_bFiresUnderwater( false )
			, m_bAltFiresUnderwater( false )
			, m_fMinRange1( 65.0f )
			, m_fMinRange2( 65.0f )
			, m_fMaxRange1( 1024.0f )
			, m_fMaxRange2( 1024.0f )
			, m_bReloadsSingly( false )
		{
		}

		bool Parse( KeyValues *pKVWeapon );
	};

private:
	CNetworkString( m_iszWeaponScriptName, 128 );

	Data_t m_CustomData;

	bool	m_bNeedPump;
	bool	m_bDelayedFire1;
	bool	m_bDelayedFire2;
	bool	m_bInZoom;
	bool	m_bMustReload;

	int		m_nShotsFired;
	float	m_flNextSoundTime;
};

IMPLEMENT_SERVERCLASS_ST( CHLCustomWeaponGun, DT_HLCustomWeaponGun )
	SendPropString( SENDINFO( m_iszWeaponScriptName ) ),
END_SEND_TABLE()

BEGIN_DATADESC( CHLCustomWeaponGun )
	DEFINE_FIELD( m_nShotsFired, FIELD_INTEGER ),
	DEFINE_FIELD( m_flNextSoundTime, FIELD_TIME ),
	DEFINE_FIELD( m_bNeedPump, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bDelayedFire1, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bDelayedFire2, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bInZoom, FIELD_BOOLEAN ),
	DEFINE_FIELD( m_bMustReload, FIELD_BOOLEAN ),
END_DATADESC()

DEFINE_CUSTOM_WEAPON_FACTORY( hl2_gun, CHLCustomWeaponGun, CHLCustomWeaponGun::Cache_s );

CHLCustomWeaponGun::CHLCustomWeaponGun()
{
	m_iszWeaponScriptName.GetForModify()[0] = '\0';
	m_bNeedPump = false;
	m_bDelayedFire1 = false;
	m_bDelayedFire2 = false;
	m_bInZoom = false;
	m_bMustReload = false;
	m_nShotsFired = 0;
	m_flNextSoundTime = 0.0f;
}

acttable_t *CHLCustomWeaponGun::ActivityList( void )
{
	switch ( m_CustomData.m_nActTableIndex )
	{
	default:
	case ACTTABLE_SMG1:
		return GetSMG1Acttable();
	case ACTTABLE_PISTOL:
		return GetPistolActtable();
	case ACTTABLE_REVOLVER:
		return s_357Acttable;
	case ACTTABLE_SHOTGUN:
		return GetShotgunActtable();
	case ACTTABLE_AR2:
		return GetAR2Acttable();
	case ACTTABLE_CROSSBOW:
		return s_CrossbowActtable;
	case ACTTABLE_ANNABELLE:
		return GetAnnabelleActtable();
	}
}

int CHLCustomWeaponGun::ActivityListCount( void )
{
	switch ( m_CustomData.m_nActTableIndex )
	{
	default:
	case ACTTABLE_SMG1:
		return GetSMG1ActtableCount();
	case ACTTABLE_PISTOL:
		return GetPistolActtableCount();
	case ACTTABLE_REVOLVER:
		return ARRAYSIZE( s_357Acttable );
	case ACTTABLE_SHOTGUN:
		return GetShotgunActtableCount();
	case ACTTABLE_AR2:
		return GetAR2ActtableCount();
	case ACTTABLE_CROSSBOW:
		return ARRAYSIZE( s_CrossbowActtable );
	case ACTTABLE_ANNABELLE:
		return GetAnnabelleActtableCount();
	}
}

static void ReadIntervalInt( const char *pString, int &iMin, int &iMax )
{
	char tempString[128];
	Q_strncpy( tempString, pString ? pString : "1", sizeof( tempString ) );

	char *token = strtok( tempString, "," );
	if ( token )
	{
		iMin = atoi( token );
		token = strtok( NULL, "," );
		if ( token )
		{
			iMax = atoi( token );
		}
		else
		{
			iMax = iMin;
		}
	}
}

bool CHLCustomWeaponGun::Cache_s::Parse( KeyValues *pKVWeapon )
{
	static const char *ppszCustomGunAnimTypes[NUM_GUN_ACT_TABLES] = {
		"smg",
		"pistol",
		"revolver",
		"shotgun",
		"ar2",
		"crossbow",
		"annabelle",
	};

	KeyValues *pkvData = pKVWeapon ? pKVWeapon->FindKey( "CustomData" ) : nullptr;
	if ( !pkvData )
		return false;

	m_flFireRate = MAX( 0.01f, pkvData->GetFloat( "fire_rate", 0.5f ) );
	ReadIntervalInt( pkvData->GetString( "npc_burst", "1" ), m_nMinBurst, m_nMaxBurst );
	m_RestInterval = ReadInterval( pkvData->GetString( "npc_rest_time", "0.3,0.6" ) );
	m_flAutoAimScale = pkvData->GetFloat( "autoaim_scale", 1.0f );
	m_bFullAuto = pkvData->GetBool( "auto_fire", false );
	m_nBulletsPerShot = MAX( 1, pkvData->GetInt( "bullets", 1 ) );
	m_bUseRecoilAnims = pkvData->GetBool( "recoil_anims", true );
	m_bReloadsSingly = pkvData->GetBool( "reload_singly", false );
	m_bFiresUnderwater = pkvData->GetBool( "fires_underwater", false );
	m_bAltFiresUnderwater = pkvData->GetBool( "alt_fires_underwater", false );
	m_bHasZoom = pkvData->GetBool( "zoom_enable", false );
	m_bZoomDuringReload = m_bHasZoom && pkvData->GetBool( "zoom_in_reload", false );

	m_fMinRange1 = pkvData->GetFloat( "range1_min", 65.0f );
	m_fMinRange2 = pkvData->GetFloat( "range2_min", 65.0f );
	m_fMaxRange1 = pkvData->GetFloat( "range1_max", 1024.0f );
	m_fMaxRange2 = pkvData->GetFloat( "range2_max", 1024.0f );

	if ( m_bFullAuto )
	{
		m_flMaxVerticalKick = pkvData->GetFloat( "viewkick_vertical_max", 1.0f );
		m_flSlideLimit = pkvData->GetFloat( "viewkick_slide_limit", 2.0f );
		m_bNextAttackFromSequence = false;
		m_bUsePumpAnimation = false;
	}
	else
	{
		m_flSlideLimit = pkvData->GetFloat( "viewpunch_side_max", 0.6f );
		m_VerticalPunchRange = ReadInterval( pkvData->GetString( "viewpunch_vertical", "0.25,0.5" ) );
		m_bNextAttackFromSequence = pkvData->GetBool( "next_attack_time_from_sequence", false );
		m_bUsePumpAnimation = pkvData->GetBool( "use_pump_anim", false );
	}

	// NOTE: Each component == sin(degrees / 2)
	float flSpread = pkvData->GetFloat( "spread", 5.0f );
	float flNPCSpread = pkvData->GetFloat( "spread_npc", flSpread );
	float flAllySpread = pkvData->GetFloat( "spread_ally", flNPCSpread );
	m_vPlayerSpread = MakeSpreadConeFromDegrees( flSpread );
	m_vNPCSpread = MakeSpreadConeFromDegrees( flNPCSpread );
	m_vAllySpread = MakeSpreadConeFromDegrees( flAllySpread );

	m_nActTableIndex = ACTTABLE_SMG1;
	const char *pszAnimType = pkvData->GetString( "anim_type", nullptr );
	if ( pszAnimType && pszAnimType[0] )
	{
		for ( int i = 0; i < NUM_GUN_ACT_TABLES; i++ )
		{
			if ( V_stricmp( pszAnimType, ppszCustomGunAnimTypes[i] ) == 0 )
			{
				m_nActTableIndex = i;
				break;
			}
		}
	}

	return true;
}

void CHLCustomWeaponGun::InitCustomWeaponFromData( const void *pData, const char *pszWeaponScript )
{
	ExtractWeaponScriptName( pszWeaponScript, m_iszWeaponScriptName.GetForModify(), 128 );
	if ( !pData )
		return;

	const Cache_s *pCache = static_cast< const Cache_s * >( pData );
	m_CustomData = *pCache;
	m_bFiresUnderwater = pCache->m_bFiresUnderwater;
	m_bAltFiresUnderwater = pCache->m_bAltFiresUnderwater;
	m_fMinRange1 = pCache->m_fMinRange1;
	m_fMinRange2 = pCache->m_fMinRange2;
	m_fMaxRange1 = pCache->m_fMaxRange1;
	m_fMaxRange2 = pCache->m_fMaxRange2;
	m_bReloadsSingly = pCache->m_bReloadsSingly;
}

const Vector &CHLCustomWeaponGun::GetBulletSpread()
{
	if ( !GetOwner() || !GetOwner()->IsNPC() )
		return m_CustomData.m_vPlayerSpread;

	if ( GetOwner()->MyNPCPointer() && GetOwner()->MyNPCPointer()->IsPlayerAlly() )
	{
		return m_CustomData.m_vAllySpread;
	}

	return m_CustomData.m_vNPCSpread;
}

void CHLCustomWeaponGun::AddViewKick( void )
{
	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	if ( !pPlayer )
		return;

	if ( m_CustomData.m_bFullAuto )
	{
		float flDuration = m_fFireDuration;

		if ( g_pGameRules->GetAutoAimMode() == AUTOAIM_ON_CONSOLE )
		{
			flDuration = MIN( flDuration, 0.75f );
		}

		CHLMachineGun::DoMachineGunKick( pPlayer, 0.5f, m_CustomData.m_flMaxVerticalKick, flDuration, m_CustomData.m_flSlideLimit );
	}
	else
	{
		QAngle viewPunch;
		viewPunch.x = RandomInterval( m_CustomData.m_VerticalPunchRange );
		viewPunch.y = RandomFloat( -m_CustomData.m_flSlideLimit, m_CustomData.m_flSlideLimit );
		viewPunch.z = 0.0f;

		pPlayer->ViewPunch( viewPunch );
	}
}

bool CHLCustomWeaponGun::Holster( CBaseCombatWeapon *pSwitchingTo )
{
	if ( m_bInZoom )
	{
		ToggleZoom();
	}

	return BaseClass::Holster( pSwitchingTo );
}

void CHLCustomWeaponGun::CheckZoomToggle( void )
{
	if ( !m_CustomData.m_bHasZoom )
		return;

	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	if ( !pPlayer )
		return;

	int iButtonsTest = IN_ATTACK3;
	if ( !m_CustomData.m_bHasSecondaryFire )
		iButtonsTest |= IN_ATTACK2;

	if ( pPlayer->m_afButtonPressed & iButtonsTest )
	{
		ToggleZoom();
	}
}

void CHLCustomWeaponGun::ToggleZoom( void )
{
	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	if ( pPlayer == NULL )
		return;

	if ( m_bInZoom )
	{
		if ( pPlayer->SetFOV( this, 0, 0.2f ) )
		{
			m_bInZoom = false;
		}
	}
	else
	{
		if ( pPlayer->SetFOV( this, 20, 0.1f ) )
		{
			m_bInZoom = true;
		}
	}
}

bool CHLCustomWeaponGun::StartReload( void )
{
	CBaseCombatCharacter *pOwner = GetOwner();
	if ( pOwner == NULL )
		return false;

	if ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
		return false;

	if ( m_iClip1 >= GetMaxClip1() )
		return false;

	if ( m_CustomData.m_bUsePumpAnimation && m_iClip1 <= 0 )
	{
		m_bNeedPump = true;
	}

	int j = MIN( 1, pOwner->GetAmmoCount( m_iPrimaryAmmoType ) );
	if ( j <= 0 )
		return false;

	SendWeaponAnim( ACT_SHOTGUN_RELOAD_START );

	// Make shotgun shell visible
	SetBodygroup( 1, 0 );

	pOwner->m_flNextAttack = gpGlobals->curtime;
	m_flNextPrimaryAttack = gpGlobals->curtime + SequenceDuration();

	if ( pOwner->IsPlayer() )
	{
		static_cast< CBasePlayer * >( pOwner )->SetAnimation( PLAYER_RELOAD );
	}

	if ( m_bInZoom && !m_CustomData.m_bZoomDuringReload )
	{
		ToggleZoom();
	}

	m_bInReload = true;
	m_bMustReload = false;
	return true;
}

bool CHLCustomWeaponGun::Reload( void )
{
	if ( m_bReloadsSingly )
	{
		if ( !m_bInReload )
		{
			Warning( "ERROR: Custom gun single-shell Reload called before StartReload!\n" );
		}

		CBaseCombatCharacter *pOwner = GetOwner();
		if ( pOwner == NULL )
			return false;

		if ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
			return false;

		if ( m_iClip1 >= GetMaxClip1() )
			return false;

		int j = MIN( 1, pOwner->GetAmmoCount( m_iPrimaryAmmoType ) );
		if ( j <= 0 )
			return false;

		FillClip();
		WeaponSound( RELOAD );
		SendWeaponAnim( ACT_VM_RELOAD );

		pOwner->m_flNextAttack = gpGlobals->curtime;
		m_flNextPrimaryAttack = gpGlobals->curtime + SequenceDuration();

		return true;
	}
	else if ( BaseClass::Reload() )
	{
		if ( m_bInZoom && !m_CustomData.m_bZoomDuringReload )
		{
			ToggleZoom();
		}

		m_bMustReload = false;
		return true;
	}

	return false;
}

void CHLCustomWeaponGun::FinishReload( void )
{
	if ( m_bReloadsSingly )
	{
		SetBodygroup( 1, 1 );

		CBaseCombatCharacter *pOwner = GetOwner();
		if ( pOwner == NULL )
			return;

		m_bInReload = false;

		SendWeaponAnim( ACT_SHOTGUN_RELOAD_FINISH );

		pOwner->m_flNextAttack = gpGlobals->curtime;
		m_flNextPrimaryAttack = gpGlobals->curtime + SequenceDuration();
	}
	else
	{
		BaseClass::FinishReload();
	}
}

void CHLCustomWeaponGun::FillClip( void )
{
	CBaseCombatCharacter *pOwner = GetOwner();
	if ( pOwner == NULL )
		return;

	if ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) > 0 )
	{
		if ( Clip1() < GetMaxClip1() )
		{
			m_iClip1++;
			pOwner->RemoveAmmo( 1, m_iPrimaryAmmoType );
		}
	}
}

void CHLCustomWeaponGun::Pump( void )
{
	CBaseCombatCharacter *pOwner = GetOwner();
	if ( pOwner == NULL )
		return;

	m_bNeedPump = false;

	WeaponSound( SPECIAL1 );
	SendWeaponAnim( ACT_SHOTGUN_PUMP );

	pOwner->m_flNextAttack = gpGlobals->curtime + SequenceDuration();
	m_flNextPrimaryAttack = gpGlobals->curtime + SequenceDuration();
}

bool CHLCustomWeaponGun::ReloadOrSwitchWeapons( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return false;

	m_bFireOnEmpty = false;

	if ( !HasAnyAmmo() && m_flNextPrimaryAttack < gpGlobals->curtime && m_flNextSecondaryAttack < gpGlobals->curtime )
	{
		if ( ( ( GetWeaponFlags() & ITEM_FLAG_NOAUTOSWITCHEMPTY ) == false ) && ( g_pGameRules->SwitchToNextBestWeapon( pOwner, this ) ) )
		{
			m_flNextPrimaryAttack = gpGlobals->curtime + 0.3f;
			return true;
		}
	}
	else
	{
		if ( UsesClipsForAmmo1() && !AutoFiresFullClip() &&
			( m_iClip1 == 0 ) &&
			( GetWeaponFlags() & ITEM_FLAG_NOAUTORELOAD ) == false &&
			m_flNextPrimaryAttack < gpGlobals->curtime &&
			m_flNextSecondaryAttack < gpGlobals->curtime )
		{
			if ( m_bReloadsSingly )
				return StartReload();
			else
				return Reload();
		}
	}

	return false;
}

void CHLCustomWeaponGun::ItemBusyFrame( void )
{
	BaseClass::ItemBusyFrame();

	if ( m_CustomData.m_bZoomDuringReload )
		CheckZoomToggle();
}

void CHLCustomWeaponGun::ItemPostFrame( void )
{
	CBasePlayer *pOwner = ToBasePlayer( GetOwner() );
	if ( !pOwner )
		return;

	if ( ( pOwner->m_nButtons & IN_ATTACK ) == false )
	{
		m_nShotsFired = 0;
	}

	UpdateAutoFire();

	if ( m_CustomData.m_bZoomDuringReload || !m_bInReload )
		CheckZoomToggle();

	if ( m_bReloadsSingly )
	{
		if ( m_bInReload )
		{
			m_fFireDuration = 0.0f;

			if ( ( pOwner->m_nButtons & IN_ATTACK ) && ( m_iClip1 >= 1 ) )
			{
				m_bInReload = false;
				m_bNeedPump = false;
				m_bDelayedFire1 = true;
			}
			else if ( m_CustomData.m_bHasSecondaryFire && ( pOwner->m_nButtons & IN_ATTACK2 ) && ( m_iClip1 >= 2 ) )
			{
				m_bInReload = false;
				m_bNeedPump = false;
				m_bDelayedFire2 = true;
			}
			else if ( m_flNextPrimaryAttack <= gpGlobals->curtime )
			{
				if ( pOwner->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
				{
					FinishReload();
					return;
				}
				if ( m_iClip1 < GetMaxClip1() )
				{
					Reload();
					return;
				}
				else
				{
					FinishReload();
					return;
				}
			}
		}
		else
		{
			SetBodygroup( 1, 1 );
		}
	}
	else if ( UsesClipsForAmmo1() )
	{
		CheckReload();
	}

	if ( m_CustomData.m_bUsePumpAnimation && m_bNeedPump && ( m_flNextPrimaryAttack <= gpGlobals->curtime ) )
	{
		m_fFireDuration = 0.0f;
		Pump();
		return;
	}

	m_fFireDuration = ( pOwner->m_nButtons & IN_ATTACK ) ? ( m_fFireDuration + gpGlobals->frametime ) : 0.0f;

	bool bFired = false;

	// Secondary attack has priority
	if ( m_CustomData.m_bHasSecondaryFire && !m_bMustReload && ( m_bDelayedFire2 || ( pOwner->m_nButtons & IN_ATTACK2 ) ) && ( m_flNextSecondaryAttack <= gpGlobals->curtime ) )
	{
		m_bDelayedFire2 = false;

		if ( UsesSecondaryAmmo() && pOwner->GetAmmoCount( m_iSecondaryAmmoType ) <= 0 )
		{
			if ( m_flNextEmptySoundTime < gpGlobals->curtime )
			{
				WeaponSound( EMPTY );
				m_flNextSecondaryAttack = m_flNextEmptySoundTime = gpGlobals->curtime + 0.5f;
			}
		}
		else if ( pOwner->GetWaterLevel() == 3 && m_bAltFiresUnderwater == false )
		{
			WeaponSound( EMPTY );
			m_flNextPrimaryAttack = gpGlobals->curtime + 0.2f;
			return;
		}
		else
		{
			if ( !IsX360() || !ClassMatches( "weapon_crossbow" ) )
			{
				bFired = ShouldBlockPrimaryFire();
			}

			SecondaryAttack();

			if ( UsesClipsForAmmo2() )
			{
				if ( m_iClip2 < 1 )
				{
					pOwner->RemoveAmmo( 1, m_iSecondaryAmmoType );
					m_iClip2 = m_iClip2 + 1;
				}
			}
		}
	}

	if ( !bFired && !m_bMustReload && ( m_bDelayedFire1 || ( pOwner->m_nButtons & IN_ATTACK ) ) && ( m_flNextPrimaryAttack <= gpGlobals->curtime ) )
	{
		m_bDelayedFire1 = false;

		if ( ( UsesClipsForAmmo1() && m_iClip1 <= 0 ) || ( !UsesClipsForAmmo1() && pOwner->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 ) )
		{
			HandleFireOnEmpty();
		}
		else if ( pOwner->GetWaterLevel() == 3 && m_bFiresUnderwater == false )
		{
			WeaponSound( EMPTY );
			m_flNextPrimaryAttack = gpGlobals->curtime + 0.2f;
			return;
		}
		else
		{
			if ( ( pOwner->m_afButtonPressed & IN_ATTACK ) || ( pOwner->m_afButtonReleased & IN_ATTACK2 ) )
			{
				m_flNextPrimaryAttack = gpGlobals->curtime;
			}

			PrimaryAttack();

			if ( AutoFiresFullClip() )
			{
				m_bFiringWholeClip = true;
			}
		}
	}

	if ( ( ( pOwner->m_nButtons & IN_RELOAD ) || m_bMustReload ) && UsesClipsForAmmo1() && !m_bInReload )
	{
		if ( m_bReloadsSingly )
			StartReload();
		else
			Reload();

		m_fFireDuration = 0.0f;
	}
	else if ( !( ( pOwner->m_nButtons & IN_ATTACK ) || ( pOwner->m_nButtons & IN_ATTACK2 ) || ( CanReload() && ( pOwner->m_nButtons & IN_RELOAD ) ) ) )
	{
		if ( !ReloadOrSwitchWeapons() && ( m_bInReload == false ) )
		{
			WeaponIdle();
		}
	}
}

void CHLCustomWeaponGun::PrimaryAttack()
{
	CBasePlayer *pPlayer = ToBasePlayer( GetOwner() );
	if ( !pPlayer )
		return;

	if ( ( UsesClipsForAmmo1() && m_iClip1 <= 0 ) || ( !UsesClipsForAmmo1() && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 ) )
		return;

	if ( m_CustomData.m_bFullAuto )
	{
		m_nShotsFired++;

		pPlayer->DoMuzzleFlash();

		int iBulletsToFire = 0;
		float fireRate = MAX( 0.01f, GetFireRate() );

		// MUST call sound before removing a round from the clip
		while ( m_flNextPrimaryAttack <= gpGlobals->curtime )
		{
			WeaponSound( SINGLE, m_flNextPrimaryAttack );
			m_flNextPrimaryAttack = m_flNextPrimaryAttack + fireRate;
			iBulletsToFire++;
		}

		if ( UsesClipsForAmmo1() )
		{
			if ( iBulletsToFire > m_iClip1 )
				iBulletsToFire = m_iClip1;
			m_iClip1 -= iBulletsToFire;
		}
		else
		{
			int iAmmo = pPlayer->GetAmmoCount( m_iPrimaryAmmoType );
			if ( iBulletsToFire > iAmmo )
				iBulletsToFire = iAmmo;
			pPlayer->RemoveAmmo( iBulletsToFire, m_iPrimaryAmmoType );
		}

		FireBulletsInfo_t info;
		info.m_iShots = iBulletsToFire * m_CustomData.m_nBulletsPerShot;
		info.m_vecSrc = pPlayer->Weapon_ShootPosition();
		info.m_vecDirShooting = pPlayer->GetAutoaimVector( AUTOAIM_SCALE_DEFAULT );
		info.m_vecSpread = pPlayer->GetAttackSpread( this );
		info.m_flDistance = MAX_TRACE_LENGTH;
		info.m_iAmmoType = m_iPrimaryAmmoType;
		info.m_iTracerFreq = 2;
		FireBullets( info );

		SendWeaponAnim( GetPrimaryAttackActivity() );
	}
	else
	{
		if ( !m_CustomData.m_bNextAttackFromSequence && !m_CustomData.m_bUsePumpAnimation && !( pPlayer->m_afButtonPressed & IN_ATTACK ) )
			return;

		m_nShotsFired++;

		WeaponSound( SINGLE );
		pPlayer->DoMuzzleFlash();
		SendWeaponAnim( GetPrimaryAttackActivity() );

		m_flNextPrimaryAttack = gpGlobals->curtime + ( ( m_CustomData.m_bNextAttackFromSequence || m_CustomData.m_bUsePumpAnimation ) ? GetViewModelSequenceDuration() : GetFireRate() );

		if ( UsesClipsForAmmo1() )
		{
			m_iClip1 -= 1;
		}
		else
		{
			pPlayer->RemoveAmmo( 1, m_iPrimaryAmmoType );
		}

		Vector vecSrc = pPlayer->Weapon_ShootPosition();
		Vector vecAiming = pPlayer->GetAutoaimVector( AUTOAIM_SCALE_DEFAULT );

		pPlayer->SetMuzzleFlashTime( gpGlobals->curtime + 1.0f );

		pPlayer->FireBullets( m_CustomData.m_nBulletsPerShot, vecSrc, vecAiming, GetBulletSpread(), MAX_TRACE_LENGTH, m_iPrimaryAmmoType, 0, -1, -1, 0, NULL, ( m_CustomData.m_nBulletsPerShot > 1 ), true );

		if ( m_CustomData.m_bUsePumpAnimation && ( UsesClipsForAmmo1() ? ( m_iClip1 > 0 ) : ( pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) > 0 ) ) )
		{
			m_bNeedPump = true;
		}
	}

	m_iPrimaryAttacks++;

	AddViewKick();

	CSoundEnt::InsertSound( SOUND_COMBAT, GetAbsOrigin(), SOUNDENT_VOLUME_MACHINEGUN, 0.2f, pPlayer );

	if ( ( !UsesClipsForAmmo1() || !m_iClip1 ) && pPlayer->GetAmmoCount( m_iPrimaryAmmoType ) <= 0 )
	{
		pPlayer->SetSuitUpdate( "!HEV_AMO0", FALSE, 0 );
	}

	pPlayer->SetAnimation( PLAYER_ATTACK1 );
	pPlayer->SetMuzzleFlashTime( gpGlobals->curtime + 0.5f );
}

Activity CHLCustomWeaponGun::GetPrimaryAttackActivity( void )
{
	if ( !m_CustomData.m_bUseRecoilAnims || m_nShotsFired < 2 )
		return ACT_VM_PRIMARYATTACK;

	if ( m_nShotsFired < 3 )
		return ACT_VM_RECOIL1;

	if ( m_nShotsFired < 4 )
		return ACT_VM_RECOIL2;

	return ACT_VM_RECOIL3;
}

int CHLCustomWeaponGun::WeaponSoundRealtime( WeaponSound_t shoot_type )
{
	int numBullets = 0;
	float fireRate = MAX( 0.01f, GetFireRate() );

	if ( m_flNextSoundTime < gpGlobals->curtime )
	{
		m_flNextSoundTime = gpGlobals->curtime;
	}

	float dt = Clamp( m_flAnimTime - m_flPrevAnimTime, 0.0f, 0.2f );
	if ( m_flNextSoundTime < gpGlobals->curtime + dt )
	{
		WeaponSound( shoot_type, m_flNextSoundTime );
		m_flNextSoundTime += fireRate;
		numBullets++;
	}
	if ( m_flNextSoundTime < gpGlobals->curtime + dt )
	{
		WeaponSound( shoot_type, m_flNextSoundTime );
		m_flNextSoundTime += fireRate;
		numBullets++;
	}

	return numBullets;
}

void CHLCustomWeaponGun::FireNPCPrimaryAttack( CBaseCombatCharacter *pOperator, bool bUseWeaponAngles )
{
	if ( !pOperator )
		return;

	Vector vecShootOrigin, vecShootDir;
	CAI_BaseNPC *npc = pOperator->MyNPCPointer();
	int iMuzzle = LookupAttachment( "muzzle" );

	if ( !npc )
		return;

	if ( bUseWeaponAngles )
	{
		QAngle angShootDir;
		GetAttachment( iMuzzle, vecShootOrigin, angShootDir );
		AngleVectors( angShootDir, &vecShootDir );
	}
	else
	{
		vecShootOrigin = pOperator->Weapon_ShootPosition();
		vecShootDir = npc->GetActualShootTrajectory( vecShootOrigin );
	}

	CSoundEnt::InsertSound( SOUND_COMBAT | SOUND_CONTEXT_GUNFIRE, pOperator->GetAbsOrigin(), SOUNDENT_VOLUME_MACHINEGUN, 0.2f, pOperator, SOUNDENT_CHANNEL_WEAPON, pOperator->GetEnemy() );

	const Vector &vecSpread = ( bUseWeaponAngles || m_CustomData.m_nBulletsPerShot > 1 ) ? GetBulletSpread() : VECTOR_CONE_PRECALCULATED;
	if ( m_CustomData.m_bFullAuto )
	{
		int nShots = WeaponSoundRealtime( SINGLE_NPC );
		if ( nShots <= 0 )
			nShots = 1;
		if ( UsesClipsForAmmo1() && m_iClip1 > 0 && nShots > m_iClip1 )
			nShots = m_iClip1;

		pOperator->FireBullets( nShots * m_CustomData.m_nBulletsPerShot, vecShootOrigin, vecShootDir, vecSpread, MAX_TRACE_LENGTH, m_iPrimaryAmmoType, 2, entindex(), iMuzzle );
		pOperator->DoMuzzleFlash();
		if ( UsesClipsForAmmo1() )
			m_iClip1 = MAX( 0, m_iClip1 - nShots );
	}
	else
	{
		WeaponSound( SINGLE_NPC );
		pOperator->FireBullets( m_CustomData.m_nBulletsPerShot, vecShootOrigin, vecShootDir, vecSpread, MAX_TRACE_LENGTH, m_iPrimaryAmmoType, 2, entindex(), iMuzzle );
		pOperator->DoMuzzleFlash();
		if ( UsesClipsForAmmo1() )
			m_iClip1 = MAX( 0, m_iClip1 - 1 );
	}
}

void CHLCustomWeaponGun::FireNPCSecondaryAttack( CBaseCombatCharacter *pOperator, bool bUseWeaponAngles )
{
}

void CHLCustomWeaponGun::Operator_ForceNPCFire( CBaseCombatCharacter *pOperator, bool bSecondary )
{
	if ( bSecondary )
	{
		FireNPCSecondaryAttack( pOperator, true );
	}
	else
	{
		if ( UsesClipsForAmmo1() )
		{
			m_iClip1++;
		}
		FireNPCPrimaryAttack( pOperator, true );
	}
}

void CHLCustomWeaponGun::Operator_HandleAnimEvent( animevent_t *pEvent, CBaseCombatCharacter *pOperator )
{
	switch ( pEvent->event )
	{
	case EVENT_WEAPON_SMG1:
	case EVENT_WEAPON_SHOTGUN_FIRE:
	case EVENT_WEAPON_AR1:
	case EVENT_WEAPON_AR2:
	case EVENT_WEAPON_HMG1:
	case EVENT_WEAPON_SMG2:
	case EVENT_WEAPON_SNIPER_RIFLE_FIRE:
	case EVENT_WEAPON_PISTOL_FIRE:
		FireNPCPrimaryAttack( pOperator, false );
		break;

	case EVENT_WEAPON_AR2_ALTFIRE:
		FireNPCSecondaryAttack( pOperator, false );
		break;

	default:
		CBaseCombatWeapon::Operator_HandleAnimEvent( pEvent, pOperator );
		break;
	}
}
