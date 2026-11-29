//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: Material proxy to copy a ConVar value into a material var
//          (supports float, int, vector, and string vars; safe if convar
//          is registered after material load).
//
//=============================================================================//

#include "cbase.h"
#include "convar.h"
#include "materialsystem/imaterialproxy.h"
#include "materialsystem/imaterialvar.h"
#include "tier1/KeyValues.h"

// NOTE: This has to be the last file included!
#include "tier0/memdbgon.h"

class CConVarMaterialProxy : public IMaterialProxy
{
public:
	CConVarMaterialProxy()
		: m_pResult( NULL ),
		  m_conVarRef( "", true )
	{
		m_szConVarName[0] = '\0';
	}

	virtual ~CConVarMaterialProxy()
	{
	}

	virtual bool Init( IMaterial *pMaterial, KeyValues *pKeyValues )
	{
		if ( !pMaterial || !pKeyValues )
			return false;

		const char *pResult = pKeyValues->GetString( "resultVar", NULL );
		if ( !pResult || !pResult[0] )
			return false;

		bool bFound = false;
		m_pResult = pMaterial->FindVar( pResult, &bFound, false );
		if ( !bFound || !m_pResult )
		{
			m_pResult = NULL;
			return false;
		}

		const char *pConVarName = pKeyValues->GetString( "convar", NULL );
		if ( !pConVarName || !pConVarName[0] )
		{
			return false;
		}

		Q_strncpy( m_szConVarName, pConVarName, sizeof( m_szConVarName ) );
		m_conVarRef.Init( m_szConVarName, true );

		// Return true even if the convar is registered later (or absent in CS:GO materials)
		// to prevent proxy-not-found spam; OnBind checks validity safely.
		return true;
	}

	virtual void OnBind( void * )
	{
		if ( !m_pResult )
			return;

		if ( !m_conVarRef.IsValid() )
		{
			if ( !m_szConVarName[0] )
				return;
			m_conVarRef.Init( m_szConVarName, true );
			if ( !m_conVarRef.IsValid() )
				return;
		}

		switch ( m_pResult->GetType() )
		{
		case MATERIAL_VAR_TYPE_VECTOR:
			{
				float f = m_conVarRef.GetFloat();
				Vector4D vec( f, f, f, f );
				m_pResult->SetVecValue( vec.Base(), m_pResult->VectorSize() );
			}
			break;

		case MATERIAL_VAR_TYPE_STRING:
			m_pResult->SetStringValue( m_conVarRef.GetString() );
			break;

		case MATERIAL_VAR_TYPE_INT:
			m_pResult->SetIntValue( m_conVarRef.GetInt() );
			break;

		case MATERIAL_VAR_TYPE_FLOAT:
		default:
			m_pResult->SetFloatValue( m_conVarRef.GetFloat() );
			break;
		}
	}

	virtual IMaterial *GetMaterial()
	{
		return m_pResult ? m_pResult->GetOwningMaterial() : NULL;
	}

	virtual void Release()
	{
		delete this;
	}

protected:
	IMaterialVar *m_pResult;
	ConVarRef m_conVarRef;
	char m_szConVarName[128];
};

EXPOSE_INTERFACE( CConVarMaterialProxy, IMaterialProxy, "ConVar" IMATERIAL_PROXY_INTERFACE_VERSION );
class CConVarMaterialProxy_Lower : public CConVarMaterialProxy {};
EXPOSE_INTERFACE( CConVarMaterialProxy_Lower, IMaterialProxy, "convar" IMATERIAL_PROXY_INTERFACE_VERSION );
