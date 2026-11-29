//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: System to easily switch between player characters (native 64-bit).
//
// Author:  Blixibon
//
//==================================================================================//

#ifndef PROTAGONIST_SYSTEM_H
#define PROTAGONIST_SYSTEM_H
#ifdef _WIN32
#pragma once
#endif

#ifdef CLIENT_DLL
#include "c_baseplayer.h"
#else
#include "player.h"
#endif

#include "utldict.h"
#include "utlmap.h"
#include "utlrbtree.h"
#include "weapon_parse.h"

#define MAX_PROTAGONIST_NAME 32

typedef HandRigTypes_e HandRigType_t;

extern const char *pHandRigs[NUM_HAND_RIG_TYPES];

class CProtagonistSystem : public CAutoGameSystem
{
public:
	CProtagonistSystem()
		: CAutoGameSystem( "CProtagonistSystem" )
		, m_PlayerProtagonists( DefLessFunc( int ) )
		, m_Strings( 256, 0, &StringLessThan )
	{
	}
	~CProtagonistSystem() { PurgeProtagonists(); }

private:
	struct ProtagonistData_t
	{
		ProtagonistData_t()
		{
			szName[0] = '\0';
#ifndef CLIENT_DLL
			pszPlayerModel = NULL;
			nPlayerSkin = -1;
			nPlayerBody = -1;
			for ( int i = 0; i < NUM_HAND_RIG_TYPES; i++ )
				pszHandModels[i] = NULL;
			nHandSkin = -1;
			nHandBody = -1;
			pszResponseContexts = NULL;
			nTeam = -1;
			bPrecached = false;
#endif
		}

		char szName[MAX_PROTAGONIST_NAME];
		CUtlVector< int > vecParents;

#ifndef CLIENT_DLL
		const char *pszPlayerModel;
		int nPlayerSkin;
		int nPlayerBody;

		const char *pszHandModels[NUM_HAND_RIG_TYPES];
		int nHandSkin;
		int nHandBody;

		const char *pszResponseContexts;
		int nTeam;
		bool bPrecached;
#endif

		struct WeaponDataOverride_t
		{
			WeaponDataOverride_t()
				: pszVM( NULL )
				, bUsesHands( false )
				, nHandRig( HANDRIG_DEFAULT )
				, flVMFOV( 0.0f )
			{
			}

			const char *pszVM;
			bool bUsesHands;
			int nHandRig;
			float flVMFOV;
		};

		CUtlDict< WeaponDataOverride_t > dictWpnData;
	};

public:
	virtual bool Init();
	virtual void Shutdown();
	virtual void LevelInitPreEntity();
	virtual void LevelShutdownPostEntity();

	void LoadProtagonistManifest( const char *pszFile );
	void LoadProtagonistFile( const char *pszFile );

	int FindProtagonistIndex( const char *pszName ) const;
	const char *FindProtagonistByModel( const char *pszModelName ) const;

	void SetPlayerProtagonist( CBasePlayer *pPlayer, const char *pszName );
	void SetPlayerProtagonistIndex( CBasePlayer *pPlayer, int nIndex );
	int GetPlayerProtagonistIndex( const CBasePlayer *pPlayer ) const;
	const char *GetPlayerProtagonistName( const CBasePlayer *pPlayer ) const;

	void PrecacheProtagonist( CBaseEntity *pSource, int nIdx, int nDepth = 0 );

#ifndef CLIENT_DLL
	const char *GetProtagonist_PlayerModel( const CBasePlayer *pPlayer );
	const char *GetProtagonist_PlayerModel( int nProtagonistIndex );
	int GetProtagonist_PlayerModelSkin( const CBasePlayer *pPlayer );
	int GetProtagonist_PlayerModelSkin( int nProtagonistIndex );
	int GetProtagonist_PlayerModelBody( const CBasePlayer *pPlayer );
	int GetProtagonist_PlayerModelBody( int nProtagonistIndex );
	const char *GetProtagonist_HandModel( const CBasePlayer *pPlayer, int nRigType = HANDRIG_DEFAULT );
	const char *GetProtagonist_HandModel( int nProtagonistIndex, int nRigType = HANDRIG_DEFAULT );
	int GetProtagonist_HandModelSkin( const CBasePlayer *pPlayer );
	int GetProtagonist_HandModelSkin( int nProtagonistIndex );
	int GetProtagonist_HandModelBody( const CBasePlayer *pPlayer );
	int GetProtagonist_HandModelBody( int nProtagonistIndex );
	bool GetProtagonist_ResponseContexts( const CBasePlayer *pPlayer, char *pszContexts, int nContextsSize );
	bool GetProtagonist_ResponseContexts( int nProtagonistIndex, char *pszContexts, int nContextsSize );
	int GetProtagonist_Team( const CBasePlayer *pPlayer );
	int GetProtagonist_Team( int nProtagonistIndex );
#endif

	const char *GetProtagonist_ViewModel( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon );
	const char *GetProtagonist_ViewModel( int nProtagonistIndex, const CBaseCombatWeapon *pWeapon );
	float *GetProtagonist_ViewModelFOV( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon );
	float *GetProtagonist_ViewModelFOV( int nProtagonistIndex, const CBaseCombatWeapon *pWeapon );
	bool *GetProtagonist_UsesHands( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon );
	bool *GetProtagonist_UsesHands( int nProtagonistIndex, const CBaseCombatWeapon *pWeapon );
	int *GetProtagonist_HandRig( const CBasePlayer *pPlayer, const CBaseCombatWeapon *pWeapon );
	int *GetProtagonist_HandRig( int nProtagonistIndex, const CBaseCombatWeapon *pWeapon );

	void PurgeProtagonists();
	void PrintProtagonistData();

private:
#ifndef CLIENT_DLL
	const char *DoGetProtagonist_PlayerModel( ProtagonistData_t &pProtag, int nDepth );
	int DoGetProtagonist_PlayerModelSkin( ProtagonistData_t &pProtag, int nDepth );
	int DoGetProtagonist_PlayerModelBody( ProtagonistData_t &pProtag, int nDepth );
	const char *DoGetProtagonist_HandModel( ProtagonistData_t &pProtag, int nRigType, int nDepth );
	int DoGetProtagonist_HandModelSkin( ProtagonistData_t &pProtag, int nDepth );
	int DoGetProtagonist_HandModelBody( ProtagonistData_t &pProtag, int nDepth );
	bool DoGetProtagonist_ResponseContexts( ProtagonistData_t &pProtag, char *pszContexts, int nContextsSize, int nDepth );
	int DoGetProtagonist_Team( ProtagonistData_t &pProtag, int nDepth );
#endif
	const char *DoGetProtagonist_ViewModel( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth );
	float *DoGetProtagonist_ViewModelFOV( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth );
	bool *DoGetProtagonist_UsesHands( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth );
	int *DoGetProtagonist_HandRig( ProtagonistData_t &pProtag, const CBaseCombatWeapon *pWeapon, int nDepth );

	ProtagonistData_t *GetPlayerProtagonist( const CBasePlayer *pPlayer );
	ProtagonistData_t *FindProtagonist( const char *pszName );
	ProtagonistData_t *FindProtagonist( int nIndex );

	const char *AllocateString( const char *string );

private:
	CUtlVector< ProtagonistData_t > m_Protagonists;
	CUtlMap< int, int > m_PlayerProtagonists;
	CUtlRBTree< const char * > m_Strings;
};

extern CProtagonistSystem g_ProtagonistSystem;

#endif // PROTAGONIST_SYSTEM_H
