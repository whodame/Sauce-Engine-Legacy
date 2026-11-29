//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: System to easily switch between player characters (native 64-bit).
//
// Author:  Blixibon
//
//==================================================================================//

#include "cbase.h"
#include "mapbase/protagonist_system.h"
#include "weapon_parse.h"
#include "filesystem.h"
#ifdef HL2MP
#include "hl2mp_gamerules.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define MAX_PROTAGONIST_INHERIT_DEPTH 16

CProtagonistSystem g_ProtagonistSystem;

bool CProtagonistSystem::Init()
{
	return true;
}

void CProtagonistSystem::Shutdown()
{
	PurgeProtagonists();
}

void CProtagonistSystem::LevelInitPreEntity()
{
	m_PlayerProtagonists.RemoveAll();
	LoadProtagonistManifest( "scripts/protagonists/protagonists_manifest.txt" );
}

void CProtagonistSystem::LevelShutdownPostEntity()
{
	PurgeProtagonists();
}

void CProtagonistSystem::LoadProtagonistManifest( const char *pszFile )
{
	if ( !pszFile || !pszFile[0] )
		return;

	KeyValuesAD pManifest( "ProtagonistsManifest" );
	if ( pManifest->LoadFromFile( filesystem, pszFile, "GAME" ) )
	{
		FOR_EACH_SUBKEY( pManifest, pSubKey )
		{
			LoadProtagonistFile( pSubKey->GetString() );
		}
	}
}

void CProtagonistSystem::LoadProtagonistFile( const char *pszFile )
{
	if ( !pszFile || !pszFile[0] )
		return;

	KeyValuesAD pManifest( "Protagonists" );
	if ( !pManifest->LoadFromFile( filesystem, pszFile, "GAME" ) )
		return;

	FOR_EACH_SUBKEY( pManifest, pProtagKey )
	{
		if ( !pProtagKey->GetName()[0] )
			continue;

		ProtagonistData_t *pProtag = FindProtagonist( pProtagKey->GetName() );
		if ( !pProtag )
		{
			int idx = m_Protagonists.AddToTail();
			pProtag = &m_Protagonists[idx];
			V_strncpy( pProtag->szName, pProtagKey->GetName(), sizeof( pProtag->szName ) );
		}

		FOR_EACH_SUBKEY( pProtagKey, pSubKey )
		{
			const char *pszSubKeyName = pSubKey->GetName();

			if ( FStrEq( pszSubKeyName, "inherits_from" ) )
			{
				char szParents[128];
				V_strncpy( szParents, pSubKey->GetString(), sizeof( szParents ) );

				char *pszToken = strtok( szParents, ";" );
				for ( ; pszToken != NULL; pszToken = strtok( NULL, ";" ) )
				{
					if ( !pszToken || !*pszToken )
						continue;

					int nParent = FindProtagonistIndex( pszToken );
					if ( nParent >= 0 )
					{
						pProtag->vecParents.FindAndRemove( nParent );
						pProtag->vecParents.AddToTail( nParent );
					}
				}
			}
#ifndef CLIENT_DLL
			else if ( V_strnicmp( pszSubKeyName, "playermodel", 11 ) == 0 )
			{
				pszSubKeyName += 11;
				if ( !pszSubKeyName[0] )
				{
					pProtag->pszPlayerModel = AllocateString( pSubKey->GetString() );
				}
				else if ( FStrEq( pszSubKeyName, "_skin" ) )
				{
					pProtag->nPlayerSkin = pSubKey->GetInt();
				}
				else if ( FStrEq( pszSubKeyName, "_body" ) )
				{
					pProtag->nPlayerBody = pSubKey->GetInt();
				}
			}
			else if ( V_strnicmp( pszSubKeyName, "hands", 5 ) == 0 )
			{
				pszSubKeyName += 5;
				if ( !pszSubKeyName[0] )
				{
					pProtag->pszHandModels[HANDRIG_DEFAULT] = AllocateString( pSubKey->GetString() );
				}
				else if ( FStrEq( pszSubKeyName, "_skin" ) )
				{
					pProtag->nHandSkin = pSubKey->GetInt();
				}
				else if ( FStrEq( pszSubKeyName, "_body" ) )
				{
					pProtag->nHandBody = pSubKey->GetInt();
				}
				else if ( pszSubKeyName[0] == '_' )
				{
					pszSubKeyName += 1;
					for ( int i = 0; i < NUM_HAND_RIG_TYPES; i++ )
					{
						if ( V_stricmp( pszSubKeyName, pHandRigs[i] ) == 0 )
						{
							pProtag->pszHandModels[i] = AllocateString( pSubKey->GetString() );
							break;
						}
					}
				}
			}
			else if ( FStrEq( pszSubKeyName, "response_contexts" ) )
			{
				pProtag->pszResponseContexts = AllocateString( pSubKey->GetString() );
			}
			else if ( FStrEq( pszSubKeyName, "team" ) )
			{
#ifdef HL2MP
				if ( FStrEq( pSubKey->GetString(), "combine" ) )
					pProtag->nTeam = TEAM_COMBINE;
				else if ( FStrEq( pSubKey->GetString(), "rebels" ) )
					pProtag->nTeam = TEAM_REBELS;
				else
#endif
					pProtag->nTeam = atoi( pSubKey->GetString() );
			}
#endif
			else if ( V_strnicmp( pszSubKeyName, "wpn_viewmodels", 14 ) == 0 )
			{
				bool bHands = FStrEq( pszSubKeyName + 14, "_c" );

				FOR_EACH_SUBKEY( pSubKey, pWeaponKey )
				{
					int i = pProtag->dictWpnData.Find( pWeaponKey->GetName() );
					if ( i == pProtag->dictWpnData.InvalidIndex() )
						i = pProtag->dictWpnData.Insert( pWeaponKey->GetName() );

					pProtag->dictWpnData[i].pszVM = AllocateString( pWeaponKey->GetString() );
					pProtag->dictWpnData[i].bUsesHands = bHands;
				}
			}
			else if ( FStrEq( pszSubKeyName, "wpn_data" ) )
			{
				FOR_EACH_SUBKEY( pSubKey, pWeaponKey )
				{
					int i = pProtag->dictWpnData.Find( pWeaponKey->GetName() );
					if ( i == pProtag->dictWpnData.InvalidIndex() )
						i = pProtag->dictWpnData.Insert( pWeaponKey->GetName() );

					const char *pszVM = pWeaponKey->GetString( "viewmodel", NULL );
					if ( pszVM )
						pProtag->dictWpnData[i].pszVM = AllocateString( pszVM );

					const char *pszHandRig = pWeaponKey->GetString( "hand_rig", NULL );
					if ( pszHandRig )
					{
						pProtag->dictWpnData[i].bUsesHands = true;
						for ( int j = 0; j < NUM_HAND_RIG_TYPES; j++ )
						{
							if ( V_stricmp( pszHandRig, pHandRigs[j] ) == 0 )
							{
								pProtag->dictWpnData[i].nHandRig = j;
								break;
							}
						}
					}
					else
					{
						KeyValues *pUsesHands = pWeaponKey->FindKey( "uses_hands" );
						if ( pUsesHands )
							pProtag->dictWpnData[i].bUsesHands = pUsesHands->GetBool();
					}

					KeyValues *pVMFOV = pWeaponKey->FindKey( "viewmodel_fov" );
					if ( pVMFOV )
						pProtag->dictWpnData[i].flVMFOV = pVMFOV->GetFloat();
				}
			}
		}
	}
}

void CProtagonistSystem::SetPlayerProtagonistIndex( CBasePlayer *pPlayer, int nIndex )
{
	if ( !pPlayer )
		return;

	int entIdx = pPlayer->entindex();
	if ( nIndex < 0 || nIndex >= m_Protagonists.Count() )
	{
		m_PlayerProtagonists.Remove( entIdx );
		return;
	}

	int mapIdx = m_PlayerProtagonists.Find( entIdx );
	if ( mapIdx == m_PlayerProtagonists.InvalidIndex() )
		m_PlayerProtagonists.Insert( entIdx, nIndex );
	else
		m_PlayerProtagonists[mapIdx] = nIndex;

#ifndef CLIENT_DLL
	PrecacheProtagonist( pPlayer, nIndex );

	const char *pszModel = GetProtagonist_PlayerModel( nIndex );
	if ( pszModel && pszModel[0] )
	{
		pPlayer->SetModel( pszModel );
	}

	int nSkin = GetProtagonist_PlayerModelSkin( nIndex );
	if ( nSkin >= 0 )
		pPlayer->m_nSkin = nSkin;

	int nBody = GetProtagonist_PlayerModelBody( nIndex );
	if ( nBody >= 0 )
		pPlayer->m_nBody = nBody;

	char szContexts[256];
	szContexts[0] = '\0';
	if ( GetProtagonist_ResponseContexts( nIndex, szContexts, sizeof( szContexts ) ) && szContexts[0] )
	{
		pPlayer->AddContext( szContexts );
	}
#endif
}

void CProtagonistSystem::SetPlayerProtagonist( CBasePlayer *pPlayer, const char *pszName )
{
	if ( !pPlayer )
		return;

	if ( !pszName || !pszName[0] )
	{
		SetPlayerProtagonistIndex( pPlayer, -1 );
		return;
	}

	int nIdx = FindProtagonistIndex( pszName );
	if ( nIdx >= 0 )
	{
		SetPlayerProtagonistIndex( pPlayer, nIdx );
	}
	else
	{
		Warning( "Protagonist \"%s\" not found.\n", pszName );
	}
}

int CProtagonistSystem::GetPlayerProtagonistIndex( const CBasePlayer *pPlayer ) const
{
	if ( !pPlayer )
		return -1;

	int mapIdx = m_PlayerProtagonists.Find( const_cast< CBasePlayer * >( pPlayer )->entindex() );
	if ( mapIdx == m_PlayerProtagonists.InvalidIndex() )
		return -1;

	int idx = m_PlayerProtagonists[mapIdx];
	return ( idx >= 0 && idx < m_Protagonists.Count() ) ? idx : -1;
}

const char *CProtagonistSystem::GetPlayerProtagonistName( const CBasePlayer *pPlayer ) const
{
	int idx = GetPlayerProtagonistIndex( pPlayer );
	return ( idx >= 0 && idx < m_Protagonists.Count() ) ? m_Protagonists[idx].szName : "";
}

CProtagonistSystem::ProtagonistData_t *CProtagonistSystem::GetPlayerProtagonist( const CBasePlayer *pPlayer )
{
	int idx = GetPlayerProtagonistIndex( pPlayer );
	return FindProtagonist( idx );
}

CProtagonistSystem::ProtagonistData_t *CProtagonistSystem::FindProtagonist( const char *pszName )
{
	if ( !pszName || !pszName[0] )
		return NULL;

	FOR_EACH_VEC( m_Protagonists, i )
	{
		if ( FStrEq( pszName, m_Protagonists[i].szName ) )
			return &m_Protagonists[i];
	}
	return NULL;
}

CProtagonistSystem::ProtagonistData_t *CProtagonistSystem::FindProtagonist( int nIndex )
{
	if ( nIndex < 0 || nIndex >= m_Protagonists.Count() )
		return NULL;
	return &m_Protagonists[nIndex];
}

int CProtagonistSystem::FindProtagonistIndex( const char *pszName ) const
{
	if ( !pszName || !pszName[0] )
		return -1;

	FOR_EACH_VEC( m_Protagonists, i )
	{
		if ( FStrEq( pszName, m_Protagonists[i].szName ) )
			return i;
	}
	return -1;
}

const char *CProtagonistSystem::FindProtagonistByModel( const char *pszModelName ) const
{
#ifndef CLIENT_DLL
	if ( !pszModelName || !pszModelName[0] )
		return NULL;

	FOR_EACH_VEC( m_Protagonists, i )
	{
		if ( m_Protagonists[i].pszPlayerModel && FStrEq( pszModelName, m_Protagonists[i].pszPlayerModel ) )
			return m_Protagonists[i].szName;
	}
#endif
	return NULL;
}

void CProtagonistSystem::PrecacheProtagonist( CBaseEntity *pSource, int nIdx, int nDepth )
{
#ifndef CLIENT_DLL
	if ( !pSource || nIdx < 0 || nIdx >= m_Protagonists.Count() || nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return;

	ProtagonistData_t &pProtag = m_Protagonists[nIdx];
	if ( pProtag.bPrecached )
		return;

	pProtag.bPrecached = true;

	bool bPrevAllow = CBaseEntity::IsPrecacheAllowed();
	CBaseEntity::SetAllowPrecache( true );

	if ( pProtag.pszPlayerModel )
		pSource->PrecacheModel( pProtag.pszPlayerModel );

	for ( int i = 0; i < NUM_HAND_RIG_TYPES; i++ )
	{
		if ( pProtag.pszHandModels[i] )
			pSource->PrecacheModel( pProtag.pszHandModels[i] );
	}

	FOR_EACH_DICT_FAST( pProtag.dictWpnData, i )
	{
		if ( pProtag.dictWpnData[i].pszVM )
			pSource->PrecacheModel( pProtag.dictWpnData[i].pszVM );
	}

	CBaseEntity::SetAllowPrecache( bPrevAllow );

	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		PrecacheProtagonist( pSource, pProtag.vecParents[i], nDepth + 1 );
	}
#endif
}

//----------------------------------------------------------------------------
// Property Getters with Safe Recursive Inheritance
//----------------------------------------------------------------------------
#ifndef CLIENT_DLL
const char *CProtagonistSystem::GetProtagonist_PlayerModel( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_PlayerModel( *p, 0 ) : NULL;
}
const char *CProtagonistSystem::GetProtagonist_PlayerModel( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_PlayerModel( *p, 0 ) : NULL;
}
const char *CProtagonistSystem::DoGetProtagonist_PlayerModel( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.pszPlayerModel )
		return pProtag.pszPlayerModel;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			const char *res = DoGetProtagonist_PlayerModel( *pParent, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

int CProtagonistSystem::GetProtagonist_PlayerModelSkin( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_PlayerModelSkin( *p, 0 ) : -1;
}
int CProtagonistSystem::GetProtagonist_PlayerModelSkin( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_PlayerModelSkin( *p, 0 ) : -1;
}
int CProtagonistSystem::DoGetProtagonist_PlayerModelSkin( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.nPlayerSkin >= 0 )
		return pProtag.nPlayerSkin;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return -1;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int res = DoGetProtagonist_PlayerModelSkin( *pParent, nDepth + 1 );
			if ( res >= 0 ) return res;
		}
	}
	return -1;
}

int CProtagonistSystem::GetProtagonist_PlayerModelBody( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_PlayerModelBody( *p, 0 ) : -1;
}
int CProtagonistSystem::GetProtagonist_PlayerModelBody( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_PlayerModelBody( *p, 0 ) : -1;
}
int CProtagonistSystem::DoGetProtagonist_PlayerModelBody( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.nPlayerBody >= 0 )
		return pProtag.nPlayerBody;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return -1;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int res = DoGetProtagonist_PlayerModelBody( *pParent, nDepth + 1 );
			if ( res >= 0 ) return res;
		}
	}
	return -1;
}

const char *CProtagonistSystem::GetProtagonist_HandModel( const CBasePlayer *pPlayer, int nRigType )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_HandModel( *p, nRigType, 0 ) : NULL;
}
const char *CProtagonistSystem::GetProtagonist_HandModel( int nIdx, int nRigType )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_HandModel( *p, nRigType, 0 ) : NULL;
}
const char *CProtagonistSystem::DoGetProtagonist_HandModel( ProtagonistData_t &pProtag, int nRigType, int nDepth )
{
	if ( nRigType < 0 || nRigType >= NUM_HAND_RIG_TYPES )
		nRigType = HANDRIG_DEFAULT;
	if ( pProtag.pszHandModels[nRigType] )
		return pProtag.pszHandModels[nRigType];
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			const char *res = DoGetProtagonist_HandModel( *pParent, nRigType, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

int CProtagonistSystem::GetProtagonist_HandModelSkin( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_HandModelSkin( *p, 0 ) : -1;
}
int CProtagonistSystem::GetProtagonist_HandModelSkin( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_HandModelSkin( *p, 0 ) : -1;
}
int CProtagonistSystem::DoGetProtagonist_HandModelSkin( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.nHandSkin >= 0 )
		return pProtag.nHandSkin;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return -1;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int res = DoGetProtagonist_HandModelSkin( *pParent, nDepth + 1 );
			if ( res >= 0 ) return res;
		}
	}
	return -1;
}

int CProtagonistSystem::GetProtagonist_HandModelBody( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_HandModelBody( *p, 0 ) : -1;
}
int CProtagonistSystem::GetProtagonist_HandModelBody( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_HandModelBody( *p, 0 ) : -1;
}
int CProtagonistSystem::DoGetProtagonist_HandModelBody( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.nHandBody >= 0 )
		return pProtag.nHandBody;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return -1;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int res = DoGetProtagonist_HandModelBody( *pParent, nDepth + 1 );
			if ( res >= 0 ) return res;
		}
	}
	return -1;
}

static void TrimTrailingComma( char *pszContexts )
{
	if ( !pszContexts || !pszContexts[0] )
		return;
	int nLast = V_strlen( pszContexts ) - 1;
	if ( nLast >= 0 && pszContexts[nLast] == ',' )
		pszContexts[nLast] = '\0';
}

bool CProtagonistSystem::GetProtagonist_ResponseContexts( const CBasePlayer *pPlayer, char *pszContexts, int nContextsSize )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	if ( !p || !pszContexts || nContextsSize <= 0 )
		return false;
	bool ok = DoGetProtagonist_ResponseContexts( *p, pszContexts, nContextsSize, 0 );
	TrimTrailingComma( pszContexts );
	return ok;
}
bool CProtagonistSystem::GetProtagonist_ResponseContexts( int nIdx, char *pszContexts, int nContextsSize )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	if ( !p || !pszContexts || nContextsSize <= 0 )
		return false;
	bool ok = DoGetProtagonist_ResponseContexts( *p, pszContexts, nContextsSize, 0 );
	TrimTrailingComma( pszContexts );
	return ok;
}
bool CProtagonistSystem::DoGetProtagonist_ResponseContexts( ProtagonistData_t &pProtag, char *pszContexts, int nContextsSize, int nDepth )
{
	if ( pProtag.pszResponseContexts && pProtag.pszResponseContexts[0] )
	{
		V_strncat( pszContexts, pProtag.pszResponseContexts, nContextsSize );
		V_strncat( pszContexts, ",", nContextsSize );
	}
	if ( nDepth < MAX_PROTAGONIST_INHERIT_DEPTH )
	{
		FOR_EACH_VEC( pProtag.vecParents, i )
		{
			ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
			if ( pParent )
				DoGetProtagonist_ResponseContexts( *pParent, pszContexts, nContextsSize, nDepth + 1 );
		}
	}
	return pszContexts[0] != '\0';
}

int CProtagonistSystem::GetProtagonist_Team( const CBasePlayer *pPlayer )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return p ? DoGetProtagonist_Team( *p, 0 ) : -1;
}
int CProtagonistSystem::GetProtagonist_Team( int nIdx )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return p ? DoGetProtagonist_Team( *p, 0 ) : -1;
}
int CProtagonistSystem::DoGetProtagonist_Team( ProtagonistData_t &pProtag, int nDepth )
{
	if ( pProtag.nTeam >= 0 )
		return pProtag.nTeam;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return -1;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int res = DoGetProtagonist_Team( *pParent, nDepth + 1 );
			if ( res >= 0 ) return res;
		}
	}
	return -1;
}
#endif

const char *CProtagonistSystem::GetProtagonist_ViewModel( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return ( p && pWeapon ) ? DoGetProtagonist_ViewModel( *p, pWeapon, 0 ) : NULL;
}
const char *CProtagonistSystem::GetProtagonist_ViewModel( int nIdx, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return ( p && pWeapon ) ? DoGetProtagonist_ViewModel( *p, pWeapon, 0 ) : NULL;
}
const char *CProtagonistSystem::DoGetProtagonist_ViewModel( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth )
{
	const char *pszClass = const_cast< CBaseCombatWeapon * >( pWeapon )->GetClassname();
	int idx = pProtag.dictWpnData.Find( pszClass );
	if ( idx != pProtag.dictWpnData.InvalidIndex() && pProtag.dictWpnData[idx].pszVM )
		return pProtag.dictWpnData[idx].pszVM;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			const char *res = DoGetProtagonist_ViewModel( *pParent, pWeapon, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

float *CProtagonistSystem::GetProtagonist_ViewModelFOV( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return ( p && pWeapon ) ? DoGetProtagonist_ViewModelFOV( *p, pWeapon, 0 ) : NULL;
}
float *CProtagonistSystem::GetProtagonist_ViewModelFOV( int nIdx, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return ( p && pWeapon ) ? DoGetProtagonist_ViewModelFOV( *p, pWeapon, 0 ) : NULL;
}
float *CProtagonistSystem::DoGetProtagonist_ViewModelFOV( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth )
{
	const char *pszClass = const_cast< CBaseCombatWeapon * >( pWeapon )->GetClassname();
	int idx = pProtag.dictWpnData.Find( pszClass );
	if ( idx != pProtag.dictWpnData.InvalidIndex() )
		return &pProtag.dictWpnData[idx].flVMFOV;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			float *res = DoGetProtagonist_ViewModelFOV( *pParent, pWeapon, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

bool *CProtagonistSystem::GetProtagonist_UsesHands( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return ( p && pWeapon ) ? DoGetProtagonist_UsesHands( *p, pWeapon, 0 ) : NULL;
}
bool *CProtagonistSystem::GetProtagonist_UsesHands( int nIdx, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return ( p && pWeapon ) ? DoGetProtagonist_UsesHands( *p, pWeapon, 0 ) : NULL;
}
bool *CProtagonistSystem::DoGetProtagonist_UsesHands( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth )
{
	const char *pszClass = const_cast< CBaseCombatWeapon * >( pWeapon )->GetClassname();
	int idx = pProtag.dictWpnData.Find( pszClass );
	if ( idx != pProtag.dictWpnData.InvalidIndex() )
		return &pProtag.dictWpnData[idx].bUsesHands;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			bool *res = DoGetProtagonist_UsesHands( *pParent, pWeapon, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

int *CProtagonistSystem::GetProtagonist_HandRig( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = GetPlayerProtagonist( pPlayer );
	return ( p && pWeapon ) ? DoGetProtagonist_HandRig( *p, pWeapon, 0 ) : NULL;
}
int *CProtagonistSystem::GetProtagonist_HandRig( int nIdx, const CBaseCombatWeapon *pWeapon )
{
	ProtagonistData_t *p = FindProtagonist( nIdx );
	return ( p && pWeapon ) ? DoGetProtagonist_HandRig( *p, pWeapon, 0 ) : NULL;
}
int *CProtagonistSystem::DoGetProtagonist_HandRig( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth )
{
	const char *pszClass = const_cast< CBaseCombatWeapon * >( pWeapon )->GetClassname();
	int idx = pProtag.dictWpnData.Find( pszClass );
	if ( idx != pProtag.dictWpnData.InvalidIndex() )
		return &pProtag.dictWpnData[idx].nHandRig;
	if ( nDepth >= MAX_PROTAGONIST_INHERIT_DEPTH )
		return NULL;
	FOR_EACH_VEC( pProtag.vecParents, i )
	{
		ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[i] );
		if ( pParent )
		{
			int *res = DoGetProtagonist_HandRig( *pParent, pWeapon, nDepth + 1 );
			if ( res ) return res;
		}
	}
	return NULL;
}

//----------------------------------------------------------------------------
// String Pool & Cleanup
//----------------------------------------------------------------------------
const char *CProtagonistSystem::AllocateString( const char *string )
{
	if ( !string )
		return "";

	int i = m_Strings.Find( string );
	if ( i != m_Strings.InvalidIndex() )
		return m_Strings[i];

	size_t len = Q_strlen( string );
	char *out = new char[len + 1];
	Q_memcpy( out, string, len + 1 );

	return m_Strings[m_Strings.Insert( out )];
}

void CProtagonistSystem::PurgeProtagonists()
{
	m_Protagonists.RemoveAll();
	m_PlayerProtagonists.RemoveAll();

	for ( unsigned short i = m_Strings.FirstInorder(); i != m_Strings.InvalidIndex(); i = m_Strings.NextInorder( i ) )
	{
		delete[] m_Strings[i];
	}
	m_Strings.Purge();
}

void CProtagonistSystem::PrintProtagonistData()
{
	Msg( "PROTAGONISTS (%d)\n\n", m_Protagonists.Count() );

	FOR_EACH_VEC( m_Protagonists, i )
	{
		ProtagonistData_t &pProtag = m_Protagonists[i];
		Msg( "\t\"%s\"\n", pProtag.szName );

		Msg( "\t\tParents: %i\n", pProtag.vecParents.Count() );
		FOR_EACH_VEC( pProtag.vecParents, j )
		{
			ProtagonistData_t *pParent = FindProtagonist( pProtag.vecParents[j] );
			if ( pParent )
				Msg( "\t\t\t\"%s\"\n", pParent->szName );
		}

#ifndef CLIENT_DLL
		if ( pProtag.pszPlayerModel )
			Msg( "\t\tPlayer model: \"%s\" (skin %i, body %i)\n", pProtag.pszPlayerModel, pProtag.nPlayerSkin, pProtag.nPlayerBody );

		if ( pProtag.nTeam >= 0 )
			Msg( "\t\tTeam: %i\n", pProtag.nTeam );

		for ( int j = 0; j < NUM_HAND_RIG_TYPES; j++ )
		{
			if ( pProtag.pszHandModels[j] )
				Msg( "\t\tHand %s model: \"%s\" (skin %i, body %i)\n", pHandRigs[j], pProtag.pszHandModels[j], pProtag.nHandSkin, pProtag.nHandBody );
		}

		Msg( "\t\tWeapon Data: %i\n", pProtag.dictWpnData.Count() );
		FOR_EACH_DICT_FAST( pProtag.dictWpnData, j )
		{
			Msg( "\t\t\t%s\n", pProtag.dictWpnData.GetElementName( j ) );
			if ( pProtag.dictWpnData[j].pszVM )
				Msg( "\t\t\t\tViewmodel: \"%s\"\n", pProtag.dictWpnData[j].pszVM );

			Msg( "\t\t\t\tUses hands: %d, hand rig: %i, vm_fov: %.1f\n",
				pProtag.dictWpnData[j].bUsesHands ? 1 : 0,
				pProtag.dictWpnData[j].nHandRig,
				pProtag.dictWpnData[j].flVMFOV );
		}
#endif
	}
}

#ifndef CLIENT_DLL
CON_COMMAND( protagonist_reload, "Reloads protagonist manifest and definitions" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;
	g_ProtagonistSystem.PurgeProtagonists();
	g_ProtagonistSystem.LoadProtagonistManifest( "scripts/protagonists/protagonists_manifest.txt" );
}

CON_COMMAND( protagonist_dump, "Dumps loaded protagonist data" )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;
	g_ProtagonistSystem.PrintProtagonistData();
}

CON_COMMAND_F( protagonist_set, "Sets the local player's protagonist by name", FCVAR_CHEAT )
{
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: protagonist_set <name>\n" );
		return;
	}
	CBasePlayer *pPlayer = UTIL_GetLocalPlayer();
	if ( pPlayer )
	{
		g_ProtagonistSystem.SetPlayerProtagonist( pPlayer, args[1] );
	}
}
#else
CON_COMMAND( cl_protagonist_reload, "Reloads client protagonist data" )
{
	if ( C_BasePlayer::GetLocalPlayer() == NULL )
	{
		Msg( "Must be in a level\n" );
		return;
	}
	g_ProtagonistSystem.PurgeProtagonists();
	g_ProtagonistSystem.LoadProtagonistManifest( "scripts/protagonists/protagonists_manifest.txt" );
}

CON_COMMAND( cl_protagonist_dump, "Dumps client protagonist data" )
{
	if ( C_BasePlayer::GetLocalPlayer() == NULL )
	{
		Msg( "Must be in a level\n" );
		return;
	}
	g_ProtagonistSystem.PrintProtagonistData();
}
#endif
