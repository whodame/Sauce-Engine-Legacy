//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose:
//
// $NoKeywords: $
//===========================================================================//
#include "cbase.h"

#include "sourcevirtualreality.h"
#include "icommandline.h"
#include "filesystem.h"
#include "materialsystem/imaterial.h"
#include "materialsystem/imesh.h"
#include "materialsystem/imaterialvar.h"
#include "renderparm.h"
#include "openvr/openvr.h"

#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
#include <d3d9.h>
#include <d3d11.h>
#include <dxgi.h>
#endif

using namespace vr;

CSourceVirtualReality g_SourceVirtualReality;
EXPOSE_SINGLE_INTERFACE_GLOBALVAR( CSourceVirtualReality, ISourceVirtualReality,
	SOURCE_VIRTUAL_REALITY_INTERFACE_VERSION, g_SourceVirtualReality );

static VMatrix VMatrixFrom44(const float v[4][4]);
static VMatrix VMatrixFrom34(const float v[3][4]);
static VMatrix OpenVRToSourceCoordinateSystem(const VMatrix& vortex);

#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
struct DX9ToDX11Slot_t
{
	// Zero-copy D3D9Ex -> D3D11 shared texture fast path
	IDirect3DTexture9 *pSharedTex9;
	IDirect3DSurface9 *pSharedSurf9;
	IDirect3DQuery9 *pFlushQuery9;
	bool bShared;

	// CPU fallback path (only used if -nod3d9ex or OpenSharedResource fails)
	IDirect3DSurface9 *pResolveRT;
	IDirect3DSurface9 *pSysMem;

	ID3D11Texture2D *pTex11;
	UINT width;
	UINT height;
	D3DFORMAT d3d9Fmt;
};

static ID3D11Device *s_pD3D11Device = NULL;
static ID3D11DeviceContext *s_pD3D11Context = NULL;
static bool s_bD3D11InitFailed = false;
static bool s_bLoggedBridgeMode = false;
static bool s_bLoggedFirstSubmit = false;
static DX9ToDX11Slot_t s_vrSlots[3] = {}; // 0=left eye, 1=right eye, 2=GUI overlay

static void ReleaseDX9BridgeSlots()
{
	for ( int i = 0; i < 3; ++i )
	{
		if ( s_vrSlots[i].pFlushQuery9 ) { s_vrSlots[i].pFlushQuery9->Release(); s_vrSlots[i].pFlushQuery9 = NULL; }
		if ( s_vrSlots[i].pSharedSurf9 ) { s_vrSlots[i].pSharedSurf9->Release(); s_vrSlots[i].pSharedSurf9 = NULL; }
		if ( s_vrSlots[i].pSharedTex9 ) { s_vrSlots[i].pSharedTex9->Release(); s_vrSlots[i].pSharedTex9 = NULL; }
		if ( s_vrSlots[i].pResolveRT ) { s_vrSlots[i].pResolveRT->Release(); s_vrSlots[i].pResolveRT = NULL; }
		if ( s_vrSlots[i].pSysMem ) { s_vrSlots[i].pSysMem->Release(); s_vrSlots[i].pSysMem = NULL; }
		if ( s_vrSlots[i].pTex11 ) { s_vrSlots[i].pTex11->Release(); s_vrSlots[i].pTex11 = NULL; }
		s_vrSlots[i].bShared = false;
		s_vrSlots[i].width = s_vrSlots[i].height = 0;
	}
}

static void VR_OnMaterialSystemRelease()
{
	// Release all D3DPOOL_DEFAULT shared textures before D3D9 device Reset / Alt-Tab
	ReleaseDX9BridgeSlots();
}

static void ShutdownDX9ToDX11Bridge()
{
	ReleaseDX9BridgeSlots();
	if ( s_pD3D11Context ) { s_pD3D11Context->Release(); s_pD3D11Context = NULL; }
	if ( s_pD3D11Device ) { s_pD3D11Device->Release(); s_pD3D11Device = NULL; }
	s_bD3D11InitFailed = false;
	s_bLoggedBridgeMode = false;
	s_bLoggedFirstSubmit = false;
}

static IDXGIAdapter1 *FindMatchingDXGIAdapter( IDirect3DDevice9 *pDev9 )
{
	if ( !pDev9 )
		return NULL;

	IDirect3DDevice9Ex *pDev9Ex = NULL;
	if ( FAILED( pDev9->QueryInterface( __uuidof( IDirect3DDevice9Ex ), (void **)&pDev9Ex ) ) || !pDev9Ex )
		return NULL;

	LUID d3d9Luid = {};
	bool bHaveLuid = false;
	D3DDEVICE_CREATION_PARAMETERS cp = {};
	if ( SUCCEEDED( pDev9Ex->GetCreationParameters( &cp ) ) )
	{
		IDirect3D9 *pD3D9 = NULL;
		if ( SUCCEEDED( pDev9Ex->GetDirect3D( &pD3D9 ) ) && pD3D9 )
		{
			IDirect3D9Ex *pD3D9Ex = NULL;
			if ( SUCCEEDED( pD3D9->QueryInterface( __uuidof( IDirect3D9Ex ), (void **)&pD3D9Ex ) ) && pD3D9Ex )
			{
				if ( SUCCEEDED( pD3D9Ex->GetAdapterLUID( cp.AdapterOrdinal, &d3d9Luid ) ) )
				{
					bHaveLuid = true;
				}
				pD3D9Ex->Release();
			}
			pD3D9->Release();
		}
	}
	pDev9Ex->Release();

	if ( !bHaveLuid )
		return NULL;

	HMODULE hDXGI = LoadLibraryA( "dxgi.dll" );
	if ( !hDXGI )
		return NULL;

	typedef HRESULT (WINAPI *PFN_CreateDXGIFactory1)( REFIID, void ** );
	PFN_CreateDXGIFactory1 pfnFactory = (PFN_CreateDXGIFactory1)GetProcAddress( hDXGI, "CreateDXGIFactory1" );
	if ( !pfnFactory )
		return NULL;

	IDXGIFactory1 *pFactory = NULL;
	if ( FAILED( pfnFactory( __uuidof( IDXGIFactory1 ), (void **)&pFactory ) ) || !pFactory )
		return NULL;

	IDXGIAdapter1 *pMatched = NULL;
	for ( UINT i = 0; ; ++i )
	{
		IDXGIAdapter1 *pAdapter = NULL;
		if ( pFactory->EnumAdapters1( i, &pAdapter ) == DXGI_ERROR_NOT_FOUND )
			break;
		if ( pAdapter )
		{
			DXGI_ADAPTER_DESC1 ad = {};
			if ( SUCCEEDED( pAdapter->GetDesc1( &ad ) ) &&
				 ad.AdapterLuid.LowPart == d3d9Luid.LowPart &&
				 ad.AdapterLuid.HighPart == d3d9Luid.HighPart )
			{
				pMatched = pAdapter;
				break;
			}
			pAdapter->Release();
		}
	}
	pFactory->Release();
	return pMatched;
}

static bool EnsureD3D11Device( IDirect3DDevice9 *pDev9 )
{
	if ( s_pD3D11Device && s_pD3D11Context )
		return true;
	if ( s_bD3D11InitFailed )
		return false;

	HMODULE hD3D11 = LoadLibraryA( "d3d11.dll" );
	if ( !hD3D11 )
	{
		s_bD3D11InitFailed = true;
		return false;
	}

	typedef HRESULT (WINAPI *PFN_D3D11CreateDevice)(
		IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT,
		ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext** );
	PFN_D3D11CreateDevice pfnCreate = (PFN_D3D11CreateDevice)GetProcAddress( hD3D11, "D3D11CreateDevice" );
	if ( !pfnCreate )
	{
		s_bD3D11InitFailed = true;
		return false;
	}

	IDXGIAdapter1 *pAdapter = FindMatchingDXGIAdapter( pDev9 );
	D3D_FEATURE_LEVEL fl = D3D_FEATURE_LEVEL_11_0;
	HRESULT hr = E_FAIL;
	if ( pAdapter )
	{
		hr = pfnCreate( pAdapter, D3D_DRIVER_TYPE_UNKNOWN, NULL, 0, &fl, 1, D3D11_SDK_VERSION,
			&s_pD3D11Device, NULL, &s_pD3D11Context );
		pAdapter->Release();
	}
	if ( FAILED( hr ) || !s_pD3D11Device || !s_pD3D11Context )
	{
		hr = pfnCreate( NULL, D3D_DRIVER_TYPE_HARDWARE, NULL, 0, &fl, 1, D3D11_SDK_VERSION,
			&s_pD3D11Device, NULL, &s_pD3D11Context );
	}
	if ( FAILED( hr ) || !s_pD3D11Device || !s_pD3D11Context )
	{
		s_bD3D11InitFailed = true;
		return false;
	}
	return true;
}

static bool SubmitDX9TextureToOpenVR( ITexture *pTexture, int nSlot, vr::Hmd_Eye eEye, bool bOverlay, vr::VROverlayHandle_t hOverlay, const vr::VRTextureBounds_t &bounds, bool bMirrorToBackbuffer )
{
	if ( !pTexture || nSlot < 0 || nSlot >= 3 )
		return false;

	IDirect3DBaseTexture9 *pBaseTex = (IDirect3DBaseTexture9 *)materials->GetShaderAPID3DTexture( pTexture, 0, 0 );
	if ( !pBaseTex || pBaseTex->GetType() != D3DRTYPE_TEXTURE )
		return false;

	IDirect3DTexture9 *pTex9 = (IDirect3DTexture9 *)pBaseTex;
	IDirect3DSurface9 *pSurf9 = NULL;
	if ( FAILED( pTex9->GetSurfaceLevel( 0, &pSurf9 ) ) || !pSurf9 )
		return false;

	D3DSURFACE_DESC desc;
	pSurf9->GetDesc( &desc );
	IDirect3DDevice9 *pDev9 = NULL;
	pSurf9->GetDevice( &pDev9 );
	if ( !pDev9 )
	{
		pSurf9->Release();
		return false;
	}

	if ( !EnsureD3D11Device( pDev9 ) )
	{
		pDev9->Release();
		pSurf9->Release();
		return false;
	}

	DXGI_FORMAT dxgiFmt = ( desc.Format == D3DFMT_A8R8G8B8 || desc.Format == D3DFMT_X8R8G8B8 ) ? DXGI_FORMAT_B8G8R8A8_UNORM :
						  ( desc.Format == D3DFMT_A8B8G8R8 ) ? DXGI_FORMAT_R8G8B8A8_UNORM :
						  ( desc.Format == D3DFMT_A16B16G16R16F ) ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_UNKNOWN;
	if ( dxgiFmt == DXGI_FORMAT_UNKNOWN )
	{
		pDev9->Release();
		pSurf9->Release();
		return false;
	}

	DX9ToDX11Slot_t &slot = s_vrSlots[nSlot];
	if ( !slot.pTex11 || slot.width != desc.Width || slot.height != desc.Height || slot.d3d9Fmt != desc.Format )
	{
		if ( slot.pFlushQuery9 ) { slot.pFlushQuery9->Release(); slot.pFlushQuery9 = NULL; }
		if ( slot.pSharedSurf9 ) { slot.pSharedSurf9->Release(); slot.pSharedSurf9 = NULL; }
		if ( slot.pSharedTex9 ) { slot.pSharedTex9->Release(); slot.pSharedTex9 = NULL; }
		if ( slot.pResolveRT ) { slot.pResolveRT->Release(); slot.pResolveRT = NULL; }
		if ( slot.pSysMem ) { slot.pSysMem->Release(); slot.pSysMem = NULL; }
		if ( slot.pTex11 ) { slot.pTex11->Release(); slot.pTex11 = NULL; }
		slot.bShared = false;

		// Fast path: D3D9Ex -> D3D11 zero-copy GPU shared texture (no CPU readback!)
		IDirect3DDevice9Ex *pDev9Ex = NULL;
		if ( SUCCEEDED( pDev9->QueryInterface( __uuidof( IDirect3DDevice9Ex ), (void **)&pDev9Ex ) ) && pDev9Ex )
		{
			HANDLE hShared = NULL;
			if ( SUCCEEDED( pDev9Ex->CreateTexture( desc.Width, desc.Height, 1, D3DUSAGE_RENDERTARGET, desc.Format, D3DPOOL_DEFAULT, &slot.pSharedTex9, &hShared ) ) &&
				 slot.pSharedTex9 && hShared )
			{
				if ( SUCCEEDED( slot.pSharedTex9->GetSurfaceLevel( 0, &slot.pSharedSurf9 ) ) && slot.pSharedSurf9 &&
					 SUCCEEDED( s_pD3D11Device->OpenSharedResource( hShared, __uuidof( ID3D11Texture2D ), (void **)&slot.pTex11 ) ) && slot.pTex11 )
				{
					pDev9Ex->CreateQuery( D3DQUERYTYPE_EVENT, &slot.pFlushQuery9 );
					slot.bShared = true;
				}
				else
				{
					if ( slot.pSharedSurf9 ) { slot.pSharedSurf9->Release(); slot.pSharedSurf9 = NULL; }
					if ( slot.pSharedTex9 ) { slot.pSharedTex9->Release(); slot.pSharedTex9 = NULL; }
					if ( slot.pTex11 ) { slot.pTex11->Release(); slot.pTex11 = NULL; }
				}
			}
			pDev9Ex->Release();
		}

		// Fallback path: CPU staging copy (only if -nod3d9ex or shared handle unsupported)
		if ( !slot.bShared )
		{
			if ( FAILED( pDev9->CreateOffscreenPlainSurface( desc.Width, desc.Height, desc.Format, D3DPOOL_SYSTEMMEM, &slot.pSysMem, NULL ) ) )
			{
				pDev9->Release();
				pSurf9->Release();
				return false;
			}

			D3D11_TEXTURE2D_DESC td = {};
			td.Width = desc.Width;
			td.Height = desc.Height;
			td.MipLevels = 1;
			td.ArraySize = 1;
			td.Format = dxgiFmt;
			td.SampleDesc.Count = 1;
			td.Usage = D3D11_USAGE_DEFAULT;
			td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			if ( FAILED( s_pD3D11Device->CreateTexture2D( &td, NULL, &slot.pTex11 ) ) )
			{
				slot.pSysMem->Release();
				slot.pSysMem = NULL;
				pDev9->Release();
				pSurf9->Release();
				return false;
			}
		}

		slot.width = desc.Width;
		slot.height = desc.Height;
		slot.d3d9Fmt = desc.Format;

		if ( !s_bLoggedBridgeMode )
		{
			Msg( "[VR] DX9->D3D11 OpenVR bridge initialized (%ux%u, mode=%s)\n",
				desc.Width, desc.Height, slot.bShared ? "ZeroCopy-SharedTexture" : "CPU-Fallback" );
			s_bLoggedBridgeMode = true;
		}
	}

	bool bCopied = false;
	if ( slot.bShared && slot.pSharedSurf9 )
	{
		// Single GPU-to-GPU blit (also hardware-resolves MSAA if needed)
		if ( SUCCEEDED( pDev9->StretchRect( pSurf9, NULL, slot.pSharedSurf9, NULL, D3DTEXF_NONE ) ) )
		{
			// Non-blocking flush of DX9 command buffer so GPU completes StretchRect before D3D11 reads it
			if ( slot.pFlushQuery9 )
			{
				slot.pFlushQuery9->Issue( D3DISSUE_END );
				slot.pFlushQuery9->GetData( NULL, 0, D3DGETDATA_FLUSH );
			}
			bCopied = true;
		}
	}
	else if ( slot.pSysMem )
	{
		IDirect3DSurface9 *pReadSurf = pSurf9;
		if ( desc.MultiSampleType != D3DMULTISAMPLE_NONE )
		{
			if ( !slot.pResolveRT )
			{
				pDev9->CreateRenderTarget( desc.Width, desc.Height, desc.Format, D3DMULTISAMPLE_NONE, 0, FALSE, &slot.pResolveRT, NULL );
			}
			if ( slot.pResolveRT && SUCCEEDED( pDev9->StretchRect( pSurf9, NULL, slot.pResolveRT, NULL, D3DTEXF_NONE ) ) )
			{
				pReadSurf = slot.pResolveRT;
			}
		}

		if ( SUCCEEDED( pDev9->GetRenderTargetData( pReadSurf, slot.pSysMem ) ) )
		{
			D3DLOCKED_RECT lr;
			if ( SUCCEEDED( slot.pSysMem->LockRect( &lr, NULL, D3DLOCK_READONLY ) ) )
			{
				s_pD3D11Context->UpdateSubresource( slot.pTex11, 0, NULL, lr.pBits, lr.Pitch, 0 );
				slot.pSysMem->UnlockRect();
				bCopied = true;
			}
		}
	}

	bool bOk = false;
	if ( bCopied )
	{
		vr::EColorSpace colorSpace = ( dxgiFmt == DXGI_FORMAT_R16G16B16A16_FLOAT ) ? vr::ColorSpace_Linear : vr::ColorSpace_Gamma;
		vr::Texture_t vrTex = { slot.pTex11, vr::TextureType_DirectX, colorSpace };
		if ( bOverlay )
		{
			if ( vr::VROverlay() && hOverlay != vr::k_ulOverlayHandleInvalid )
			{
				vr::VROverlay()->SetOverlayTextureBounds( hOverlay, &bounds );
				vr::VROverlay()->SetOverlayTexture( hOverlay, &vrTex );
				vr::VROverlay()->ShowOverlay( hOverlay );
			}
		}
		else if ( vr::VRCompositor() )
		{
			vr::EVRCompositorError compErr = vr::VRCompositor()->Submit( eEye, &vrTex, &bounds );
			if ( compErr != vr::VRCompositorError_None )
			{
				static bool s_bLoggedErr = false;
				if ( !s_bLoggedErr )
				{
					Warning( "[VR] OpenVR VRCompositor::Submit(eye=%d) failed: %d\n", (int)eEye, (int)compErr );
					s_bLoggedErr = true;
				}
			}
			else if ( !s_bLoggedFirstSubmit && eEye == vr::Eye_Right )
			{
				Msg( "[VR] First stereo frame submitted to SteamVR Compositor!\n" );
				s_bLoggedFirstSubmit = true;
			}
			if ( eEye == vr::Eye_Right )
			{
				vr::VRCompositor()->PostPresentHandoff();
			}
		}
		bOk = true;
	}

	// Mirror left eye live to the desktop window backbuffer (single cheap GPU StretchRect)
	if ( bMirrorToBackbuffer && !bOverlay )
	{
		IDirect3DSurface9 *pBackBuf = NULL;
		if ( SUCCEEDED( pDev9->GetBackBuffer( 0, 0, D3DBACKBUFFER_TYPE_MONO, &pBackBuf ) ) && pBackBuf )
		{
			pDev9->StretchRect( pSurf9, NULL, pBackBuf, NULL, D3DTEXF_LINEAR );
			pBackBuf->Release();
		}
	}

	pDev9->Release();
	pSurf9->Release();
	return bOk;
}
#endif

// --------------------------------------------------------------------
// Purpose: Set the current HMD pose as the zero pose
// --------------------------------------------------------------------
void CC_VR_Reset_Home_Pos( const CCommand& args )
{
	g_SourceVirtualReality.AcquireNewZeroPose();
}
static ConCommand vr_reset_home_pos("vr_reset_home_pos", CC_VR_Reset_Home_Pos, "Sets the current HMD position as the zero point" );


// --------------------------------------------------------------------
// Purpose: Reinitialize the IHeadtrack object
// --------------------------------------------------------------------
void CC_VR_Track_Reinit( const CCommand& args )
{
	if( g_SourceVirtualReality.ResetTracking() )
	{
		// Tracker can't be restarted: show a message, but don't quit.
		Warning("Can't reset HMD tracker");
	}
}
static ConCommand vr_track_reinit("vr_track_reinit", CC_VR_Track_Reinit, "Reinitializes HMD tracking" );


// Disable distortion processing altogether.
ConVar vr_distortion_enable ( "vr_distortion_enable", "1" );

// Disable distortion by changing the distortion texture itself, so that the rendering path is otherwise identical.
// This won't take effect until the texture is refresed.
ConVar vr_debug_nodistortion ( "vr_debug_nodistortion", "0" );

// Disable just the chromatic aberration correction in the distortion texture, to make undistort quality/artifacts
// easier to see and debug.  As above, won't take effect until the texture is refreshed.
ConVar vr_debug_nochromatic ( "vr_debug_nochromatic", "0" );

// Resolution of the undistort map.
static const int distortionTextureSize = 128;


void CC_vr_refresh_distortion_texture( const CCommand& args )
{
	g_SourceVirtualReality.RefreshDistortionTexture();
}
ConCommand vr_refresh_distortion_texture( "vr_refresh_distortion_texture", CC_vr_refresh_distortion_texture );

ConVar vr_use_offscreen_render_target( "vr_use_offscreen_render_target", "1", 0, "Use offscreen render target for pre-distorted scene in VR (required for OpenVR Compositor)" );
ConVar vr_max_rt_size( "vr_max_rt_size", "2048", FCVAR_ARCHIVE, "Maximum per-eye render target dimension for DX9->OpenVR bridge" );

// --------------------------------------------------------------------
// construction/destruction
// --------------------------------------------------------------------
CSourceVirtualReality::CSourceVirtualReality()
	: m_textureGeneratorLeft( vr::Eye_Left ),
	m_textureGeneratorRight( vr::Eye_Right )
{
	m_bActive = false;
	m_bShouldForceVRMode = false;
	m_bUsingOffscreenRenderTarget = true;
	m_pHmd = NULL;
	m_pExtDisplay = NULL;
	m_pChap = NULL;
	m_GuiOverlay = vr::k_ulOverlayHandleInvalid;
	m_bHaveValidPose = false;
	m_bPosesFetchedThisFrame = false;
	m_ZeroFromHeadPose.Identity();
}

CSourceVirtualReality::~CSourceVirtualReality()
{
}


// --------------------------------------------------------------------
// Purpose:
// --------------------------------------------------------------------
bool			CSourceVirtualReality::Connect( CreateInterfaceFn factory )
{
	if ( !factory )
		return false;

	if ( !BaseClass::Connect( factory ) )
		return false;

	if ( !g_pFullFileSystem )
	{
		Warning( "The head tracker requires the filesystem to run!\n" );
		return false;
	}

	return true;
}


// --------------------------------------------------------------------
// Purpose:
// --------------------------------------------------------------------
void			CSourceVirtualReality::Disconnect()
{
	BaseClass::Disconnect();
}


// --------------------------------------------------------------------
// Purpose:
// --------------------------------------------------------------------
void *			CSourceVirtualReality::QueryInterface( const char *pInterfaceName )
{
	CreateInterfaceFn factory = Sys_GetFactoryThis();	// This silly construction is necessary
	return factory( pInterfaceName, NULL );				// to prevent the LTCG compiler from crashing.
}


// --------------------------------------------------------------------
// Purpose:
// --------------------------------------------------------------------
InitReturnVal_t	CSourceVirtualReality::Init()
{
	InitReturnVal_t nRetVal = BaseClass::Init();
	if ( nRetVal != INIT_OK )
		return nRetVal;

	MathLib_Init( 2.2f, 2.2f, 0.0f, 2.0f );

#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
	if ( materials )
	{
		materials->AddReleaseFunc( VR_OnMaterialSystemRelease );
	}
#endif

	return INIT_OK;
}

void CSourceVirtualReality::RefreshDistortionTexture()
{
	// OpenVR Compositor performs lens distortion natively on the GPU;
	// legacy Oculus DK1 CPU distortion maps are no longer needed.
}


void CDistortionTextureRegen::RegenerateTextureBits( ITexture *pTexture, IVTFTexture *pVTFTexture, Rect_t *pSubRect )
{
	// only do this if we have an HMD
	if( !g_SourceVirtualReality.GetHmd() )
		return;

	unsigned short *imageData = (unsigned short*) pVTFTexture->ImageData( 0, 0, 0 );
	enum ImageFormat imageFormat = pVTFTexture->Format();
	if( imageFormat != IMAGE_FORMAT_RGBA16161616 )
	{
		return;
	}


	// we use different UVs for the full FB source texture
	float fUScale;
	float fUOffset;
	if( g_SourceVirtualReality.UsingOffscreenRenderTarget() )
	{
		fUScale = 1.f;
		fUOffset = 0.f;
	}
	else
	{
		fUScale = 0.5f;
		fUOffset = m_eEye == Eye_Left ? 0.f : 0.5f;
	}

	// optimize
	int width = pVTFTexture->Width();
	int height = pVTFTexture->Height();
	float fHeight = height;
	float fWidth = width;
	int x, y;
	for( y = 0; y < height; y++ )
	{
		for( x = 0; x < width; x++ )
		{
			int offset = 4 * ( x + y * width );
			assert( offset < width * height * 4 );

			float u = ( (float)x + 0.5f) / fWidth;
			float v = ( (float)y + 0.5f) / fHeight;

			DistortionCoordinates_t coords;
			if(!g_SourceVirtualReality.GetHmd()->ComputeDistortion( m_eEye, u, v, &coords ))
			{
				Warning("ComputeDistortion failed");
			}

			coords.rfRed[0] = Clamp( coords.rfRed[0], 0.f, 1.f ) * fUScale + fUOffset;
			coords.rfGreen[0] = Clamp( coords.rfGreen[0], 0.f, 1.f ) * fUScale + fUOffset;
			coords.rfBlue[0] = Clamp( coords.rfBlue[0], 0.f, 1.f ) * fUScale + fUOffset;

			if ( vr_debug_nodistortion.GetBool() )
			{
				coords.rfRed[0] = coords.rfGreen[0] = coords.rfBlue[0] = u * fUScale + fUOffset;
				coords.rfRed[1] = coords.rfGreen[1] = coords.rfBlue[1] = v;
			}

			if ( vr_debug_nochromatic.GetBool() )
			{
				coords.rfRed[0] = coords.rfBlue[0] = coords.rfGreen[0];
				coords.rfRed[1] = coords.rfBlue[1] = coords.rfGreen[1];
			}

			imageData[offset + 0] = (unsigned short)(Clamp( coords.rfRed[0], 0.f, 1.f ) * 65535.f );
			imageData[offset + 1] = (unsigned short)(Clamp( coords.rfRed[1], 0.f, 1.f ) * 65535.f );
			imageData[offset + 2] = (unsigned short)(Clamp( coords.rfBlue[0], 0.f, 1.f ) * 65535.f  );
			imageData[offset + 3] = (unsigned short)(Clamp( coords.rfBlue[1], 0.f, 1.f ) * 65535.f );
		}
	}
}


// --------------------------------------------------------------------
// Purpose:
// --------------------------------------------------------------------
void			CSourceVirtualReality::Shutdown()
{
#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
	if ( materials )
	{
		materials->RemoveReleaseFunc( VR_OnMaterialSystemRelease );
	}
	ShutdownDX9ToDX11Bridge();
#endif

	BaseClass::Shutdown();

	if( m_pHmd )
	{
		VR_Shutdown();
		m_pHmd = NULL;
	}

	m_pDistortionTextureLeft.Shutdown();
	m_pDistortionTextureRight.Shutdown();
}


// --------------------------------------------------------------------
// Purpose: Let the caller know if we're in VR mode
// --------------------------------------------------------------------
bool CSourceVirtualReality::ShouldRunInVR()
{
	return m_bActive && m_pHmd;
}


// --------------------------------------------------------------------
// Purpose: Returns true if there's an Hmd connected and everything
//			started up.
// --------------------------------------------------------------------
bool CSourceVirtualReality::IsHmdConnected()
{
	if ( m_pHmd )
		return true;

	// Lightweight non-launching check so flat-screen sessions never auto-start SteamVR
	return vr::VR_IsHmdPresent();
}


// --------------------------------------------------------------------
// Purpose: Let the caller know how big to make the window and where
//			to put it.
// --------------------------------------------------------------------
bool CSourceVirtualReality::GetDisplayBounds( VRRect_t *pRect )
{
	if( m_pHmd && m_pExtDisplay )
	{
		int32_t x = 0, y = 0;
		uint32_t width = 0, height = 0;
		m_pExtDisplay->GetWindowBounds( &x, &y, &width, &height );
		if ( width >= 320 && height >= 240 )
		{
			pRect->nX = x;
			pRect->nY = y;
			pRect->nWidth = width;
			pRect->nHeight = height;
			return true;
		}
	}
	return false;
}

// --------------------------------------------------------------------
// Purpose: Allocates the pre-distortion render targets.
// --------------------------------------------------------------------
void CSourceVirtualReality::CreateRenderTargets( IMaterialSystem *pMaterialSystem )
{
	if( !m_pHmd || !m_bActive )
		return;

	g_StereoGuiTexture.Init( materials->CreateNamedRenderTargetTextureEx2(
		"_rt_gui",
		640, 480, RT_SIZE_OFFSCREEN,
		materials->GetBackBufferFormat(),
		MATERIAL_RT_DEPTH_SHARED,
		TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT,
		CREATERENDERTARGETFLAGS_HDR )
		);

	if( UsingOffscreenRenderTarget() )
	{
		uint32_t nWidth = 1280, nHeight = 1280;
		m_pHmd->GetRecommendedRenderTargetSize( &nWidth, &nHeight );
		uint32_t nMaxDim = (uint32_t)Clamp( vr_max_rt_size.GetInt(), 512, 4096 );
		if ( nWidth > nMaxDim || nHeight > nMaxDim )
		{
			float flScale = (float)nMaxDim / (float)Max( nWidth, nHeight );
			nWidth = Max( 256u, (uint32_t)( nWidth * flScale ) );
			nHeight = Max( 256u, (uint32_t)( nHeight * flScale ) );
		}

		m_pPredistortRT.Init( pMaterialSystem->CreateNamedRenderTargetTextureEx2(
			"_rt_vr_predistort",
			nWidth, nHeight, RT_SIZE_LITERAL,
			IMAGE_FORMAT_RGBA8888,
			MATERIAL_RT_DEPTH_SEPARATE,
			TEXTUREFLAGS_RENDERTARGET |TEXTUREFLAGS_NOMIP/*TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT */,
			0 ) );

		//TODO: Figure out what I really want for the depth texture format
		m_pPredistortRTDepth.Init( pMaterialSystem->CreateNamedRenderTargetTextureEx2( "_rt_vr_predistort_depth", nWidth, nHeight,
			RT_SIZE_LITERAL, IMAGE_FORMAT_NV_DST24, MATERIAL_RT_DEPTH_NONE,
			TEXTUREFLAGS_CLAMPS | TEXTUREFLAGS_CLAMPT |TEXTUREFLAGS_NOMIP,
			0 ) );
	}

}

void CSourceVirtualReality::ShutdownRenderTargets()
{
#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
	ShutdownDX9ToDX11Bridge();
#endif
	g_StereoGuiTexture.Shutdown();
	m_pPredistortRT.Shutdown();
	m_pPredistortRTDepth.Shutdown();
}


// Returns the (possibly overridden) framebuffer size for render target sizing.
void CSourceVirtualReality::GetRenderTargetFrameBufferDimensions( int & nWidth, int & nHeight )
{
	if( m_pHmd && UsingOffscreenRenderTarget() )
	{

		uint32_t w, h;
		m_pHmd->GetRecommendedRenderTargetSize( &w, &h );
		nWidth = w;
		nHeight = h;
	}
	else
	{
		// this will cause material system to fall back to the
		// actual size of the frame buffer
		nWidth = nHeight = 0;
	}
}


// --------------------------------------------------------------------
// Purpose: fetches the render target for the specified eye
// --------------------------------------------------------------------
ITexture *CSourceVirtualReality::GetRenderTarget( ISourceVirtualReality::VREye eEye, ISourceVirtualReality::EWhichRenderTarget eWhich )
{
	// we don't use any render targets if distortion is disabled
	// Just let the game render to the frame buffer.
	if( !vr_distortion_enable.GetBool() )
		return NULL;

	if( !m_bActive || !m_pHmd )
		return NULL;

	if( !UsingOffscreenRenderTarget() )
		return NULL;

	switch( eWhich )
	{
	case ISourceVirtualReality::RT_Color:
		return m_pPredistortRT;

	case ISourceVirtualReality::RT_Depth:
		return m_pPredistortRTDepth;
	}
	return NULL;
}

vr::Hmd_Eye SourceEyeToHmdEye( ISourceVirtualReality::VREye eEye )
{
	if( eEye == ISourceVirtualReality::VREye_Left )
		return vr::Eye_Left;
	else
		return vr::Eye_Right;
}


// --------------------------------------------------------------------
// Purpose: Let the caller know if we're in VR mode
// --------------------------------------------------------------------
void CSourceVirtualReality::GetViewportBounds( VREye eEye, int *pnX, int *pnY, int *pnWidth, int *pnHeight )
{
	if( !m_pHmd || !m_bActive )
	{
		*pnWidth = 0;
		*pnHeight = 0;
		return;
	}

	// if there are textures, use those
	if( m_pPredistortRT && vr_distortion_enable.GetBool() )
	{
		if( pnX && pnY )
		{
			*pnX = 0;
			*pnY = 0;
		}
		*pnWidth = m_pPredistortRT->GetActualWidth();
		*pnHeight = m_pPredistortRT->GetActualHeight();
	}
	else
	{
		uint32_t w = 1024, h = 1024;
		m_pHmd->GetRecommendedRenderTargetSize( &w, &h );
		if( pnX && pnY )
		{
			*pnX = 0;
			*pnY = 0;
		}
		*pnWidth = w;
		*pnHeight = h;
	}
}


// --------------------------------------------------------------------
// Purpose: Returns the current pose
// --------------------------------------------------------------------
VMatrix CSourceVirtualReality::GetMideyePose()
{
	return m_ZeroFromHeadPose;
}

// ----------------------------------------------------------------------
// Purpose: Create a 4x4 projection transform from eye projection and distortion parameters
// ----------------------------------------------------------------------
inline static void ComposeProjectionTransform(float fLeft, float fRight, float fTop, float fBottom, float zNear, float zFar, float fovScale, VMatrix *pmProj )
{
	/*if( fovScale != 1.0f  && fovScale > 0.f )
	{
		float fFovScaleAdjusted = tan( atan( fTop  ) / fovScale ) / fTop;
		fRight *= fFovScaleAdjusted;
		fLeft *= fFovScaleAdjusted;
		fTop *= fFovScaleAdjusted;
		fBottom *= fFovScaleAdjusted;
	}*/

	float idx = 1.0f / (fRight - fLeft);
	float idy = 1.0f / (fBottom - fTop);
	float idz = 1.0f / (zFar - zNear);
	float sx =  fRight + fLeft;
	float sy =  fBottom + fTop;

	float (*p)[4] = pmProj->m;
	p[0][0] = 2*idx; p[0][1] = 0;     p[0][2] = sx*idx;    p[0][3] = 0;
	p[1][0] = 0;     p[1][1] = 2*idy; p[1][2] = sy*idy;    p[1][3] = 0;
	p[2][0] = 0;     p[2][1] = 0;     p[2][2] = -zFar*idz; p[2][3] = -zFar*zNear*idz;
	p[3][0] = 0;     p[3][1] = 0;     p[3][2] = -1.0f;     p[3][3] = 0;
}


// ----------------------------------------------------------------------
// Purpose: Computes and returns the projection matrix for the eye
// ----------------------------------------------------------------------
bool CSourceVirtualReality::GetEyeProjectionMatrix ( VMatrix *pResult, VREye eEye, float zNear, float zFar, float fovScale )
{
	Assert ( pResult != NULL );
	if( !pResult || !m_pHmd || !m_bActive )
		return false;

	float fLeft, fRight, fTop, fBottom;
	m_pHmd->GetProjectionRaw( SourceEyeToHmdEye( eEye ), &fLeft, &fRight, &fTop, &fBottom );

	ComposeProjectionTransform( fLeft, fRight, fTop, fBottom, zNear, zFar, fovScale, pResult );
	return true;
}


// ----------------------------------------------------------------------
// Purpose: Returns the mid eye from left/right eye part of the view
// matrix transform chain.
// ----------------------------------------------------------------------
VMatrix CSourceVirtualReality::GetMidEyeFromEye( VREye eEye )
{
	if( m_pHmd )
	{
		vr::HmdMatrix34_t matMidEyeFromEye = m_pHmd->GetEyeToHeadTransform( SourceEyeToHmdEye( eEye ) );
		return OpenVRToSourceCoordinateSystem( VMatrixFrom34( matMidEyeFromEye.m ) );
	}
	else
	{
		VMatrix mat;
		mat.Identity();
		return mat;
	}
}

// returns the adapter index to use for VR mode
int CSourceVirtualReality::GetVRModeAdapter()
{
	if ( !IsHmdConnected() )
		return -1;

	if ( m_pHmd )
	{
		int32_t nAdapter = m_pHmd->GetD3D9AdapterIndex();
		if ( nAdapter >= 0 )
			return nAdapter;
	}

	// Modern SteamVR Direct Mode has no separate Windows D3D9 monitor adapter;
	// our DX9->D3D11 OpenVR compositor bridge works on the primary adapter (0).
	return 0;
}

bool CSourceVirtualReality::WillDriftInYaw()
{
	if( m_pHmd )
		return m_pHmd->GetBoolTrackedDeviceProperty( vr::k_unTrackedDeviceIndex_Hmd, Prop_WillDriftInYaw_Bool );
	else
		return false;
}

void CSourceVirtualReality::AcquireNewZeroPose()
{
	// just let the next tracker update re-zero us
	if( m_pChap )
		m_pChap->ResetZeroPose(TrackingUniverseSeated);
}

bool CSourceVirtualReality::SampleTrackingState ( float PlayerGameFov, float fPredictionSeconds )
{
	if( !m_pHmd || !m_bActive )
		return false;
	vr::VREvent_t event;
	while( m_pHmd->PollNextEvent( &event, sizeof( event ) ) )
	{
		//ProcessVREvent( event );
	}
	vr::TrackedDevicePose_t m_rTrackedDevicePose[ vr::k_unMaxTrackedDeviceCount ];
	memset( m_rTrackedDevicePose, 0, sizeof( m_rTrackedDevicePose ) );
	if ( vr::VRCompositor() && !m_bPosesFetchedThisFrame )
	{
		vr::VRCompositor()->WaitGetPoses( m_rTrackedDevicePose, vr::k_unMaxTrackedDeviceCount, NULL, 0 );
		m_bPosesFetchedThisFrame = true;
	}
	// If tracker can't return a pose (it's possibly recalibrating itself)
	// then we will freeze tracking at its current state, rather than
	// snapping it back to the zero position
	vr::TrackedDevicePose_t pose = m_rTrackedDevicePose[ vr::k_unTrackedDeviceIndex_Hmd ];

	if ( pose.bPoseIsValid )
	{
		m_bHaveValidPose = true;
	}
	else if ( m_pHmd->IsTrackedDeviceConnected( k_unTrackedDeviceIndex_Hmd ) )
	{
		float fSecondsSinceLastVsync = 0.0f;
		m_pHmd->GetTimeSinceLastVsync( &fSecondsSinceLastVsync, NULL );

		float fDisplayFreq = m_pHmd->GetFloatTrackedDeviceProperty( vr::k_unTrackedDeviceIndex_Hmd,
		                                                            vr::Prop_DisplayFrequency_Float );
		float fFrameDuration = ( fDisplayFreq > 1.0f ) ? ( 1.0f / fDisplayFreq ) : ( 1.0f / 90.0f );
		float fPredictedSecondsFromNow = fFrameDuration - fSecondsSinceLastVsync
		                                 + m_pHmd->GetFloatTrackedDeviceProperty( vr::k_unTrackedDeviceIndex_Hmd,
		                                                                          vr::Prop_SecondsFromVsyncToPhotons_Float );

		// Use Seated here because everything using this interface or older is expecting a seated experience
		m_pHmd->GetDeviceToAbsoluteTrackingPose( vr::TrackingUniverseSeated, fPredictedSecondsFromNow, &pose, 1 );

		m_bHaveValidPose = pose.bPoseIsValid;
	}
	else
	{
		m_bHaveValidPose = false;
	}

	if( !m_bHaveValidPose )
		return false;

	m_ZeroFromHeadPose = OpenVRToSourceCoordinateSystem( VMatrixFrom34( pose.mDeviceToAbsoluteTracking.m ) );

	return true;
}
#include "togl/rendermechanism.h"


// ----------------------------------------------------------------------
// Purpose: Performs the distortion required for the HMD display
// ----------------------------------------------------------------------
bool CSourceVirtualReality::DoDistortionProcessing ( VREye eEye )
{
	if( !ShouldRunInVR() )
		return false;
	if ( !vr_distortion_enable.GetBool() )
	{
		return false;
	}

	CMatRenderContextPtr pRenderContext( materials );

	IMaterial	*pDistortMaterial;
	ITexture *pDistortTexture;
	
	if( eEye == VREye_Left )
		pDistortMaterial = m_DistortLeftMaterial;
	else
		pDistortMaterial = m_DistortRightMaterial;
	if( eEye == VREye_Left )
		pDistortTexture = m_pDistortionTextureLeft;
	else
		pDistortTexture = m_pDistortionTextureRight;

	if( !UsingOffscreenRenderTarget() )
	{
		// copy the frame buffer to the source texture
		ITexture	*pFullFrameFB1 = materials->FindTexture( "_rt_FullFrameFB1", TEXTURE_GROUP_RENDER_TARGET );
		if( !pFullFrameFB1 )
			return false;

		Rect_t	r;
		r.x = !eEye?0:640;
		r.y = 0;
		r.width = 640;
		r.height = 480;
		this->GetViewportBounds( eEye, &r.x, &r.y, &r.width, &r.height );
		pRenderContext->CopyRenderTargetToTextureEx( pFullFrameFB1, 0, &r, &r );
	}

	// This is where we are rendering to
	uint32_t x, y, w, h;
		x = !eEye?0:640;
		y = 0;
		w = 640;
		h = 480;
	//m_pExtDisplay->GetEyeOutputViewport( SourceEyeToHmdEye( eEye ), &x, &y, &w, &h );

//	pRenderContext->DrawScreenSpaceRectangle (	pDistortMaterial,
//		x, y, w, h,
//		0, 0, distortionTextureSize-1,distortionTextureSize-1,distortionTextureSize,distortionTextureSize);

#if defined( DX_TO_GL_ABSTRACTION )
	static int id = -1;
	id = materials->GetShaderAPIGLTexture(m_pPredistortRT,0,0);

	static int last_tex[2] = {-1, -1};
	if(id > 0)
		last_tex[eEye != VREye_Left] = id;
	const vr::VRTextureBounds_t bounds = { 0.0f, 1.0f, 1.0f, 0.0f };
	vr::Texture_t eyeTexture = {(void*)(uintptr_t)last_tex[eEye != VREye_Left], vr::TextureType_OpenGL, vr::ColorSpace_Gamma };
	if(last_tex[eEye != VREye_Left] <= 0)
		return true;
	materials->Flush();
	glFinish();
	vr::VRCompositor()->Submit(SourceEyeToHmdEye( eEye ), &eyeTexture, &bounds );
#elif defined( _WIN32 )
	if ( !m_pPredistortRT.IsValid() )
		return false;
	// Never touch raw D3D9 device while queued render thread is still winding down
	if ( materials->GetThreadMode() != MATERIAL_SINGLE_THREADED )
		return false;

	pRenderContext->Flush( false );
	const vr::VRTextureBounds_t bounds = { 0.0f, 0.0f, 1.0f, 1.0f };
	SubmitDX9TextureToOpenVR( m_pPredistortRT, ( eEye == VREye_Left ) ? 0 : 1, SourceEyeToHmdEye( eEye ), false, 0, bounds, ( eEye == VREye_Left ) );
	if ( eEye == VREye_Right )
	{
		m_bPosesFetchedThisFrame = false;
	}
#endif

	return true;
}


// --------------------------------------------------------------------
// Pastes the HUD directly onto the backbuffer / render target, including
// applying the undistort.
// --------------------------------------------------------------------
bool CSourceVirtualReality::CompositeHud ( VREye eEye, float ndcHudBounds[4], bool bDoUndistort, bool bBlackout, bool bTranslucent )
{
	// run away if we're not doing VR at all
	if ( ! ShouldRunInVR() )
		return false;

#if defined( _WIN32 ) && !defined( DX_TO_GL_ABSTRACTION )
	if ( eEye == VREye_Left && g_StereoGuiTexture.IsValid() && materials->GetThreadMode() == MATERIAL_SINGLE_THREADED )
	{
		CMatRenderContextPtr pRenderContext( materials );
		pRenderContext->Flush( false );
		const vr::VRTextureBounds_t bounds = { 0.0f, 0.0f, 1.0f, 1.0f };
		SubmitDX9TextureToOpenVR( g_StereoGuiTexture, 2, vr::Eye_Left, true, m_GuiOverlay, bounds, false );
	}
	return true;
#else
	bDoUndistort = bDoUndistort && vr_distortion_enable.GetBool();

	IMaterial *pDistortHUDMaterial = ( eEye == VREye_Left ) ? m_DistortHUDLeftMaterial : m_DistortHUDRightMaterial;
	if ( pDistortHUDMaterial )
	{
		pDistortHUDMaterial->SetMaterialVarFlag( MATERIAL_VAR_TRANSLUCENT, ! bBlackout );
		float huduvs[4];
		huduvs[0] = ndcHudBounds[0] * 0.5 + 0.5;
		huduvs[1] = ndcHudBounds[1] * 0.5 + 0.5;
		huduvs[2] = ndcHudBounds[2] * 0.5 + 0.5;
		huduvs[3] = ndcHudBounds[3] * 0.5 + 0.5;
		IMaterialVar *pVar = pDistortHUDMaterial->FindVar( "$distortbounds", NULL );
		if ( pVar ) pVar->SetVecValue( huduvs, 4 );
		pVar = pDistortHUDMaterial->FindVar( "$hudtranslucent", NULL );
		if ( pVar ) pVar->SetIntValue( bTranslucent );
		pVar = pDistortHUDMaterial->FindVar( "$hudundistort", NULL );
		if ( pVar ) pVar->SetIntValue( bDoUndistort );
	}

	int id = materials->GetShaderAPIGLTexture(g_StereoGuiTexture,0,0);
	vr::Texture_t guiTexture = {(void*)(uintptr_t)id, vr::TextureType_OpenGL, vr::ColorSpace_Gamma };
	const vr::VRTextureBounds_t bounds = { 0.0f, 1.0f, 1.0f, 0.0f };
	vr::VROverlay()->SetOverlayTextureBounds(m_GuiOverlay, &bounds);
	vr::VROverlay()->SetOverlayTexture(m_GuiOverlay, &guiTexture);
	return true;
#endif
}


bool CSourceVirtualReality::EnsureOpenVRInited()
{
	if( m_pHmd )
		return true;

	return StartTracker();
}

bool CSourceVirtualReality::StartTracker()
{
	Assert( m_pHmd == NULL );

	if ( !vr::VR_IsRuntimeInstalled() )
	{
		Warning( "[VR] SteamVR / OpenVR runtime is not installed.\n" );
		return false;
	}

	// Initialize SteamVR
	vr::HmdError err = vr::VRInitError_None;
	m_pHmd = vr::VR_Init( &err, vr::VRApplication_Scene );
	if( err != vr::VRInitError_None || !m_pHmd )
	{
		Warning( "[VR] Unable to initialize HMD tracker. Error %d (%s)\n", err, vr::VR_GetVRInitErrorAsEnglishDescription( err ) );
		if ( err == vr::VRInitError_IPC_NamespaceUnavailable )
		{
			Warning( "[VR] SteamVR IPC unavailable (310): make sure SteamVR is running before launching hl2.exe, and both SteamVR and hl2.exe run with the same privileges (both non-Admin or both Admin).\n" );
		}
		m_pHmd = NULL;
		return false;
	}
	m_pExtDisplay = vr::VRExtendedDisplay();
	m_pChap = vr::VRChaperone();

	if( !vr::VRCompositor() )
	{
		Msg("[VR] Compositor initialization failed. See log file for details\n");
	}
	if ( vr::VROverlay() )
	{
		vr::VROverlay()->CreateOverlay("GuiOverlayKey", "GuiOverlay", &m_GuiOverlay);
		vr::VROverlay()->SetOverlayWidthInMeters( m_GuiOverlay, 2.2f );
		vr::HmdMatrix34_t overlayMat = {
			1.0f, 0.0f, 0.0f,  0.0f,
			0.0f, 1.0f, 0.0f,  0.0f,
			0.0f, 0.0f, 1.0f, -2.0f
		};
		vr::VROverlay()->SetOverlayTransformAbsolute( m_GuiOverlay, vr::TrackingUniverseSeated, &overlayMat );
		// Keep hidden until CompositeHud actually uploads a GUI texture
		vr::VROverlay()->HideOverlay(m_GuiOverlay);
	}
	if ( m_pChap )
	{
		m_pChap->ResetZeroPose(TrackingUniverseSeated);
	}

	Msg( "[VR] OpenVR initialized successfully.\n" );
	m_bHaveValidPose = false;
	m_bPosesFetchedThisFrame = false;
	m_ZeroFromHeadPose.Identity();

	return true;
}

void CSourceVirtualReality::StopTracker()
{
	if ( m_pHmd )
	{
		VR_Shutdown();
		m_pHmd = NULL;
	}
}

bool CSourceVirtualReality::ResetTracking()
{
	StopTracker();
	return StartTracker();
}


bool CSourceVirtualReality::Activate()
{
	// Reuse existing OpenVR session instead of shutting down and restarting SteamVR
	if( !EnsureOpenVRInited() )
		return false;

	m_bActive = true;
	m_bPosesFetchedThisFrame = false;
	m_bUsingOffscreenRenderTarget = vr_use_offscreen_render_target.GetBool();

	m_InWorldUIMaterial.Init( "vgui/inworldui", "Other" );
	m_InWorldUIOpaqueMaterial.Init( "vgui/inworldui_opaque", "Other" );
	m_blackMaterial.Init( "vgui/black", "Other" );

	Msg( "[VR] SourceVR activated (offscreenRT=%d).\n", m_bUsingOffscreenRenderTarget ? 1 : 0 );
	return true;
}


void CSourceVirtualReality::Deactivate()
{
	m_bActive = false;
	m_bShouldForceVRMode = false;
	m_bPosesFetchedThisFrame = false;
	if ( vr::VROverlay() && m_GuiOverlay != vr::k_ulOverlayHandleInvalid )
	{
		vr::VROverlay()->HideOverlay( m_GuiOverlay );
	}

	m_warpMaterial.Shutdown();
	m_DistortLeftMaterial.Shutdown();
	m_DistortRightMaterial.Shutdown();
	m_DistortHUDLeftMaterial.Shutdown();
	m_DistortHUDRightMaterial.Shutdown();
	m_InWorldUIMaterial.Shutdown();
	m_InWorldUIOpaqueMaterial.Shutdown();
	m_blackMaterial.Shutdown();
}

bool CSourceVirtualReality::ShouldForceVRMode()
{
	return m_bShouldForceVRMode;
}

void CSourceVirtualReality::SetShouldForceVRMode()
{
	m_bShouldForceVRMode = true;
}

static inline float ApplyDeadzone( float v, float dz = 0.18f )
{
	return ( fabsf( v ) < dz ) ? 0.0f : v;
}

bool CSourceVirtualReality::GetControllerInput( VRControllerInput_t *pOut )
{
	if ( !pOut )
		return false;
	memset( pOut, 0, sizeof( *pOut ) );
	if ( !m_pHmd || !m_bActive )
		return false;

	bool bAny = false;
	vr::TrackedDeviceIndex_t leftIdx = m_pHmd->GetTrackedDeviceIndexForControllerRole( vr::TrackedControllerRole_LeftHand );
	vr::TrackedDeviceIndex_t rightIdx = m_pHmd->GetTrackedDeviceIndexForControllerRole( vr::TrackedControllerRole_RightHand );
	vr::VRControllerState_t st;

	if ( leftIdx != vr::k_unTrackedDeviceIndexInvalid && m_pHmd->GetControllerState( leftIdx, &st, sizeof( st ) ) )
	{
		bAny = true;
		pOut->flMoveX = ApplyDeadzone( st.rAxis[0].x );
		pOut->flMoveY = ApplyDeadzone( st.rAxis[0].y );
		if ( st.rAxis[1].x > 0.5f ) pOut->nButtons |= 64; // Sprint
		if ( st.ulButtonPressed & vr::ButtonMaskFromId( vr::k_EButton_Grip ) ) pOut->nButtons |= 16; // Duck
	}

	if ( rightIdx != vr::k_unTrackedDeviceIndexInvalid && m_pHmd->GetControllerState( rightIdx, &st, sizeof( st ) ) )
	{
		bAny = true;
		pOut->flTurnX = ApplyDeadzone( st.rAxis[0].x );
		pOut->flRightAxisY = ApplyDeadzone( st.rAxis[0].y );
		if ( st.rAxis[1].x > 0.5f ) pOut->nButtons |= 1; // Attack
		if ( st.ulButtonPressed & vr::ButtonMaskFromId( vr::k_EButton_Grip ) ) pOut->nButtons |= 2; // Attack2
		if ( st.ulButtonPressed & vr::ButtonMaskFromId( vr::k_EButton_A ) ) pOut->nButtons |= 4; // Use
		if ( st.ulButtonPressed & vr::ButtonMaskFromId( vr::k_EButton_ApplicationMenu ) ) pOut->nButtons |= 32; // Reload
		if ( pOut->flRightAxisY > 0.65f ) pOut->nButtons |= 8; // Jump
		else if ( pOut->flRightAxisY < -0.65f ) pOut->nButtons |= 16; // Duck
	}

	return bAny;
}

static VMatrix OpenVRToSourceCoordinateSystem(const VMatrix& vortex)
{
	const float inchesPerMeter = (float)(39.3700787);

	// From Vortex: X=right, Y=up, Z=backwards, scale is meters.
	// To Source: X=forwards, Y=left, Z=up, scale is inches.
	//
	// s_from_v = [ 0 0 -1 0
	//             -1 0 0 0
	//              0 1 0 0
	//              0 0 0 1];
	//
	// We want to compute vmatrix = s_from_v * vortex * v_from_s; v_from_s = s_from_v'
	// Given vortex =
	// [00    01    02    03
	//  10    11    12    13
	//  20    21    22    23
	//  30    31    32    33]
	//
	// s_from_v * vortex * s_from_v' =
	//  22    20   -21   -23
	//  02    00   -01   -03
	// -12   -10    11    13
	// -32   -30    31    33
	//
	const vec_t (*v)[4] = vortex.m;
	VMatrix result(
		v[2][2],  v[2][0], -v[2][1], -v[2][3] * inchesPerMeter,
		v[0][2],  v[0][0], -v[0][1], -v[0][3] * inchesPerMeter,
		-v[1][2], -v[1][0],  v[1][1],  v[1][3] * inchesPerMeter,
		-v[3][2], -v[3][0],  v[3][1],  v[3][3]);

	return result;
}

static VMatrix VMatrixFrom44(const float v[4][4])
{
	return VMatrix(
		v[0][0], v[0][1], v[0][2], v[0][3],
		v[1][0], v[1][1], v[1][2], v[1][3],
		v[2][0], v[2][1], v[2][2], v[2][3],
		v[3][0], v[3][1], v[3][2], v[3][3]);
}

static VMatrix VMatrixFrom34(const float v[3][4])
{
	return VMatrix(
		v[0][0], v[0][1], v[0][2], v[0][3],
		v[1][0], v[1][1], v[1][2], v[1][3],
		v[2][0], v[2][1], v[2][2], v[2][3],
		0,       0,       0,       1       );
}

static VMatrix VMatrixFrom33(const float v[3][3])
{
	return VMatrix(
		v[0][0], v[0][1], v[0][2], 0,
		v[1][0], v[1][1], v[1][2], 0,
		v[2][0], v[2][1], v[2][2], 0,
		0,       0,       0,       1);
}
