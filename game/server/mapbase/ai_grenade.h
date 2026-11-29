//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Reusable grenade & alt-fire AI template for HL2 NPCs (native 64-bit).
//
//==================================================================================//

#ifndef AI_GRENADE_H
#define AI_GRENADE_H
#ifdef _WIN32
#pragma once
#endif

#include "cbase.h"
#include "ai_basenpc.h"
#include "npcevent.h"
#include "grenade_frag.h"
#include "basegrenade_shared.h"
#include "ai_squad.h"
#include "mapbase/GlobalStrings.h"
#include "gameweaponmanager.h"
#include "hl2_gamerules.h"
#include "weapon_physcannon.h"
#include "globalstate.h"
#include "ai_hint.h"
#include "soundent.h"

#define COMBINE_AE_GREN_TOSS			( 7 )
#define COMBINE_GRENADE_THROW_SPEED		650
#define COMBINE_GRENADE_TIMER			3.5
#define COMBINE_GRENADE_FLUSH_TIME		3.0
#define COMBINE_GRENADE_FLUSH_DIST		256.0
#define COMBINE_MIN_GRENADE_CLEAR_DIST	250

#define DEFINE_AIGRENADE_DATADESC() \
	DEFINE_KEYFIELD( m_iNumGrenades, FIELD_INTEGER, "NumGrenades" ), \
	DEFINE_FIELD( m_flNextGrenadeCheck, FIELD_TIME ), \
	DEFINE_FIELD( m_hForcedGrenadeTarget, FIELD_EHANDLE ), \
	DEFINE_FIELD( m_flNextAltFireTime, FIELD_TIME ), \
	DEFINE_FIELD( m_vecAltFireTarget, FIELD_VECTOR ), \
	DEFINE_FIELD( m_vecTossVelocity, FIELD_VECTOR ), \
	DEFINE_FIELD( m_iLastAnimEventHandled, FIELD_INTEGER ), \
	DEFINE_INPUTFUNC( FIELD_STRING, "ThrowGrenadeAtTarget", InputThrowGrenadeAtTarget ), \
	DEFINE_INPUTFUNC( FIELD_STRING, "ThrowGrenadeGestureAtTarget", InputThrowGrenadeGestureAtTarget ), \
	DEFINE_INPUTFUNC( FIELD_INTEGER, "SetGrenades", InputSetGrenades ), \
	DEFINE_INPUTFUNC( FIELD_INTEGER, "AddGrenades", InputAddGrenades ), \
	DEFINE_OUTPUT( m_OnThrowGrenade, "OnThrowGrenade" ), \
	DEFINE_OUTPUT( m_OnOutOfGrenades, "OnOutOfGrenades" ),

#define SMGGrenadeArc( shootpos, targetpos ) \
	Vector vecShootPos = shootpos; \
	Vector vecThrow = ( targetpos - vecShootPos ); \
	float time = MAX( 0.01f, vecThrow.Length() / 600.0f ); \
	vecThrow = vecThrow * ( 1.0f / time ); \
	vecThrow.z += ( GetCurrentGravity() * 0.5f ) * time * 0.5f; \
	Vector vecFace = vecShootPos + ( vecThrow * 0.5f ); \
	AddFacingTarget( vecFace, 1.0f, 0.5f );

#define MASK_COMBINE_BALL_LOS MASK_SHOT_HULL

extern int COMBINE_AE_BEGIN_ALTFIRE;
extern int COMBINE_AE_ALTFIRE;

extern ConVar ai_grenade_always_drop;

enum eGrenadeCapabilities
{
	GRENCAP_GRENADE = ( 1 << 0 ),
	GRENCAP_ALTFIRE = ( 1 << 1 ),
};

enum eGrenadeDropCapabilities
{
	GRENDROPCAP_GRENADE = ( 1 << 0 ),
	GRENDROPCAP_ALTFIRE = ( 1 << 1 ),
	GRENDROPCAP_INTERRUPTED = ( 1 << 2 ),
};

class CAI_GrenadeUserSink
{
public:
	CAI_GrenadeUserSink() {}
	virtual ~CAI_GrenadeUserSink() {}

	virtual bool UsingOnThrowGrenade() { return false; }
	virtual void DelayGrenadeCheck( float delay ) {}
};

template < class BASE_NPC >
class CAI_GrenadeUser : public BASE_NPC, public CAI_GrenadeUserSink
{
	DECLARE_CLASS_NOFRIEND( CAI_GrenadeUser, BASE_NPC );

public:
	CAI_GrenadeUser()
		: CAI_GrenadeUserSink()
		, m_iNumGrenades( 0 )
		, m_flNextGrenadeCheck( 0.0f )
		, m_flNextAltFireTime( 0.0f )
		, m_vecAltFireTarget( vec3_origin )
		, m_vecTossVelocity( vec3_origin )
		, m_iLastAnimEventHandled( -1 )
	{
	}

	void AddGrenades( int inc, CBaseEntity *pLastGrenade = NULL )
	{
		m_iNumGrenades += inc;
		if ( m_iNumGrenades <= 0 )
			m_OnOutOfGrenades.Set( pLastGrenade, pLastGrenade, this );
	}

	virtual bool IsAltFireCapable() { return ( this->GetActiveWeapon() && this->GetActiveWeapon()->UsesSecondaryAmmo() ); }
	virtual bool IsGrenadeCapable() { return true; }
	inline bool HasGrenades() const { return m_iNumGrenades > 0; }

	void InputSetGrenades( inputdata_t &inputdata ) { AddGrenades( inputdata.value.Int() - m_iNumGrenades ); }
	void InputAddGrenades( inputdata_t &inputdata ) { AddGrenades( inputdata.value.Int() ); }
	void InputThrowGrenadeAtTarget( inputdata_t &inputdata );
	void InputThrowGrenadeGestureAtTarget( inputdata_t &inputdata );

	virtual void DelayGrenadeCheck( float delay ) { m_flNextGrenadeCheck = gpGlobals->curtime + delay; }

	void HandleAnimEvent( animevent_t *pEvent );
	void SetActivity( Activity NewActivity );

	virtual const char *GetGrenadeAttachment() { return "anim_attachment_LH"; }

	void ClearAttackConditions( void );
	bool FValidateHintType( CAI_Hint *pHint );

	Vector GetAltFireTarget() const { return m_vecAltFireTarget; }
	virtual bool CanAltFireEnemy( bool bUseFreeKnowledge );
	void DelayAltFireAttack( float flDelay );
	void DelaySquadAltFireAttack( float flDelay );

	virtual bool CanGrenadeEnemy( bool bUseFreeKnowledge = true );
	bool CanThrowGrenade( const Vector &vecTarget );
	bool CheckCanThrowGrenade( const Vector &vecTarget );

	virtual bool UsingOnThrowGrenade() { return m_OnThrowGrenade.NumberOfElements() > 0; }

	void DropGrenadeItemsOnDeath( const CTakeDamageInfo &info, CBasePlayer *pPlayer );
	virtual bool ShouldDropGrenades() { return HasGrenades(); }
	virtual bool ShouldDropInterruptedGrenades() { return true; }
	virtual bool ShouldDropAltFire() { return HasGrenades(); }

protected:
	void StartTask_FaceAltFireTarget( const Task_t *pTask );
	void StartTask_GetPathToForced( const Task_t *pTask );
	void StartTask_DeferSquad( const Task_t *pTask );

	void RunTask_FaceAltFireTarget( const Task_t *pTask );
	void RunTask_GetPathToForced( const Task_t *pTask );
	void RunTask_FaceTossDir( const Task_t *pTask );

protected:
	int m_iNumGrenades;
	float m_flNextGrenadeCheck;
	EHANDLE m_hForcedGrenadeTarget;

	float m_flNextAltFireTime;
	Vector m_vecAltFireTarget;
	Vector m_vecTossVelocity;

	int m_iLastAnimEventHandled;

	COutputEHANDLE m_OnThrowGrenade;
	COutputEHANDLE m_OnOutOfGrenades;
};

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::HandleAnimEvent( animevent_t *pEvent )
{
	if ( pEvent->event == COMBINE_AE_BEGIN_ALTFIRE )
	{
		if ( this->GetActiveWeapon() )
			this->GetActiveWeapon()->WeaponSound( SPECIAL1 );

		m_iLastAnimEventHandled = pEvent->event;
		return;
	}
	if ( pEvent->event == COMBINE_AE_ALTFIRE )
	{
		animevent_t fakeEvent;
		fakeEvent.pSource = this;
		fakeEvent.event = EVENT_WEAPON_AR2_ALTFIRE;

		if ( this->GetActiveWeapon() )
			this->GetActiveWeapon()->Operator_HandleAnimEvent( &fakeEvent, this );

		DelaySquadAltFireAttack( 10.0f );
		AddGrenades( -1 );
		m_iLastAnimEventHandled = pEvent->event;
		return;
	}
	if ( pEvent->event == COMBINE_AE_GREN_TOSS )
	{
		Vector vecSpin;
		vecSpin.x = random->RandomFloat( -1000.0f, 1000.0f );
		vecSpin.y = random->RandomFloat( -1000.0f, 1000.0f );
		vecSpin.z = random->RandomFloat( -1000.0f, 1000.0f );

		Vector vecStart;
		this->GetAttachment( GetGrenadeAttachment(), vecStart );

		if ( this->GetState() == NPC_STATE_SCRIPT )
		{
			Vector forward, up, vecThrow;
			this->GetVectors( &forward, NULL, &up );
			vecThrow = forward * 750.0f + up * 175.0f;

			CBaseEntity *pGrenade = Fraggrenade_Create( vecStart, vec3_angle, vecThrow, vecSpin, this, COMBINE_GRENADE_TIMER, !this->IsPlayerAlly() );
			m_OnThrowGrenade.Set( pGrenade, pGrenade, this );
		}
		else
		{
			CBaseEntity *pGrenade = Fraggrenade_Create( vecStart, vec3_angle, m_vecTossVelocity, vecSpin, this, COMBINE_GRENADE_TIMER, !this->IsPlayerAlly() );
			m_OnThrowGrenade.Set( pGrenade, pGrenade, this );
			AddGrenades( -1, pGrenade );
		}

		m_flNextGrenadeCheck = gpGlobals->curtime + 6.0f;
		m_iLastAnimEventHandled = pEvent->event;
		return;
	}

	BaseClass::HandleAnimEvent( pEvent );
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::SetActivity( Activity NewActivity )
{
	BaseClass::SetActivity( NewActivity );
	m_iLastAnimEventHandled = -1;
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::InputThrowGrenadeAtTarget( inputdata_t &inputdata )
{
	if ( this->GetState() == NPC_STATE_SCRIPT && this->m_hCine )
		return;

	CBaseEntity *pEntity = gEntList.FindEntityByName( NULL, inputdata.value.String(), this, inputdata.pActivator, inputdata.pCaller );
	if ( !pEntity )
	{
		DevMsg( "%s (%s) received ThrowGrenadeAtTarget input, but couldn't find target entity '%s'\n",
			this->GetClassname(), this->GetDebugName(), inputdata.value.String() );
		return;
	}

	m_hForcedGrenadeTarget = pEntity;
	m_flNextGrenadeCheck = 0.0f;
	this->ClearSchedule( "Told to throw grenade via input" );
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::InputThrowGrenadeGestureAtTarget( inputdata_t &inputdata )
{
	CBaseEntity *pEntity = gEntList.FindEntityByName( NULL, inputdata.value.String(), this, inputdata.pActivator, inputdata.pCaller );
	if ( !pEntity )
	{
		DevMsg( "%s (%s) received ThrowGrenadeGestureAtTarget input, but couldn't find target entity '%s'\n",
			this->GetClassname(), this->GetDebugName(), inputdata.value.String() );
		return;
	}

	m_hForcedGrenadeTarget = pEntity;
	m_flNextGrenadeCheck = 0.0f;
	this->ClearSchedule( "Told to throw grenade gesture via input" );
}

template < class BASE_NPC >
bool CAI_GrenadeUser< BASE_NPC >::CanAltFireEnemy( bool bUseFreeKnowledge )
{
	if ( !HasGrenades() || !IsAltFireCapable() || !this->GetActiveWeapon() || this->IsCrouching() )
		return false;

	if ( gpGlobals->curtime < m_flNextAltFireTime || gpGlobals->curtime < m_flNextGrenadeCheck )
		return false;

	if ( !this->GetEnemy() )
		return false;

	if ( !EntIsClass( this->GetActiveWeapon(), gm_isz_class_AR2 ) && !EntIsClass( this->GetActiveWeapon(), gm_isz_class_SMG1 ) )
		return false;

	CBaseEntity *pEnemy = this->GetEnemy();
	Vector vecTarget = bUseFreeKnowledge
		? ( this->GetEnemies()->LastKnownPosition( pEnemy ) + ( pEnemy->GetViewOffset() * 0.75f ) )
		: ( this->GetEnemies()->LastSeenPosition( pEnemy ) + ( pEnemy->GetViewOffset() * 0.75f ) );

	trace_t tr;
	Vector mins( -12, -12, -12 );
	Vector maxs( 12, 12, 12 );
	Vector vShootPosition = this->EyePosition();
	if ( this->GetActiveWeapon() )
		this->GetActiveWeapon()->GetAttachment( "muzzle", vShootPosition );

	UTIL_TraceHull( vShootPosition, vecTarget, mins, maxs, MASK_COMBINE_BALL_LOS, this, COLLISION_GROUP_NONE, &tr );

	float flLength = ( vShootPosition - vecTarget ).Length() * tr.fraction;
	if ( tr.fraction >= 0.65f && ( !tr.m_pEnt || !tr.m_pEnt->IsWorld() ) && flLength > 128.0f )
	{
		m_vecAltFireTarget = vecTarget;
		return true;
	}

	m_vecAltFireTarget = vec3_origin;
	m_flNextGrenadeCheck = gpGlobals->curtime + 1.0f;
	return false;
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::DelayAltFireAttack( float flDelay )
{
	float flNextAltFire = gpGlobals->curtime + flDelay;
	if ( flNextAltFire > m_flNextAltFireTime )
		m_flNextAltFireTime = flNextAltFire;
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::DelaySquadAltFireAttack( float flDelay )
{
	DelayAltFireAttack( flDelay );

	AISquadIter_t iter;
	CAI_Squad *pSquad = this->GetSquad();
	CAI_BaseNPC *pSquadmate = pSquad ? pSquad->GetFirstMember( &iter ) : NULL;
	while ( pSquadmate )
	{
		CAI_GrenadeUser *pUser = dynamic_cast< CAI_GrenadeUser * >( pSquadmate );
		if ( pUser && pUser->IsAltFireCapable() )
			pUser->DelayAltFireAttack( flDelay );

		pSquadmate = pSquad->GetNextMember( &iter );
	}
}

template < class BASE_NPC >
bool CAI_GrenadeUser< BASE_NPC >::CanGrenadeEnemy( bool bUseFreeKnowledge )
{
	CBaseEntity *pEnemy = this->GetEnemy();
	if ( !pEnemy )
		return false;

	if ( bUseFreeKnowledge )
		return CanThrowGrenade( this->GetEnemies()->LastKnownPosition( pEnemy ) );

	return CanThrowGrenade( this->GetEnemies()->LastSeenPosition( pEnemy ) );
}

template < class BASE_NPC >
bool CAI_GrenadeUser< BASE_NPC >::CanThrowGrenade( const Vector &vecTarget )
{
	if ( m_iNumGrenades < 1 || !IsGrenadeCapable() || gpGlobals->curtime < m_flNextGrenadeCheck )
		return false;

	float flDist = ( vecTarget - this->GetAbsOrigin() ).Length();
	if ( flDist > 1024.0f || flDist < 128.0f )
	{
		m_flNextGrenadeCheck = gpGlobals->curtime + 1.0f;
		return false;
	}

	if ( this->m_flGroundSpeed != 0.0f )
		return false;

	CAI_Squad *pSquad = this->GetSquad();
	if ( pSquad && pSquad->SquadMemberInRange( vecTarget, COMBINE_MIN_GRENADE_CLEAR_DIST ) )
	{
		m_flNextGrenadeCheck = gpGlobals->curtime + 1.0f;
		CSoundEnt::InsertSound( SOUND_MOVE_AWAY, vecTarget, COMBINE_MIN_GRENADE_CLEAR_DIST, 0.1f, this );
		return false;
	}

	return CheckCanThrowGrenade( vecTarget );
}

template < class BASE_NPC >
bool CAI_GrenadeUser< BASE_NPC >::CheckCanThrowGrenade( const Vector &vecTarget )
{
	Vector vecToss;
	Vector vecMins( -4, -4, -4 );
	Vector vecMaxs( 4, 4, 4 );
	if ( this->FInViewCone( vecTarget ) && CBaseEntity::FVisible( vecTarget ) )
	{
		vecToss = VecCheckThrow( this, this->EyePosition(), vecTarget, COMBINE_GRENADE_THROW_SPEED, 1.0f, &vecMins, &vecMaxs );
	}
	else
	{
		trace_t tr;
		AI_TraceLine( this->EyePosition(), this->EyePosition() + Vector( 0, 0, 64 ), MASK_SHOT, this, COLLISION_GROUP_NONE, &tr );
		if ( tr.fraction != 1.0f )
			return false;

		vecToss = VecCheckToss( this, this->EyePosition(), vecTarget, -1.0f, 1.0f, true, &vecMins, &vecMaxs );
	}

	m_flNextGrenadeCheck = gpGlobals->curtime + 1.0f;
	if ( vecToss != vec3_origin )
	{
		m_vecTossVelocity = vecToss;
		return true;
	}
	return false;
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::ClearAttackConditions()
{
	bool fCanRangeAttack2 = IsGrenadeCapable() && this->HasCondition( COND_CAN_RANGE_ATTACK2 );
	BaseClass::ClearAttackConditions();
	if ( fCanRangeAttack2 )
		this->SetCondition( COND_CAN_RANGE_ATTACK2 );
}

template < class BASE_NPC >
bool CAI_GrenadeUser< BASE_NPC >::FValidateHintType( CAI_Hint *pHint )
{
	return BaseClass::FValidateHintType( pHint );
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::DropGrenadeItemsOnDeath( const CTakeDamageInfo &info, CBasePlayer *pPlayer )
{
	if ( IsAltFireCapable() && ShouldDropAltFire() )
	{
		CBaseEntity *pItem;
		if ( this->GetActiveWeapon() && FClassnameIs( this->GetActiveWeapon(), "weapon_smg1" ) )
			pItem = this->DropItem( "item_ammo_smg1_grenade", this->WorldSpaceCenter() + RandomVector( -4, 4 ), RandomAngle( 0, 360 ) );
		else
			pItem = this->DropItem( "item_ammo_ar2_altfire", this->WorldSpaceCenter() + RandomVector( -4, 4 ), RandomAngle( 0, 360 ) );

		if ( pItem )
		{
			IPhysicsObject *pObj = pItem->VPhysicsGetObject();
			if ( pObj )
			{
				Vector vel = RandomVector( -64.0f, 64.0f );
				AngularImpulse angImp = RandomAngularImpulse( -300.0f, 300.0f );
				vel[2] = 0.0f;
				pObj->AddVelocity( &vel, &angImp );
			}

			if ( info.GetDamageType() & DMG_DISSOLVE )
			{
				CBaseAnimating *pAnimating = dynamic_cast< CBaseAnimating * >( pItem );
				if ( pAnimating )
					pAnimating->Dissolve( NULL, gpGlobals->curtime, false, ENTITY_DISSOLVE_NORMAL );
			}
			else
			{
				WeaponManager_AddManaged( pItem );
			}
		}
	}

	if ( IsGrenadeCapable() )
	{
		if ( ShouldDropGrenades() )
		{
			CHalfLife2 *pHL2GameRules = static_cast< CHalfLife2 * >( g_pGameRules );
			if ( pHL2GameRules && pHL2GameRules->NPC_ShouldDropGrenade( pPlayer ) )
			{
				this->DropItem( "weapon_frag", this->WorldSpaceCenter() + RandomVector( -4, 4 ), RandomAngle( 0, 360 ) );
				pHL2GameRules->NPC_DroppedGrenade();
			}
		}

		if ( this->GetActivity() == ACT_RANGE_ATTACK2 && ShouldDropInterruptedGrenades() && m_iLastAnimEventHandled != COMBINE_AE_GREN_TOSS )
		{
			Vector vecStart;
			this->GetAttachment( GetGrenadeAttachment(), vecStart );

			CBaseEntity *pItem = this->DropItem( "weapon_frag", vecStart, RandomAngle( 0, 360 ) );
			if ( pItem )
			{
				IPhysicsObject *pObj = pItem->VPhysicsGetObject();
				if ( pObj )
				{
					Vector vel( random->RandomFloat( -100.0f, 100.0f ), random->RandomFloat( -100.0f, 100.0f ), 0.0f );
					AngularImpulse angImp = RandomAngularImpulse( -300.0f, 300.0f );
					pObj->AddVelocity( &vel, &angImp );
				}

				if ( PlayerHasMegaPhysCannon() && GlobalEntity_GetCounter( "super_phys_gun" ) != 1 )
				{
					CBaseCombatWeapon *pWeapon = static_cast< CBaseCombatWeapon * >( pItem );
					pWeapon->Dissolve( NULL, gpGlobals->curtime, false, ENTITY_DISSOLVE_NORMAL );
				}
			}
		}
	}
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::StartTask_FaceAltFireTarget( const Task_t *pTask )
{
	this->SetIdealActivity( (Activity)(int)pTask->flTaskData );
	this->GetMotor()->SetIdealYawToTargetAndUpdate( m_vecAltFireTarget, AI_KEEP_YAW_SPEED );
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::StartTask_GetPathToForced( const Task_t *pTask )
{
	if ( !m_hForcedGrenadeTarget )
	{
		this->TaskFail( FAIL_NO_ENEMY );
		return;
	}

	float flMaxRange = 2000.0f;
	float flMinRange = 0.0f;
	Vector vecEnemy = m_hForcedGrenadeTarget->GetAbsOrigin();
	Vector vecEnemyEye = vecEnemy + m_hForcedGrenadeTarget->GetViewOffset();

	Vector posLos;
	bool found = false;
	if ( this->GetTacticalServices()->FindLateralLos( vecEnemyEye, &posLos ) )
	{
		float dist = ( posLos - vecEnemyEye ).Length();
		if ( dist < flMaxRange && dist > flMinRange )
			found = true;
	}

	if ( !found && this->GetTacticalServices()->FindLos( vecEnemy, vecEnemyEye, flMinRange, flMaxRange, 1.0f, &posLos ) )
		found = true;

	if ( !found )
		this->TaskFail( FAIL_NO_SHOOT );
	else
		this->m_vInterruptSavePosition = posLos;
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::StartTask_DeferSquad( const Task_t *pTask )
{
	CAI_Squad *pSquad = this->GetSquad();
	if ( pSquad )
	{
		AISquadIter_t iter;
		CAI_BaseNPC *pSquadmate = pSquad->GetFirstMember( &iter );
		while ( pSquadmate )
		{
			CAI_GrenadeUserSink *pSink = dynamic_cast< CAI_GrenadeUserSink * >( pSquadmate );
			if ( pSink )
				pSink->DelayGrenadeCheck( 5.0f );
			pSquadmate = pSquad->GetNextMember( &iter );
		}
	}
	this->TaskComplete();
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::RunTask_FaceAltFireTarget( const Task_t *pTask )
{
	this->GetMotor()->SetIdealYawToTargetAndUpdate( m_vecAltFireTarget, AI_KEEP_YAW_SPEED );
	this->SetAim( m_vecAltFireTarget - this->Weapon_ShootPosition() );

	if ( this->IsActivityFinished() )
		this->TaskComplete();
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::RunTask_GetPathToForced( const Task_t *pTask )
{
	if ( !m_hForcedGrenadeTarget )
	{
		this->TaskFail( FAIL_NO_ENEMY );
		return;
	}

	if ( this->GetTaskInterrupt() > 0 )
	{
		this->ClearTaskInterrupt();
		Vector vecEnemy = m_hForcedGrenadeTarget->GetAbsOrigin();
		AI_NavGoal_t goal( this->m_vInterruptSavePosition, ACT_RUN, AIN_HULL_TOLERANCE );
		this->GetNavigator()->SetGoal( goal, AIN_CLEAR_TARGET );
		this->GetNavigator()->SetArrivalDirection( vecEnemy - goal.dest );
	}
	else
	{
		this->TaskInterrupt();
	}
}

template < class BASE_NPC >
void CAI_GrenadeUser< BASE_NPC >::RunTask_FaceTossDir( const Task_t *pTask )
{
	this->GetMotor()->SetIdealYawToTargetAndUpdate( this->GetLocalOrigin() + m_vecTossVelocity * 64.0f, AI_KEEP_YAW_SPEED );
	if ( this->FacingIdeal() )
		this->TaskComplete( true );
}

#endif // AI_GRENADE_H
