//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: The central manager of the custom weapons system (native 64-bit).
//
// Author: Peter Covington (petercov@outlook.com)
//
//==================================================================================//

#include "cbase.h"
#include "filesystem.h"
#include "mapbase/custom_weapon_factory.h"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#define GENERIC_MANIFEST_FILE "scripts/mapbase_default_manifest.txt"
#define AUTOLOADED_MANIFEST_FILE UTIL_VarArgs( "maps/%s_manifest.txt", STRING( gpGlobals->mapname ) )
#define GLOBAL_WEAPONS_MANIFEST "scripts/custom_weapon_manifest.txt"

extern IEntityFactory *EntityFactoryDictionary_FindFactory( const char *pClassName );
extern void EntityFactoryDictionary_UninstallFactory( const char *pClassName );

extern ConVar mapbase_load_default_manifest;

IMPLEMENT_PRIVATE_SYMBOLTYPE( CustomWeaponSymbol );

CCustomWeaponSystem::CCustomWeaponSystem() : CAutoGameSystem( "CustomWeaponFactorySystem" )
{
}

void CCustomWeaponSystem::LevelInitPreEntity()
{
	LoadCustomWeaponsManifest( GLOBAL_WEAPONS_MANIFEST, true );

	// Check for a map-specific "maps/<mapname>_manifest.txt" file and load it.
	const char *pszMapManifest = AUTOLOADED_MANIFEST_FILE;
	if ( filesystem->FileExists( pszMapManifest, "GAME" ) )
	{
		AddManifestFile( pszMapManifest );
	}
	else
	{
		// Load the generic default manifest instead if present.
		ParseGenericManifest();
	}
}

void CCustomWeaponSystem::ParseGenericManifest()
{
	if ( !mapbase_load_default_manifest.GetBool() )
		return;

	if ( !filesystem->FileExists( GENERIC_MANIFEST_FILE, "GAME" ) )
		return;

	KeyValuesAD pKV( "DefaultManifest" );
	if ( pKV->LoadFromFile( filesystem, GENERIC_MANIFEST_FILE, "GAME" ) )
	{
		AddManifestFile( pKV, true );
	}
}

void CCustomWeaponSystem::AddManifestFile( const char *file )
{
	KeyValuesAD pKV( file );
	if ( !pKV->LoadFromFile( filesystem, file, "GAME" ) )
	{
		Warning( "Mapbase Manifest: \"%s\" is unreadable or missing (can't load KV, check for syntax errors)\n", file );
		return;
	}

	DevMsg( "===== Mapbase Manifest: Loading manifest file %s =====\n", file );
	AddManifestFile( pKV, false );
	DevMsg( "==============================================================================\n" );
}

void CCustomWeaponSystem::AddManifestFile( KeyValues *pKV, bool bDontWarn )
{
	if ( !pKV )
		return;

	bool bNoErrors = pKV->GetBool( "NoErrors", bDontWarn );

	for ( KeyValues *pKey = pKV->GetFirstValue(); pKey != nullptr; pKey = pKey->GetNextValue() )
	{
		if ( !FStrEq( pKey->GetName(), "weapons" ) )
			continue;

		char value[MAX_PATH];
		value[0] = '\0';

		// Parse %mapname% and %language% tokens.
		bool inparam = false;
		CUtlStringList outStrings;
		V_SplitString( pKey->GetString(), "%", outStrings );
		for ( int i = 0; i < outStrings.Count(); i++ )
		{
			if ( inparam )
			{
				if ( FStrEq( outStrings[i], "mapname" ) )
				{
					Q_strncat( value, STRING( gpGlobals->mapname ), sizeof( value ) );
				}
				else if ( FStrEq( outStrings[i], "language" ) )
				{
					// Server has no UI language accessor; use English.
					Q_strncat( value, "english", sizeof( value ) );
				}
			}
			else
			{
				Q_strncat( value, outStrings[i], sizeof( value ) );
			}

			inparam = !inparam;
		}

		outStrings.PurgeAndDeleteElements();

		if ( value[0] )
		{
			LoadCustomWeaponsManifest( value, bNoErrors );
		}
	}
}

void CCustomWeaponSystem::LoadCustomWeaponsManifest( const char *file, bool bDontWarn )
{
	if ( !file || !file[0] )
		return;

	CUtlDict< ICustomWeaponDataLoader *, unsigned short > &factoryDict = CustomWeaponsFactoryDictionary();

	KeyValuesAD pKV( "weapons_manifest" );
	if ( !pKV->LoadFromFile( filesystem, file, "GAME" ) )
	{
		if ( !bDontWarn )
		{
			Warning( "Mapbase Custom Weapons: Failed to load weapon manifest \"%s\"\n", file );
		}
		return;
	}

	for ( KeyValues *pkvWeapon = pKV->GetFirstValue(); pkvWeapon != nullptr; pkvWeapon = pkvWeapon->GetNextValue() )
	{
		const char *pszClassname = pkvWeapon->GetName();
		const char *pszScriptPath = pkvWeapon->GetString();
		if ( !pszClassname || !pszClassname[0] || !pszScriptPath || !pszScriptPath[0] )
			continue;

		KeyValuesAD pkvWeaponScript( "WeaponData" );
		if ( !pkvWeaponScript->LoadFromFile( filesystem, pszScriptPath, "GAME" ) )
		{
			if ( !bDontWarn )
			{
				Warning( "Mapbase Custom Weapons: Failed to load weapon script \"%s\" for \"%s\"\n", pszScriptPath, pszClassname );
			}
			continue;
		}

		const char *pszFactory = pkvWeaponScript->GetString( "custom_factory", nullptr );
		if ( !pszFactory || !pszFactory[0] )
		{
			if ( !bDontWarn )
			{
				Warning( "Mapbase Custom Weapons: Script \"%s\" for \"%s\" is missing \"custom_factory\"\n", pszScriptPath, pszClassname );
			}
			continue;
		}

		unsigned short nFactoryIndex = factoryDict.Find( pszFactory );
		if ( !factoryDict.IsValidIndex( nFactoryIndex ) )
		{
			if ( !bDontWarn )
			{
				Warning( "Mapbase Custom Weapons: Unknown custom_factory \"%s\" in \"%s\" for \"%s\"\n", pszFactory, pszScriptPath, pszClassname );
			}
			continue;
		}

		ICustomWeaponDataLoader *pFactory = factoryDict.Element( nFactoryIndex );
		const void *pData = pFactory->ParseDataFromWeaponFile( pkvWeaponScript );
		if ( !pData )
		{
			if ( !bDontWarn )
			{
				Warning( "Mapbase Custom Weapons: Failed to parse CustomData in \"%s\" for \"%s\"\n", pszScriptPath, pszClassname );
			}
			continue;
		}

		unsigned short nClassIndex = m_ClassFactories.Find( pszClassname );
		if ( !m_ClassFactories.IsValidIndex( nClassIndex ) )
		{
			nClassIndex = m_ClassFactories.Insert( pszClassname );
			m_ClassFactories[nClassIndex].pOldFactory = EntityFactoryDictionary_FindFactory( pszClassname );
		}
		else
		{
			Assert( m_ClassFactories[nClassIndex].pNewFactory );
			Assert( m_ClassFactories[nClassIndex].pData );

			m_ClassFactories[nClassIndex].pNewFactory->ReleaseData( m_ClassFactories[nClassIndex].pData );
		}

		m_ClassFactories[nClassIndex].sDataFile = pszScriptPath;
		m_ClassFactories[nClassIndex].pNewFactory = pFactory;
		m_ClassFactories[nClassIndex].pData = pData;

		EntityFactoryDictionary_UninstallFactory( pszClassname );
		EntityFactoryDictionary()->InstallFactory( m_ClassFactories[nClassIndex].pNewFactory, pszClassname );

		DevMsg( "Mapbase Custom Weapons: Registered \"%s\" (factory \"%s\", script \"%s\")\n",
			pszClassname, pszFactory, pszScriptPath );
	}
}

void CCustomWeaponSystem::LevelShutdownPostEntity()
{
	for ( unsigned short i = m_ClassFactories.First(); m_ClassFactories.IsValidIndex( i ); i = m_ClassFactories.Next( i ) )
	{
		const char *pszClassname = m_ClassFactories.GetElementName( i );
		const CustomClassName_t &entry = m_ClassFactories.Element( i );

		EntityFactoryDictionary_UninstallFactory( pszClassname );
		if ( entry.pOldFactory )
		{
			EntityFactoryDictionary()->InstallFactory( entry.pOldFactory, pszClassname );
		}

		if ( entry.pNewFactory && entry.pData )
		{
			entry.pNewFactory->ReleaseData( entry.pData );
		}
	}

	m_ClassFactories.Purge();
	g_CustomWeaponSymbolSymbolTable.RemoveAll();
}

void CCustomWeaponSystem::ParseWeapon( CBaseCombatWeapon *pWeapon, const char *pClassName )
{
	ICustomWeapon *pCustom = dynamic_cast< ICustomWeapon * >( pWeapon );
	if ( !pCustom || !pClassName || !pClassName[0] )
		return;

	unsigned short i = m_ClassFactories.Find( pClassName );
	if ( !m_ClassFactories.IsValidIndex( i ) )
		return;

	pCustom->InitCustomWeaponFromData( m_ClassFactories[i].pData, m_ClassFactories[i].sDataFile.String() );
}

void CCustomWeaponSystem::DumpCustomWeapons() const
{
	const CUtlDict< ICustomWeaponDataLoader *, unsigned short > &factoryDict = CustomWeaponsFactoryDictionary();
	Msg( "Registered custom weapon factories (%u):\n", (unsigned int)factoryDict.Count() );
	for ( unsigned short i = factoryDict.First(); factoryDict.IsValidIndex( i ); i = factoryDict.Next( i ) )
	{
		Msg( "  - %s\n", factoryDict.GetElementName( i ) );
	}

	Msg( "Active custom weapon classes (%u):\n", (unsigned int)m_ClassFactories.Count() );
	for ( unsigned short i = m_ClassFactories.First(); m_ClassFactories.IsValidIndex( i ); i = m_ClassFactories.Next( i ) )
	{
		const CustomClassName_t &entry = m_ClassFactories.Element( i );
		Msg( "  - %s -> %s%s\n",
			m_ClassFactories.GetElementName( i ),
			entry.sDataFile.String(),
			entry.pOldFactory ? " (overrides existing class)" : "" );
	}
}

CUtlDict< ICustomWeaponDataLoader *, unsigned short > &CustomWeaponsFactoryDictionary()
{
	static CUtlDict< ICustomWeaponDataLoader *, unsigned short > dict;
	return dict;
}

static CCustomWeaponSystem g_CustomWeaponsSystem;
CCustomWeaponSystem *CustomWeaponSystem()
{
	return &g_CustomWeaponsSystem;
}

CON_COMMAND( mapbase_custom_weapons_list, "Lists registered Mapbase custom weapon factories and active custom weapon classes." )
{
	if ( !UTIL_IsCommandIssuedByServerAdmin() )
		return;

	CustomWeaponSystem()->DumpCustomWeapons();
}
