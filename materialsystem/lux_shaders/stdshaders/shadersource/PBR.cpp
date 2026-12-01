//========= Sauce Engine — Native PBR Shader (DX9 SM3.0 / LUX) =============//
//
// Purpose: Physically Based Rendering shader supporting MRAO (Metalness,
//          Roughness, Ambient Occlusion), Cook-Torrance GGX BRDF, cubemap
//          IBL with roughness-driven mip sampling, emission, and Parallax
//          Occlusion Mapping on both brushes (RNM lightmaps) and models.
//
//==========================================================================//

#include "../cpp_lux_shared.h"

#include "lux_brush_vs30.inc"
#include "lux_model_bump_vs30.inc"
#include "lux_pbr_brush_ps30.inc"
#include "lux_pbr_model_ps30.inc"

DEFINE_FALLBACK_SHADER( PBR_DX9, PBR )
DEFINE_FALLBACK_SHADER( LUX_PBR, PBR )

BEGIN_VS_SHADER( PBR, "Sauce Engine Physically Based Rendering Shader (MRAO / GGX / IBL / POM)" )
SHADER_INFO_GEOMETRY( "Brushes ($model 0) and Models ($model 1)." )
SHADER_INFO_USAGE( "Use $basetexture, $bumpmap, $mraotexture, $emissiontexture, $envmap, $parallax." )
SHADER_INFO_LIMITATIONS( "Requires Direct3D 9 Shader Model 3.0." )
SHADER_INFO_PERFORMANCE( "Fast SM3.0 single-pass PBR." )
SHADER_INFO_FALLBACK( "Falls back to Wireframe below DX90." )
SHADER_INFO_WEBLINKS( WEBLINK_VDC )
SHADER_INFO_D3D( LUX_SHADERINFO_SM30 )

BEGIN_SHADER_PARAMS
	SHADER_PARAM( BUMPMAP, SHADER_PARAM_TYPE_TEXTURE, "", "Tangent-space normal map (linear)" )
	SHADER_PARAM( BUMPFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Frame number for $bumpmap" )
	SHADER_PARAM( MRAOTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Packed MRAO texture: R=Metalness, G=Roughness, B=AO, A=Height" )
	SHADER_PARAM( MRAOFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Frame number for $mraotexture" )
	SHADER_PARAM( MRAOSCALE, SHADER_PARAM_TYPE_FLOAT, "1.0", "Global multiplier for MRAO texture channels" )
	SHADER_PARAM( EMISSIONTEXTURE, SHADER_PARAM_TYPE_TEXTURE, "", "Emissive RGB texture (sRGB)" )
	SHADER_PARAM( EMISSIONFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Frame number for $emissiontexture" )
	SHADER_PARAM( EMISSIONSCALE, SHADER_PARAM_TYPE_COLOR, "[1 1 1]", "Emissive color/intensity multiplier" )
	SHADER_PARAM( ENVMAP, SHADER_PARAM_TYPE_TEXTURE, "", "Cubemap texture for IBL specular reflections" )
	SHADER_PARAM( ENVMAPFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Frame number for $envmap" )
	SHADER_PARAM( ENVMAPTINT, SHADER_PARAM_TYPE_COLOR, "[1 1 1]", "IBL cubemap tint" )
	SHADER_PARAM( METALNESS, SHADER_PARAM_TYPE_FLOAT, "-1.0", "Scalar metalness override/multiplier [0..1]" )
	SHADER_PARAM( ROUGHNESS, SHADER_PARAM_TYPE_FLOAT, "-1.0", "Scalar roughness override/multiplier [0..1]" )
	SHADER_PARAM( AO, SHADER_PARAM_TYPE_FLOAT, "1.0", "Ambient occlusion strength [0..1]" )
	SHADER_PARAM( PARALLAX, SHADER_PARAM_TYPE_BOOL, "0", "Enable Parallax Occlusion Mapping (height in MRAO.a or BumpMap.a)" )
	SHADER_PARAM( PARALLAXDEPTH, SHADER_PARAM_TYPE_FLOAT, "0.04", "Parallax occlusion raymarch depth" )
	SHADER_PARAM( PARALLAXCENTER, SHADER_PARAM_TYPE_FLOAT, "0.5", "Parallax occlusion reference height" )
	SHADER_PARAM( MODEL, SHADER_PARAM_TYPE_BOOL, "0", "Enable model/prop vertex pipeline (skinning + 4 dynamic lights)" )
END_SHADER_PARAMS

SHADER_INIT_PARAMS()
{
	if ( GetBool( MODEL ) )
	{
		SetFlag( MATERIAL_VAR_MODEL );
	}
	if ( HasFlag( MATERIAL_VAR_MODEL ) )
	{
		SetBool( MODEL, true );
		SetFlag2( MATERIAL_VAR2_SUPPORTS_HW_SKINNING );
		SetFlag2( MATERIAL_VAR2_LIGHTING_VERTEX_LIT );
		SetFlag2( MATERIAL_VAR2_NEEDS_TANGENT_SPACES );
	}
	else
	{
		SetFlag2( MATERIAL_VAR2_LIGHTING_LIGHTMAP );
		SetFlag2( MATERIAL_VAR2_LIGHTING_BUMPED_LIGHTMAP );
		SetFlag2( MATERIAL_VAR2_NEEDS_TANGENT_SPACES );
	}

	DefaultFloat( MRAOSCALE, 1.0f );
	DefaultFloat( METALNESS, -1.0f );
	DefaultFloat( ROUGHNESS, -1.0f );
	DefaultFloat( AO, 1.0f );
	DefaultFloat( PARALLAXDEPTH, 0.04f );
	DefaultFloat( PARALLAXCENTER, 0.5f );
	DefaultFloat3( EMISSIONSCALE, 1.0f, 1.0f, 1.0f );
	DefaultFloat3( ENVMAPTINT, 1.0f, 1.0f, 1.0f );
}

SHADER_FALLBACK
{
	if ( g_pHardwareConfig->GetDXSupportLevel() < 90 )
		return "Wireframe";
	return 0;
}

SHADER_INIT
{
	if ( IsDefined( BaseTexture ) )
		LoadTexture( BaseTexture, TEXTUREFLAGS_SRGB );
	if ( IsDefined( BUMPMAP ) )
		LoadBumpMap( BUMPMAP );
	if ( IsDefined( MRAOTEXTURE ) )
		LoadTexture( MRAOTEXTURE, 0 );
	if ( IsDefined( EMISSIONTEXTURE ) )
		LoadTexture( EMISSIONTEXTURE, TEXTUREFLAGS_SRGB );
	if ( IsDefined( ENVMAP ) )
		LoadCubeMap( ENVMAP, IsHDREnabled() ? 0 : TEXTUREFLAGS_SRGB );
}

SHADER_DRAW
{
	bool bIsModel     = HasFlag( MATERIAL_VAR_MODEL ) || GetBool( MODEL );
	bool bHasBump     = IsTextureLoaded( BUMPMAP );
	bool bHasMRAO     = IsTextureLoaded( MRAOTEXTURE );
	bool bHasEmiss    = IsTextureLoaded( EMISSIONTEXTURE );
	bool bHasEnvMap   = IsTextureLoaded( ENVMAP );
	bool bParallax    = GetBool( PARALLAX ) && ( bHasMRAO || bHasBump );
	bool bAlphaTest   = HasFlag( MATERIAL_VAR_ALPHATEST );
	bool bTranslucent = HasFlag( MATERIAL_VAR_TRANSLUCENT );

	if ( IsSnapshotting() )
	{
		SetInitialShadowState();

		if ( bAlphaTest )
		{
			pShaderShadow->EnableAlphaTest( true );
			float flRef = IsDefined( AlphaTestReference ) ? GetFloat( AlphaTestReference ) : 0.5f;
			pShaderShadow->AlphaFunc( SHADER_ALPHAFUNC_GEQUAL, flRef );
		}

		if ( bTranslucent )
		{
			EnableAlphaBlending( SHADER_BLEND_SRC_ALPHA, SHADER_BLEND_ONE_MINUS_SRC_ALPHA );
			pShaderShadow->EnableDepthWrites( false );
		}
		else
		{
			pShaderShadow->EnableAlphaWrites( true );
		}

		pShaderShadow->EnableSRGBWrite( true );

		// Samplers: s0=Base (sRGB), s1=Bump (linear), s2=MRAO (linear), s3=Emission (sRGB), s4=EnvMap, s13=Lightmap (brushes)
		EnableSampler( SHADER_SAMPLER0, true );
		if ( bHasBump )   EnableSampler( SHADER_SAMPLER1, false );
		if ( bHasMRAO )   EnableSampler( SHADER_SAMPLER2, false );
		if ( bHasEmiss )  EnableSampler( SHADER_SAMPLER3, true );
		if ( bHasEnvMap ) EnableSampler( SHADER_SAMPLER4, !IsHDREnabled() );

		if ( !bIsModel )
		{
			EnableSampler( SHADER_SAMPLER13, !IsHDREnabled() );

			unsigned int nFlags = VERTEX_POSITION | VERTEX_NORMAL | VERTEX_TANGENT_S | VERTEX_TANGENT_T;
			int nTexCoords = 3;
			int pTexCoordDims[3] = { 2, 2, 2 };
			pShaderShadow->VertexShaderVertexFormat( nFlags, nTexCoords, pTexCoordDims, 0 );

			DECLARE_STATIC_VERTEX_SHADER( lux_brush_vs30 );
			SET_STATIC_VERTEX_SHADER_COMBO( TEXCOORDS, 0 );
			SET_STATIC_VERTEX_SHADER_COMBO( TANGENTS, 1 );
			SET_STATIC_VERTEX_SHADER_COMBO( BUMPED_LIGHTMAP, 1 );
			SET_STATIC_VERTEX_SHADER_COMBO( VERTEXCOLORS, 0 );
			SET_STATIC_VERTEX_SHADER( lux_brush_vs30 );

			DECLARE_STATIC_PIXEL_SHADER( lux_pbr_brush_ps30 );
			SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAPPED, bHasBump ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( MRAOTEXTURE, bHasMRAO ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( EMISSION, bHasEmiss ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( CUBEMAP, bHasEnvMap ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( PARALLAX, bParallax ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER( lux_pbr_brush_ps30 );
		}
		else
		{
			unsigned int nFlags = VERTEX_POSITION | VERTEX_NORMAL | VERTEX_FORMAT_COMPRESSED;
			int nTexCoords = 1;
			int nUserDataSize = 4; // Tangent + binormal sign
			pShaderShadow->VertexShaderVertexFormat( nFlags, nTexCoords, NULL, nUserDataSize );

			DECLARE_STATIC_VERTEX_SHADER( lux_model_bump_vs30 );
			SET_STATIC_VERTEX_SHADER_COMBO( TEXCOORDS, 0 );
			SET_STATIC_VERTEX_SHADER_COMBO( WRINKLEMAPS, 0 );
			SET_STATIC_VERTEX_SHADER_COMBO( VERTEX_SWAY, 0 );
			SET_STATIC_VERTEX_SHADER( lux_model_bump_vs30 );

			DECLARE_STATIC_PIXEL_SHADER( lux_pbr_model_ps30 );
			SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAPPED, bHasBump ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( MRAOTEXTURE, bHasMRAO ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( EMISSION, bHasEmiss ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( CUBEMAP, bHasEnvMap ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER_COMBO( PARALLAX, bParallax ? 1 : 0 );
			SET_STATIC_PIXEL_SHADER( lux_pbr_model_ps30 );
		}
	}

	if ( IsDynamicState() )
	{
		BindTexture( IsTextureLoaded( BaseTexture ), SHADER_SAMPLER0, BaseTexture, Frame, TEXTURE_WHITE );
		if ( bHasBump )   BindTexture( SHADER_SAMPLER1, BUMPMAP, BUMPFRAME );
		if ( bHasMRAO )   BindTexture( SHADER_SAMPLER2, MRAOTEXTURE, MRAOFRAME );
		if ( bHasEmiss )  BindTexture( SHADER_SAMPLER3, EMISSIONTEXTURE, EMISSIONFRAME );
		if ( bHasEnvMap ) BindTexture( SHADER_SAMPLER4, ENVMAP, ENVMAPFRAME );

		if ( !bIsModel )
		{
			pShaderAPI->BindStandardTexture( SHADER_SAMPLER13, TEXTURE_LIGHTMAP_BUMPED );
		}

		// Vertex shader texture transform
		SetVertexShaderTextureTransform( LUX_VS_TEXTURETRANSFORM_01, BaseTextureTransform );

		// Shared LUX PS constants (eye pos, fog, modulation, color tint)
		SetPixelShaderCameraPosition( LUX_PS_FLOAT_CAMERAPOSITION );
		pShaderAPI->SetPixelShaderFogParams( LUX_PS_FLOAT_FOGPARAMETERS );
		SetModulationConstant( false, !bIsModel );

		float4 f4Tint = ComputeTint( !GetBool( NoTint ) && GetBool( AllowDiffuseModulation ), Alpha );
		pShaderAPI->SetPixelShaderConstant( LUX_PS_FLOAT_DEFAULTCONTROLS, f4Tint );

		// PBR material constants (c0..c2)
		float flMraoScale = GetFloat( MRAOSCALE );
		float flMetal = GetFloat( METALNESS );
		float flRough = GetFloat( ROUGHNESS );
		if ( flMetal < 0.0f )
			flMetal = bHasMRAO ? flMraoScale : 0.0f;
		if ( flRough < 0.0f )
			flRough = bHasMRAO ? flMraoScale : 0.5f;
		float flAO = clamp( GetFloat( AO ), 0.0f, 1.0f );
		float flParallaxDepth = clamp( GetFloat( PARALLAXDEPTH ), 0.0f, 0.25f );

		float4 f4PBRParams( flMetal, flRough, flAO, flParallaxDepth );
		pShaderAPI->SetPixelShaderConstant( REGISTER_FLOAT_000, f4PBRParams );

		float3 f3Emiss = GetFloat3( EMISSIONSCALE );
		float4 f4PBREmiss( f3Emiss.x, f3Emiss.y, f3Emiss.z, clamp( GetFloat( PARALLAXCENTER ), 0.0f, 1.0f ) );
		pShaderAPI->SetPixelShaderConstant( REGISTER_FLOAT_001, f4PBREmiss );

		float3 f3EnvTint = GetFloat3( ENVMAPTINT );
		float flEnvMips = bHasEnvMap ? clamp( (float)( GetMipCount( ENVMAP ) - 1 ), 1.0f, 8.0f ) : 6.0f;
		float4 f4PBREnv( f3EnvTint.x, f3EnvTint.y, f3EnvTint.z, flEnvMips );
		pShaderAPI->SetPixelShaderConstant( REGISTER_FLOAT_002, f4PBREnv );

		// Boolean registers (fog + depth-to-dest-alpha)
		BOOL bBools[REGISTER_BOOL_MAX] = { false };
		bBools[LUX_PS_BOOL_HEIGHTFOG] = ( pShaderAPI->GetSceneFogMode() == MATERIAL_FOG_LINEAR_BELOW_FOG_Z );
		bBools[LUX_PS_BOOL_RADIALFOG] = true;
		bBools[LUX_PS_BOOL_DEPTHTODESTALPHA] = ( !bTranslucent && pShaderAPI->ShouldWriteDepthToDestAlpha() );
		pShaderAPI->SetBooleanPixelShaderConstant( REGISTER_BOOL_START, bBools, REGISTER_BOOL_MAX );

		if ( !bIsModel )
		{
			DECLARE_DYNAMIC_VERTEX_SHADER( lux_brush_vs30 );
			SET_DYNAMIC_VERTEX_SHADER( lux_brush_vs30 );

			DECLARE_DYNAMIC_PIXEL_SHADER( lux_pbr_brush_ps30 );
			SET_DYNAMIC_PIXEL_SHADER( lux_pbr_brush_ps30 );
		}
		else
		{
			LightState_t lightState = { 0, false, false };
			pShaderAPI->GetDX9LightState( &lightState );

			pShaderAPI->SetPixelShaderStateAmbientLightCube( LUX_PS_FLOAT_AMBIENTCUBE, !lightState.m_bAmbientLight );
			pShaderAPI->CommitPixelShaderLighting( LUX_PS_FLOAT_LIGHTDATA );

			DECLARE_DYNAMIC_VERTEX_SHADER( lux_model_bump_vs30 );
			SET_DYNAMIC_VERTEX_SHADER_COMBO( STATICPROPLIGHTING, 0 );
			SET_DYNAMIC_VERTEX_SHADER_COMBO( SKINNING, HasSkinning() );
			SET_DYNAMIC_VERTEX_SHADER_COMBO( COMPRESSION, HasVertexCompression() );
			SET_DYNAMIC_VERTEX_SHADER( lux_model_bump_vs30 );

			DECLARE_DYNAMIC_PIXEL_SHADER( lux_pbr_model_ps30 );
			SET_DYNAMIC_PIXEL_SHADER_COMBO( NUM_LIGHTS, clamp( lightState.m_nNumLights, 0, 4 ) );
			SET_DYNAMIC_PIXEL_SHADER( lux_pbr_model_ps30 );
		}
	}

	Draw();
}
END_SHADER
