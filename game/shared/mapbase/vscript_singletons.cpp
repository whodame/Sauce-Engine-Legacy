//========= Mapbase / Sauce Engine Native x64 VScript Singletons ==============//
//
// Purpose: Full native 64-bit Mapbase VScript singletons & utilities:
//          - NetProps (SendTable/RecvTable + DataMap reflection, native 64-bit ptrs)
//          - Localize (ILocalize UTF-8 lookup & registration)
//          - GameEvents (ListenToGameEvent / StopListening* / FireGameEvent*,
//                        monotonic int IDs & KeyValues schema, zero 32-bit ptr/offset hacks)
//          - SaveTable / RestoreTable / ClearSavedTable + OnSave / OnRestore hooks
//          - FileIO (StringToFile / FileToString / FileExists / KeyValuesToFile / FileToKeyValues)
//          - debugoverlay (NDebugOverlay / IVDebugOverlay wrapper)
//          - Convars (full read/write + RegisterConvar/RegisterCommand + security blocklist)
//          - Client-only: GlowObjectManager, effects, steam
//
//=============================================================================//

#include "cbase.h"
#include "vscript_runtime.h"
#include "igamesystem.h"
#include "igameevents.h"
#include "filesystem.h"
#include "debugoverlay_shared.h"
#include "tier0/icommandline.h"
#include "tier1/KeyValues.h"
#include "tier1/utlbuffer.h"
#include "tier1/utlmap.h"
#include "tier1/utlstring.h"
#include "tier1/utldict.h"
#include "tier1/fmtstr.h"
#include "tier1/strtools.h"
#include "tier1/convar.h"
#include "icvar.h"
#include "tier3/tier3.h"
#include "vgui/ILocalize.h"

#ifdef GAME_DLL
#include "dt_send.h"
#include "sendproxy.h"
#include "server_class.h"
#else
#include "dt_recv.h"
#include "recvproxy.h"
#include "client_class.h"
#include "dlight.h"
#include "iefx.h"
#include "fx.h"
#include "c_te_legacytempents.h"
#include "glow_outline_effect.h"
#if !defined(NO_STEAM)
#include "steam/steam_api.h"
#endif
#endif

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

#ifdef GAME_DLL
extern void SendProxy_UInt8ToInt32( const SendProp *, const void *, const void *, DVariant *, int, int );
extern void SendProxy_UInt16ToInt32( const SendProp *, const void *, const void *, DVariant *, int, int );
extern void SendProxy_UInt32ToInt32( const SendProp *, const void *, const void *, DVariant *, int, int );
extern void SendProxy_StringT_To_String( const SendProp *, const void *, const void *, DVariant *, int, int );
#endif

//=============================================================================
// 1. NetProps (Native 64-bit SendTable/RecvTable + DataMap reflection)
//=============================================================================
class CScriptNetPropManager
{
private:
	enum ResolvedKind_t
	{
		KIND_NONE = 0,
		KIND_BOOL,
		KIND_INT8,
		KIND_UINT8,
		KIND_INT16,
		KIND_UINT16,
		KIND_INT32,
		KIND_FLOAT,
		KIND_VECTOR,
		KIND_VECTOR2D,
		KIND_EHANDLE,
		KIND_CLASSPTR,
		KIND_CSTRING,
		KIND_STRING_T,
	};

	struct ResolvedField_t
	{
		byte *pAddr;
		ResolvedKind_t kind;
		int arraySize;
		int elemStride;
		int stringBufSize;
		bool isNetworked;

		ResolvedField_t()
			: pAddr( NULL ), kind( KIND_NONE ), arraySize( 1 ), elemStride( 0 ), stringBufSize( 0 ), isNetworked( false ) {}
	};

#ifdef GAME_DLL
	typedef SendProp NetProp_t;
	typedef SendTable NetTable_t;
	static NetTable_t *GetNetTable( CBaseEntity *pEnt )
	{
		ServerClass *pSC = pEnt ? pEnt->GetServerClass() : NULL;
		return pSC ? pSC->m_pTable : NULL;
	}
	static datamap_t *GetEntityDataMap( CBaseEntity *pEnt ) { return pEnt ? pEnt->GetDataDescMap() : NULL; }
	static void MarkChanged( CBaseEntity *pEnt, bool bNetworked )
	{
		if ( pEnt && bNetworked && pEnt->NetworkProp() )
			pEnt->NetworkProp()->NetworkStateChanged();
	}
#else
	typedef RecvProp NetProp_t;
	typedef RecvTable NetTable_t;
	static NetTable_t *GetNetTable( CBaseEntity *pEnt )
	{
		ClientClass *pCC = pEnt ? pEnt->GetClientClass() : NULL;
		return pCC ? pCC->m_pRecvTable : NULL;
	}
	static datamap_t *GetEntityDataMap( CBaseEntity *pEnt ) { return pEnt ? pEnt->GetPredDescMap() : NULL; }
	static void MarkChanged( CBaseEntity *, bool ) {}
#endif

	static NetProp_t *FindPropInTable( NetTable_t *pTable, const char *pszName, byte *pBase, byte **ppOutBase )
	{
		if ( !pTable || !pszName )
			return NULL;

		int numProps = pTable->GetNumProps();
		for ( int i = 0; i < numProps; ++i )
		{
			NetProp_t *pProp = pTable->GetProp( i );
			if ( !pProp || pProp->IsInsideArray() )
				continue;

			if ( !Q_strcmp( pProp->GetName(), pszName ) )
			{
				*ppOutBase = pBase + (ptrdiff_t)pProp->GetOffset();
				return pProp;
			}

			if ( ( pProp->GetFlags() & SPROP_COLLAPSIBLE ) ||
				 ( pProp->GetType() == DPT_DataTable && pProp->GetOffset() == 0 ) )
			{
				NetTable_t *pSub = pProp->GetDataTable();
				if ( pSub )
				{
					byte *pSubAddr = NULL;
					NetProp_t *pFound = FindPropInTable( pSub, pszName, pBase + (ptrdiff_t)pProp->GetOffset(), &pSubAddr );
					if ( pFound )
					{
						*ppOutBase = pSubAddr;
						return pFound;
					}
				}
			}
		}
		return NULL;
	}

	static NetProp_t *FindInNetTablePath( byte *pBase, NetTable_t *pTable, const char *pszFullProp, byte **ppOutAddr )
	{
		if ( !pBase || !pTable || !pszFullProp || !pszFullProp[0] )
			return NULL;

		NetProp_t *pExact = FindPropInTable( pTable, pszFullProp, pBase, ppOutAddr );
		if ( pExact )
			return pExact;

		char szCopy[512];
		Q_strncpy( szCopy, pszFullProp, sizeof( szCopy ) );

		char *pCur = szCopy;
		byte *pCurBase = pBase;
		NetTable_t *pCurTable = pTable;

		while ( char *pDot = strchr( pCur, '.' ) )
		{
			*pDot = '\0';
			byte *pNextBase = NULL;
			NetProp_t *pSeg = FindPropInTable( pCurTable, pCur, pCurBase, &pNextBase );
			pCur = pDot + 1;

			if ( !pSeg || !pSeg->GetDataTable() )
				return NULL;

			pCurTable = pSeg->GetDataTable();
			pCurBase = pNextBase;

			NetProp_t *pRem = FindPropInTable( pCurTable, pCur, pCurBase, ppOutAddr );
			if ( pRem )
				return pRem;
		}

		return FindPropInTable( pCurTable, pCur, pCurBase, ppOutAddr );
	}

	static typedescription_t *FindFieldInDataMap( byte *pBase, datamap_t *pMap, const char *pszName, byte **ppOutAddr )
	{
		if ( !pBase || !pMap || !pszName )
			return NULL;

		if ( pMap->baseMap )
		{
			typedescription_t *pParent = FindFieldInDataMap( pBase, pMap->baseMap, pszName, ppOutAddr );
			if ( pParent )
				return pParent;
		}

		for ( int i = 0; i < pMap->dataNumFields; ++i )
		{
			typedescription_t *td = &pMap->dataDesc[i];
			if ( td->flags & ( FTYPEDESC_FUNCTIONTABLE | FTYPEDESC_INPUT | FTYPEDESC_OUTPUT ) )
				continue;
			if ( td->fieldType == FIELD_VOID || td->fieldType == FIELD_FUNCTION )
				continue;
			if ( !td->fieldName || Q_strcmp( td->fieldName, pszName ) != 0 )
				continue;

			byte *pFieldAddr = pBase + (ptrdiff_t)td->fieldOffset[TD_OFFSET_NORMAL];
			if ( td->flags & FTYPEDESC_PTR )
			{
				// Native 64-bit pointer dereference: NEVER compute (int)(pRef - pBase)!
				pFieldAddr = *(byte **)pFieldAddr;
				if ( !pFieldAddr )
					return NULL;
			}

			*ppOutAddr = pFieldAddr;
			return td;
		}

		return NULL;
	}

	static typedescription_t *FindInDataMapPath( byte *pBase, datamap_t *pMap, const char *pszFullProp, byte **ppOutAddr )
	{
		if ( !pBase || !pMap || !pszFullProp || !pszFullProp[0] )
			return NULL;

		typedescription_t *pExact = FindFieldInDataMap( pBase, pMap, pszFullProp, ppOutAddr );
		if ( pExact )
			return pExact;

		char szCopy[512];
		Q_strncpy( szCopy, pszFullProp, sizeof( szCopy ) );

		char *pCur = szCopy;
		byte *pCurBase = pBase;
		datamap_t *pCurMap = pMap;

		while ( char *pDot = strchr( pCur, '.' ) )
		{
			*pDot = '\0';
			byte *pNextBase = NULL;
			typedescription_t *pSeg = FindFieldInDataMap( pCurBase, pCurMap, pCur, &pNextBase );
			pCur = pDot + 1;

			if ( !pSeg || !pSeg->td )
				return NULL;

			pCurMap = pSeg->td;
			pCurBase = pNextBase;

			typedescription_t *pRem = FindFieldInDataMap( pCurBase, pCurMap, pCur, ppOutAddr );
			if ( pRem )
				return pRem;
		}

		return FindFieldInDataMap( pCurBase, pCurMap, pCur, ppOutAddr );
	}

	static bool ResolveField( CBaseEntity *pEnt, const char *pszProp, int index, ResolvedField_t &out )
	{
		if ( !pEnt || !pszProp || !pszProp[0] || index < 0 )
			return false;

		byte *pBase = reinterpret_cast<byte *>( pEnt );

		// 1) Try NetTable (SendTable / RecvTable)
		NetTable_t *pTable = GetNetTable( pEnt );
		byte *pNetAddr = NULL;
		NetProp_t *pProp = FindInNetTablePath( pBase, pTable, pszProp, &pNetAddr );
		if ( pProp && pNetAddr )
		{
			// Handle DataTable array (e.g. m_hMyWeapons[i])
			if ( pProp->GetType() == DPT_DataTable )
			{
				NetTable_t *pArr = pProp->GetDataTable();
				if ( pArr && pArr->GetNumProps() > 0 && !Q_strcmp( pProp->GetName(), pArr->GetName() ) )
				{
					if ( index >= pArr->GetNumProps() )
						return false;
					NetProp_t *pElem = pArr->GetProp( index );
					if ( pElem )
					{
						pNetAddr += (ptrdiff_t)pElem->GetOffset();
						pProp = pElem;
						out.arraySize = pArr->GetNumProps();
						out.elemStride = 0; // already indexed
						index = 0;
					}
				}
			}

			int numElems = Max( 1, pProp->GetNumElements() );
			if ( out.arraySize <= 1 )
				out.arraySize = numElems;

			if ( index >= numElems )
				return false;

			int stride = pProp->GetElementStride();
			if ( index > 0 )
			{
				if ( stride <= 0 )
					return false;
				pNetAddr += (ptrdiff_t)index * (ptrdiff_t)stride;
			}

			out.pAddr = pNetAddr;
			out.elemStride = stride;
			out.isNetworked = true;

			switch ( pProp->GetType() )
			{
			case DPT_Int:
			{
#ifdef GAME_DLL
				SendVarProxyFn proxy = pProp->GetProxyFn();
				if ( proxy == SendProxy_EHandleToInt )
				{
					out.kind = KIND_EHANDLE;
					return true;
				}
				if ( proxy == SendProxy_Int8ToInt32 )
					out.kind = KIND_INT8;
				else if ( proxy == SendProxy_UInt8ToInt32 )
					out.kind = KIND_UINT8;
				else if ( proxy == SendProxy_Int16ToInt32 )
					out.kind = KIND_INT16;
				else if ( proxy == SendProxy_UInt16ToInt32 )
					out.kind = KIND_UINT16;
				else
					out.kind = KIND_INT32;
				return true;
#else
				RecvVarProxyFn proxy = pProp->GetProxyFn();
				if ( proxy == RecvProxy_IntToEHandle )
				{
					out.kind = KIND_EHANDLE;
					return true;
				}
				if ( proxy == RecvProxy_Int32ToInt8 )
					out.kind = KIND_INT8;
				else if ( proxy == RecvProxy_Int32ToInt16 )
					out.kind = KIND_INT16;
				else if ( proxy == RecvProxy_Int32ToInt32 )
					out.kind = KIND_INT32;
				else
					break; // custom RecvProxy -> fall back to pred datamap
				return true;
#endif
			}
			case DPT_Float:
				out.kind = KIND_FLOAT;
				return true;
			case DPT_Vector:
				out.kind = KIND_VECTOR;
				return true;
			case DPT_VectorXY:
				out.kind = KIND_VECTOR2D;
				return true;
			case DPT_String:
#ifdef GAME_DLL
				if ( pProp->GetProxyFn() == SendProxy_StringT_To_String )
				{
					out.kind = KIND_STRING_T;
					out.stringBufSize = 0;
				}
				else
				{
					out.kind = KIND_CSTRING;
					out.stringBufSize = DT_MAX_STRING_BUFFERSIZE;
				}
#else
				out.kind = KIND_CSTRING;
				out.stringBufSize = pProp->m_StringBufferSize;
#endif
				return true;
			default:
				break;
			}
		}

		// 2) Fallback to DataMap (GetDataDescMap on server / GetPredDescMap on client)
		datamap_t *pMap = GetEntityDataMap( pEnt );
		byte *pDataAddr = NULL;
		typedescription_t *td = FindInDataMapPath( pBase, pMap, pszProp, &pDataAddr );
		if ( !td || !pDataAddr )
			return false;

		int fieldSize = Max( 1, (int)td->fieldSize );
		if ( td->fieldType == FIELD_CHARACTER )
		{
			out.pAddr = pDataAddr;
			out.kind = KIND_CSTRING;
			out.arraySize = 1;
			out.stringBufSize = fieldSize;
			out.isNetworked = false;
			return true;
		}

		if ( index >= fieldSize )
			return false;

		int elemBytes = ( td->fieldSizeInBytes > 0 && fieldSize > 0 ) ? ( td->fieldSizeInBytes / fieldSize ) : 0;
		out.arraySize = fieldSize;
		out.elemStride = elemBytes;
		out.isNetworked = false;

		switch ( td->fieldType )
		{
		case FIELD_BOOLEAN:
			out.kind = KIND_BOOL;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( bool );
			break;
		case FIELD_SHORT:
			out.kind = KIND_INT16;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( short );
			break;
		case FIELD_INTEGER:
		case FIELD_TICK:
		case FIELD_MODELINDEX:
		case FIELD_MATERIALINDEX:
		case FIELD_COLOR32:
			out.kind = KIND_INT32;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( int );
			break;
		case FIELD_FLOAT:
		case FIELD_TIME:
			out.kind = KIND_FLOAT;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( float );
			break;
		case FIELD_VECTOR:
		case FIELD_POSITION_VECTOR:
			out.kind = KIND_VECTOR;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( Vector );
			break;
		case FIELD_EHANDLE:
			out.kind = KIND_EHANDLE;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( EHANDLE );
			break;
		case FIELD_CLASSPTR:
			out.kind = KIND_CLASSPTR;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( CBaseEntity * );
			break;
		case FIELD_STRING:
		case FIELD_MODELNAME:
		case FIELD_SOUNDNAME:
			out.kind = KIND_STRING_T;
			if ( elemBytes <= 0 ) elemBytes = (int)sizeof( string_t );
			break;
		default:
			return false;
		}

		out.pAddr = pDataAddr + (ptrdiff_t)index * (ptrdiff_t)elemBytes;
		return true;
	}

public:
	bool HasProp( HSCRIPT hEnt, const char *pszProp )
	{
		ResolvedField_t f;
		return ResolveField( VScript_ToEnt( hEnt ), pszProp, 0, f );
	}

	int GetPropArraySize( HSCRIPT hEnt, const char *pszProp )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, 0, f ) )
			return -1;
		return f.arraySize;
	}

	const char *GetPropType( HSCRIPT hEnt, const char *pszProp )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, 0, f ) )
			return NULL;
		switch ( f.kind )
		{
		case KIND_BOOL:
		case KIND_INT8:
		case KIND_UINT8:
		case KIND_INT16:
		case KIND_UINT16:
		case KIND_INT32:
			return "integer";
		case KIND_FLOAT:
			return "float";
		case KIND_VECTOR:
		case KIND_VECTOR2D:
			return "Vector";
		case KIND_EHANDLE:
		case KIND_CLASSPTR:
			return "instance";
		case KIND_CSTRING:
		case KIND_STRING_T:
			return "string";
		default:
			return NULL;
		}
	}

	int GetPropIntArray( HSCRIPT hEnt, const char *pszProp, int index )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, index, f ) )
			return 0;
		switch ( f.kind )
		{
		case KIND_BOOL:   return *(bool *)f.pAddr ? 1 : 0;
		case KIND_INT8:   return (int)( *(int8 *)f.pAddr );
		case KIND_UINT8:  return (int)( *(uint8 *)f.pAddr );
		case KIND_INT16:  return (int)( *(int16 *)f.pAddr );
		case KIND_UINT16: return (int)( *(uint16 *)f.pAddr );
		case KIND_INT32:  return *(int32 *)f.pAddr;
		case KIND_FLOAT:  return (int)( *(float *)f.pAddr );
		default:          return 0;
		}
	}
	int GetPropInt( HSCRIPT hEnt, const char *pszProp ) { return GetPropIntArray( hEnt, pszProp, 0 ); }

	void SetPropIntArray( HSCRIPT hEnt, const char *pszProp, int value, int index )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		ResolvedField_t f;
		if ( !ResolveField( pEnt, pszProp, index, f ) )
			return;
		switch ( f.kind )
		{
		case KIND_BOOL:   *(bool *)f.pAddr = ( value != 0 ); break;
		case KIND_INT8:   *(int8 *)f.pAddr = (int8)value; break;
		case KIND_UINT8:  *(uint8 *)f.pAddr = (uint8)value; break;
		case KIND_INT16:  *(int16 *)f.pAddr = (int16)value; break;
		case KIND_UINT16: *(uint16 *)f.pAddr = (uint16)value; break;
		case KIND_INT32:  *(int32 *)f.pAddr = (int32)value; break;
		case KIND_FLOAT:  *(float *)f.pAddr = (float)value; break;
		default:          return;
		}
		MarkChanged( pEnt, f.isNetworked );
	}
	void SetPropInt( HSCRIPT hEnt, const char *pszProp, int value ) { SetPropIntArray( hEnt, pszProp, value, 0 ); }

	float GetPropFloatArray( HSCRIPT hEnt, const char *pszProp, int index )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, index, f ) )
			return 0.0f;
		if ( f.kind == KIND_FLOAT )
			return *(float *)f.pAddr;
		if ( f.kind == KIND_INT32 )
			return (float)( *(int32 *)f.pAddr );
		return 0.0f;
	}
	float GetPropFloat( HSCRIPT hEnt, const char *pszProp ) { return GetPropFloatArray( hEnt, pszProp, 0 ); }

	void SetPropFloatArray( HSCRIPT hEnt, const char *pszProp, float value, int index )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		ResolvedField_t f;
		if ( !ResolveField( pEnt, pszProp, index, f ) )
			return;
		if ( f.kind == KIND_FLOAT )
		{
			*(float *)f.pAddr = value;
			MarkChanged( pEnt, f.isNetworked );
		}
	}
	void SetPropFloat( HSCRIPT hEnt, const char *pszProp, float value ) { SetPropFloatArray( hEnt, pszProp, value, 0 ); }

	const Vector &GetPropVectorArray( HSCRIPT hEnt, const char *pszProp, int index )
	{
		static Vector s_vecOut;
		s_vecOut = vec3_origin;
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, index, f ) )
			return s_vecOut;
		if ( f.kind == KIND_VECTOR )
			s_vecOut = *(Vector *)f.pAddr;
		else if ( f.kind == KIND_VECTOR2D )
		{
			const Vector2D &v2 = *(Vector2D *)f.pAddr;
			s_vecOut.Init( v2.x, v2.y, 0.0f );
		}
		return s_vecOut;
	}
	const Vector &GetPropVector( HSCRIPT hEnt, const char *pszProp ) { return GetPropVectorArray( hEnt, pszProp, 0 ); }

	void SetPropVectorArray( HSCRIPT hEnt, const char *pszProp, const Vector &value, int index )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		ResolvedField_t f;
		if ( !ResolveField( pEnt, pszProp, index, f ) )
			return;
		if ( f.kind == KIND_VECTOR )
		{
			*(Vector *)f.pAddr = value;
			MarkChanged( pEnt, f.isNetworked );
		}
		else if ( f.kind == KIND_VECTOR2D )
		{
			( (Vector2D *)f.pAddr )->Init( value.x, value.y );
			MarkChanged( pEnt, f.isNetworked );
		}
	}
	void SetPropVector( HSCRIPT hEnt, const char *pszProp, const Vector &value ) { SetPropVectorArray( hEnt, pszProp, value, 0 ); }

	const char *GetPropStringArray( HSCRIPT hEnt, const char *pszProp, int index )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, index, f ) )
			return "";
		if ( f.kind == KIND_CSTRING )
			return reinterpret_cast<const char *>( f.pAddr );
		if ( f.kind == KIND_STRING_T )
			return STRING( *(string_t *)f.pAddr );
		return "";
	}
	const char *GetPropString( HSCRIPT hEnt, const char *pszProp ) { return GetPropStringArray( hEnt, pszProp, 0 ); }

	void SetPropStringArray( HSCRIPT hEnt, const char *pszProp, const char *value, int index )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		ResolvedField_t f;
		if ( !ResolveField( pEnt, pszProp, index, f ) || !value )
			return;
		if ( f.kind == KIND_CSTRING && f.stringBufSize > 0 )
		{
			Q_strncpy( reinterpret_cast<char *>( f.pAddr ), value, f.stringBufSize );
			MarkChanged( pEnt, f.isNetworked );
		}
		else if ( f.kind == KIND_STRING_T )
		{
#ifdef GAME_DLL
			*(string_t *)f.pAddr = AllocPooledString( value );
#else
			*(string_t *)f.pAddr = MAKE_STRING( value );
#endif
			MarkChanged( pEnt, f.isNetworked );
		}
	}
	void SetPropString( HSCRIPT hEnt, const char *pszProp, const char *value ) { SetPropStringArray( hEnt, pszProp, value, 0 ); }

	HSCRIPT GetPropEntityArray( HSCRIPT hEnt, const char *pszProp, int index )
	{
		ResolvedField_t f;
		if ( !ResolveField( VScript_ToEnt( hEnt ), pszProp, index, f ) )
			return NULL;
		if ( f.kind == KIND_EHANDLE )
			return VScript_ToHScript( ( (EHANDLE *)f.pAddr )->Get() );
		if ( f.kind == KIND_CLASSPTR )
			return VScript_ToHScript( *(CBaseEntity **)f.pAddr );
		return NULL;
	}
	HSCRIPT GetPropEntity( HSCRIPT hEnt, const char *pszProp ) { return GetPropEntityArray( hEnt, pszProp, 0 ); }

	void SetPropEntityArray( HSCRIPT hEnt, const char *pszProp, HSCRIPT hValue, int index )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		CBaseEntity *pVal = VScript_ToEnt( hValue );
		ResolvedField_t f;
		if ( !ResolveField( pEnt, pszProp, index, f ) )
			return;
		if ( f.kind == KIND_EHANDLE )
		{
			( (EHANDLE *)f.pAddr )->Set( pVal );
			MarkChanged( pEnt, f.isNetworked );
		}
		else if ( f.kind == KIND_CLASSPTR )
		{
			*(CBaseEntity **)f.pAddr = pVal;
			MarkChanged( pEnt, f.isNetworked );
		}
	}
	void SetPropEntity( HSCRIPT hEnt, const char *pszProp, HSCRIPT hValue ) { SetPropEntityArray( hEnt, pszProp, hValue, 0 ); }
};

static CScriptNetPropManager g_ScriptNetPropManager;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptNetPropManager, "CNetPropManager", SCRIPT_SINGLETON "Allows reading and updating entity network properties and data fields." )
	DEFINE_SCRIPTFUNC( HasProp, "Checks if netprop/datafield exists." )
	DEFINE_SCRIPTFUNC( GetPropType, "Returns the netprop/datafield type as a string." )
	DEFINE_SCRIPTFUNC( GetPropArraySize, "Returns the array size of a property." )
	DEFINE_SCRIPTFUNC( GetPropInt, "Reads an integer property." )
	DEFINE_SCRIPTFUNC( GetPropIntArray, "Reads an integer property from an array." )
	DEFINE_SCRIPTFUNC( SetPropInt, "Writes an integer property." )
	DEFINE_SCRIPTFUNC( SetPropIntArray, "Writes an integer property in an array." )
	DEFINE_SCRIPTFUNC( GetPropFloat, "Reads a float property." )
	DEFINE_SCRIPTFUNC( GetPropFloatArray, "Reads a float property from an array." )
	DEFINE_SCRIPTFUNC( SetPropFloat, "Writes a float property." )
	DEFINE_SCRIPTFUNC( SetPropFloatArray, "Writes a float property in an array." )
	DEFINE_SCRIPTFUNC( GetPropString, "Reads a string property." )
	DEFINE_SCRIPTFUNC( GetPropStringArray, "Reads a string property from an array." )
	DEFINE_SCRIPTFUNC( SetPropString, "Writes a string property." )
	DEFINE_SCRIPTFUNC( SetPropStringArray, "Writes a string property in an array." )
	DEFINE_SCRIPTFUNC( GetPropVector, "Reads a Vector property." )
	DEFINE_SCRIPTFUNC( GetPropVectorArray, "Reads a Vector property from an array." )
	DEFINE_SCRIPTFUNC( SetPropVector, "Writes a Vector property." )
	DEFINE_SCRIPTFUNC( SetPropVectorArray, "Writes a Vector property in an array." )
	DEFINE_SCRIPTFUNC( GetPropEntity, "Reads an entity property." )
	DEFINE_SCRIPTFUNC( GetPropEntityArray, "Reads an entity property from an array." )
	DEFINE_SCRIPTFUNC( SetPropEntity, "Writes an entity property." )
	DEFINE_SCRIPTFUNC( SetPropEntityArray, "Writes an entity property in an array." )
END_SCRIPTDESC();

//=============================================================================
// 2. Localize (ILocalize UTF-8 interface)
//=============================================================================
class CScriptLocalize
{
public:
	const char *GetTokenAsUTF8( const char *pszToken )
	{
		if ( !g_pVGuiLocalize || !pszToken || !pszToken[0] )
			return NULL;
		return g_pVGuiLocalize->FindAsUTF8( pszToken );
	}

	void AddStringAsUTF8( const char *pszToken, const char *pszString )
	{
		if ( !g_pVGuiLocalize || !pszToken || !pszToken[0] || !pszString )
			return;
		wchar_t wszBuf[512];
		V_UTF8ToUnicode( pszString, wszBuf, sizeof( wszBuf ) );
		g_pVGuiLocalize->AddString( pszToken, wszBuf, "resource/vscript_localization.txt" );
	}
};

static CScriptLocalize g_ScriptLocalize;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptLocalize, "CLocalize", SCRIPT_SINGLETON "Accesses localization strings." )
	DEFINE_SCRIPTFUNC( GetTokenAsUTF8, "Gets the localized string for a token as UTF-8." )
	DEFINE_SCRIPTFUNC( AddStringAsUTF8, "Adds a localized UTF-8 string token at runtime." )
END_SCRIPTDESC();

//=============================================================================
// 3. GameEvents (Native 64-bit: monotonic int IDs + clean KeyValues schema)
//=============================================================================
class CScriptGameEventManager : public CAutoGameSystem
{
public:
	enum EventFieldType_t
	{
		TYPE_LOCAL = 0,
		TYPE_STRING = 1,
		TYPE_FLOAT = 2,
		TYPE_LONG = 3,
		TYPE_SHORT = 4,
		TYPE_BYTE = 5,
		TYPE_BOOL = 6
	};

	class CListener : public IGameEventListener2
	{
	public:
		CListener( int nId, HSCRIPT hCallback, unsigned int nContextHash )
			: m_nId( nId ), m_hCallback( hCallback ), m_nContextHash( nContextHash ),
			  m_bActive( true ), m_bFiring( false ), m_bPendingDelete( false ) {}

		virtual ~CListener()
		{
			Detach();
		}

		void Detach()
		{
			if ( !m_bActive )
				return;
			m_bActive = false;
			if ( gameeventmanager )
				gameeventmanager->RemoveListener( this );
			if ( g_pScriptVM && m_hCallback )
				g_pScriptVM->ReleaseScript( m_hCallback );
			m_hCallback = NULL;
		}

		virtual void FireGameEvent( IGameEvent *event );

		int m_nId;
		HSCRIPT m_hCallback;
		unsigned int m_nContextHash;
		bool m_bActive;
		bool m_bFiring;
		bool m_bPendingDelete;
	};

	CScriptGameEventManager()
		: CAutoGameSystem( "CScriptGameEventManager" ),
		  m_EventSchemas( k_eDictCompareTypeCaseInsensitive ),
		  m_nNextListenerId( 1 ) {}

	void LoadSchemas()
	{
		ClearSchemas();
		if ( !g_pFullFileSystem )
			return;

		static const char *s_Files[] =
		{
			"resource/serverevents.res",
			"resource/gameevents.res",
			"resource/mapbaseevents.res",
			"resource/modevents.res"
		};
		static const char *s_Paths[] = { "GAME", "MOD" };

		for ( int p = 0; p < ARRAYSIZE( s_Paths ); ++p )
		{
			for ( int f = 0; f < ARRAYSIZE( s_Files ); ++f )
			{
				KeyValues *pKV = new KeyValues( "GameEvents" );
				if ( !pKV->LoadFromFile( g_pFullFileSystem, s_Files[f], s_Paths[p] ) )
				{
					pKV->deleteThis();
					continue;
				}

				for ( KeyValues *pEvent = pKV->GetFirstSubKey(); pEvent; pEvent = pEvent->GetNextKey() )
				{
					for ( KeyValues *pSub = pEvent->GetFirstSubKey(); pSub; pSub = pSub->GetNextKey() )
					{
						if ( pSub->GetDataType() == KeyValues::TYPE_STRING )
						{
							const char *szType = pSub->GetString();
							if ( !Q_stricmp( szType, "string" ) )      pSub->SetInt( NULL, TYPE_STRING );
							else if ( !Q_stricmp( szType, "bool" ) )   pSub->SetInt( NULL, TYPE_BOOL );
							else if ( !Q_stricmp( szType, "byte" ) )   pSub->SetInt( NULL, TYPE_BYTE );
							else if ( !Q_stricmp( szType, "short" ) )  pSub->SetInt( NULL, TYPE_SHORT );
							else if ( !Q_stricmp( szType, "long" ) )   pSub->SetInt( NULL, TYPE_LONG );
							else if ( !Q_stricmp( szType, "float" ) )  pSub->SetInt( NULL, TYPE_FLOAT );
							else                                       pSub->SetInt( NULL, TYPE_LOCAL );
						}
					}

					int idx = m_EventSchemas.Find( pEvent->GetName() );
					if ( idx != m_EventSchemas.InvalidIndex() )
						m_EventSchemas[idx] = pEvent;
					else
						m_EventSchemas.Insert( pEvent->GetName(), pEvent );
				}

				m_LoadedFiles.AddToTail( pKV );
			}
		}
	}

	void ClearSchemas()
	{
		FOR_EACH_VEC( m_LoadedFiles, i )
		{
			m_LoadedFiles[i]->deleteThis();
		}
		m_LoadedFiles.Purge();
		m_EventSchemas.Purge();
	}

	void ClearListeners()
	{
		for ( int i = m_Listeners.Count() - 1; i >= 0; --i )
		{
			CListener *p = m_Listeners[i];
			m_Listeners.FastRemove( i );
			delete p;
		}
	}

	int AddListener( const char *pszEvent, HSCRIPT hFunc, const char *pszContext )
	{
		if ( !gameeventmanager || !g_pScriptVM || !pszEvent || !pszEvent[0] || !hFunc )
			return 0;

		HSCRIPT hCopy = g_pScriptVM->CopyObject( hFunc );
		if ( !hCopy )
			return 0;

		int nId = m_nNextListenerId++;
		if ( nId <= 0 )
			nId = m_nNextListenerId = 1;

		unsigned int nHash = ( pszContext && pszContext[0] ) ? HashStringCaseless( pszContext ) : 0;
		CListener *pListener = new CListener( nId, hCopy, nHash );

#ifdef CLIENT_DLL
		bool bOk = gameeventmanager->AddListener( pListener, pszEvent, false );
#else
		bool bOk = gameeventmanager->AddListener( pListener, pszEvent, true );
#endif
		if ( !bOk )
		{
			delete pListener;
			return 0;
		}

		m_Listeners.AddToTail( pListener );
		return nId;
	}

	bool RemoveListenerById( int nId )
	{
		if ( nId <= 0 )
			return false;

		FOR_EACH_VEC( m_Listeners, i )
		{
			CListener *p = m_Listeners[i];
			if ( p->m_nId == nId )
			{
				m_Listeners.FastRemove( i );
				if ( p->m_bFiring )
				{
					p->Detach();
					p->m_bPendingDelete = true;
				}
				else
				{
					delete p;
				}
				return true;
			}
		}
		return false;
	}

	void RemoveListenersByContext( const char *pszContext )
	{
		unsigned int nHash = ( pszContext && pszContext[0] ) ? HashStringCaseless( pszContext ) : 0;
		for ( int i = m_Listeners.Count() - 1; i >= 0; --i )
		{
			CListener *p = m_Listeners[i];
			if ( p->m_nContextHash == nHash )
			{
				m_Listeners.FastRemove( i );
				if ( p->m_bFiring )
				{
					p->Detach();
					p->m_bPendingDelete = true;
				}
				else
				{
					delete p;
				}
			}
		}
	}

	void WriteEventData( IGameEvent *event, HSCRIPT hTable )
	{
		if ( !event || !hTable || !g_pScriptVM )
			return;

		int idx = m_EventSchemas.Find( event->GetName() );
		if ( idx == m_EventSchemas.InvalidIndex() )
			return;

		KeyValues *pSchema = m_EventSchemas[idx];
		for ( KeyValues *pSub = pSchema->GetFirstSubKey(); pSub; pSub = pSub->GetNextKey() )
		{
			const char *szKey = pSub->GetName();
			switch ( pSub->GetInt() )
			{
			case TYPE_LOCAL:
			case TYPE_STRING: g_pScriptVM->SetValue( hTable, szKey, event->GetString( szKey ) ); break;
			case TYPE_FLOAT:  g_pScriptVM->SetValue( hTable, szKey, event->GetFloat( szKey ) ); break;
			case TYPE_BOOL:   g_pScriptVM->SetValue( hTable, szKey, event->GetBool( szKey ) ); break;
			default:          g_pScriptVM->SetValue( hTable, szKey, event->GetInt( szKey ) ); break;
			}
		}
	}

	virtual void LevelShutdownPreEntity()
	{
		ClearListeners();
	}

	virtual void Shutdown()
	{
		ClearListeners();
		ClearSchemas();
	}

private:
	CUtlVector<CListener *> m_Listeners;
	CUtlVector<KeyValues *> m_LoadedFiles;
	CUtlDict<KeyValues *, int> m_EventSchemas;
	int m_nNextListenerId;
};

static CScriptGameEventManager g_ScriptGameEventManager;

void CScriptGameEventManager::CListener::FireGameEvent( IGameEvent *event )
{
	if ( !m_bActive || !g_pScriptVM || !m_hCallback || !event )
		return;

	m_bFiring = true;

	ScriptVariant_t hTable;
	g_pScriptVM->CreateTable( hTable );
	g_ScriptGameEventManager.WriteEventData( event, hTable );
	g_pScriptVM->SetValue( hTable, "game_event_listener", m_nId );
	g_pScriptVM->SetValue( hTable, "game_event_name", event->GetName() );
	g_pScriptVM->ExecuteFunction( m_hCallback, &hTable, 1, NULL, NULL, true );
	g_pScriptVM->ReleaseScript( hTable );

	m_bFiring = false;
	if ( m_bPendingDelete )
	{
		delete this;
	}
}

static int ScriptListenToGameEvent( const char *szEvent, HSCRIPT hFunc, const char *szContext )
{
	return g_ScriptGameEventManager.AddListener( szEvent, hFunc, szContext );
}

static bool ScriptStopListeningToGameEvent( int nListenerId )
{
	return g_ScriptGameEventManager.RemoveListenerById( nListenerId );
}

static void ScriptStopListeningToAllGameEvents( const char *szContext )
{
	g_ScriptGameEventManager.RemoveListenersByContext( szContext );
}

static void FillEventFromScriptTable( IGameEvent *event, HSCRIPT hTable )
{
	if ( !event || !hTable || !g_pScriptVM )
		return;

	ScriptVariant_t key, val;
	int nIter = -1;
	while ( ( nIter = g_pScriptVM->GetKeyValue( hTable, nIter, &key, &val ) ) != -1 )
	{
		if ( key.m_type == FIELD_CSTRING && key.m_pszString )
		{
			switch ( val.m_type )
			{
			case FIELD_FLOAT:   event->SetFloat( key.m_pszString, val.m_float ); break;
			case FIELD_INTEGER: event->SetInt( key.m_pszString, val.m_int ); break;
			case FIELD_BOOLEAN: event->SetBool( key.m_pszString, val.m_bool ); break;
			case FIELD_CSTRING:
				if ( val.m_pszString )
					event->SetString( key.m_pszString, val.m_pszString );
				break;
			}
		}
		g_pScriptVM->ReleaseValue( key );
		g_pScriptVM->ReleaseValue( val );
	}
}

static void ScriptFireGameEvent( const char *szEvent, HSCRIPT hTable )
{
	if ( !gameeventmanager || !szEvent || !szEvent[0] )
		return;
	IGameEvent *event = gameeventmanager->CreateEvent( szEvent );
	if ( !event )
		return;
	FillEventFromScriptTable( event, hTable );
#ifdef CLIENT_DLL
	gameeventmanager->FireEventClientSide( event );
#else
	gameeventmanager->FireEvent( event );
#endif
}

#ifdef GAME_DLL
static void ScriptFireGameEventLocal( const char *szEvent, HSCRIPT hTable )
{
	if ( !gameeventmanager || !szEvent || !szEvent[0] )
		return;
	IGameEvent *event = gameeventmanager->CreateEvent( szEvent );
	if ( !event )
		return;
	FillEventFromScriptTable( event, hTable );
	gameeventmanager->FireEvent( event, true );
}
#endif

//=============================================================================
// 4. SaveTable / RestoreTable / ClearSavedTable + OnSave / OnRestore hooks
//=============================================================================
class CScriptSaveRestoreUtil : public CAutoGameSystem
{
public:
	CScriptSaveRestoreUtil()
		: CAutoGameSystem( "CScriptSaveRestoreUtil" ),
		  m_SavedTables( k_eDictCompareTypeCaseSensitive ) {}

	virtual void OnSave()
	{
		if ( g_pScriptVM )
		{
			HSCRIPT hFunc = g_pScriptVM->LookupFunction( "OnSave" );
			if ( hFunc )
			{
				g_pScriptVM->Call( hFunc );
				g_pScriptVM->ReleaseFunction( hFunc );
			}
		}
	}

	virtual void OnRestore()
	{
		if ( g_pScriptVM )
		{
			HSCRIPT hFunc = g_pScriptVM->LookupFunction( "OnRestore" );
			if ( hFunc )
			{
				g_pScriptVM->Call( hFunc );
				g_pScriptVM->ReleaseFunction( hFunc );
			}
		}
	}

	virtual void Shutdown()
	{
		for ( int i = m_SavedTables.First(); i != m_SavedTables.InvalidIndex(); i = m_SavedTables.Next( i ) )
		{
			m_SavedTables[i]->deleteThis();
		}
		m_SavedTables.Purge();
	}

	void SaveTable( const char *szId, HSCRIPT hTable )
	{
		if ( !g_pScriptVM || !szId || !szId[0] || !hTable )
			return;

		KeyValues *pKV = NULL;
		int idx = m_SavedTables.Find( szId );
		if ( idx == m_SavedTables.InvalidIndex() )
		{
			pKV = new KeyValues( "ScriptSavedTable" );
			m_SavedTables.Insert( szId, pKV );
		}
		else
		{
			pKV = m_SavedTables[idx];
			pKV->Clear();
		}

		ScriptVariant_t key, val;
		int nIter = -1;
		while ( ( nIter = g_pScriptVM->GetKeyValue( hTable, nIter, &key, &val ) ) != -1 )
		{
			if ( key.m_type == FIELD_CSTRING && key.m_pszString )
			{
				switch ( val.m_type )
				{
				case FIELD_FLOAT:   pKV->SetFloat( key.m_pszString, val.m_float ); break;
				case FIELD_INTEGER: pKV->SetInt( key.m_pszString, val.m_int ); break;
				case FIELD_BOOLEAN: pKV->SetBool( key.m_pszString, val.m_bool ); break;
				case FIELD_CSTRING:
					if ( val.m_pszString )
						pKV->SetString( key.m_pszString, val.m_pszString );
					break;
				}
			}
			g_pScriptVM->ReleaseValue( key );
			g_pScriptVM->ReleaseValue( val );
		}
	}

	void RestoreTable( const char *szId, HSCRIPT hTable )
	{
		if ( !g_pScriptVM || !szId || !szId[0] || !hTable )
			return;

		int idx = m_SavedTables.Find( szId );
		if ( idx == m_SavedTables.InvalidIndex() )
			return;

		KeyValues *pKV = m_SavedTables[idx];
		FOR_EACH_SUBKEY( pKV, pSub )
		{
			switch ( pSub->GetDataType() )
			{
			case KeyValues::TYPE_STRING: g_pScriptVM->SetValue( hTable, pSub->GetName(), pSub->GetString() ); break;
			case KeyValues::TYPE_INT:    g_pScriptVM->SetValue( hTable, pSub->GetName(), pSub->GetInt() ); break;
			case KeyValues::TYPE_FLOAT:  g_pScriptVM->SetValue( hTable, pSub->GetName(), pSub->GetFloat() ); break;
			default: break;
			}
		}
	}

	void ClearSavedTable( const char *szId )
	{
		if ( !szId || !szId[0] )
			return;
		int idx = m_SavedTables.Find( szId );
		if ( idx != m_SavedTables.InvalidIndex() )
		{
			m_SavedTables[idx]->deleteThis();
			m_SavedTables.RemoveAt( idx );
		}
	}

private:
	CUtlDict<KeyValues *, int> m_SavedTables;
};

static CScriptSaveRestoreUtil g_ScriptSaveRestoreUtil;

static void ScriptSaveTable( const char *szId, HSCRIPT hTable ) { g_ScriptSaveRestoreUtil.SaveTable( szId, hTable ); }
static void ScriptRestoreTable( const char *szId, HSCRIPT hTable ) { g_ScriptSaveRestoreUtil.RestoreTable( szId, hTable ); }
static void ScriptClearSavedTable( const char *szId ) { g_ScriptSaveRestoreUtil.ClearSavedTable( szId ); }

//=============================================================================
// 5. File I/O (Sandboxed MOD/vscript_io/, RAII memory-safe)
//=============================================================================
#define SCRIPT_MAX_FILE_IO_SIZE (64U * 1024U * 1024U)
#define SCRIPT_RW_PATH_ID "MOD"
#define SCRIPT_RW_FULL_PATH_FMT "vscript_io/%s"

class CScriptFileIO : public CAutoGameSystem
{
public:
	CScriptFileIO() : CAutoGameSystem( "CScriptFileIO" ) {}

	virtual void LevelShutdownPostEntity()
	{
		m_LastReadBuffer.Purge();
	}

	static bool BuildSafePath( const char *szFile, char *pszOut, size_t nOutSize, bool bAllowDotSlash )
	{
		if ( !szFile || !szFile[0] || !g_pFullFileSystem )
			return false;
		Q_snprintf( pszOut, (int)nOutSize, SCRIPT_RW_FULL_PATH_FMT, szFile );
		if ( !bAllowDotSlash && !V_RemoveDotSlashes( pszOut, CORRECT_PATH_SEPARATOR, true ) )
		{
			DevWarning( "VScript FileIO: Invalid file path '%s'\n", szFile );
			return false;
		}
		return true;
	}

	bool FileWrite( const char *szFile, const char *szInput )
	{
		if ( !szInput )
			return false;
		size_t len = strlen( szInput );
		if ( len > SCRIPT_MAX_FILE_IO_SIZE )
			return false;

		char szFull[MAX_PATH];
		if ( !BuildSafePath( szFile, szFull, sizeof( szFull ), false ) )
			return false;

		char szDir[MAX_PATH];
		Q_strncpy( szDir, szFull, sizeof( szDir ) );
		V_StripFilename( szDir );
		g_pFullFileSystem->CreateDirHierarchy( szDir, SCRIPT_RW_PATH_ID );

		CUtlBuffer buf( 0, (int)len + 1, CUtlBuffer::TEXT_BUFFER );
		buf.PutString( szInput );
		return g_pFullFileSystem->WriteFile( szFull, SCRIPT_RW_PATH_ID, buf );
	}

	const char *FileRead( const char *szFile )
	{
		bool bAllowDot = CommandLine() && CommandLine()->FindParm( "-script_dotslash_read" ) != 0;
		char szFull[MAX_PATH];
		if ( !BuildSafePath( szFile, szFull, sizeof( szFull ), bAllowDot ) )
			return NULL;

		unsigned int nSize = g_pFullFileSystem->Size( szFull, SCRIPT_RW_PATH_ID );
		if ( nSize == 0 || nSize >= SCRIPT_MAX_FILE_IO_SIZE )
		{
			if ( !g_pFullFileSystem->FileExists( szFull, SCRIPT_RW_PATH_ID ) || nSize >= SCRIPT_MAX_FILE_IO_SIZE )
				return NULL;
		}

		CUtlBuffer buf;
		if ( !g_pFullFileSystem->ReadFile( szFull, SCRIPT_RW_PATH_ID, buf ) )
			return NULL;

		buf.PutChar( '\0' );
		m_LastReadBuffer.Set( (const char *)buf.Base() );
		return m_LastReadBuffer.Get();
	}

	bool FileExists( const char *szFile )
	{
		bool bAllowDot = CommandLine() && CommandLine()->FindParm( "-script_dotslash_read" ) != 0;
		char szFull[MAX_PATH];
		if ( !BuildSafePath( szFile, szFull, sizeof( szFull ), bAllowDot ) )
			return false;
		return g_pFullFileSystem->FileExists( szFull, SCRIPT_RW_PATH_ID );
	}

	bool KeyValuesWrite( const char *szFile, HSCRIPT hInput )
	{
		if ( !scriptmanager || !g_pScriptVM || !hInput )
			return false;
		KeyValues *pKV = scriptmanager->GetKeyValuesFromScriptKV( g_pScriptVM, hInput );
		if ( !pKV )
			return false;

		CUtlBuffer buf( 0, 0, CUtlBuffer::TEXT_BUFFER );
		pKV->RecursiveSaveToFile( buf, 0 );
		if ( (unsigned int)buf.TellPut() > SCRIPT_MAX_FILE_IO_SIZE )
			return false;

		char szFull[MAX_PATH];
		if ( !BuildSafePath( szFile, szFull, sizeof( szFull ), false ) )
			return false;

		char szDir[MAX_PATH];
		Q_strncpy( szDir, szFull, sizeof( szDir ) );
		V_StripFilename( szDir );
		g_pFullFileSystem->CreateDirHierarchy( szDir, SCRIPT_RW_PATH_ID );
		return g_pFullFileSystem->WriteFile( szFull, SCRIPT_RW_PATH_ID, buf );
	}

	HSCRIPT_RC KeyValuesRead( const char *szFile )
	{
		if ( !scriptmanager || !g_pScriptVM )
			return NULL;
		bool bAllowDot = CommandLine() && CommandLine()->FindParm( "-script_dotslash_read" ) != 0;
		char szFull[MAX_PATH];
		if ( !BuildSafePath( szFile, szFull, sizeof( szFull ), bAllowDot ) )
			return NULL;

		unsigned int nSize = g_pFullFileSystem->Size( szFull, SCRIPT_RW_PATH_ID );
		if ( nSize >= SCRIPT_MAX_FILE_IO_SIZE )
			return NULL;

		KeyValues *pKV = new KeyValues( szFile );
		if ( !pKV->LoadFromFile( g_pFullFileSystem, szFull, SCRIPT_RW_PATH_ID ) )
		{
			pKV->deleteThis();
			return NULL;
		}
		return scriptmanager->CreateScriptKeyValues( g_pScriptVM, pKV );
	}

private:
	CUtlString m_LastReadBuffer;
};

static CScriptFileIO g_ScriptFileIO;

static bool ScriptStringToFile( const char *szFile, const char *szInput ) { return g_ScriptFileIO.FileWrite( szFile, szInput ); }
static const char *ScriptFileToString( const char *szFile ) { return g_ScriptFileIO.FileRead( szFile ); }
static bool ScriptFileExists( const char *szFile ) { return g_ScriptFileIO.FileExists( szFile ); }
static bool ScriptKeyValuesToFile( const char *szFile, HSCRIPT hInput ) { return g_ScriptFileIO.KeyValuesWrite( szFile, hInput ); }
static HSCRIPT_RC ScriptFileToKeyValues( const char *szFile ) { return g_ScriptFileIO.KeyValuesRead( szFile ); }

//=============================================================================
// 6. debugoverlay singleton (shared client/server via NDebugOverlay)
//=============================================================================
class CScriptDebugOverlay
{
public:
	void Line( const Vector &origin, const Vector &target, int r, int g, int b, bool noDepthTest, float flDuration )
	{
		NDebugOverlay::Line( origin, target, r, g, b, noDepthTest, flDuration );
	}
	void Box( const Vector &origin, const Vector &mins, const Vector &maxs, int r, int g, int b, int a, float flDuration )
	{
		NDebugOverlay::Box( origin, mins, maxs, r, g, b, a, flDuration );
	}
	void BoxAngles( const Vector &origin, const Vector &mins, const Vector &maxs, const Vector &angles, int r, int g, int b, int a, float flDuration )
	{
		QAngle q( angles.x, angles.y, angles.z );
		NDebugOverlay::BoxAngles( origin, mins, maxs, q, r, g, b, a, flDuration );
	}
	void SweptBox( const Vector &start, const Vector &end, const Vector &mins, const Vector &maxs, const Vector &angles, int r, int g, int b, int a, float flDuration )
	{
		QAngle q( angles.x, angles.y, angles.z );
		NDebugOverlay::SweptBox( start, end, mins, maxs, q, r, g, b, a, flDuration );
	}
	void Sphere( const Vector &center, float radius, int r, int g, int b, bool noDepthTest, float flDuration )
	{
		NDebugOverlay::Sphere( center, radius, r, g, b, noDepthTest, flDuration );
	}
	void Cross3D( const Vector &position, float size, int r, int g, int b, bool noDepthTest, float flDuration )
	{
		NDebugOverlay::Cross3D( position, size, r, g, b, noDepthTest, flDuration );
	}
	void Axis( const Vector &position, const Vector &angles, float size, bool noDepthTest, float flDuration )
	{
		QAngle q( angles.x, angles.y, angles.z );
		NDebugOverlay::Axis( position, q, size, noDepthTest, flDuration );
	}
	void Text( const Vector &origin, const char *text, bool bViewCheck, float flDuration )
	{
		if ( text )
			NDebugOverlay::Text( origin, text, bViewCheck, flDuration );
	}
	void ScreenText( float fXpos, float fYpos, const char *text, int r, int g, int b, int a, float flDuration )
	{
		if ( text )
			NDebugOverlay::ScreenText( fXpos, fYpos, text, r, g, b, a, flDuration );
	}
	void EntityText( int entityID, int textOffset, const char *text, float flDuration, int r, int g, int b, int a )
	{
		if ( text )
			NDebugOverlay::EntityText( entityID, textOffset, text, flDuration, r, g, b, a );
	}
	void EntityBounds( HSCRIPT hEnt, int r, int g, int b, int a, float flDuration )
	{
		CBaseEntity *pEnt = VScript_ToEnt( hEnt );
		if ( pEnt )
			NDebugOverlay::EntityBounds( pEnt, r, g, b, a, flDuration );
	}
	void Triangle( const Vector &p1, const Vector &p2, const Vector &p3, int r, int g, int b, int a, bool noDepthTest, float duration )
	{
		NDebugOverlay::Triangle( p1, p2, p3, r, g, b, a, noDepthTest, duration );
	}
	void Grid( const Vector &vPosition )
	{
		NDebugOverlay::Grid( vPosition );
	}
	void ClearAllOverlays()
	{
		if ( debugoverlay )
			debugoverlay->ClearAllOverlays();
	}
};

static CScriptDebugOverlay g_ScriptDebugOverlay;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptDebugOverlay, "CDebugOverlay", SCRIPT_SINGLETON "Draws debug overlays in world and screen space." )
	DEFINE_SCRIPTFUNC( Line, "Draws a debug line." )
	DEFINE_SCRIPTFUNC( Box, "Draws an axis-aligned debug box." )
	DEFINE_SCRIPTFUNC( BoxAngles, "Draws an oriented debug box." )
	DEFINE_SCRIPTFUNC( SweptBox, "Draws a swept debug box." )
	DEFINE_SCRIPTFUNC( Sphere, "Draws a debug sphere." )
	DEFINE_SCRIPTFUNC( Cross3D, "Draws a 3D cross." )
	DEFINE_SCRIPTFUNC( Axis, "Draws RGB coordinate axes." )
	DEFINE_SCRIPTFUNC( Text, "Draws 3D text at a world position." )
	DEFINE_SCRIPTFUNC( ScreenText, "Draws 2D screen text at normalized coordinates." )
	DEFINE_SCRIPTFUNC( EntityText, "Draws stacked text over an entity index." )
	DEFINE_SCRIPTFUNC( EntityBounds, "Draws an entity's bounding box." )
	DEFINE_SCRIPTFUNC( Triangle, "Draws a debug triangle." )
	DEFINE_SCRIPTFUNC( Grid, "Draws a debug grid." )
	DEFINE_SCRIPTFUNC( ClearAllOverlays, "Clears all active debug overlays." )
END_SCRIPTDESC();

//=============================================================================
// 7. Enhanced Convars singleton (with dynamic ConVar/ConCommand + security)
//=============================================================================
class CScriptConvarAccessor
{
private:
	struct ScriptCommandEntry_t
	{
		CUtlString name;
		CUtlString help;
		ConCommand *pCmd;
		HSCRIPT hCallback;
	};

	struct ScriptConvarEntry_t
	{
		CUtlString name;
		CUtlString defVal;
		CUtlString help;
		ConVar *pVar;
	};

	static bool IsBlockedConvar( const char *pszName )
	{
		if ( !pszName || !pszName[0] )
			return true;
		static const char *s_Blocked[] =
		{
			"sv_cheats", "exec", "alias", "bind", "unbind", "unbindall",
			"quit", "exit", "host_writeconfig", "con_logfile", "developer",
			"rcon_password", "rcon_address", "rcon", "cmd", "script",
			"script_execute", "script_client", "script_execute_client",
			"map", "changelevel", "disconnect", "connect"
		};
		for ( int i = 0; i < ARRAYSIZE( s_Blocked ); ++i )
		{
			if ( !Q_stricmp( pszName, s_Blocked[i] ) )
				return true;
		}
		return false;
	}

	static void OnScriptCommandDispatched( const CCommand &args );

public:
	void ShutdownAll()
	{
		FOR_EACH_VEC( m_ScriptCommands, i )
		{
			ScriptCommandEntry_t *p = m_ScriptCommands[i];
			if ( p->pCmd && g_pCVar )
			{
				g_pCVar->UnregisterConCommand( p->pCmd );
				delete p->pCmd;
			}
			if ( p->hCallback && g_pScriptVM )
			{
				g_pScriptVM->ReleaseScript( p->hCallback );
			}
			delete p;
		}
		m_ScriptCommands.Purge();

		FOR_EACH_VEC( m_ScriptConvars, i )
		{
			ScriptConvarEntry_t *p = m_ScriptConvars[i];
			if ( p->pVar && g_pCVar )
			{
				g_pCVar->UnregisterConCommand( p->pVar );
				delete p->pVar;
			}
			delete p;
		}
		m_ScriptConvars.Purge();
	}

	bool RegisterConvar( const char *pszName, const char *pszDefault, const char *pszHelp, int nFlags )
	{
		if ( !g_pCVar || IsBlockedConvar( pszName ) || g_pCVar->FindCommandBase( pszName ) )
			return false;

		ScriptConvarEntry_t *pEntry = new ScriptConvarEntry_t();
		pEntry->name = pszName;
		pEntry->defVal = pszDefault ? pszDefault : "";
		pEntry->help = pszHelp ? pszHelp : "";
		pEntry->pVar = new ConVar( pEntry->name.Get(), pEntry->defVal.Get(), nFlags, pEntry->help.Get() );
		m_ScriptConvars.AddToTail( pEntry );
		return true;
	}

	bool RegisterCommand( const char *pszName, HSCRIPT hCallback, const char *pszHelp, int nFlags )
	{
		if ( !g_pCVar || !g_pScriptVM || !hCallback || IsBlockedConvar( pszName ) || g_pCVar->FindCommandBase( pszName ) )
			return false;

		HSCRIPT hCopy = g_pScriptVM->CopyObject( hCallback );
		if ( !hCopy )
			return false;

		ScriptCommandEntry_t *pEntry = new ScriptCommandEntry_t();
		pEntry->name = pszName;
		pEntry->help = pszHelp ? pszHelp : "";
		pEntry->hCallback = hCopy;
		pEntry->pCmd = new ConCommand( pEntry->name.Get(), OnScriptCommandDispatched, pEntry->help.Get(), nFlags );
		m_ScriptCommands.AddToTail( pEntry );
		return true;
	}

	bool UnregisterCommand( const char *pszName )
	{
		if ( !pszName || !pszName[0] )
			return false;
		FOR_EACH_VEC( m_ScriptCommands, i )
		{
			ScriptCommandEntry_t *p = m_ScriptCommands[i];
			if ( !Q_stricmp( p->name.Get(), pszName ) )
			{
				if ( p->pCmd && g_pCVar )
				{
					g_pCVar->UnregisterConCommand( p->pCmd );
					delete p->pCmd;
				}
				if ( p->hCallback && g_pScriptVM )
					g_pScriptVM->ReleaseScript( p->hCallback );
				delete p;
				m_ScriptCommands.FastRemove( i );
				return true;
			}
		}
		return false;
	}

	float GetFloat( const char *name )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.GetFloat() : 0.0f;
	}
	int GetInt( const char *name )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.GetInt() : 0;
	}
	bool GetBool( const char *name )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.GetBool() : false;
	}
	const char *GetStr( const char *name )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.GetString() : "";
	}
	const char *GetDefaultValue( const char *name )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.GetDefault() : "";
	}
	bool IsFlagSet( const char *name, int flag )
	{
		ConVarRef cv( name );
		return cv.IsValid() ? cv.IsFlagSet( flag ) : false;
	}

	void SetValue( const char *name, const char *value )
	{
		if ( IsBlockedConvar( name ) || !value )
			return;
		ConVarRef cv( name );
		if ( cv.IsValid() )
			cv.SetValue( value );
	}
	void SetStr( const char *name, const char *value ) { SetValue( name, value ); }
	void SetFloat( const char *name, float value )
	{
		if ( IsBlockedConvar( name ) )
			return;
		ConVarRef cv( name );
		if ( cv.IsValid() )
			cv.SetValue( value );
	}
	void SetInt( const char *name, int value )
	{
		if ( IsBlockedConvar( name ) )
			return;
		ConVarRef cv( name );
		if ( cv.IsValid() )
			cv.SetValue( value );
	}
	void SetBool( const char *name, bool value )
	{
		if ( IsBlockedConvar( name ) )
			return;
		ConVarRef cv( name );
		if ( cv.IsValid() )
			cv.SetValue( value );
	}

#ifdef GAME_DLL
	const char *GetClientConvarValue( const char *name, int entindex )
	{
		if ( !name || !name[0] )
			return "";
		return engine->GetClientConVarValue( entindex, name );
	}
#endif

	void DispatchCommand( const CCommand &args )
	{
		if ( !g_pScriptVM || args.ArgC() < 1 )
			return;

		const char *pszCmd = args[0];
		FOR_EACH_VEC( m_ScriptCommands, i )
		{
			ScriptCommandEntry_t *p = m_ScriptCommands[i];
			if ( !Q_stricmp( p->name.Get(), pszCmd ) && p->hCallback )
			{
				ScriptVariant_t vArgs[2];
				vArgs[0] = pszCmd;
				vArgs[1] = args.ArgS();
				g_pScriptVM->ExecuteFunction( p->hCallback, vArgs, 2, NULL, NULL, true );
				return;
			}
		}
	}

private:
	CUtlVector<ScriptCommandEntry_t *> m_ScriptCommands;
	CUtlVector<ScriptConvarEntry_t *> m_ScriptConvars;
};

static CScriptConvarAccessor g_ScriptConvarAccessor;

void CScriptConvarAccessor::OnScriptCommandDispatched( const CCommand &args )
{
	g_ScriptConvarAccessor.DispatchCommand( args );
}

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptConvarAccessor, "CConvars", SCRIPT_SINGLETON "Provides an interface to console variables and commands." )
	DEFINE_SCRIPTFUNC( RegisterConvar, "Register a new console variable." )
	DEFINE_SCRIPTFUNC( RegisterCommand, "Register a new console command." )
	DEFINE_SCRIPTFUNC( UnregisterCommand, "Unregister a script console command." )
#ifdef GAME_DLL
	DEFINE_SCRIPTFUNC( GetClientConvarValue, "Get a client convar value by player entity index." )
#endif
	DEFINE_SCRIPTFUNC( GetFloat, "Returns the convar as a float." )
	DEFINE_SCRIPTFUNC( GetInt, "Returns the convar as an int." )
	DEFINE_SCRIPTFUNC( GetBool, "Returns the convar as a bool." )
	DEFINE_SCRIPTFUNC( GetStr, "Returns the convar as a string." )
	DEFINE_SCRIPTFUNC( GetDefaultValue, "Returns the convar default value as a string." )
	DEFINE_SCRIPTFUNC( IsFlagSet, "Returns true if the given FCVAR_* flag is set on the convar." )
	DEFINE_SCRIPTFUNC( SetValue, "Sets the convar value from a string." )
	DEFINE_SCRIPTFUNC( SetFloat, "Sets the convar value as a float." )
	DEFINE_SCRIPTFUNC( SetInt, "Sets the convar value as an int." )
	DEFINE_SCRIPTFUNC( SetBool, "Sets the convar value as a bool." )
	DEFINE_SCRIPTFUNC( SetStr, "Sets the convar value as a string." )
END_SCRIPTDESC();

//=============================================================================
// 8. Client-only singletons: GlowObjectManager, effects, steam
//=============================================================================
#ifdef CLIENT_DLL

class CScriptGlowObjectManager : public CAutoGameSystem
{
public:
	CScriptGlowObjectManager() : CAutoGameSystem( "CScriptGlowObjectManager" ) {}

	virtual void LevelShutdownPostEntity()
	{
		ShutdownAll();
	}

	void ShutdownAll()
	{
		FOR_EACH_VEC( m_RegisteredObjects, i )
		{
			g_GlowObjectManager.UnregisterGlowObject( m_RegisteredObjects[i] );
		}
		m_RegisteredObjects.Purge();
	}

	int Register( HSCRIPT hEntity, int r, int g, int b, int a, bool bRenderWhenOccluded, bool bRenderWhenUnoccluded )
	{
		C_BaseEntity *pEnt = VScript_ToEnt( hEntity );
		if ( !pEnt )
			return -1;

		Vector vColor( r * ( 1.0f / 255.0f ), g * ( 1.0f / 255.0f ), b * ( 1.0f / 255.0f ) );
		float flAlpha = a * ( 1.0f / 255.0f );
		int nHandle = g_GlowObjectManager.RegisterGlowObject( pEnt, vColor, flAlpha, bRenderWhenOccluded, bRenderWhenUnoccluded, -1 );
		m_RegisteredObjects.AddToTail( nHandle );
		return nHandle;
	}

	void Unregister( int nHandle )
	{
		int idx = m_RegisteredObjects.Find( nHandle );
		if ( idx == -1 )
			return;
		g_GlowObjectManager.UnregisterGlowObject( nHandle );
		m_RegisteredObjects.FastRemove( idx );
	}

	void SetEntity( int nHandle, HSCRIPT hEntity )
	{
		if ( m_RegisteredObjects.Find( nHandle ) == -1 )
			return;
		g_GlowObjectManager.SetEntity( nHandle, VScript_ToEnt( hEntity ) );
	}

	void SetColor( int nHandle, int r, int g, int b )
	{
		if ( m_RegisteredObjects.Find( nHandle ) == -1 )
			return;
		Vector vColor( r * ( 1.0f / 255.0f ), g * ( 1.0f / 255.0f ), b * ( 1.0f / 255.0f ) );
		g_GlowObjectManager.SetColor( nHandle, vColor );
	}

	void SetAlpha( int nHandle, int a )
	{
		if ( m_RegisteredObjects.Find( nHandle ) == -1 )
			return;
		g_GlowObjectManager.SetAlpha( nHandle, a * ( 1.0f / 255.0f ) );
	}

	void SetRenderFlags( int nHandle, bool bRenderWhenOccluded, bool bRenderWhenUnoccluded )
	{
		if ( m_RegisteredObjects.Find( nHandle ) == -1 )
			return;
		g_GlowObjectManager.SetRenderFlags( nHandle, bRenderWhenOccluded, bRenderWhenUnoccluded );
	}

private:
	CUtlVector<int> m_RegisteredObjects;
};

static CScriptGlowObjectManager g_ScriptGlowObjectManager;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptGlowObjectManager, "CGlowObjectManager", SCRIPT_SINGLETON "Controls clientside entity glow outlines." )
	DEFINE_SCRIPTFUNC( Register, "Register an entity glow outline and return its handle." )
	DEFINE_SCRIPTFUNC( Unregister, "Unregister a glow outline handle." )
	DEFINE_SCRIPTFUNC( SetEntity, "Change the entity attached to a glow handle." )
	DEFINE_SCRIPTFUNC( SetColor, "Change glow RGB color [0..255]." )
	DEFINE_SCRIPTFUNC( SetAlpha, "Change glow alpha [0..255]." )
	DEFINE_SCRIPTFUNC( SetRenderFlags, "Set renderWhenOccluded / renderWhenUnoccluded." )
END_SCRIPTDESC();

class CEffectsScriptHelper
{
public:
	void DynamicLight( int index, const Vector &origin, int r, int g, int b, int exponent, float radius, float die, float decay, int style, int flags )
	{
		if ( !effects )
			return;
		dlight_t *dl = effects->CL_AllocDlight( index );
		if ( !dl )
			return;
		dl->origin = origin;
		dl->color.r = (byte)clamp( r, 0, 255 );
		dl->color.g = (byte)clamp( g, 0, 255 );
		dl->color.b = (byte)clamp( b, 0, 255 );
		dl->color.exponent = (signed char)clamp( exponent, -128, 127 );
		dl->radius = radius;
		dl->die = gpGlobals->curtime + die;
		dl->decay = decay;
		dl->style = style;
		dl->flags = flags;
	}

	void Sparks( const Vector &pos, int nMagnitude, int nTrailLength, const Vector &dir )
	{
		FX_ElectricSpark( pos, nMagnitude, nTrailLength, &dir );
	}

	void MetalSparks( const Vector &pos, const Vector &dir )
	{
		FX_MetalSpark( pos, dir, dir );
	}

	void Dust( const Vector &pos, const Vector &dir, float size, float speed )
	{
		FX_Dust( pos, dir, size, speed );
	}

	void Bubbles( const Vector &mins, const Vector &maxs, float height, int modelindex, int count, float speed )
	{
		if ( tempents )
			tempents->Bubbles( mins, maxs, height, modelindex, count, speed );
	}

	void Sprite( const Vector &pos, const Vector &dir, float scale, int modelIndex, int rendermode, int renderfx, int brightness, float life, int flags )
	{
		if ( tempents )
			tempents->TempSprite( pos, dir, scale, modelIndex, rendermode, renderfx, brightness * ( 1.0f / 255.0f ), life, flags );
	}

	void ClientProjectile( const Vector &vecOrigin, const Vector &vecVelocity, const Vector &vecAccel, int modelindex, int lifetime, HSCRIPT hOwner, const char *pszImpactEffect, const char *pszParticleEffect )
	{
		if ( !tempents )
			return;
		if ( pszImpactEffect && !pszImpactEffect[0] )
			pszImpactEffect = NULL;
		if ( pszParticleEffect && !pszParticleEffect[0] )
			pszParticleEffect = NULL;
		tempents->ClientProjectile( vecOrigin, vecVelocity, vecAccel, modelindex, lifetime, VScript_ToEnt( hOwner ), pszImpactEffect, pszParticleEffect );
	}
};

static CEffectsScriptHelper g_ScriptEffectsHelper;

BEGIN_SCRIPTDESC_ROOT_NAMED( CEffectsScriptHelper, "CEffects", SCRIPT_SINGLETON "Clientside visual effects and dynamic lights." )
	DEFINE_SCRIPTFUNC( DynamicLight, "Spawns/updates a clientside dynamic light." )
	DEFINE_SCRIPTFUNC( Sparks, "Spawns electric sparks." )
	DEFINE_SCRIPTFUNC( MetalSparks, "Spawns metal impact sparks." )
	DEFINE_SCRIPTFUNC( Dust, "Spawns dust puff." )
	DEFINE_SCRIPTFUNC( Bubbles, "Spawns underwater bubbles." )
	DEFINE_SCRIPTFUNC( Sprite, "Spawns a temporary clientside sprite." )
	DEFINE_SCRIPTFUNC( ClientProjectile, "Spawns a clientside temporary projectile." )
END_SCRIPTDESC();

#if !defined(NO_STEAM)
class CScriptSteamAPI
{
public:
	const char *GetSteam2ID()
	{
		if ( !steamapicontext || !steamapicontext->SteamUser() )
			return NULL;
		CSteamID id = steamapicontext->SteamUser()->GetSteamID();
		uint32 accountID = id.GetAccountID();
		static char s_szSteam2[48];
		Q_snprintf( s_szSteam2, sizeof( s_szSteam2 ), "STEAM_0:%u:%u", accountID % 2, accountID / 2 );
		return s_szSteam2;
	}

	int GetSecondsSinceComputerActive()
	{
		if ( !steamapicontext || !steamapicontext->SteamUtils() )
			return 0;
		return (int)steamapicontext->SteamUtils()->GetSecondsSinceComputerActive();
	}

	int GetCurrentBatteryPower()
	{
		if ( !steamapicontext || !steamapicontext->SteamUtils() )
			return 255;
		return (int)steamapicontext->SteamUtils()->GetCurrentBatteryPower();
	}

	const char *GetCurrentGameLanguage()
	{
		if ( !steamapicontext || !steamapicontext->SteamApps() )
			return NULL;
		const char *lang = steamapicontext->SteamApps()->GetCurrentGameLanguage();
		if ( !lang )
			return NULL;
		static char s_szLang[32];
		Q_strncpy( s_szLang, lang, sizeof( s_szLang ) );
		return s_szLang;
	}

	const char *GetCurrentBetaName()
	{
		if ( !steamapicontext || !steamapicontext->SteamApps() )
			return NULL;
		static char s_szBeta[64];
		s_szBeta[0] = '\0';
		steamapicontext->SteamApps()->GetCurrentBetaName( s_szBeta, sizeof( s_szBeta ) );
		return s_szBeta;
	}

	bool IsAppInstalled( int nAppID )
	{
		if ( !steamapicontext || !steamapicontext->SteamApps() )
			return false;
		return steamapicontext->SteamApps()->BIsAppInstalled( (AppId_t)nAppID );
	}
};

static CScriptSteamAPI g_ScriptSteamAPI;

BEGIN_SCRIPTDESC_ROOT_NAMED( CScriptSteamAPI, "CSteamAPI", SCRIPT_SINGLETON "Safe read-only Steam client info." )
	DEFINE_SCRIPTFUNC( GetSteam2ID, "Returns the local user's Steam2 ID string." )
	DEFINE_SCRIPTFUNC( GetSecondsSinceComputerActive, "Seconds since user last interacted with the PC." )
	DEFINE_SCRIPTFUNC( GetCurrentBatteryPower, "Battery percentage [0..100] or 255 on AC power." )
	DEFINE_SCRIPTFUNC( GetCurrentGameLanguage, "Current Steam game language code." )
	DEFINE_SCRIPTFUNC( GetCurrentBetaName, "Current Steam beta branch name." )
	DEFINE_SCRIPTFUNC( IsAppInstalled, "Returns true if the given Steam AppID is installed." )
END_SCRIPTDESC();
#endif // !NO_STEAM

#endif // CLIENT_DLL

//=============================================================================
// Registration & Shutdown entry points
//=============================================================================
void RegisterMapbaseVScriptSingletons()
{
	if ( !g_pScriptVM )
		return;

	g_ScriptGameEventManager.LoadSchemas();

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptSaveTable, "SaveTable", "Persist a primitive table across map transitions and saves." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptRestoreTable, "RestoreTable", "Restore a persisted table into an existing Squirrel table." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptClearSavedTable, "ClearSavedTable", "Remove a persisted table by context ID." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptStringToFile, "StringToFile", "Write text to MOD/vscript_io/<file>." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptFileToString, "FileToString", "Read text from MOD/vscript_io/<file>." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptFileExists, "FileExists", "Check whether MOD/vscript_io/<file> exists." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptKeyValuesToFile, "KeyValuesToFile", "Write CScriptKeyValues to MOD/vscript_io/<file>." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptFileToKeyValues, "FileToKeyValues", "Read CScriptKeyValues from MOD/vscript_io/<file>." );

	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptListenToGameEvent, "ListenToGameEvent", "Register a Squirrel callback for a game event; returns listener ID." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptStopListeningToGameEvent, "StopListeningToGameEvent", "Unregister a game event listener by ID." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptStopListeningToAllGameEvents, "StopListeningToAllGameEvents", "Unregister all game event listeners for a context." );
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptFireGameEvent, "FireGameEvent", "Fire a game event populated from a Squirrel table." );
#ifdef GAME_DLL
	ScriptRegisterFunctionNamed( g_pScriptVM, ScriptFireGameEventLocal, "FireGameEventLocal", "Fire a server-local game event without broadcasting to clients." );
#endif

	g_pScriptVM->RegisterInstance( &g_ScriptNetPropManager, "NetProps" );
	g_pScriptVM->RegisterInstance( &g_ScriptLocalize, "Localize" );
	g_pScriptVM->RegisterInstance( &g_ScriptDebugOverlay, "debugoverlay" );
	g_pScriptVM->RegisterInstance( &g_ScriptConvarAccessor, "Convars" );

	extern void Mapbase_RegisterVScriptSingleton();
	Mapbase_RegisterVScriptSingleton();

#ifdef CLIENT_DLL
	g_pScriptVM->RegisterInstance( &g_ScriptGlowObjectManager, "GlowObjectManager" );
	g_pScriptVM->RegisterInstance( &g_ScriptEffectsHelper, "effects" );
#if !defined(NO_STEAM)
	g_pScriptVM->RegisterInstance( &g_ScriptSteamAPI, "steam" );
#endif
#endif
}

void ShutdownMapbaseVScriptSingletons()
{
	g_ScriptGameEventManager.ClearListeners();
	g_ScriptConvarAccessor.ShutdownAll();
#ifdef CLIENT_DLL
	g_ScriptGlowObjectManager.ShutdownAll();
#endif
}
