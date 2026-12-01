//========= Mapbase / Sauce Engine Native x64 VScript Runtime ==================//
//
// Purpose: Shared internal interface for the native 64-bit Squirrel 3.1 (_SQ64)
//          VScript runtime in server.dll and client.dll.
//
//=============================================================================//

#ifndef MAPBASE_VSCRIPT_RUNTIME_H
#define MAPBASE_VSCRIPT_RUNTIME_H
#ifdef _WIN32
#pragma once
#endif


#include "vscript/ivscript.h"

class CBaseEntity;
#ifdef GAME_DLL
class variant_t;
#endif

extern IScriptManager *scriptmanager;
extern IScriptVM *g_pScriptVM;
extern IScriptVM *g_pAngelScriptVM;

// Entity <-> HSCRIPT conversion (EHANDLE-backed, dangling-pointer safe, native x64)
HSCRIPT VScript_ToHScript( CBaseEntity *pEnt );
CBaseEntity *VScript_ToEnt( HSCRIPT hEnt );

inline HSCRIPT ToHScript( CBaseEntity *pEnt ) { return VScript_ToHScript( pEnt ); }
inline CBaseEntity *ToEnt( HSCRIPT hEnt ) { return VScript_ToEnt( hEnt ); }

// Ensure VM is active and run scripts from scripts/vscripts/
void VScript_EnsureVMStarted();
void VScript_EnsureAngelScriptVMStarted();
unsigned int VScript_GetVMGeneration();
bool VScriptRunScript( const char *pszScriptName, HSCRIPT hScope = NULL, bool bWarnMissing = true );
bool VScriptRunAngelScript( const char *pszScriptName, HSCRIPT hScope = NULL, bool bWarnMissing = true );
bool VScriptDumpAngelScriptAPI( const char *pszFilePath = NULL );

// Universal entity VScript scope & I/O API (zero CBaseEntity ABI changes)
HSCRIPT VScript_GetEntityScope( CBaseEntity *pEnt );
HSCRIPT VScript_GetOrCreateEntityScope( CBaseEntity *pEnt );
const char *VScript_GetEntityScriptId( CBaseEntity *pEnt );
bool VScript_RunScriptFileInScope( CBaseEntity *pEnt, const char *pszScriptFile, CBaseEntity *pActivator = NULL, CBaseEntity *pCaller = NULL );
bool VScript_RunScriptCodeInScope( CBaseEntity *pEnt, const char *pszCode, CBaseEntity *pActivator = NULL, CBaseEntity *pCaller = NULL );
bool VScript_CallFunctionInScope( CBaseEntity *pEnt, const char *pszFuncName, ScriptVariant_t *pRet = NULL, ScriptVariant_t *pArgs = NULL, int nArgs = 0, CBaseEntity *pActivator = NULL, CBaseEntity *pCaller = NULL );
void VScript_SetEntityThink( CBaseEntity *pEnt, const char *pszFuncName );

#ifdef GAME_DLL
void VScript_EntityKeyValue( CBaseEntity *pEnt, const char *szKeyName, const char *szValue );
void VScript_OnEntitySpawned( CBaseEntity *pEnt );
bool VScript_EntityAcceptInput( CBaseEntity *pEnt, const char *szInputName, CBaseEntity *pActivator, CBaseEntity *pCaller, const variant_t &Value );
#endif

// Pack 11 & 13 extension registration & shutdown hooks
void RegisterMapbaseVScriptSingletons();
void ShutdownMapbaseVScriptSingletons();
void RegisterMapbaseVScriptSharedFuncs();
void RegisterMapbaseVScriptHL2Funcs();
#ifdef CLIENT_DLL
void RegisterScriptVGUI();
#endif

#endif // MAPBASE_VSCRIPT_RUNTIME_H
