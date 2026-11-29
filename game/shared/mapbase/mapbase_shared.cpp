//========= Mapbase - https://github.com/mapbase-source/source-sdk-2013 ============//
//
// Purpose: Carries the Mapbase CAutoGameSystem that loads map manifests,
//          exposes mapbase_version / mapbase_version_client, manages console
//          groups, provides mapbase_manifest entity, and registers the
//          Mapbase VScript singleton.
//
//=============================================================================//

#include "cbase.h"

#include "tier0/icommandline.h"
#include "tier1/mapbase_con_groups.h"
#include "igamesystem.h"
#include "filesystem.h"
#include <vgui_controls/Controls.h>
#include <vgui/ILocalize.h>
#include "props_shared.h"
#include "utlbuffer.h"
#include "usermessages.h"
#include "SoundEmitterSystem/isoundemittersystembase.h"
#include "vphysics_interface.h"
#include "mapbase/vscript_runtime.h"
#ifdef CLIENT_DLL
#include "panelmetaclassmgr.h"
#include "clientmode_shared.h"
#else
#include "gameinterface.h"
#include "mapbase/choreosentence.h"
#endif
#if defined(HL2_DLL) || defined(HL2_CLIENT_DLL)
#include "mapbase/protagonist_system.h"
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifndef MAPBASE_VERSION
#define MAPBASE_VERSION "8.0"
#endif

#define GENERIC_MANIFEST_FILE "scripts/mapbase_default_manifest.txt"

static char g_szCurrentMapName[MAX_PATH] = "";

extern ISoundEmitterSystemBase *soundemitterbase;
extern void AddSurfacepropFile( const char *pFileName, IPhysicsSurfaceProps *pProps, IFileSystem *pFileSystem );

ConVar mapbase_load_default_manifest( "mapbase_load_default_manifest", "1", FCVAR_ARCHIVE | FCVAR_REPLICATED, "Automatically load default Mapbase manifest (maps/<mapname>_manifest.txt or scripts/mapbase_default_manifest.txt)." );

#ifdef GAME_DLL
ConVar mapbase_version( "mapbase_version", MAPBASE_VERSION, FCVAR_NONE, "The version of Mapbase integrated in server.dll" );
extern void MapbaseGameLog_Init();

// Default player configuration read from gameinfo.txt
char g_szDefaultPlayerModel[MAX_PATH] = "models/player.mdl";
bool g_bDefaultPlayerLegs = false;
bool g_bDefaultPlayerDrawExternally = false;
char g_szDefaultHandsModel[MAX_PATH] = "models/weapons/v_hands.mdl";
int g_iDefaultHandsSkin = 0;
int g_iDefaultHandsBody = 0;
#ifdef HL2_DLL
char g_szDefaultProtagonist[MAX_PROTAGONIST_NAME] = "";
#endif
#else
ConVar mapbase_version_client( "mapbase_version_client", MAPBASE_VERSION, FCVAR_NONE, "The version of Mapbase integrated in client.dll" );
#endif

static bool g_bMapbaseCore = false;
char g_iszGameName[128] = "";

enum
{
	MANIFEST_SOUNDSCRIPTS,
	MANIFEST_LOCALIZATION,
	MANIFEST_SURFACEPROPS,
#ifdef CLIENT_DLL
	MANIFEST_VGUI,
#else
	MANIFEST_CHOREOSENTENCES,
#endif
	MANIFEST_VSCRIPT,
#if defined(HL2_DLL) || defined(HL2_CLIENT_DLL)
	MANIFEST_PROTAGONISTS,
#endif

	MANIFEST_NUM_TYPES,
};

struct ManifestType_t
{
	ManifestType_t( const char *_string, const char *cvarname, const char *cvardesc )
		: string( _string ),
		  cvar( cvarname, "1", FCVAR_ARCHIVE | FCVAR_REPLICATED, cvardesc )
	{
	}

	const char *string;
	ConVar cvar;
};

static const ManifestType_t gm_szManifestFileStrings[MANIFEST_NUM_TYPES] = {
	{ "soundscripts",	"mapbase_load_soundscripts",	"Load map-specific soundscripts? e.g. \"maps/<mapname>_level_sounds.txt\"" },
	{ "localization",	"mapbase_load_localization",	"Load map-specific localized text files? e.g. \"maps/<mapname>_english.txt\"" },
	{ "surfaceprops",	"mapbase_load_surfaceprops",	"Load map-specific surfaceproperties files? e.g. \"maps/<mapname>_surfaceproperties.txt\"" },
#ifdef CLIENT_DLL
	{ "vgui",			"mapbase_load_vgui",			"Load map-specific VGUI screens? e.g. \"maps/<mapname>_screens.txt\"" },
#else
	{ "choreosentences","mapbase_load_choreosentences",	"Load map-specific choreo sentences? e.g. \"maps/<mapname>_choreosentences.txt\"" },
#endif
	{ "vscript",		"mapbase_load_vscript",			"Load map-specific VScript map spawn files? e.g. \"maps/<mapname>_mapspawn.nut\"" },
#if defined(HL2_DLL) || defined(HL2_CLIENT_DLL)
	{ "protagonists",	"mapbase_load_protagonists",	"Load map-specific protagonist files? e.g. \"maps/<mapname>_protagonists.txt\"" },
#endif
};

//-----------------------------------------------------------------------------
// Purpose: System used to load map-specific files and initialize Mapbase systems
//-----------------------------------------------------------------------------
class CMapbaseSystem : public CAutoGameSystem
{
public:
	CMapbaseSystem() : CAutoGameSystem( "CMapbaseSystem" )
	{
	}

	inline bool GetGameInfoKeyValues( KeyValues *pKeyValues )
	{
		return pKeyValues->LoadFromFile( filesystem, "gameinfo.txt", "MOD" );
	}

	virtual bool Init()
	{
		InitConsoleGroups( g_pFullFileSystem );

		KeyValues *gameinfo = new KeyValues( "GameInfo" );
		if ( GetGameInfoKeyValues( gameinfo ) )
		{
			KeyValues *pCommandLineList = gameinfo->FindKey( "CommandLine", false );
			if ( pCommandLineList )
			{
				for ( KeyValues *pKey = pCommandLineList->GetFirstSubKey(); pKey; pKey = pKey->GetNextKey() )
				{
					CommandLine()->AppendParm( pKey->GetName(), pKey->GetString() );
				}
			}
		}
		gameinfo->deleteThis();

		return true;
	}

	virtual void LevelInitPreEntity()
	{
#ifdef GAME_DLL
		CGMsg( 1, CON_GROUP_MAPBASE_MISC, "Mapbase system loaded (v%s)\n", MAPBASE_VERSION );
#endif

		KeyValues *gameinfo = new KeyValues( "GameInfo" );
		if ( GetGameInfoKeyValues( gameinfo ) )
		{
			g_bMapbaseCore = gameinfo->GetBool( "mapbase_core", false );

			if ( !gameinfo->GetBool( "hide_mod_name", false ) )
			{
				const char *pszGameName = gameinfo->GetString( "game_rpc", NULL );
				if ( !pszGameName || !pszGameName[0] )
					pszGameName = gameinfo->GetString( "game", "" );

				Q_strncpy( g_iszGameName, pszGameName, sizeof( g_iszGameName ) );
			}

#ifdef GAME_DLL
			Q_strncpy( g_szDefaultPlayerModel, gameinfo->GetString( "player_default_model", "models/player.mdl" ), sizeof( g_szDefaultPlayerModel ) );
			g_bDefaultPlayerLegs = gameinfo->GetBool( "player_default_legs", false );
			g_bDefaultPlayerDrawExternally = gameinfo->GetBool( "player_default_draw_externally", false );

			Q_strncpy( g_szDefaultHandsModel, gameinfo->GetString( "player_default_hands", "models/weapons/v_hands.mdl" ), sizeof( g_szDefaultHandsModel ) );
			g_iDefaultHandsSkin = gameinfo->GetInt( "player_default_hands_skin", 0 );
			g_iDefaultHandsBody = gameinfo->GetInt( "player_default_hands_body", 0 );

#ifdef HL2_DLL
			Q_strncpy( g_szDefaultProtagonist, gameinfo->GetString( "player_default_protagonist", "" ), sizeof( g_szDefaultProtagonist ) );
#endif
#endif
		}
		gameinfo->deleteThis();

		RefreshMapName();

		// Load optional shared Mapbase localization & VGUI screen definitions if present
		if ( g_pVGuiLocalize && filesystem && filesystem->FileExists( "resource/mapbase_english.txt", "GAME" ) )
		{
			g_pVGuiLocalize->AddFile( "resource/mapbase_%language%.txt" );
		}
#ifdef CLIENT_DLL
		if ( filesystem && filesystem->FileExists( "scripts/vgui_screens_mapbase.txt", "GAME" ) )
		{
			PanelMetaClassMgr()->LoadMetaClassDefinitionFile( "scripts/vgui_screens_mapbase.txt" );
		}
#endif
	}

	virtual void OnRestore()
	{
		RefreshMapName();
	}

	virtual void LevelInitPostEntity()
	{
		if ( g_szCurrentMapName[0] )
		{
			char szAutoManifest[MAX_PATH];
			Q_snprintf( szAutoManifest, sizeof( szAutoManifest ), "maps/%s_manifest.txt", g_szCurrentMapName );
			if ( filesystem->FileExists( szAutoManifest, "GAME" ) )
			{
				AddManifestFile( szAutoManifest );
			}
			else
			{
				ParseGenericManifest();
			}
		}

#ifdef GAME_DLL
		MapbaseGameLog_Init();
#endif
	}

	virtual void LevelShutdownPostEntity()
	{
		g_szCurrentMapName[0] = '\0';
	}

	bool RefreshMapName()
	{
#ifdef GAME_DLL
		const char *pszMapName = STRING( gpGlobals->mapname );
#else
		const char *pszMapName = MapName();
#endif
		if ( !pszMapName )
			pszMapName = "";

		if ( !FStrEq( pszMapName, g_szCurrentMapName ) )
		{
			Q_strncpy( g_szCurrentMapName, pszMapName, sizeof( g_szCurrentMapName ) );
			return true;
		}
		return false;
	}

	void ParseGenericManifest()
	{
		if ( !mapbase_load_default_manifest.GetBool() )
			return;

		if ( !filesystem->FileExists( GENERIC_MANIFEST_FILE, "GAME" ) )
			return;

		KeyValues *pKV = new KeyValues( "DefaultManifest" );
		if ( pKV->LoadFromFile( filesystem, GENERIC_MANIFEST_FILE ) )
		{
			AddManifestFile( pKV, g_szCurrentMapName, true );
		}
		pKV->deleteThis();
	}

	void AddManifestFile( const char *file )
	{
		if ( !file || !file[0] )
			return;

		KeyValues *pKV = new KeyValues( file );
		if ( !pKV->LoadFromFile( filesystem, file ) )
		{
			Warning( "Mapbase Manifest: \"%s\" is unreadable or missing.\n", file );
			pKV->deleteThis();
			return;
		}

		CGMsg( 1, CON_GROUP_MAPBASE_MISC, "===== Mapbase Manifest: Loading manifest file %s =====\n", file );
		AddManifestFile( pKV, g_szCurrentMapName, false );
		CGMsg( 1, CON_GROUP_MAPBASE_MISC, "==============================================================================\n" );

		pKV->deleteThis();
	}

	void LoadFromValue( const char *value, int type, bool bDontWarn )
	{
		if ( !value || !value[0] )
			return;

		if ( type != MANIFEST_VSCRIPT && !filesystem->FileExists( value, "MOD" ) )
		{
			if ( !bDontWarn )
			{
				Warning( "Mapbase Manifest: WARNING! \"%s\" does not exist!\n", value );
			}
			return;
		}

		switch ( type )
		{
		case MANIFEST_SOUNDSCRIPTS:
			if ( soundemitterbase )
				soundemitterbase->AddSoundOverrides( value );
			break;
		case MANIFEST_LOCALIZATION:
			if ( g_pVGuiLocalize )
				g_pVGuiLocalize->AddFile( value, "MOD", true );
			break;
		case MANIFEST_SURFACEPROPS:
			if ( physprops )
				AddSurfacepropFile( value, physprops, filesystem );
			break;
#ifdef CLIENT_DLL
		case MANIFEST_VGUI:
			PanelMetaClassMgr()->LoadMetaClassDefinitionFile( value );
			break;
#else
		case MANIFEST_CHOREOSENTENCES:
			LoadChoreoSentenceFile( value );
			break;
#endif
		case MANIFEST_VSCRIPT:
			VScriptRunScript( value, NULL, false );
			break;
#if defined(HL2_DLL) || defined(HL2_CLIENT_DLL)
		case MANIFEST_PROTAGONISTS:
			g_ProtagonistSystem.LoadProtagonistFile( value );
			break;
#endif
		}
	}

	void AddManifestFile( KeyValues *pKV, const char *pszMapName, bool bDontWarn = false )
	{
		if ( !pKV )
			return;

		char value[MAX_PATH];
		for ( KeyValues *pKey = pKV->GetFirstSubKey(); pKey; pKey = pKey->GetNextKey() )
		{
			value[0] = '\0';
			const char *name = pKey->GetName();

			bool inparam = false;
			CUtlStringList outStrings;
			V_SplitString( pKey->GetString(), "%", outStrings );
			FOR_EACH_VEC( outStrings, i )
			{
				if ( inparam )
				{
					if ( FStrEq( outStrings[i], "mapname" ) )
					{
						Q_strncat( value, pszMapName ? pszMapName : "", sizeof( value ) );
					}
					else if ( FStrEq( outStrings[i], "language" ) )
					{
#ifdef CLIENT_DLL
						char uilanguage[64];
						uilanguage[0] = '\0';
						engine->GetUILanguage( uilanguage, sizeof( uilanguage ) );
						Q_strncat( value, uilanguage[0] ? uilanguage : "english", sizeof( value ) );
#else
						Q_strncat( value, "english", sizeof( value ) );
#endif
					}
				}
				else
				{
					Q_strncat( value, outStrings[i], sizeof( value ) );
				}

				inparam = !inparam;
			}
			outStrings.PurgeAndDeleteElements();

			if ( FStrEq( name, "NoErrors" ) )
			{
				bDontWarn = pKey->GetBool();
				continue;
			}

			for ( int i = 0; i < MANIFEST_NUM_TYPES; ++i )
			{
				if ( FStrEq( name, gm_szManifestFileStrings[i].string ) )
				{
					if ( gm_szManifestFileStrings[i].cvar.GetBool() )
					{
						LoadFromValue( value, i, bDontWarn );
					}
					break;
				}
			}
		}
	}

	void LoadCustomSoundscriptFile( const char *szScript )		{ LoadFromValue( szScript, MANIFEST_SOUNDSCRIPTS, false ); }
	void LoadCustomLocalizationFile( const char *szScript )		{ LoadFromValue( szScript, MANIFEST_LOCALIZATION, false ); }
	void LoadCustomSurfacePropsFile( const char *szScript )		{ LoadFromValue( szScript, MANIFEST_SURFACEPROPS, false ); }
#ifdef CLIENT_DLL
	void LoadCustomVGUIFile( const char *szScript )				{ LoadFromValue( szScript, MANIFEST_VGUI, false ); }
#else
	void LoadCustomChoreoSentenceFile( const char *szScript )	{ LoadFromValue( szScript, MANIFEST_CHOREOSENTENCES, false ); }
#endif

	const char *GetModName() { return g_iszGameName; }
	bool IsCoreMapbase() { return g_bMapbaseCore; }
	void ScriptAddManifestFile( const char *szScript ) { AddManifestFile( szScript ); }
};

CMapbaseSystem g_MapbaseSystem;

BEGIN_SCRIPTDESC_ROOT( CMapbaseSystem, SCRIPT_SINGLETON "All-purpose Mapbase system primarily used for map-specific files." )
	DEFINE_SCRIPTFUNC_NAMED( ScriptAddManifestFile, "AddManifestFile", "Loads a manifest file." )
	DEFINE_SCRIPTFUNC( LoadCustomSoundscriptFile, "Loads a custom soundscript file." )
	DEFINE_SCRIPTFUNC( LoadCustomLocalizationFile, "Loads a custom localization file." )
	DEFINE_SCRIPTFUNC( LoadCustomSurfacePropsFile, "Loads a custom surface properties file." )
#ifdef CLIENT_DLL
	DEFINE_SCRIPTFUNC( LoadCustomVGUIFile, "Loads a custom VGUI definitions file." )
#else
	DEFINE_SCRIPTFUNC( LoadCustomChoreoSentenceFile, "Loads a custom choreo sentence file." )
#endif
	DEFINE_SCRIPTFUNC( GetModName, "Gets the name of the mod." )
	DEFINE_SCRIPTFUNC( IsCoreMapbase, "Indicates whether this is a core Mapbase mod." )
	DEFINE_SCRIPTFUNC_NAMED( LoadCustomSoundscriptFile, "LoadSoundscriptFile", SCRIPT_HIDE )
END_SCRIPTDESC();

void Mapbase_RegisterVScriptSingleton()
{
	if ( g_pScriptVM )
	{
		g_pScriptVM->RegisterInstance( &g_MapbaseSystem, "Mapbase" );
	}
}

static void CC_Mapbase_LoadManifestFile( const CCommand &args )
{
	if ( args.ArgC() < 2 )
	{
		Msg( "Usage: %s <manifest_path>\n", args[0] );
		return;
	}
	g_MapbaseSystem.AddManifestFile( args[1] );
}

#ifdef CLIENT_DLL
static ConCommand mapbase_loadmanifestfile( "mapbase_loadmanifestfile_client", CC_Mapbase_LoadManifestFile, "Loads a Mapbase manifest file on the client." );
#else
static ConCommand mapbase_loadmanifestfile( "mapbase_loadmanifestfile", CC_Mapbase_LoadManifestFile, "Loads a Mapbase manifest file." );
#endif

#ifdef GAME_DLL
static CUtlVector<MODTITLECOMMENT> g_MapbaseChapterMaps;
static CUtlVector<MODCHAPTER> g_MapbaseChapterList;

CUtlVector<MODTITLECOMMENT> *Mapbase_GetChapterMaps()
{
	if ( g_MapbaseChapterMaps.Count() == 0 )
	{
		KeyValues *chapterlist = new KeyValues( "ChapterList" );
		if ( chapterlist->LoadFromFile( filesystem, "scripts/chapters.txt", "MOD" ) )
		{
			KeyValues *pKey = chapterlist->GetFirstSubKey();
			if ( pKey )
			{
				if ( Q_stricmp( pKey->GetName(), "Chapters" ) == 0 )
				{
					for ( KeyValues *pChapters = pKey->GetFirstSubKey(); pChapters; pChapters = pChapters->GetNextKey() )
					{
						int index = g_MapbaseChapterList.AddToTail();
						g_MapbaseChapterList[index].iChapter = atoi( pChapters->GetName() );
						Q_strncpy( g_MapbaseChapterList[index].pChapterName, pChapters->GetString(), sizeof( g_MapbaseChapterList[index].pChapterName ) );
					}
					pKey = pKey->GetNextKey();
				}

				for ( ; pKey; pKey = pKey->GetNextKey() )
				{
					int index = g_MapbaseChapterMaps.AddToTail();
					Q_strncpy( g_MapbaseChapterMaps[index].pBSPName, pKey->GetName(), sizeof( g_MapbaseChapterMaps[index].pBSPName ) );
					Q_strncpy( g_MapbaseChapterMaps[index].pTitleName, pKey->GetString(), sizeof( g_MapbaseChapterMaps[index].pTitleName ) );
				}
			}
		}
		chapterlist->deleteThis();
	}

	return &g_MapbaseChapterMaps;
}

CUtlVector<MODCHAPTER> *Mapbase_GetChapterList()
{
	return &g_MapbaseChapterList;
}

int Mapbase_GetChapterCount()
{
	return g_MapbaseChapterList.Count();
}

ThreeState_t Flashlight_GetLegacyVersionKey()
{
	ThreeState_t result = TRS_NONE;
	KeyValues *gameinfo = new KeyValues( "GameInfo" );
	if ( g_MapbaseSystem.GetGameInfoKeyValues( gameinfo ) )
	{
		int iUseLegacyFlashlight = gameinfo->GetInt( "use_legacy_flashlight", -1 );
		if ( iUseLegacyFlashlight > -1 )
			result = ( iUseLegacyFlashlight != 0 ) ? TRS_TRUE : TRS_FALSE;
	}
	gameinfo->deleteThis();
	return result;
}

#define SF_MANIFEST_START_ACTIVATED (1 << 0)

class CMapbaseManifestEntity : public CPointEntity
{
public:
	DECLARE_DATADESC();
	DECLARE_CLASS( CMapbaseManifestEntity, CPointEntity );

	void Spawn( void )
	{
		BaseClass::Spawn();
		if ( HasSpawnFlags( SF_MANIFEST_START_ACTIVATED ) )
		{
			LoadManifestFile();
		}
	}

	void LoadManifestFile( void )
	{
		const char *scriptfile = STRING( m_target );
		if ( scriptfile && scriptfile[0] && filesystem->FileExists( scriptfile, "MOD" ) )
		{
			CGMsg( 1, CON_GROUP_MAPBASE_MISC, "Mapbase: Adding manifest file \"%s\"\n", scriptfile );
			g_MapbaseSystem.AddManifestFile( scriptfile );
		}
		else
		{
			Warning( "Mapbase: Manifest file \"%s\" does not exist!\n", scriptfile ? scriptfile : "" );
		}
	}

	void InputActivate( inputdata_t &inputdata )
	{
		LoadManifestFile();
	}
};

LINK_ENTITY_TO_CLASS( mapbase_manifest, CMapbaseManifestEntity );

BEGIN_DATADESC( CMapbaseManifestEntity )
	DEFINE_INPUTFUNC( FIELD_VOID, "Activate", InputActivate ),
END_DATADESC()
#endif

//-----------------------------------------------------------------------------
// Console group commands & convars
//-----------------------------------------------------------------------------
static void CV_IncludeNameChanged( IConVar *pConVar, const char *pOldString, float flOldValue );

#ifdef CLIENT_DLL
ConVar con_group_include_name_client( "con_group_include_name_client", "0", FCVAR_NONE, "Includes groups when printing on the client.", CV_IncludeNameChanged );

static void CV_IncludeNameChanged( IConVar *pConVar, const char *pOldString, float flOldValue )
{
	SetConsoleGroupIncludeNames( con_group_include_name_client.GetBool() );
}

CON_COMMAND( con_group_reload_client, "Reloads all client console groups." )
{
	InitConsoleGroups( g_pFullFileSystem );
}

CON_COMMAND( con_group_list_client, "Prints a list of all client console groups." )
{
	PrintAllConsoleGroups();
}

CON_COMMAND( con_group_toggle_client, "Toggles a client console group." )
{
	if ( args.ArgC() >= 2 )
		ToggleConsoleGroups( args.Arg( 1 ) );
}
#else
ConVar con_group_include_name( "con_group_include_name", "0", FCVAR_NONE, "Includes groups when printing.", CV_IncludeNameChanged );

static void CV_IncludeNameChanged( IConVar *pConVar, const char *pOldString, float flOldValue )
{
	SetConsoleGroupIncludeNames( con_group_include_name.GetBool() );
}

CON_COMMAND( con_group_reload, "Reloads all console groups." )
{
	InitConsoleGroups( g_pFullFileSystem );
}

CON_COMMAND( con_group_list, "Prints a list of all console groups." )
{
	PrintAllConsoleGroups();
}

CON_COMMAND( con_group_toggle, "Toggles a console group." )
{
	if ( args.ArgC() >= 2 )
		ToggleConsoleGroups( args.Arg( 1 ) );
}
#endif
