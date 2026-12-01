//========= Sauce Engine — Side-by-Side AngelScript VScript VM ================//
//
// Purpose: Full native IScriptVM backend powered by StrataSource/angelscript
//          (AngelScript 2.39.0 WIP), running additively alongside Squirrel 3.1
//          without altering any existing .nut behavior or ABI.
//
// Features:
//   - Standard library add-ons: string, array<T>, dictionary, math, ref,
//     exceptions, and coroutines (sleep / yield / createCoRoutine)
//   - Native POD Vector value type with full operators & math methods
//   - Automatic asCALL_GENERIC bridge for all Source/Mapbase ScriptFunctionBinding_t,
//     ScriptClassDesc_t, ScriptEnumDesc_t, ScriptConstantBinding_t, and singletons
//   - Full module compilation (.as files with classes/functions/main) + immediate
//     snippet execution (script_as <code>)
//   - Live VS Code LSP .as.predefined API dumper (DumpPredefinedAPI)
//
//=============================================================================//

#include "tier0/platform.h"
#include "tier0/dbg.h"
#include "tier1/interface.h"
#include "tier1/strtools.h"
#include "tier1/utlbuffer.h"
#include "tier1/utlvector.h"
#include "mathlib/vector.h"
#include "mathlib/mathlib.h"
#include "vscript/ivscript.h"

#include <angelscript.h>
#include <scriptstdstring.h>
#include <scriptarray.h>
#include <scriptdictionary.h>
#include <scriptmath.h>
#include <scripthandle.h>
#include <scripthelper.h>
#include <contextmgr.h>

#include <cstdio>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <fstream>
#include <sstream>
#include <algorithm>

// NOTE: Do NOT include memdbgon.h before STL/AngelScript headers (conflicts with placement new)

//-----------------------------------------------------------------------------
// Forward declarations
//-----------------------------------------------------------------------------
class CAngelScriptVM;
struct CASHandle;
struct CASInstance;

static const char *const kAngelScriptInterfaceVersion = "VScriptAngelScriptVM001";

//-----------------------------------------------------------------------------
// Timing callback for AngelScript CContextMgr (milliseconds)
//-----------------------------------------------------------------------------
static asUINT AS_GetTimeMilliseconds()
{
	return (asUINT)( Plat_FloatTime() * 1000.0 );
}

//-----------------------------------------------------------------------------
// Reference-counted wrapper for registered C++ class instances
//-----------------------------------------------------------------------------
struct CASInstance
{
	int m_nRefCount;
	ScriptClassDesc_t *m_pDesc;
	void *m_pObject;
	bool m_bOwnsMemory;
	bool m_bValid;
	std::string m_strUniqueId;

	CASInstance( ScriptClassDesc_t *pDesc, void *pObj, bool bOwns )
		: m_nRefCount( 1 )
		, m_pDesc( pDesc )
		, m_pObject( pObj )
		, m_bOwnsMemory( bOwns )
		, m_bValid( pObj != NULL )
	{
	}

	void AddRef()
	{
		++m_nRefCount;
	}

	void Release()
	{
		if ( --m_nRefCount <= 0 )
		{
			if ( m_bOwnsMemory && m_bValid && m_pObject && m_pDesc && m_pDesc->m_pfnDestruct )
			{
				m_pDesc->m_pfnDestruct( m_pObject );
			}
			m_pObject = NULL;
			m_bValid = false;
			delete this;
		}
	}

	void Invalidate()
	{
		if ( m_bOwnsMemory && m_bValid && m_pObject && m_pDesc && m_pDesc->m_pfnDestruct )
		{
			m_pDesc->m_pfnDestruct( m_pObject );
		}
		m_pObject = NULL;
		m_bValid = false;
		m_bOwnsMemory = false;
	}
};

//-----------------------------------------------------------------------------
// Generic HSCRIPT handle wrapper exposed to AngelScript as `HScript`
//-----------------------------------------------------------------------------
enum EASHKind
{
	ASH_NULL = 0,
	ASH_INSTANCE,
	ASH_DICTIONARY,
	ASH_ARRAY,
	ASH_MODULE,
	ASH_FUNCTION,
	ASH_SCOPE,
};

struct CASHandle
{
	int m_nRefCount;
	EASHKind m_eKind;
	CASInstance *m_pInstance;
	CScriptDictionary *m_pDict;
	CScriptArray *m_pArray;
	asIScriptModule *m_pModule;
	asIScriptFunction *m_pFunction;
	std::string m_strName;
	std::unordered_map<std::string, std::string> m_ScopeStrings;

	explicit CASHandle( EASHKind kind = ASH_NULL )
		: m_nRefCount( 1 )
		, m_eKind( kind )
		, m_pInstance( NULL )
		, m_pDict( NULL )
		, m_pArray( NULL )
		, m_pModule( NULL )
		, m_pFunction( NULL )
	{
	}

	void AddRef()
	{
		++m_nRefCount;
	}

	void Release()
	{
		if ( --m_nRefCount <= 0 )
		{
			if ( m_pInstance )
			{
				m_pInstance->Release();
				m_pInstance = NULL;
			}
			if ( m_pDict )
			{
				m_pDict->Release();
				m_pDict = NULL;
			}
			if ( m_pArray )
			{
				m_pArray->Release();
				m_pArray = NULL;
			}
			if ( m_pFunction )
			{
				m_pFunction->Release();
				m_pFunction = NULL;
			}
			delete this;
		}
	}

	bool IsValid() const
	{
		if ( m_eKind == ASH_INSTANCE )
			return m_pInstance && m_pInstance->m_bValid && m_pInstance->m_pObject != NULL;
		return m_eKind != ASH_NULL;
	}

	CScriptDictionary *AsDictionary() const
	{
		if ( m_eKind == ASH_DICTIONARY && m_pDict )
		{
			m_pDict->AddRef();
			return m_pDict;
		}
		return NULL;
	}
};

static inline CASHandle *FromHScript( HSCRIPT h )
{
	if ( !h || h == INVALID_HSCRIPT )
		return NULL;
	return reinterpret_cast<CASHandle *>( h );
}

static inline HSCRIPT ToHScriptPtr( CASHandle *p )
{
	return reinterpret_cast<HSCRIPT>( p );
}

//-----------------------------------------------------------------------------
// Generic binding invocation context attached to AngelScript auxiliary pointer
//-----------------------------------------------------------------------------
struct CASFuncThunkData
{
	CAngelScriptVM *m_pVM;
	ScriptFunctionBinding_t *m_pBinding;
	ScriptClassDesc_t *m_pClassDesc;
};

struct CASClassCastData
{
	ScriptClassDesc_t *m_pDesc;
};

struct CASConstStorage
{
	int m_nType;
	int m_intVal;
	float m_floatVal;
	bool m_boolVal;
	std::string m_strVal;
	Vector m_vecVal;
};

//-----------------------------------------------------------------------------
// Vector native value-type helpers for AngelScript
//-----------------------------------------------------------------------------
static void AS_Vector_ConstructDefault( asIScriptGeneric *gen )
{
	Vector *v = reinterpret_cast<Vector *>( gen->GetObject() );
	new ( v ) Vector( 0.0f, 0.0f, 0.0f );
}

static void AS_Vector_ConstructXYZ( asIScriptGeneric *gen )
{
	Vector *v = reinterpret_cast<Vector *>( gen->GetObject() );
	float x = gen->GetArgFloat( 0 );
	float y = gen->GetArgFloat( 1 );
	float z = gen->GetArgFloat( 2 );
	new ( v ) Vector( x, y, z );
}

static void AS_Vector_ConstructCopy( asIScriptGeneric *gen )
{
	Vector *v = reinterpret_cast<Vector *>( gen->GetObject() );
	const Vector *o = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	new ( v ) Vector( o ? *o : Vector( 0.0f, 0.0f, 0.0f ) );
}

static void AS_Vector_OpAdd( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	Vector r = *a + *b;
	gen->SetReturnObject( &r );
}

static void AS_Vector_OpSub( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	Vector r = *a - *b;
	gen->SetReturnObject( &r );
}

static void AS_Vector_OpMulScalar( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	float s = gen->GetArgFloat( 0 );
	Vector r = *a * s;
	gen->SetReturnObject( &r );
}

static void AS_Vector_OpDivScalar( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	float s = gen->GetArgFloat( 0 );
	Vector r = ( s != 0.0f ) ? ( *a / s ) : Vector( 0.0f, 0.0f, 0.0f );
	gen->SetReturnObject( &r );
}

static void AS_Vector_OpNeg( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	Vector r( -a->x, -a->y, -a->z );
	gen->SetReturnObject( &r );
}

static void AS_Vector_OpEquals( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	gen->SetReturnByte( ( a->x == b->x && a->y == b->y && a->z == b->z ) ? 1 : 0 );
}

static void AS_Vector_OpAddAssign( asIScriptGeneric *gen )
{
	Vector *a = reinterpret_cast<Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	*a += *b;
	gen->SetReturnAddress( a );
}

static void AS_Vector_OpSubAssign( asIScriptGeneric *gen )
{
	Vector *a = reinterpret_cast<Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	*a -= *b;
	gen->SetReturnAddress( a );
}

static void AS_Vector_OpMulAssign( asIScriptGeneric *gen )
{
	Vector *a = reinterpret_cast<Vector *>( gen->GetObject() );
	*a *= gen->GetArgFloat( 0 );
	gen->SetReturnAddress( a );
}

static void AS_Vector_OpDivAssign( asIScriptGeneric *gen )
{
	Vector *a = reinterpret_cast<Vector *>( gen->GetObject() );
	float s = gen->GetArgFloat( 0 );
	if ( s != 0.0f )
		*a /= s;
	gen->SetReturnAddress( a );
}

static void AS_Vector_Length( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	gen->SetReturnFloat( a->Length() );
}

static void AS_Vector_LengthSqr( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	gen->SetReturnFloat( a->LengthSqr() );
}

static void AS_Vector_Length2D( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	gen->SetReturnFloat( a->Length2D() );
}

static void AS_Vector_Length2DSqr( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	gen->SetReturnFloat( a->Length2DSqr() );
}

static void AS_Vector_Normalize( asIScriptGeneric *gen )
{
	Vector *a = reinterpret_cast<Vector *>( gen->GetObject() );
	gen->SetReturnFloat( a->NormalizeInPlace() );
}

static void AS_Vector_Normalized( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	Vector r = *a;
	r.NormalizeInPlace();
	gen->SetReturnObject( &r );
}

static void AS_Vector_Dot( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	gen->SetReturnFloat( a->Dot( *b ) );
}

static void AS_Vector_Cross( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	Vector r = a->Cross( *b );
	gen->SetReturnObject( &r );
}

static void AS_Vector_DistTo( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	gen->SetReturnFloat( a->DistTo( *b ) );
}

static void AS_Vector_DistToSqr( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	const Vector *b = reinterpret_cast<const Vector *>( gen->GetArgObject( 0 ) );
	gen->SetReturnFloat( a->DistToSqr( *b ) );
}

static void AS_Vector_ToKVString( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	char buf[128];
	V_snprintf( buf, sizeof( buf ), "%g %g %g", a->x, a->y, a->z );
	std::string s( buf );
	gen->SetReturnObject( &s );
}

static void AS_Vector_ToString( asIScriptGeneric *gen )
{
	const Vector *a = reinterpret_cast<const Vector *>( gen->GetObject() );
	char buf[128];
	V_snprintf( buf, sizeof( buf ), "(%g, %g, %g)", a->x, a->y, a->z );
	std::string s( buf );
	gen->SetReturnObject( &s );
}

//-----------------------------------------------------------------------------
// HScript generic ref-type callbacks
//-----------------------------------------------------------------------------
static void AS_HScript_AddRef( asIScriptGeneric *gen )
{
	CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetObject() );
	if ( h )
		h->AddRef();
}

static void AS_HScript_Release( asIScriptGeneric *gen )
{
	CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetObject() );
	if ( h )
		h->Release();
}

static void AS_HScript_IsValid( asIScriptGeneric *gen )
{
	CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetObject() );
	gen->SetReturnByte( ( h && h->IsValid() ) ? 1 : 0 );
}

static void AS_HScript_AsDictionary( asIScriptGeneric *gen )
{
	CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetObject() );
	CScriptDictionary *d = h ? h->AsDictionary() : NULL;
	gen->SetReturnAddress( d );
}

static void AS_Dictionary_ToHScript( asIScriptGeneric *gen )
{
	CScriptDictionary *d = reinterpret_cast<CScriptDictionary *>( gen->GetArgObject( 0 ) );
	if ( !d )
	{
		gen->SetReturnAddress( NULL );
		return;
	}
	CASHandle *h = new CASHandle( ASH_DICTIONARY );
	d->AddRef();
	h->m_pDict = d;
	gen->SetReturnAddress( h );
}

static void AS_Instance_AddRef( asIScriptGeneric *gen )
{
	CASInstance *inst = reinterpret_cast<CASInstance *>( gen->GetObject() );
	if ( inst )
		inst->AddRef();
}

static void AS_Instance_Release( asIScriptGeneric *gen )
{
	CASInstance *inst = reinterpret_cast<CASInstance *>( gen->GetObject() );
	if ( inst )
		inst->Release();
}

static void AS_Instance_Factory( asIScriptGeneric *gen )
{
	ScriptClassDesc_t *pDesc = reinterpret_cast<ScriptClassDesc_t *>( gen->GetAuxiliary() );
	if ( !pDesc || !pDesc->m_pfnConstruct )
	{
		gen->SetReturnAddress( NULL );
		return;
	}
	void *pObj = pDesc->m_pfnConstruct();
	if ( !pObj )
	{
		gen->SetReturnAddress( NULL );
		return;
	}
	CASInstance *inst = new CASInstance( pDesc, pObj, true );
	gen->SetReturnAddress( inst );
}

static void AS_Instance_ToHScript( asIScriptGeneric *gen )
{
	CASInstance *inst = reinterpret_cast<CASInstance *>( gen->GetObject() );
	if ( !inst )
	{
		gen->SetReturnAddress( NULL );
		return;
	}
	CASHandle *h = new CASHandle( ASH_INSTANCE );
	inst->AddRef();
	h->m_pInstance = inst;
	gen->SetReturnAddress( h );
}

static bool IsClassDerivedFrom( ScriptClassDesc_t *pSub, ScriptClassDesc_t *pTarget )
{
	while ( pSub )
	{
		if ( pSub == pTarget )
			return true;
		pSub = pSub->m_pBaseDesc;
	}
	return false;
}

static void AS_HScript_CastToClass( asIScriptGeneric *gen )
{
	CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetObject() );
	CASClassCastData *pCast = reinterpret_cast<CASClassCastData *>( gen->GetAuxiliary() );
	if ( !h || !pCast || h->m_eKind != ASH_INSTANCE || !h->m_pInstance || !h->m_pInstance->m_bValid )
	{
		gen->SetReturnAddress( NULL );
		return;
	}
	if ( IsClassDerivedFrom( h->m_pInstance->m_pDesc, pCast->m_pDesc ) )
	{
		h->m_pInstance->AddRef();
		gen->SetReturnAddress( h->m_pInstance );
		return;
	}
	gen->SetReturnAddress( NULL );
}

//-----------------------------------------------------------------------------
// Main CAngelScriptVM implementing Source's IScriptVM
//-----------------------------------------------------------------------------
class CAngelScriptVM : public IScriptVM
{
public:
	CAngelScriptVM()
		: m_pEngine( NULL )
		, m_pContext( NULL )
		, m_pfnOutput( NULL )
		, m_pfnError( NULL )
		, m_nModuleCounter( 0 )
		, m_nUniqueCounter( 0 )
		, m_nStringTypeId( 0 )
		, m_nVectorTypeId( 0 )
		, m_nHScriptTypeId( 0 )
		, m_nDictTypeId( 0 )
		, m_nArrayTypeId( 0 )
	{
	}

	virtual ~CAngelScriptVM()
	{
		Shutdown();
	}

	//-------------------------------------------------------------------------
	// Lifecycle
	//-------------------------------------------------------------------------
	virtual bool Init() override
	{
		if ( m_pEngine )
			return true;

		m_pEngine = asCreateScriptEngine( ANGELSCRIPT_VERSION );
		if ( !m_pEngine )
		{
			Warning( "VScript(AngelScript): Failed to create asIScriptEngine.\n" );
			return false;
		}

		m_pEngine->SetMessageCallback( asMETHOD( CAngelScriptVM, MessageCallback ), this, asCALL_THISCALL );
		m_pEngine->SetEngineProperty( asEP_ALLOW_UNSAFE_REFERENCES, 1 );
		m_pEngine->SetEngineProperty( asEP_USE_CHARACTER_LITERALS, 1 );
		m_pEngine->SetEngineProperty( asEP_ALLOW_IMPLICIT_HANDLE_TYPES, 1 );
		m_pEngine->SetEngineProperty( asEP_BUILD_WITHOUT_LINE_CUES, 0 );

		// Standard AngelScript library add-ons (array MUST precede StdStringUtils, which uses array<string>)
		RegisterStdString( m_pEngine );
		RegisterScriptArray( m_pEngine, true );
		RegisterStdStringUtils( m_pEngine );
		RegisterScriptDictionary( m_pEngine );
		RegisterScriptMath( m_pEngine );
		RegisterScriptHandle( m_pEngine );
		RegisterExceptionRoutines( m_pEngine );

		m_ContextMgr.SetGetTimeCallback( AS_GetTimeMilliseconds );
		m_ContextMgr.RegisterThreadSupport( m_pEngine );
		m_ContextMgr.RegisterCoRoutineSupport( m_pEngine );

		// Cache core type IDs
		m_nStringTypeId = m_pEngine->GetTypeIdByDecl( "string" );
		m_nDictTypeId = m_pEngine->GetTypeIdByDecl( "dictionary" );
		m_nArrayTypeId = m_pEngine->GetTypeIdByDecl( "array<int>" );

		// Register built-in Vector value type and HScript generic handle
		RegisterVectorType();
		RegisterHScriptType();
		RegisterBuiltInHelpers();

		m_pContext = m_pEngine->CreateContext();
		if ( !m_pContext )
		{
			Shutdown();
			return false;
		}

		return true;
	}

	virtual void Shutdown() override
	{
		m_ContextMgr.AbortAll();

		for ( auto &kv : m_GlobalInstances )
		{
			if ( kv.second && *kv.second )
			{
				(*kv.second)->Release();
				*kv.second = NULL;
			}
			delete kv.second;
		}
		m_GlobalInstances.clear();

		for ( auto &kv : m_GlobalHandles )
		{
			if ( kv.second && *kv.second )
			{
				(*kv.second)->Release();
				*kv.second = NULL;
			}
			delete kv.second;
		}
		m_GlobalHandles.clear();

		if ( m_pContext )
		{
			m_pContext->Release();
			m_pContext = NULL;
		}

		if ( m_pEngine )
		{
			m_pEngine->ShutDownAndRelease();
			m_pEngine = NULL;
		}

		m_RegisteredClasses.clear();
		m_RegisteredClassNames.clear();
		m_RegisteredGlobals.clear();
		m_RegisteredFuncSigs.clear();
		m_RegisteredEnums.clear();
		m_FuncThunks.clear();
		m_CastDatas.clear();
		m_ConstPool.clear();
		m_GlobalValues.clear();
		m_SearchPaths.clear();
	}

	virtual bool ConnectDebugger( int port = 0, float timeout = 0.0f ) override
	{
		(void)port;
		(void)timeout;
		return false;
	}

	virtual void DisconnectDebugger() override {}

	virtual ScriptLanguage_t GetLanguage() override { return SL_ANGELSCRIPT; }
	virtual const char *GetLanguageName() override { return "AngelScript"; }

	virtual void AddSearchPath( const char *pszSearchPath ) override
	{
		if ( pszSearchPath && pszSearchPath[0] )
			m_SearchPaths.push_back( pszSearchPath );
	}

	virtual bool Frame( float simTime ) override
	{
		(void)simTime;
		if ( m_pEngine )
		{
			m_ContextMgr.ExecuteScripts();
		}
		return true;
	}

	//-------------------------------------------------------------------------
	// Compilation & Execution
	//-------------------------------------------------------------------------
	virtual ScriptStatus_t Run( const char *pszScript, bool bWait = true ) override
	{
		if ( !m_pEngine || !pszScript || !pszScript[0] )
			return SCRIPT_ERROR;

		// Try compiling as a full AngelScript module first (classes, functions, main())
		HSCRIPT hMod = CompileScriptInternal( pszScript, "inline_as", true );
		if ( hMod )
		{
			ScriptStatus_t status = Run( hMod, NULL, bWait );
			ReleaseScript( hMod );
			return status;
		}

		// Fallback: execute as immediate AngelScript statements via ExecuteString
		asIScriptModule *pLastMod = m_ActiveModules.empty() ? NULL : m_ActiveModules.back();
		int r = ExecuteString( m_pEngine, pszScript, pLastMod, m_pContext );
		if ( r < 0 )
		{
			return SCRIPT_ERROR;
		}
		if ( r == asEXECUTION_EXCEPTION )
		{
			ReportError( GetExceptionInfo( m_pContext, true ).c_str() );
			return SCRIPT_ERROR;
		}
		return SCRIPT_DONE;
	}

	virtual HSCRIPT CompileScript( const char *pszScript, const char *pszId = NULL ) override
	{
		return CompileScriptInternal( pszScript, pszId, false );
	}

	virtual void ReleaseScript( HSCRIPT hScript ) override
	{
		CASHandle *h = FromHScript( hScript );
		if ( !h )
			return;
		h->Release();
	}

	virtual ScriptStatus_t Run( HSCRIPT hScript, HSCRIPT hScope = NULL, bool bWait = true ) override
	{
		(void)hScope;
		if ( !m_pEngine || !hScript )
			return SCRIPT_ERROR;

		CASHandle *h = FromHScript( hScript );
		if ( !h || h->m_eKind != ASH_MODULE || !h->m_pModule )
			return SCRIPT_ERROR;

		// Look for standard entry points: void main(), void OnPostSpawn(), or generated snippet
		asIScriptFunction *pEntry = h->m_pModule->GetFunctionByDecl( "void main()" );
		if ( !pEntry )
			pEntry = h->m_pModule->GetFunctionByDecl( "void __as_snippet()" );
		if ( !pEntry )
			return SCRIPT_DONE; // Module loaded declarations/globals cleanly without needing main()

		asIScriptContext *pCoCtx = m_ContextMgr.AddContext( m_pEngine, pEntry, false );
		if ( !pCoCtx )
			return SCRIPT_ERROR;

		pCoCtx->SetExceptionCallback( asMETHOD( CAngelScriptVM, ExceptionCallback ), this, asCALL_THISCALL );
		if ( bWait )
		{
			m_ContextMgr.ExecuteScripts();
		}
		return bWait ? SCRIPT_DONE : SCRIPT_RUNNING;
	}

	virtual ScriptStatus_t Run( HSCRIPT hScript, bool bWait ) override
	{
		return Run( hScript, NULL, bWait );
	}

	//-------------------------------------------------------------------------
	// Scopes & Function Lookup/Execution
	//-------------------------------------------------------------------------
	virtual HSCRIPT CreateScope( const char *pszScope, HSCRIPT hParent = NULL ) override
	{
		(void)hParent;
		CASHandle *h = new CASHandle( ASH_SCOPE );
		h->m_strName = pszScope ? pszScope : "";
		return ToHScriptPtr( h );
	}

	virtual void ReleaseScope( HSCRIPT hScript ) override
	{
		CASHandle *h = FromHScript( hScript );
		if ( h )
			h->Release();
	}

	virtual HSCRIPT LookupFunction( const char *pszFunction, HSCRIPT hScope = NULL ) override
	{
		if ( !m_pEngine || !pszFunction || !pszFunction[0] )
			return NULL;

		asIScriptFunction *pFunc = NULL;
		CASHandle *pScope = FromHScript( hScope );
		if ( pScope && pScope->m_eKind == ASH_MODULE && pScope->m_pModule )
		{
			pFunc = pScope->m_pModule->GetFunctionByName( pszFunction );
		}
		if ( !pFunc )
		{
			// Search newest-to-oldest active modules
			for ( int i = (int)m_ActiveModules.size() - 1; i >= 0; --i )
			{
				asIScriptModule *pMod = m_ActiveModules[i];
				if ( pMod )
				{
					pFunc = pMod->GetFunctionByName( pszFunction );
					if ( pFunc )
						break;
				}
			}
		}
		if ( !pFunc )
			return NULL;

		CASHandle *h = new CASHandle( ASH_FUNCTION );
		pFunc->AddRef();
		h->m_pFunction = pFunc;
		return ToHScriptPtr( h );
	}

	virtual void ReleaseFunction( HSCRIPT hScript ) override
	{
		CASHandle *h = FromHScript( hScript );
		if ( h )
			h->Release();
	}

	virtual ScriptStatus_t ExecuteFunction( HSCRIPT hFunction, ScriptVariant_t *pArgs, int nArgs, ScriptVariant_t *pReturn, HSCRIPT hScope, bool bWait ) override
	{
		(void)hScope;
		(void)bWait;
		CASHandle *h = FromHScript( hFunction );
		if ( !h || h->m_eKind != ASH_FUNCTION || !h->m_pFunction )
			return SCRIPT_ERROR;

		return ExecuteASFunction( h->m_pFunction, pArgs, nArgs, pReturn );
	}

	virtual HScriptRaw HScriptToRaw( HSCRIPT val ) override
	{
		return reinterpret_cast<HScriptRaw>( val );
	}

	virtual ScriptStatus_t ExecuteHookFunction( const char *pszEventName, ScriptVariant_t *pArgs, int nArgs, ScriptVariant_t *pReturn, HSCRIPT hScope, bool bWait ) override
	{
		HSCRIPT hFunc = LookupFunction( pszEventName, hScope );
		if ( !hFunc )
			return SCRIPT_DONE;
		ScriptStatus_t status = ExecuteFunction( hFunc, pArgs, nArgs, pReturn, hScope, bWait );
		ReleaseFunction( hFunc );
		return status;
	}

	//-------------------------------------------------------------------------
	// External Registration (Functions, Classes, Constants, Enums, Instances)
	//-------------------------------------------------------------------------
	virtual void RegisterFunction( ScriptFunctionBinding_t *pScriptFunction ) override
	{
		if ( !m_pEngine || !pScriptFunction || !pScriptFunction->m_desc.m_pszScriptName )
			return;

		std::string decl = BuildFunctionDecl( pScriptFunction->m_desc, false );
		if ( m_RegisteredFuncSigs.count( decl ) )
			return;

		std::unique_ptr<CASFuncThunkData> thunk( new CASFuncThunkData );
		thunk->m_pVM = this;
		thunk->m_pBinding = pScriptFunction;
		thunk->m_pClassDesc = NULL;

		int r = m_pEngine->RegisterGlobalFunction(
			decl.c_str(),
			asFUNCTION( GenericBindingTrampoline ),
			asCALL_GENERIC,
			thunk.get() );
		if ( r >= 0 )
		{
			m_RegisteredFuncSigs.insert( decl );
			m_FuncThunks.push_back( std::move( thunk ) );
		}
	}

	virtual bool RegisterClass( ScriptClassDesc_t *pClassDesc ) override
	{
		if ( !m_pEngine || !pClassDesc || !pClassDesc->m_pszScriptName )
			return false;

		if ( m_RegisteredClasses.count( pClassDesc ) )
			return true;

		// Ensure base class is registered first
		if ( pClassDesc->m_pBaseDesc )
			RegisterClass( pClassDesc->m_pBaseDesc );

		std::string className = SanitizeIdentifier( pClassDesc->m_pszScriptName );
		if ( m_RegisteredClassNames.count( className ) )
		{
			m_RegisteredClasses.insert( pClassDesc );
			return true;
		}

		int r = m_pEngine->RegisterObjectType( className.c_str(), 0, asOBJ_REF );
		if ( r < 0 && r != asALREADY_REGISTERED )
			return false;

		m_RegisteredClasses.insert( pClassDesc );
		m_RegisteredClassNames.insert( className );

		// Ref-counting behaviours
		m_pEngine->RegisterObjectBehaviour( className.c_str(), asBEHAVE_ADDREF, "void f()", asFUNCTION( AS_Instance_AddRef ), asCALL_GENERIC );
		m_pEngine->RegisterObjectBehaviour( className.c_str(), asBEHAVE_RELEASE, "void f()", asFUNCTION( AS_Instance_Release ), asCALL_GENERIC );

		// Optional default factory constructor
		if ( pClassDesc->m_pfnConstruct )
		{
			std::string factoryDecl = className + "@ f()";
			m_pEngine->RegisterObjectBehaviour( className.c_str(), asBEHAVE_FACTORY, factoryDecl.c_str(), asFUNCTION( AS_Instance_Factory ), asCALL_GENERIC, pClassDesc );
		}

		// Null-safe implicit & explicit handle cast ClassName@ -> HScript@
		m_pEngine->RegisterObjectMethod( className.c_str(), "HScript@ opImplCast()", asFUNCTION( AS_Instance_ToHScript ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( className.c_str(), "HScript@ opCast()", asFUNCTION( AS_Instance_ToHScript ), asCALL_GENERIC );

		// Explicit & implicit cast HScript@ -> ClassName@
		std::unique_ptr<CASClassCastData> castData( new CASClassCastData );
		castData->m_pDesc = pClassDesc;
		std::string castDecl = className + "@ opCast()";
		std::string implCastDecl = className + "@ opImplCast()";
		m_pEngine->RegisterObjectMethod( "HScript", castDecl.c_str(), asFUNCTION( AS_HScript_CastToClass ), asCALL_GENERIC, castData.get() );
		m_pEngine->RegisterObjectMethod( "HScript", implCastDecl.c_str(), asFUNCTION( AS_HScript_CastToClass ), asCALL_GENERIC, castData.get() );
		m_CastDatas.push_back( std::move( castData ) );

		// Register methods from this class and its inheritance chain
		std::unordered_set<std::string> methodSigs;
		ScriptClassDesc_t *pWalk = pClassDesc;
		while ( pWalk )
		{
			for ( int i = 0; i < pWalk->m_FunctionBindings.Count(); ++i )
			{
				ScriptFunctionBinding_t *pBinding = &pWalk->m_FunctionBindings[i];
				if ( !pBinding->m_desc.m_pszScriptName || !pBinding->m_desc.m_pszScriptName[0] )
					continue;
				std::string mDecl = BuildFunctionDecl( pBinding->m_desc, true );
				if ( methodSigs.count( mDecl ) )
					continue;

				std::unique_ptr<CASFuncThunkData> thunk( new CASFuncThunkData );
				thunk->m_pVM = this;
				thunk->m_pBinding = pBinding;
				thunk->m_pClassDesc = pClassDesc;

				int mr = m_pEngine->RegisterObjectMethod(
					className.c_str(),
					mDecl.c_str(),
					asFUNCTION( GenericBindingTrampoline ),
					asCALL_GENERIC,
					thunk.get() );
				if ( mr >= 0 )
				{
					methodSigs.insert( mDecl );
					m_FuncThunks.push_back( std::move( thunk ) );
				}
			}
			pWalk = pWalk->m_pBaseDesc;
		}

		return true;
	}

	virtual void RegisterConstant( ScriptConstantBinding_t *pScriptConstant ) override
	{
		if ( !m_pEngine || !pScriptConstant || !pScriptConstant->m_pszScriptName )
			return;

		std::string name = SanitizeIdentifier( pScriptConstant->m_pszScriptName );
		if ( m_RegisteredGlobals.count( name ) )
			return;

		std::unique_ptr<CASConstStorage> store( new CASConstStorage );
		store->m_nType = pScriptConstant->m_data.m_type;

		int r = -1;
		switch ( pScriptConstant->m_data.m_type )
		{
		case FIELD_INTEGER:
			store->m_intVal = pScriptConstant->m_data.m_int;
			r = m_pEngine->RegisterGlobalProperty( ( "const int " + name ).c_str(), &store->m_intVal );
			break;
		case FIELD_FLOAT:
			store->m_floatVal = pScriptConstant->m_data.m_float;
			r = m_pEngine->RegisterGlobalProperty( ( "const float " + name ).c_str(), &store->m_floatVal );
			break;
		case FIELD_BOOLEAN:
			store->m_boolVal = pScriptConstant->m_data.m_bool;
			r = m_pEngine->RegisterGlobalProperty( ( "const bool " + name ).c_str(), &store->m_boolVal );
			break;
		case FIELD_CSTRING:
			store->m_strVal = pScriptConstant->m_data.m_pszString ? pScriptConstant->m_data.m_pszString : "";
			r = m_pEngine->RegisterGlobalProperty( ( "const string " + name ).c_str(), &store->m_strVal );
			break;
		case FIELD_VECTOR:
			store->m_vecVal = pScriptConstant->m_data.m_pVector ? *pScriptConstant->m_data.m_pVector : Vector( 0, 0, 0 );
			r = m_pEngine->RegisterGlobalProperty( ( "const Vector " + name ).c_str(), &store->m_vecVal );
			break;
		default:
			return;
		}

		if ( r >= 0 )
		{
			m_RegisteredGlobals.insert( name );
			m_ConstPool.push_back( std::move( store ) );
		}
	}

	virtual void RegisterEnum( ScriptEnumDesc_t *pEnumDesc ) override
	{
		if ( !m_pEngine || !pEnumDesc || !pEnumDesc->m_pszScriptName )
			return;

		std::string enumName = SanitizeIdentifier( pEnumDesc->m_pszScriptName );
		if ( m_RegisteredEnums.count( enumName ) )
			return;

		int r = m_pEngine->RegisterEnum( enumName.c_str() );
		if ( r < 0 && r != asALREADY_REGISTERED )
			return;

		m_RegisteredEnums.insert( enumName );
		for ( int i = 0; i < pEnumDesc->m_ConstantBindings.Count(); ++i )
		{
			const ScriptConstantBinding_t &c = pEnumDesc->m_ConstantBindings[i];
			if ( !c.m_pszScriptName || !c.m_pszScriptName[0] )
				continue;
			std::string valName = SanitizeIdentifier( c.m_pszScriptName );
			int val = 0;
			if ( c.m_data.m_type == FIELD_INTEGER )
				val = c.m_data.m_int;
			else if ( c.m_data.m_type == FIELD_BOOLEAN )
				val = c.m_data.m_bool ? 1 : 0;
			m_pEngine->RegisterEnumValue( enumName.c_str(), valName.c_str(), val );
		}
	}

	virtual void RegisterHook( ScriptHook_t *pHookDesc ) override
	{
		(void)pHookDesc;
	}

	virtual HSCRIPT RegisterInstance( ScriptClassDesc_t *pDesc, void *pInstance, bool bRefCounted = false ) override
	{
		if ( !m_pEngine || !pDesc || !pInstance )
			return NULL;

		RegisterClass( pDesc );

		CASInstance *pASInst = new CASInstance( pDesc, pInstance, bRefCounted );
		CASHandle *h = new CASHandle( ASH_INSTANCE );
		h->m_pInstance = pASInst; // transfers ownership of ref=1
		return ToHScriptPtr( h );
	}

	virtual void SetInstanceUniqeId( HSCRIPT hInstance, const char *pszId ) override
	{
		CASHandle *h = FromHScript( hInstance );
		if ( h && h->m_eKind == ASH_INSTANCE && h->m_pInstance && pszId )
		{
			h->m_pInstance->m_strUniqueId = pszId;
		}
	}

	virtual void RemoveInstance( HSCRIPT hInstance ) override
	{
		CASHandle *h = FromHScript( hInstance );
		if ( !h )
			return;
		if ( h->m_eKind == ASH_INSTANCE && h->m_pInstance )
		{
			h->m_pInstance->Invalidate();
		}
		h->Release();
	}

	virtual void *GetInstanceValue( HSCRIPT hInstance, ScriptClassDesc_t *pExpectedType = NULL ) override
	{
		CASHandle *h = FromHScript( hInstance );
		if ( !h || h->m_eKind != ASH_INSTANCE || !h->m_pInstance || !h->m_pInstance->m_bValid )
			return NULL;

		if ( pExpectedType && !IsClassDerivedFrom( h->m_pInstance->m_pDesc, pExpectedType ) )
			return NULL;

		void *pObj = h->m_pInstance->m_pObject;
		if ( h->m_pInstance->m_pDesc && h->m_pInstance->m_pDesc->pHelper )
			return h->m_pInstance->m_pDesc->pHelper->GetProxied( pObj );
		return pObj;
	}

	virtual bool GenerateUniqueKey( const char *pszRoot, char *pBuf, int nBufSize ) override
	{
		if ( !pBuf || nBufSize <= 0 )
			return false;
		V_snprintf( pBuf, nBufSize, "as_%u_%s", ++m_nUniqueCounter, pszRoot ? pszRoot : "key" );
		return true;
	}

	//-------------------------------------------------------------------------
	// Values, Tables, Arrays
	//-------------------------------------------------------------------------
	virtual bool ValueExists( HSCRIPT hScope, const char *pszKey ) override
	{
		if ( !pszKey || !pszKey[0] )
			return false;
		CASHandle *h = FromHScript( hScope );
		if ( h && h->m_eKind == ASH_DICTIONARY && h->m_pDict )
		{
			return h->m_pDict->Exists( std::string( pszKey ) );
		}
		if ( !h )
		{
			return m_RegisteredGlobals.count( pszKey ) > 0 || m_GlobalValues.count( pszKey ) > 0;
		}
		return false;
	}

	virtual bool SetValue( HSCRIPT hScope, const char *pszKey, const char *pszValue ) override
	{
		ScriptVariant_t v( pszValue ? pszValue : "" );
		return SetValue( hScope, pszKey, v );
	}

	virtual bool SetValue( HSCRIPT hScope, const char *pszKey, const ScriptVariant_t &value ) override
	{
		if ( !m_pEngine || !pszKey || !pszKey[0] )
			return false;

		CASHandle *h = FromHScript( hScope );
		if ( h && h->m_eKind == ASH_DICTIONARY && h->m_pDict )
		{
			return SetDictionaryValue( h->m_pDict, pszKey, value );
		}

		// Root-scope global binding (e.g. RegisterInstance(&g_ScriptEntities, "Entities"))
		if ( !h )
		{
			std::string name = SanitizeIdentifier( pszKey );
			if ( value.m_type == FIELD_HSCRIPT && value.m_hScript )
			{
				CASHandle *vh = FromHScript( value.m_hScript );
				if ( vh && vh->m_eKind == ASH_INSTANCE && vh->m_pInstance && vh->m_pInstance->m_pDesc )
				{
					std::string className = SanitizeIdentifier( vh->m_pInstance->m_pDesc->m_pszScriptName );
					auto it = m_GlobalInstances.find( name );
					if ( it != m_GlobalInstances.end() )
					{
						if ( *it->second )
							(*it->second)->Release();
						vh->m_pInstance->AddRef();
						*it->second = vh->m_pInstance;
						return true;
					}
					CASInstance **ppSlot = new CASInstance *( vh->m_pInstance );
					vh->m_pInstance->AddRef();
					std::string propDecl = className + "@ " + name;
					int r = m_pEngine->RegisterGlobalProperty( propDecl.c_str(), ppSlot );
					if ( r >= 0 )
					{
						m_GlobalInstances[name] = ppSlot;
						m_RegisteredGlobals.insert( name );
						return true;
					}
					vh->m_pInstance->Release();
					delete ppSlot;
					return false;
				}
				if ( vh )
				{
					auto it = m_GlobalHandles.find( name );
					if ( it != m_GlobalHandles.end() )
					{
						if ( *it->second )
							(*it->second)->Release();
						vh->AddRef();
						*it->second = vh;
						return true;
					}
					CASHandle **ppSlot = new CASHandle *( vh );
					vh->AddRef();
					std::string propDecl = "HScript@ " + name;
					int r = m_pEngine->RegisterGlobalProperty( propDecl.c_str(), ppSlot );
					if ( r >= 0 )
					{
						m_GlobalHandles[name] = ppSlot;
						m_RegisteredGlobals.insert( name );
						return true;
					}
					vh->Release();
					delete ppSlot;
					return false;
				}
			}

			// Scalar global variable
			m_GlobalValues[name] = VariantToOwnedString( value );
			return true;
		}
		return false;
	}

	virtual bool SetValue( HSCRIPT hScope, const ScriptVariant_t &key, const ScriptVariant_t &val ) override
	{
		std::string k = VariantToOwnedString( key );
		return SetValue( hScope, k.c_str(), val );
	}

	virtual void CreateTable( ScriptVariant_t &Table ) override
	{
		if ( !m_pEngine )
			return;
		CScriptDictionary *pDict = CScriptDictionary::Create( m_pEngine );
		CASHandle *h = new CASHandle( ASH_DICTIONARY );
		h->m_pDict = pDict;
		Table = ToHScriptPtr( h );
	}

	virtual int GetNumTableEntries( HSCRIPT hScope ) override
	{
		CASHandle *h = FromHScript( hScope );
		if ( h && h->m_eKind == ASH_DICTIONARY && h->m_pDict )
			return (int)h->m_pDict->GetSize();
		return 0;
	}

	virtual int GetKeyValue( HSCRIPT hScope, int nIterator, ScriptVariant_t *pKey, ScriptVariant_t *pValue ) override
	{
		CASHandle *h = FromHScript( hScope );
		if ( !h || h->m_eKind != ASH_DICTIONARY || !h->m_pDict )
			return -1;

		int targetIdx = ( nIterator < 0 ) ? 0 : nIterator;
		int idx = 0;
		for ( auto it = h->m_pDict->begin(); it != h->m_pDict->end(); ++it, ++idx )
		{
			if ( idx == targetIdx )
			{
				if ( pKey )
				{
					const std::string &k = it.GetKey();
					char *pszCopy = new char[k.size() + 1];
					memcpy( pszCopy, k.c_str(), k.size() + 1 );
					pKey->m_type = FIELD_CSTRING;
					pKey->m_pszString = pszCopy;
					pKey->m_flags = SV_FREE;
				}
				if ( pValue )
				{
					GetDictionaryValue( h->m_pDict, it.GetKey().c_str(), pValue );
				}
				return targetIdx + 1;
			}
		}
		return -1;
	}

	virtual bool GetValue( HSCRIPT hScope, const char *pszKey, ScriptVariant_t *pValue ) override
	{
		if ( !pszKey || !pszKey[0] || !pValue )
			return false;
		CASHandle *h = FromHScript( hScope );
		if ( h && h->m_eKind == ASH_DICTIONARY && h->m_pDict )
		{
			return GetDictionaryValue( h->m_pDict, pszKey, pValue );
		}
		if ( !h )
		{
			auto itI = m_GlobalInstances.find( pszKey );
			if ( itI != m_GlobalInstances.end() && *itI->second )
			{
				CASHandle *out = new CASHandle( ASH_INSTANCE );
				(*itI->second)->AddRef();
				out->m_pInstance = *itI->second;
				*pValue = ToHScriptPtr( out );
				return true;
			}
			auto itS = m_GlobalValues.find( pszKey );
			if ( itS != m_GlobalValues.end() )
			{
				char *pszCopy = new char[itS->second.size() + 1];
				memcpy( pszCopy, itS->second.c_str(), itS->second.size() + 1 );
				pValue->m_type = FIELD_CSTRING;
				pValue->m_pszString = pszCopy;
				pValue->m_flags = SV_FREE;
				return true;
			}
		}
		return false;
	}

	virtual bool GetValue( HSCRIPT hScope, ScriptVariant_t key, ScriptVariant_t *pValue ) override
	{
		std::string k = VariantToOwnedString( key );
		return GetValue( hScope, k.c_str(), pValue );
	}

	virtual void ReleaseValue( ScriptVariant_t &value ) override
	{
		if ( value.m_flags & SV_FREE )
		{
			if ( value.m_type == FIELD_CSTRING )
				delete[] value.m_pszString;
			else if ( value.m_type == FIELD_VECTOR )
				delete value.m_pVector;
			value.m_flags = 0;
		}
		if ( value.m_type == FIELD_HSCRIPT && value.m_hScript )
		{
			CASHandle *h = FromHScript( value.m_hScript );
			if ( h )
				h->Release();
		}
		value.m_type = FIELD_VOID;
		value.m_raw = 0;
	}

	virtual bool ClearValue( HSCRIPT hScope, const char *pszKey ) override
	{
		if ( !pszKey || !pszKey[0] )
			return false;
		CASHandle *h = FromHScript( hScope );
		if ( h && h->m_eKind == ASH_DICTIONARY && h->m_pDict )
		{
			return h->m_pDict->Delete( std::string( pszKey ) );
		}
		if ( !h )
		{
			m_GlobalValues.erase( pszKey );
			return true;
		}
		return false;
	}

	virtual bool ClearValue( HSCRIPT hScope, ScriptVariant_t pKey ) override
	{
		std::string k = VariantToOwnedString( pKey );
		return ClearValue( hScope, k.c_str() );
	}

	virtual void CreateArray( ScriptVariant_t &arr, int size = 0 ) override
	{
		if ( !m_pEngine )
			return;
		asITypeInfo *pType = m_pEngine->GetTypeInfoByDecl( "array<HScript@>" );
		if ( !pType )
			return;
		CScriptArray *pArr = CScriptArray::Create( pType, (asUINT)( size > 0 ? size : 0 ) );
		CASHandle *h = new CASHandle( ASH_ARRAY );
		h->m_pArray = pArr;
		arr = ToHScriptPtr( h );
	}

	virtual bool ArrayAppend( HSCRIPT hArray, const ScriptVariant_t &val ) override
	{
		CASHandle *h = FromHScript( hArray );
		if ( !h || h->m_eKind != ASH_ARRAY || !h->m_pArray )
			return false;
		if ( val.m_type == FIELD_HSCRIPT )
		{
			CASHandle *elem = FromHScript( val.m_hScript );
			h->m_pArray->InsertLast( &elem );
			return true;
		}
		return false;
	}

	virtual HSCRIPT CopyObject( HSCRIPT obj ) override
	{
		CASHandle *h = FromHScript( obj );
		if ( h )
			h->AddRef();
		return obj;
	}

	//-------------------------------------------------------------------------
	// Serialization, Diagnostics, Callbacks & Exceptions
	//-------------------------------------------------------------------------
	virtual void WriteState( CUtlBuffer *pBuffer ) override
	{
		(void)pBuffer;
	}

	virtual void ReadState( CUtlBuffer *pBuffer ) override
	{
		(void)pBuffer;
	}

	virtual void RemoveOrphanInstances() override
	{
		if ( m_pEngine )
			m_pEngine->GarbageCollect( asGC_FULL_CYCLE );
	}

	virtual void DumpState() override
	{
		if ( !m_pEngine )
		{
			Msg( "AngelScript VM: Not initialized.\n" );
			return;
		}
		Msg( "=== Sauce Engine AngelScript VM (%s) ===\n", asGetLibraryVersion() );
		Msg( "  Types            : %u\n", m_pEngine->GetObjectTypeCount() );
		Msg( "  Global Functions : %u\n", m_pEngine->GetGlobalFunctionCount() );
		Msg( "  Global Properties: %u\n", m_pEngine->GetGlobalPropertyCount() );
		Msg( "  Enums            : %u\n", m_pEngine->GetEnumCount() );
		Msg( "  Active Modules   : %u\n", (unsigned)m_ActiveModules.size() );
	}

	virtual void SetOutputCallback( ScriptOutputFunc_t pFunc ) override { m_pfnOutput = pFunc; }
	virtual void SetErrorCallback( ScriptErrorFunc_t pFunc ) override { m_pfnError = pFunc; }

	virtual bool RaiseException( const char *pszExceptionText ) override
	{
		asIScriptContext *pCtx = asGetActiveContext();
		if ( pCtx )
		{
			pCtx->SetException( pszExceptionText ? pszExceptionText : "Script exception" );
			return true;
		}
		ReportError( pszExceptionText ? pszExceptionText : "Script exception" );
		return false;
	}

	//-------------------------------------------------------------------------
	// VS Code AngelScript Language Server `.as.predefined` API Dumper
	//-------------------------------------------------------------------------
	bool DumpPredefinedAPI( const char *pszFilePath )
	{
		if ( !m_pEngine || !pszFilePath || !pszFilePath[0] )
			return false;

		std::ofstream out( pszFilePath, std::ios::out | std::ios::trunc );
		if ( !out.is_open() )
		{
			Warning( "VScript(AngelScript): Failed to open '%s' for writing as.predefined.\n", pszFilePath );
			return false;
		}

		out << "// Auto-generated by Sauce Engine AngelScript VM (" << asGetLibraryVersion() << ")\n";
		out << "// Compatible with VS Code AngelScript Language Server (as.predefined)\n\n";

		// 1. Enums
		asUINT nEnums = m_pEngine->GetEnumCount();
		for ( asUINT i = 0; i < nEnums; ++i )
		{
			asITypeInfo *pEnum = m_pEngine->GetEnumByIndex( i );
			if ( !pEnum )
				continue;
			const char *ns = pEnum->GetNamespace();
			bool hasNs = ( ns && ns[0] != '\0' );
			if ( hasNs )
				out << "namespace " << ns << " {\n";
			out << "enum " << pEnum->GetName() << " {\n";
			asUINT nVals = pEnum->GetEnumValueCount();
			for ( asUINT v = 0; v < nVals; ++v )
			{
				asINT64 val = 0;
				const char *vName = pEnum->GetEnumValueByIndex( v, &val );
				out << "    " << vName << " = " << (long long)val << ( ( v + 1 < nVals ) ? ",\n" : "\n" );
			}
			out << "}\n";
			if ( hasNs )
				out << "}\n";
			out << "\n";
		}

		// 2. Funcdefs
		asUINT nFuncdefs = m_pEngine->GetFuncdefCount();
		for ( asUINT i = 0; i < nFuncdefs; ++i )
		{
			asITypeInfo *pFd = m_pEngine->GetFuncdefByIndex( i );
			if ( !pFd || !pFd->GetFuncdefSignature() )
				continue;
			out << "funcdef " << pFd->GetFuncdefSignature()->GetDeclaration( false, false, true ) << ";\n";
		}
		if ( nFuncdefs > 0 )
			out << "\n";

		// 3. Object Types (Classes / Value Types)
		asUINT nTypes = m_pEngine->GetObjectTypeCount();
		for ( asUINT i = 0; i < nTypes; ++i )
		{
			asITypeInfo *pType = m_pEngine->GetObjectTypeByIndex( i );
			if ( !pType )
				continue;
			const char *ns = pType->GetNamespace();
			bool hasNs = ( ns && ns[0] != '\0' );
			if ( hasNs )
				out << "namespace " << ns << " {\n";

			out << "class " << pType->GetName();
			asUINT nSub = pType->GetSubTypeCount();
			if ( nSub > 0 )
			{
				out << "<";
				for ( asUINT s = 0; s < nSub; ++s )
				{
					if ( s > 0 )
						out << ", ";
					asITypeInfo *pSub = pType->GetSubType( s );
					out << ( pSub ? pSub->GetName() : "T" );
				}
				out << ">";
			}
			out << " {\n";

			// Properties
			asUINT nProps = pType->GetPropertyCount();
			for ( asUINT p = 0; p < nProps; ++p )
			{
				const char *decl = pType->GetPropertyDeclaration( p, false );
				if ( decl )
					out << "    " << decl << ";\n";
			}

			// Constructors / Factories
			asUINT nBeh = pType->GetBehaviourCount();
			for ( asUINT b = 0; b < nBeh; ++b )
			{
				asEBehaviours behType = asBEHAVE_CONSTRUCT;
				asIScriptFunction *pFn = pType->GetBehaviourByIndex( b, &behType );
				if ( !pFn )
					continue;
				if ( behType == asBEHAVE_CONSTRUCT )
				{
					std::string d = pFn->GetDeclaration( false, false, true );
					// Normalize constructor signature: "void $beh0(...)" -> "ClassName(...)"
					size_t lp = d.find( '(' );
					if ( lp != std::string::npos )
						out << "    " << pType->GetName() << d.substr( lp ) << ";\n";
				}
			}

			// Methods
			asUINT nMethods = pType->GetMethodCount();
			for ( asUINT m = 0; m < nMethods; ++m )
			{
				asIScriptFunction *pFn = pType->GetMethodByIndex( m, false );
				if ( !pFn )
					continue;
				out << "    " << pFn->GetDeclaration( false, false, true ) << ";\n";
			}

			out << "}\n";
			if ( hasNs )
				out << "}\n";
			out << "\n";
		}

		// 4. Global Properties & Constants
		asUINT nGlobals = m_pEngine->GetGlobalPropertyCount();
		for ( asUINT i = 0; i < nGlobals; ++i )
		{
			const char *name = NULL;
			const char *ns = NULL;
			int typeId = 0;
			bool isConst = false;
			if ( m_pEngine->GetGlobalPropertyByIndex( i, &name, &ns, &typeId, &isConst ) >= 0 && name )
			{
				const char *typeDecl = m_pEngine->GetTypeDeclaration( typeId, true );
				bool hasNs = ( ns && ns[0] != '\0' );
				if ( hasNs )
					out << "namespace " << ns << " { ";
				out << ( isConst ? "const " : "" ) << ( typeDecl ? typeDecl : "int" ) << " " << name << ";";
				if ( hasNs )
					out << " }";
				out << "\n";
			}
		}
		if ( nGlobals > 0 )
			out << "\n";

		// 5. Global Functions
		asUINT nFuncs = m_pEngine->GetGlobalFunctionCount();
		for ( asUINT i = 0; i < nFuncs; ++i )
		{
			asIScriptFunction *pFn = m_pEngine->GetGlobalFunctionByIndex( i );
			if ( !pFn )
				continue;
			const char *ns = pFn->GetNamespace();
			bool hasNs = ( ns && ns[0] != '\0' );
			if ( hasNs )
				out << "namespace " << ns << " { ";
			out << pFn->GetDeclaration( false, false, true ) << ";";
			if ( hasNs )
				out << " }";
			out << "\n";
		}

		out.close();
		Msg( "VScript(AngelScript): Wrote API definitions to '%s' (%u types, %u funcs, %u globals, %u enums).\n",
			pszFilePath, nTypes, nFuncs, nGlobals, nEnums );
		return true;
	}

private:
	//-------------------------------------------------------------------------
	// Internal helpers
	//-------------------------------------------------------------------------
	void ExceptionCallback( asIScriptContext *pCtx )
	{
		if ( pCtx )
			ReportError( GetExceptionInfo( pCtx, true ).c_str() );
	}

	void MessageCallback( const asSMessageInfo *msg )
	{
		if ( !msg )
			return;
		const char *typeStr = "INFO";
		if ( msg->type == asMSGTYPE_WARNING )
			typeStr = "WARN";
		else if ( msg->type == asMSGTYPE_ERROR )
			typeStr = "ERROR";

		char buf[1024];
		V_snprintf( buf, sizeof( buf ), "[AngelScript %s] %s (%d, %d): %s\n",
			typeStr, msg->section ? msg->section : "<script>", msg->row, msg->col, msg->message ? msg->message : "" );

		if ( msg->type == asMSGTYPE_ERROR )
		{
			if ( m_bSuppressCompileErrors )
				return;
			ReportError( buf );
		}
		else if ( msg->type == asMSGTYPE_WARNING )
		{
			Warning( "%s", buf );
		}
		else
		{
			ReportOutput( buf );
		}
	}

	void ReportOutput( const char *pszText )
	{
		if ( m_pfnOutput )
			m_pfnOutput( pszText );
		else
			Msg( "%s", pszText );
	}

	void ReportError( const char *pszText )
	{
		if ( m_pfnError )
			m_pfnError( SCRIPT_LEVEL_ERROR, pszText );
		else
			Warning( "%s", pszText );
	}

	static std::string SanitizeIdentifier( const char *pszIn )
	{
		if ( !pszIn || !pszIn[0] )
			return "Unnamed";
		std::string s( pszIn );
		for ( size_t i = 0; i < s.size(); ++i )
		{
			char c = s[i];
			if ( !( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '_' ) )
				s[i] = '_';
		}
		// Avoid AngelScript reserved keywords as identifier names
		static const char *s_Reserved[] = {
			"in", "out", "inout", "is", "not", "and", "or", "xor", "funcdef",
			"interface", "mixin", "override", "final", "shared", "external", "abstract",
			"from", "get", "set", "cast", "null", "true", "false", "this", "super",
			"auto", "import", "typedef", "namespace", "class", "enum", "void",
			"bool", "int", "uint", "float", "double", "const"
		};
		for ( size_t k = 0; k < sizeof( s_Reserved ) / sizeof( s_Reserved[0] ); ++k )
		{
			if ( s == s_Reserved[k] )
			{
				s += "_";
				break;
			}
		}
		return s;
	}

	static std::string FieldTypeToASDecl( ScriptDataType_t eType, bool bIsParam )
	{
		switch ( eType )
		{
		case FIELD_VOID:       return "void";
		case FIELD_INTEGER:    return "int";
		case FIELD_FLOAT:      return "float";
		case FIELD_BOOLEAN:    return "bool";
		case FIELD_CHARACTER:  return "int8";
		case FIELD_CSTRING:    return bIsParam ? "const string &in" : "string";
		case FIELD_VECTOR:     return bIsParam ? "const Vector &in" : "Vector";
		case FIELD_HSCRIPT:
		case FIELD_HSCRIPT_RC: return "HScript@";
		case FIELD_VARIANT:    return bIsParam ? "const ?&in" : "string";
		default:               return "int";
		}
	}

	static std::string BuildFunctionDecl( const ScriptFuncDescriptor_t &desc, bool bIsMethod )
	{
		(void)bIsMethod;
		std::string ret = FieldTypeToASDecl( desc.m_ReturnType, false );
		std::string name = SanitizeIdentifier( desc.m_pszScriptName );
		std::string decl = ret + " " + name + "(";
		for ( int i = 0; i < desc.m_Parameters.Count(); ++i )
		{
			if ( i > 0 )
				decl += ", ";
			decl += FieldTypeToASDecl( desc.m_Parameters[i], true );
		}
		decl += ")";
		return decl;
	}

	static std::string VariantToOwnedString( const ScriptVariant_t &v )
	{
		char buf[128];
		switch ( v.m_type )
		{
		case FIELD_CSTRING:   return v.m_pszString ? v.m_pszString : "";
		case FIELD_INTEGER:   V_snprintf( buf, sizeof( buf ), "%d", v.m_int ); return buf;
		case FIELD_FLOAT:     V_snprintf( buf, sizeof( buf ), "%g", v.m_float ); return buf;
		case FIELD_BOOLEAN:   return v.m_bool ? "true" : "false";
		case FIELD_CHARACTER: buf[0] = v.m_char; buf[1] = '\0'; return buf;
		case FIELD_VECTOR:
			if ( v.m_pVector )
			{
				V_snprintf( buf, sizeof( buf ), "%g %g %g", v.m_pVector->x, v.m_pVector->y, v.m_pVector->z );
				return buf;
			}
			return "0 0 0";
		default: return "";
		}
	}

	bool SetDictionaryValue( CScriptDictionary *pDict, const char *pszKey, const ScriptVariant_t &val )
	{
		std::string key( pszKey );
		switch ( val.m_type )
		{
		case FIELD_INTEGER:
			pDict->Set( key, (asINT64)val.m_int );
			return true;
		case FIELD_FLOAT:
			pDict->Set( key, (double)val.m_float );
			return true;
		case FIELD_BOOLEAN:
			pDict->Set( key, (asINT64)( val.m_bool ? 1 : 0 ) );
			return true;
		case FIELD_CSTRING:
		{
			std::string s( val.m_pszString ? val.m_pszString : "" );
			pDict->Set( key, &s, m_nStringTypeId );
			return true;
		}
		case FIELD_VECTOR:
		{
			Vector v = val.m_pVector ? *val.m_pVector : Vector( 0, 0, 0 );
			pDict->Set( key, &v, m_nVectorTypeId );
			return true;
		}
		case FIELD_HSCRIPT:
		{
			CASHandle *vh = FromHScript( val.m_hScript );
			pDict->Set( key, &vh, m_nHScriptTypeId | asTYPEID_OBJHANDLE );
			return true;
		}
		default:
			return false;
		}
	}

	bool GetDictionaryValue( CScriptDictionary *pDict, const char *pszKey, ScriptVariant_t *pOut )
	{
		std::string key( pszKey );
		if ( !pDict->Exists( key ) )
			return false;

		int typeId = pDict->GetTypeId( key );
		if ( typeId == asTYPEID_INT8 || typeId == asTYPEID_INT16 || typeId == asTYPEID_INT32 || typeId == asTYPEID_INT64 ||
			 typeId == asTYPEID_UINT8 || typeId == asTYPEID_UINT16 || typeId == asTYPEID_UINT32 || typeId == asTYPEID_UINT64 )
		{
			asINT64 iv = 0;
			pDict->Get( key, iv );
			*pOut = (int)iv;
			return true;
		}
		if ( typeId == asTYPEID_BOOL )
		{
			asINT64 iv = 0;
			pDict->Get( key, iv );
			*pOut = ( iv != 0 );
			return true;
		}
		if ( typeId == asTYPEID_FLOAT || typeId == asTYPEID_DOUBLE )
		{
			double dv = 0.0;
			pDict->Get( key, dv );
			*pOut = (float)dv;
			return true;
		}
		if ( typeId == m_nStringTypeId )
		{
			std::string sv;
			if ( pDict->Get( key, &sv, m_nStringTypeId ) )
			{
				char *pszCopy = new char[sv.size() + 1];
				memcpy( pszCopy, sv.c_str(), sv.size() + 1 );
				pOut->m_type = FIELD_CSTRING;
				pOut->m_pszString = pszCopy;
				pOut->m_flags = SV_FREE;
				return true;
			}
		}
		if ( typeId == m_nVectorTypeId )
		{
			Vector *pv = new Vector( 0, 0, 0 );
			if ( pDict->Get( key, pv, m_nVectorTypeId ) )
			{
				pOut->m_type = FIELD_VECTOR;
				pOut->m_pVector = pv;
				pOut->m_flags = SV_FREE;
				return true;
			}
			delete pv;
		}
		if ( ( typeId & ~asTYPEID_OBJHANDLE ) == m_nHScriptTypeId )
		{
			CASHandle *vh = NULL;
			if ( pDict->Get( key, &vh, m_nHScriptTypeId | asTYPEID_OBJHANDLE ) )
			{
				*pOut = ToHScriptPtr( vh );
				return true;
			}
		}
		return false;
	}

	HSCRIPT CompileScriptInternal( const char *pszScript, const char *pszId, bool bSilentErrors )
	{
		if ( !m_pEngine || !pszScript || !pszScript[0] )
			return NULL;

		char szModName[128];
		V_snprintf( szModName, sizeof( szModName ), "as_mod_%u", ++m_nModuleCounter );

		asIScriptModule *pMod = m_pEngine->GetModule( szModName, asGM_ALWAYS_CREATE );
		if ( !pMod )
			return NULL;

		const char *pszSection = ( pszId && pszId[0] ) ? pszId : szModName;
		if ( pMod->AddScriptSection( pszSection, pszScript, strlen( pszScript ) ) < 0 )
		{
			m_pEngine->DiscardModule( szModName );
			return NULL;
		}

		bool bPrevSilent = m_bSuppressCompileErrors;
		m_bSuppressCompileErrors = bSilentErrors;
		int r = pMod->Build();
		m_bSuppressCompileErrors = bPrevSilent;

		if ( r < 0 )
		{
			m_pEngine->DiscardModule( szModName );
			return NULL;
		}

		m_ActiveModules.push_back( pMod );
		CASHandle *h = new CASHandle( ASH_MODULE );
		h->m_pModule = pMod;
		h->m_strName = szModName;
		return ToHScriptPtr( h );
	}

	ScriptStatus_t ExecuteASFunction( asIScriptFunction *pFunc, ScriptVariant_t *pArgs, int nArgs, ScriptVariant_t *pReturn )
	{
		if ( !m_pEngine || !pFunc )
			return SCRIPT_ERROR;

		// Use a fresh or reusable context (re-entrant safe when scripts invoke scripts)
		asIScriptContext *pCtx = m_pEngine->RequestContext();
		if ( !pCtx )
			return SCRIPT_ERROR;

		int r = pCtx->Prepare( pFunc );
		if ( r < 0 )
		{
			m_pEngine->ReturnContext( pCtx );
			return SCRIPT_ERROR;
		}

		std::vector<std::string> tempStrings;
		std::vector<Vector> tempVectors;
		tempStrings.reserve( nArgs > 0 ? nArgs : 1 );
		tempVectors.reserve( nArgs > 0 ? nArgs : 1 );

		asUINT paramCount = pFunc->GetParamCount();
		int passCount = ( nArgs < (int)paramCount ) ? nArgs : (int)paramCount;
		for ( int i = 0; i < passCount; ++i )
		{
			const ScriptVariant_t &a = pArgs[i];
			int paramTypeId = 0;
			pFunc->GetParam( (asUINT)i, &paramTypeId );

			switch ( a.m_type )
			{
			case FIELD_INTEGER:
				if ( paramTypeId == asTYPEID_FLOAT )
					pCtx->SetArgFloat( i, (float)a.m_int );
				else
					pCtx->SetArgDWord( i, (asDWORD)a.m_int );
				break;
			case FIELD_FLOAT:
				pCtx->SetArgFloat( i, a.m_float );
				break;
			case FIELD_BOOLEAN:
				pCtx->SetArgByte( i, a.m_bool ? 1 : 0 );
				break;
			case FIELD_CHARACTER:
				pCtx->SetArgByte( i, (asBYTE)a.m_char );
				break;
			case FIELD_CSTRING:
				tempStrings.push_back( a.m_pszString ? a.m_pszString : "" );
				pCtx->SetArgObject( i, &tempStrings.back() );
				break;
			case FIELD_VECTOR:
				tempVectors.push_back( a.m_pVector ? *a.m_pVector : Vector( 0, 0, 0 ) );
				pCtx->SetArgObject( i, &tempVectors.back() );
				break;
			case FIELD_HSCRIPT:
			{
				CASHandle *vh = FromHScript( a.m_hScript );
				if ( ( paramTypeId & ~asTYPEID_OBJHANDLE ) == m_nHScriptTypeId )
					pCtx->SetArgObject( i, vh );
				else if ( vh && vh->m_eKind == ASH_INSTANCE )
					pCtx->SetArgObject( i, vh->m_pInstance );
				else if ( vh && vh->m_eKind == ASH_DICTIONARY )
					pCtx->SetArgObject( i, vh->m_pDict );
				else
					pCtx->SetArgObject( i, NULL );
				break;
			}
			default:
				pCtx->SetArgDWord( i, 0 );
				break;
			}
		}

		r = pCtx->Execute();
		ScriptStatus_t status = SCRIPT_DONE;
		if ( r == asEXECUTION_FINISHED )
		{
			if ( pReturn )
			{
				int retTypeId = pFunc->GetReturnTypeId();
				if ( retTypeId == asTYPEID_VOID )
				{
					pReturn->m_type = FIELD_VOID;
				}
				else if ( retTypeId == asTYPEID_BOOL )
				{
					*pReturn = ( pCtx->GetReturnByte() != 0 );
				}
				else if ( retTypeId == asTYPEID_INT8 || retTypeId == asTYPEID_INT16 || retTypeId == asTYPEID_INT32 || retTypeId == asTYPEID_UINT32 )
				{
					*pReturn = (int)pCtx->GetReturnDWord();
				}
				else if ( retTypeId == asTYPEID_FLOAT )
				{
					*pReturn = pCtx->GetReturnFloat();
				}
				else if ( retTypeId == asTYPEID_DOUBLE )
				{
					*pReturn = (float)pCtx->GetReturnDouble();
				}
				else if ( retTypeId == m_nStringTypeId )
				{
					const std::string *ps = reinterpret_cast<const std::string *>( pCtx->GetReturnObject() );
					if ( ps )
					{
						char *pszCopy = new char[ps->size() + 1];
						memcpy( pszCopy, ps->c_str(), ps->size() + 1 );
						pReturn->m_type = FIELD_CSTRING;
						pReturn->m_pszString = pszCopy;
						pReturn->m_flags = SV_FREE;
					}
				}
				else if ( retTypeId == m_nVectorTypeId )
				{
					const Vector *pv = reinterpret_cast<const Vector *>( pCtx->GetReturnObject() );
					if ( pv )
					{
						pReturn->m_type = FIELD_VECTOR;
						pReturn->m_pVector = new Vector( *pv );
						pReturn->m_flags = SV_FREE;
					}
				}
				else if ( ( retTypeId & ~asTYPEID_OBJHANDLE ) == m_nHScriptTypeId )
				{
					CASHandle *rh = reinterpret_cast<CASHandle *>( pCtx->GetReturnObject() );
					if ( rh )
						rh->AddRef();
					*pReturn = ToHScriptPtr( rh );
				}
			}
		}
		else if ( r == asEXECUTION_SUSPENDED )
		{
			status = SCRIPT_RUNNING;
		}
		else if ( r == asEXECUTION_EXCEPTION )
		{
			ReportError( GetExceptionInfo( pCtx, true ).c_str() );
			status = SCRIPT_ERROR;
		}
		else
		{
			status = SCRIPT_ERROR;
		}

		m_pEngine->ReturnContext( pCtx );
		return status;
	}

	//-------------------------------------------------------------------------
	// Generic trampoline connecting AngelScript -> Source ScriptFunctionBinding_t
	//-------------------------------------------------------------------------
	static void GenericBindingTrampoline( asIScriptGeneric *gen )
	{
		CASFuncThunkData *pThunk = reinterpret_cast<CASFuncThunkData *>( gen->GetAuxiliary() );
		if ( !pThunk || !pThunk->m_pBinding || !pThunk->m_pBinding->m_pfnBinding )
			return;

		CAngelScriptVM *pVM = pThunk->m_pVM;
		ScriptFunctionBinding_t *pBind = pThunk->m_pBinding;
		const ScriptFuncDescriptor_t &desc = pBind->m_desc;

		void *pContext = NULL;
		if ( pThunk->m_pClassDesc )
		{
			CASInstance *pInst = reinterpret_cast<CASInstance *>( gen->GetObject() );
			if ( !pInst || !pInst->m_bValid || !pInst->m_pObject )
			{
				asIScriptContext *pCtx = asGetActiveContext();
				if ( pCtx )
					pCtx->SetException( "Attempted to call method on an invalid/destroyed native object" );
				return;
			}
			pContext = pInst->m_pObject;
		}

		int nParams = desc.m_Parameters.Count();
		int nArgCount = gen->GetArgCount();
		if ( nArgCount < nParams )
			nParams = nArgCount;

		ScriptVariant_t args[16];
		Vector vecArgs[16];
		std::string strArgs[16];
		CASHandle *tempHandles[16] = { NULL };
		int nTempHandles = 0;

		if ( nParams > 16 )
			nParams = 16;

		for ( int i = 0; i < nParams; ++i )
		{
			ScriptDataType_t expected = desc.m_Parameters[i];
			switch ( expected )
			{
			case FIELD_INTEGER:
				args[i] = (int)gen->GetArgDWord( i );
				break;
			case FIELD_FLOAT:
				args[i] = gen->GetArgFloat( i );
				break;
			case FIELD_BOOLEAN:
				args[i] = ( gen->GetArgByte( i ) != 0 );
				break;
			case FIELD_CHARACTER:
				args[i] = (char)gen->GetArgByte( i );
				break;
			case FIELD_CSTRING:
			{
				const std::string *ps = reinterpret_cast<const std::string *>( gen->GetArgObject( i ) );
				strArgs[i] = ps ? *ps : "";
				args[i] = strArgs[i].c_str();
				break;
			}
			case FIELD_VECTOR:
			{
				const Vector *pv = reinterpret_cast<const Vector *>( gen->GetArgObject( i ) );
				vecArgs[i] = pv ? *pv : Vector( 0.0f, 0.0f, 0.0f );
				args[i] = &vecArgs[i];
				break;
			}
			case FIELD_HSCRIPT:
			case FIELD_HSCRIPT_RC:
			{
				CASHandle *h = reinterpret_cast<CASHandle *>( gen->GetArgObject( i ) );
				args[i] = ToHScriptPtr( h );
				break;
			}
			case FIELD_VARIANT:
			{
				int tid = gen->GetArgTypeId( i );
				void *ref = gen->GetArgAddress( i );
				if ( !ref )
				{
					args[i].m_type = FIELD_VOID;
				}
				else if ( tid == asTYPEID_BOOL )
				{
					args[i] = ( *reinterpret_cast<bool *>( ref ) );
				}
				else if ( tid == asTYPEID_INT8 || tid == asTYPEID_INT16 || tid == asTYPEID_INT32 || tid == asTYPEID_UINT32 )
				{
					args[i] = *reinterpret_cast<int *>( ref );
				}
				else if ( tid == asTYPEID_FLOAT )
				{
					args[i] = *reinterpret_cast<float *>( ref );
				}
				else if ( tid == asTYPEID_DOUBLE )
				{
					args[i] = (float)( *reinterpret_cast<double *>( ref ) );
				}
				else if ( tid == pVM->m_nStringTypeId )
				{
					const std::string *ps = reinterpret_cast<const std::string *>( ref );
					strArgs[i] = *ps;
					args[i] = strArgs[i].c_str();
				}
				else if ( tid == pVM->m_nVectorTypeId )
				{
					vecArgs[i] = *reinterpret_cast<const Vector *>( ref );
					args[i] = &vecArgs[i];
				}
				else if ( ( tid & ~asTYPEID_OBJHANDLE ) == pVM->m_nHScriptTypeId )
				{
					CASHandle *h = *reinterpret_cast<CASHandle **>( ref );
					args[i] = ToHScriptPtr( h );
				}
				else if ( ( tid & ~asTYPEID_OBJHANDLE ) == pVM->m_nDictTypeId )
				{
					CScriptDictionary *d = *reinterpret_cast<CScriptDictionary **>( ref );
					if ( d )
					{
						CASHandle *th = new CASHandle( ASH_DICTIONARY );
						d->AddRef();
						th->m_pDict = d;
						tempHandles[nTempHandles++] = th;
						args[i] = ToHScriptPtr( th );
					}
				}
				else if ( tid & asTYPEID_OBJHANDLE )
				{
					CASInstance *inst = *reinterpret_cast<CASInstance **>( ref );
					if ( inst )
					{
						CASHandle *th = new CASHandle( ASH_INSTANCE );
						inst->AddRef();
						th->m_pInstance = inst;
						tempHandles[nTempHandles++] = th;
						args[i] = ToHScriptPtr( th );
					}
				}
				else
				{
					args[i].m_type = FIELD_VOID;
				}
				break;
			}
			default:
				args[i].m_type = FIELD_VOID;
				break;
			}
		}

		ScriptVariant_t retVal;
		ScriptVariantTemporaryStorage_t tempStorage;
		memset( &tempStorage, 0, sizeof( tempStorage ) );

		bool bHasReturn = ( desc.m_ReturnType != FIELD_VOID );
		pBind->m_pfnBinding(
			pBind->m_pFunction,
			pContext,
			args,
			nParams,
			bHasReturn ? &retVal : NULL,
			tempStorage );

		for ( int i = 0; i < nTempHandles; ++i )
		{
			if ( tempHandles[i] )
				tempHandles[i]->Release();
		}

		if ( !bHasReturn )
			return;

		switch ( desc.m_ReturnType )
		{
		case FIELD_INTEGER:
			gen->SetReturnDWord( (asDWORD)retVal.m_int );
			break;
		case FIELD_FLOAT:
			gen->SetReturnFloat( retVal.m_float );
			break;
		case FIELD_BOOLEAN:
			gen->SetReturnByte( retVal.m_bool ? 1 : 0 );
			break;
		case FIELD_CHARACTER:
			gen->SetReturnByte( (asBYTE)retVal.m_char );
			break;
		case FIELD_CSTRING:
		{
			std::string s( ( retVal.m_type == FIELD_CSTRING && retVal.m_pszString ) ? retVal.m_pszString : "" );
			gen->SetReturnObject( &s );
			break;
		}
		case FIELD_VECTOR:
		{
			Vector v = ( retVal.m_type == FIELD_VECTOR && retVal.m_pVector ) ? *retVal.m_pVector : Vector( 0.0f, 0.0f, 0.0f );
			gen->SetReturnObject( &v );
			break;
		}
		case FIELD_HSCRIPT:
		case FIELD_HSCRIPT_RC:
		{
			CASHandle *h = ( retVal.m_type == FIELD_HSCRIPT ) ? FromHScript( retVal.m_hScript ) : NULL;
			if ( h && desc.m_ReturnType == FIELD_HSCRIPT )
			{
				// Non-refcounted handle returned by C++ (caller still owns ref): AddRef for AngelScript
				h->AddRef();
			}
			gen->SetReturnAddress( h );
			break;
		}
		case FIELD_VARIANT:
		{
			std::string s = VariantToOwnedString( retVal );
			gen->SetReturnObject( &s );
			break;
		}
		default:
			break;
		}

		if ( retVal.m_flags & SV_FREE )
		{
			if ( retVal.m_type == FIELD_CSTRING )
				delete[] retVal.m_pszString;
			else if ( retVal.m_type == FIELD_VECTOR )
				delete retVal.m_pVector;
			retVal.m_flags = 0;
		}
	}

	//-------------------------------------------------------------------------
	// Built-in types & helper functions
	//-------------------------------------------------------------------------
	void RegisterVectorType()
	{
		m_pEngine->RegisterObjectType( "Vector", sizeof( Vector ), asOBJ_VALUE | asOBJ_POD | asGetTypeTraits<Vector>() );
		m_nVectorTypeId = m_pEngine->GetTypeIdByDecl( "Vector" );

		m_pEngine->RegisterObjectProperty( "Vector", "float x", asOFFSET( Vector, x ) );
		m_pEngine->RegisterObjectProperty( "Vector", "float y", asOFFSET( Vector, y ) );
		m_pEngine->RegisterObjectProperty( "Vector", "float z", asOFFSET( Vector, z ) );

		m_pEngine->RegisterObjectBehaviour( "Vector", asBEHAVE_CONSTRUCT, "void f()", asFUNCTION( AS_Vector_ConstructDefault ), asCALL_GENERIC );
		m_pEngine->RegisterObjectBehaviour( "Vector", asBEHAVE_CONSTRUCT, "void f(float x, float y, float z)", asFUNCTION( AS_Vector_ConstructXYZ ), asCALL_GENERIC );
		m_pEngine->RegisterObjectBehaviour( "Vector", asBEHAVE_CONSTRUCT, "void f(const Vector &in)", asFUNCTION( AS_Vector_ConstructCopy ), asCALL_GENERIC );

		m_pEngine->RegisterObjectMethod( "Vector", "Vector opAdd(const Vector &in) const", asFUNCTION( AS_Vector_OpAdd ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector opSub(const Vector &in) const", asFUNCTION( AS_Vector_OpSub ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector opMul(float) const", asFUNCTION( AS_Vector_OpMulScalar ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector opMul_r(float) const", asFUNCTION( AS_Vector_OpMulScalar ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector opDiv(float) const", asFUNCTION( AS_Vector_OpDivScalar ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector opNeg() const", asFUNCTION( AS_Vector_OpNeg ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "bool opEquals(const Vector &in) const", asFUNCTION( AS_Vector_OpEquals ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector &opAddAssign(const Vector &in)", asFUNCTION( AS_Vector_OpAddAssign ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector &opSubAssign(const Vector &in)", asFUNCTION( AS_Vector_OpSubAssign ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector &opMulAssign(float)", asFUNCTION( AS_Vector_OpMulAssign ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector &opDivAssign(float)", asFUNCTION( AS_Vector_OpDivAssign ), asCALL_GENERIC );

		m_pEngine->RegisterObjectMethod( "Vector", "float Length() const", asFUNCTION( AS_Vector_Length ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float LengthSqr() const", asFUNCTION( AS_Vector_LengthSqr ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float Length2D() const", asFUNCTION( AS_Vector_Length2D ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float Length2DSqr() const", asFUNCTION( AS_Vector_Length2DSqr ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float Normalize()", asFUNCTION( AS_Vector_Normalize ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector Normalized() const", asFUNCTION( AS_Vector_Normalized ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float Dot(const Vector &in) const", asFUNCTION( AS_Vector_Dot ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "Vector Cross(const Vector &in) const", asFUNCTION( AS_Vector_Cross ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float DistTo(const Vector &in) const", asFUNCTION( AS_Vector_DistTo ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "float DistToSqr(const Vector &in) const", asFUNCTION( AS_Vector_DistToSqr ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "string ToKVString() const", asFUNCTION( AS_Vector_ToKVString ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "Vector", "string ToString() const", asFUNCTION( AS_Vector_ToString ), asCALL_GENERIC );
	}

	void RegisterHScriptType()
	{
		m_pEngine->RegisterObjectType( "HScript", 0, asOBJ_REF );
		m_nHScriptTypeId = m_pEngine->GetTypeIdByDecl( "HScript" );
		m_pEngine->RegisterObjectBehaviour( "HScript", asBEHAVE_ADDREF, "void f()", asFUNCTION( AS_HScript_AddRef ), asCALL_GENERIC );
		m_pEngine->RegisterObjectBehaviour( "HScript", asBEHAVE_RELEASE, "void f()", asFUNCTION( AS_HScript_Release ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "HScript", "bool IsValid() const", asFUNCTION( AS_HScript_IsValid ), asCALL_GENERIC );
		m_pEngine->RegisterObjectMethod( "HScript", "dictionary@ AsDictionary() const", asFUNCTION( AS_HScript_AsDictionary ), asCALL_GENERIC );
		m_pEngine->RegisterGlobalFunction( "HScript@ DictToHScript(dictionary@)", asFUNCTION( AS_Dictionary_ToHScript ), asCALL_GENERIC );
	}

	static void AS_Print( asIScriptGeneric *gen )
	{
		CAngelScriptVM *pVM = reinterpret_cast<CAngelScriptVM *>( gen->GetAuxiliary() );
		const std::string *s = reinterpret_cast<const std::string *>( gen->GetArgObject( 0 ) );
		if ( pVM && s )
			pVM->ReportOutput( s->c_str() );
	}

	static void AS_PrintL( asIScriptGeneric *gen )
	{
		CAngelScriptVM *pVM = reinterpret_cast<CAngelScriptVM *>( gen->GetAuxiliary() );
		const std::string *s = reinterpret_cast<const std::string *>( gen->GetArgObject( 0 ) );
		if ( pVM && s )
		{
			std::string line = *s + "\n";
			pVM->ReportOutput( line.c_str() );
		}
	}

	static void AS_Warning( asIScriptGeneric *gen )
	{
		const std::string *s = reinterpret_cast<const std::string *>( gen->GetArgObject( 0 ) );
		if ( s )
			Warning( "%s", s->c_str() );
	}

	static void AS_DumpPredefinedAPI( asIScriptGeneric *gen )
	{
		CAngelScriptVM *pVM = reinterpret_cast<CAngelScriptVM *>( gen->GetAuxiliary() );
		const std::string *s = reinterpret_cast<const std::string *>( gen->GetArgObject( 0 ) );
		bool ok = ( pVM && s ) ? pVM->DumpPredefinedAPI( s->c_str() ) : false;
		gen->SetReturnByte( ok ? 1 : 0 );
	}

	static void AS_GetVersion( asIScriptGeneric *gen )
	{
		std::string ver( asGetLibraryVersion() );
		gen->SetReturnObject( &ver );
	}

	void RegisterBuiltInHelpers()
	{
		m_pEngine->RegisterGlobalFunction( "void print(const string &in)", asFUNCTION( AS_Print ), asCALL_GENERIC, this );
		m_pEngine->RegisterGlobalFunction( "void printl(const string &in)", asFUNCTION( AS_PrintL ), asCALL_GENERIC, this );
		m_pEngine->RegisterGlobalFunction( "void Warning(const string &in)", asFUNCTION( AS_Warning ), asCALL_GENERIC, this );
		m_pEngine->RegisterGlobalFunction( "bool DumpPredefinedAPI(const string &in)", asFUNCTION( AS_DumpPredefinedAPI ), asCALL_GENERIC, this );
		m_pEngine->RegisterGlobalFunction( "string AngelScriptVersion()", asFUNCTION( AS_GetVersion ), asCALL_GENERIC, this );
	}

	//-------------------------------------------------------------------------
	// Data
	//-------------------------------------------------------------------------
	asIScriptEngine *m_pEngine;
	asIScriptContext *m_pContext;
	CContextMgr m_ContextMgr;
	ScriptOutputFunc_t m_pfnOutput;
	ScriptErrorFunc_t m_pfnError;

	unsigned int m_nModuleCounter;
	unsigned int m_nUniqueCounter;
	bool m_bSuppressCompileErrors = false;

	int m_nStringTypeId;
	int m_nVectorTypeId;
	int m_nHScriptTypeId;
	int m_nDictTypeId;
	int m_nArrayTypeId;

	std::vector<asIScriptModule *> m_ActiveModules;
	std::unordered_set<ScriptClassDesc_t *> m_RegisteredClasses;
	std::unordered_set<std::string> m_RegisteredClassNames;
	std::unordered_set<std::string> m_RegisteredGlobals;
	std::unordered_set<std::string> m_RegisteredFuncSigs;
	std::unordered_set<std::string> m_RegisteredEnums;

	std::vector<std::unique_ptr<CASFuncThunkData>> m_FuncThunks;
	std::vector<std::unique_ptr<CASClassCastData>> m_CastDatas;
	std::vector<std::unique_ptr<CASConstStorage>> m_ConstPool;

	std::unordered_map<std::string, CASInstance **> m_GlobalInstances;
	std::unordered_map<std::string, CASHandle **> m_GlobalHandles;
	std::unordered_map<std::string, std::string> m_GlobalValues;
	std::vector<std::string> m_SearchPaths;
};

//-----------------------------------------------------------------------------
// Export factory creating a fresh isolated AngelScript VM per caller (server/client)
//-----------------------------------------------------------------------------
static void *CreateAngelScriptVMInstance()
{
	return static_cast<IScriptVM *>( new CAngelScriptVM() );
}

EXPOSE_INTERFACE_FN( CreateAngelScriptVMInstance, IScriptVM, kAngelScriptInterfaceVersion );
