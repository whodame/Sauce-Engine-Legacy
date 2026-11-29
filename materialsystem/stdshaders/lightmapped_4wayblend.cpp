//========= Copyright Valve Corporation, All rights reserved. ============//
//
// Purpose: CS:GO Lightmapped_4WayBlend DX9 Shader
//
//=============================================================================//

#include "BaseVSShader.h"
#include "convar.h"
#include "lightmapped_4wayblend_vs20.inc"
#include "lightmapped_4wayblend_ps20b.inc"
#include "lightmapped_4wayblend_ps20.inc"

// memdbgon must be the last include file in a .cpp file!!!
#include "tier0/memdbgon.h"

extern ConVar mat_fullbright;

static void ReadUVScaleParam( IMaterialVar *pVar, float outScale[2] )
{
	outScale[0] = 1.0f;
	outScale[1] = 1.0f;
	if ( !pVar || !pVar->IsDefined() )
		return;
	if ( pVar->GetType() == MATERIAL_VAR_TYPE_VECTOR )
	{
		const float *v = pVar->GetVecValue();
		outScale[0] = ( v[0] != 0.0f ) ? v[0] : 1.0f;
		outScale[1] = ( v[1] != 0.0f ) ? v[1] : outScale[0];
	}
	else
	{
		float s = pVar->GetFloatValue();
		if ( s != 0.0f )
		{
			outScale[0] = s;
			outScale[1] = s;
		}
	}
}

BEGIN_VS_SHADER( Lightmapped_4WayBlend, "CS:GO 4-way blended lightmapped world shader" )

	BEGIN_SHADER_PARAMS
		SHADER_PARAM( BASETEXTURE2, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 2 base texture" )
		SHADER_PARAM( FRAME2, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 2 frame" )
		SHADER_PARAM( BASETEXTURE3, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 3 base texture" )
		SHADER_PARAM( FRAME3, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 3 frame" )
		SHADER_PARAM( BASETEXTURE4, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 4 base texture" )
		SHADER_PARAM( FRAME4, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 4 frame" )

		SHADER_PARAM( BUMPMAP, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 1 normal map" )
		SHADER_PARAM( BUMPFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 1 bump frame" )
		SHADER_PARAM( BUMPMAP2, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 2 normal map" )
		SHADER_PARAM( BUMPFRAME2, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 2 bump frame" )
		SHADER_PARAM( BUMPMAP3, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 3 normal map" )
		SHADER_PARAM( BUMPFRAME3, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 3 bump frame" )
		SHADER_PARAM( BUMPMAP4, SHADER_PARAM_TYPE_TEXTURE, "", "Layer 4 normal map" )
		SHADER_PARAM( BUMPFRAME4, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 4 bump frame" )
		SHADER_PARAM( NODIFFUSEBUMPLIGHTING, SHADER_PARAM_TYPE_INTEGER, "0", "Disable diffuse bumped lightmap" )

		SHADER_PARAM( TEXTURE2_UVSCALE, SHADER_PARAM_TYPE_VEC2, "[1 1]", "Layer 2 UV scale" )
		SHADER_PARAM( TEXTURE2_LUMSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 2 lum start" )
		SHADER_PARAM( TEXTURE2_LUMEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 2 lum end" )
		SHADER_PARAM( TEXTURE2_BLENDSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 2 blend start" )
		SHADER_PARAM( TEXTURE2_BLENDEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 2 blend end" )
		SHADER_PARAM( TEXTURE2_BUMPBLENDFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 2 bump blend factor" )
		SHADER_PARAM( TEXTURE2_BLENDMODE, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 2 blend mode" )

		SHADER_PARAM( TEXTURE3_UVSCALE, SHADER_PARAM_TYPE_VEC2, "[1 1]", "Layer 3 UV scale" )
		SHADER_PARAM( TEXTURE3_LUMSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 3 lum start" )
		SHADER_PARAM( TEXTURE3_LUMEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 3 lum end" )
		SHADER_PARAM( TEXTURE3_BLENDSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 3 blend start" )
		SHADER_PARAM( TEXTURE3_BLENDEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 3 blend end" )
		SHADER_PARAM( TEXTURE3_BUMPBLENDFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 3 bump blend factor" )
		SHADER_PARAM( TEXTURE3_BLENDMODE, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 3 blend mode" )

		SHADER_PARAM( TEXTURE4_UVSCALE, SHADER_PARAM_TYPE_VEC2, "[1 1]", "Layer 4 UV scale" )
		SHADER_PARAM( TEXTURE4_LUMSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 4 lum start" )
		SHADER_PARAM( TEXTURE4_LUMEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 4 lum end" )
		SHADER_PARAM( TEXTURE4_BLENDSTART, SHADER_PARAM_TYPE_FLOAT, "0.0", "Layer 4 blend start" )
		SHADER_PARAM( TEXTURE4_BLENDEND, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 4 blend end" )
		SHADER_PARAM( TEXTURE4_BUMPBLENDFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 4 bump blend factor" )
		SHADER_PARAM( TEXTURE4_BLENDMODE, SHADER_PARAM_TYPE_INTEGER, "0", "Layer 4 blend mode" )

		SHADER_PARAM( DETAIL, SHADER_PARAM_TYPE_TEXTURE, "", "Detail texture" )
		SHADER_PARAM( DETAILFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Detail frame" )
		SHADER_PARAM( DETAILSCALE, SHADER_PARAM_TYPE_VEC2, "[4 4]", "Detail UV scale" )
		SHADER_PARAM( DETAILBLENDMODE, SHADER_PARAM_TYPE_INTEGER, "0", "Detail blend mode" )
		SHADER_PARAM( DETAILBLENDFACTOR, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 1 detail blend factor" )
		SHADER_PARAM( DETAILBLENDFACTOR2, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 2 detail blend factor" )
		SHADER_PARAM( DETAILBLENDFACTOR3, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 3 detail blend factor" )
		SHADER_PARAM( DETAILBLENDFACTOR4, SHADER_PARAM_TYPE_FLOAT, "1.0", "Layer 4 detail blend factor" )
		SHADER_PARAM( DETAILTINT, SHADER_PARAM_TYPE_COLOR, "[1 1 1]", "Detail tint" )

		SHADER_PARAM( ENVMAP, SHADER_PARAM_TYPE_TEXTURE, "", "Environment cubemap" )
		SHADER_PARAM( ENVMAPFRAME, SHADER_PARAM_TYPE_INTEGER, "0", "Envmap frame" )
		SHADER_PARAM( ENVMAPTINT, SHADER_PARAM_TYPE_COLOR, "[1 1 1]", "Envmap tint" )
		SHADER_PARAM( ENVMAPCONTRAST, SHADER_PARAM_TYPE_FLOAT, "0.0", "Envmap contrast" )
		SHADER_PARAM( ENVMAPSATURATION, SHADER_PARAM_TYPE_FLOAT, "1.0", "Envmap saturation" )
		SHADER_PARAM( FRESNELREFLECTION, SHADER_PARAM_TYPE_FLOAT, "1.0", "Fresnel reflection" )
		SHADER_PARAM( ENVMAPLIGHTSCALE, SHADER_PARAM_TYPE_FLOAT, "0.0", "CS:GO envmap light scale" )
		SHADER_PARAM( ENVMAPLIGHTSCALEMINMAX, SHADER_PARAM_TYPE_VEC2, "[0.0 1.0]", "CS:GO envmap light scale min/max" )

		SHADER_PARAM( LUMBLENDFACTOR2, SHADER_PARAM_TYPE_FLOAT, "1.0", "Optional CS:GO lum blend factor 2" )
		SHADER_PARAM( LUMBLENDFACTOR3, SHADER_PARAM_TYPE_FLOAT, "1.0", "Optional CS:GO lum blend factor 3" )
		SHADER_PARAM( LUMBLENDFACTOR4, SHADER_PARAM_TYPE_FLOAT, "1.0", "Optional CS:GO lum blend factor 4" )
	END_SHADER_PARAMS

	SHADER_FALLBACK
	{
		if ( g_pHardwareConfig->GetDXSupportLevel() < 90 )
			return "WorldVertexTransition_DX8";
		return 0;
	}

	SHADER_INIT_PARAMS()
	{
		if ( IsUsingGraphics() && params[ENVMAP]->IsDefined() && !CanUseEditorMaterials() )
		{
			if ( Q_stricmp( params[ENVMAP]->GetStringValue(), "env_cubemap" ) == 0 )
			{
				params[ENVMAP]->SetUndefined();
			}
		}

		if ( !params[ENVMAPTINT]->IsDefined() )
			params[ENVMAPTINT]->SetVecValue( 1.0f, 1.0f, 1.0f );
		if ( !params[ENVMAPCONTRAST]->IsDefined() )
			params[ENVMAPCONTRAST]->SetFloatValue( 0.0f );
		if ( !params[ENVMAPSATURATION]->IsDefined() )
			params[ENVMAPSATURATION]->SetFloatValue( 1.0f );
		if ( !params[FRESNELREFLECTION]->IsDefined() )
			params[FRESNELREFLECTION]->SetFloatValue( 1.0f );
		if ( !params[DETAILTINT]->IsDefined() )
			params[DETAILTINT]->SetVecValue( 1.0f, 1.0f, 1.0f );
		if ( !params[NODIFFUSEBUMPLIGHTING]->IsDefined() )
			params[NODIFFUSEBUMPLIGHTING]->SetIntValue( 0 );

		SET_FLAGS2( MATERIAL_VAR2_LIGHTING_LIGHTMAP );
		bool bAnyBump = g_pConfig->UseBumpmapping() &&
			( params[BUMPMAP]->IsDefined() || params[BUMPMAP2]->IsDefined() ||
			  params[BUMPMAP3]->IsDefined() || params[BUMPMAP4]->IsDefined() );
		if ( bAnyBump && params[NODIFFUSEBUMPLIGHTING]->GetIntValue() == 0 )
		{
			SET_FLAGS2( MATERIAL_VAR2_LIGHTING_BUMPED_LIGHTMAP );
		}

		if ( !g_pConfig->UseSpecular() && params[ENVMAP]->IsDefined() && params[BASETEXTURE]->IsDefined() )
		{
			params[ENVMAP]->SetUndefined();
		}
	}

	SHADER_INIT
	{
		if ( params[BASETEXTURE]->IsDefined() )
			LoadTexture( BASETEXTURE, TEXTUREFLAGS_SRGB );
		if ( params[BASETEXTURE2]->IsDefined() )
			LoadTexture( BASETEXTURE2, TEXTUREFLAGS_SRGB );
		if ( params[BASETEXTURE3]->IsDefined() )
			LoadTexture( BASETEXTURE3, TEXTUREFLAGS_SRGB );
		if ( params[BASETEXTURE4]->IsDefined() )
			LoadTexture( BASETEXTURE4, TEXTUREFLAGS_SRGB );

		if ( g_pConfig->UseBumpmapping() )
		{
			if ( params[BUMPMAP]->IsDefined() )
				LoadBumpMap( BUMPMAP );
			if ( params[BUMPMAP2]->IsDefined() )
				LoadBumpMap( BUMPMAP2 );
			if ( params[BUMPMAP3]->IsDefined() )
				LoadBumpMap( BUMPMAP3 );
			if ( params[BUMPMAP4]->IsDefined() )
				LoadBumpMap( BUMPMAP4 );
		}

		if ( params[DETAIL]->IsDefined() )
			LoadTexture( DETAIL );

		if ( params[ENVMAP]->IsDefined() )
		{
			LoadCubeMap( ENVMAP, g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE ? TEXTUREFLAGS_SRGB : 0 );
		}
	}

	SHADER_DRAW
	{
		bool bHasBase1   = params[BASETEXTURE]->IsTexture();
		bool bHasBase2   = params[BASETEXTURE2]->IsTexture();
		bool bHasBase3   = params[BASETEXTURE3]->IsTexture();
		bool bHasBase4   = params[BASETEXTURE4]->IsTexture();
		bool bHasBump1   = g_pConfig->UseBumpmapping() && params[BUMPMAP]->IsTexture();
		bool bHasBump2   = g_pConfig->UseBumpmapping() && params[BUMPMAP2]->IsTexture();
		bool bHasBump3   = g_pConfig->UseBumpmapping() && params[BUMPMAP3]->IsTexture();
		bool bHasBump4   = g_pConfig->UseBumpmapping() && params[BUMPMAP4]->IsTexture();
		bool bHasAnyBump = ( bHasBump1 || bHasBump2 || bHasBump3 || bHasBump4 ) &&
						   ( params[NODIFFUSEBUMPLIGHTING]->GetIntValue() == 0 );
		bool bHasEnvmap  = params[ENVMAP]->IsTexture() && g_pConfig->bShowSpecular;
		bool bHasDetail  = params[DETAIL]->IsTexture();

		SHADOW_STATE
		{
			pShaderShadow->EnableAlphaTest( false );
			pShaderShadow->EnableBlending( false );
			pShaderShadow->EnableAlphaWrites( true );
			pShaderShadow->EnableSRGBWrite( true );

			// Samplers s0..s4: Base1, Lightmap, Base2, Base3, Base4
			pShaderShadow->EnableTexture( SHADER_SAMPLER0, true );
			pShaderShadow->EnableSRGBRead( SHADER_SAMPLER0, true );

			pShaderShadow->EnableTexture( SHADER_SAMPLER1, true );
			pShaderShadow->EnableSRGBRead( SHADER_SAMPLER1, g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE );

			pShaderShadow->EnableTexture( SHADER_SAMPLER2, true );
			pShaderShadow->EnableSRGBRead( SHADER_SAMPLER2, true );

			pShaderShadow->EnableTexture( SHADER_SAMPLER3, true );
			pShaderShadow->EnableSRGBRead( SHADER_SAMPLER3, true );

			pShaderShadow->EnableTexture( SHADER_SAMPLER4, true );
			pShaderShadow->EnableSRGBRead( SHADER_SAMPLER4, true );

			if ( bHasBump1 ) pShaderShadow->EnableTexture( SHADER_SAMPLER5, true );
			if ( bHasBump2 ) pShaderShadow->EnableTexture( SHADER_SAMPLER6, true );
			if ( bHasBump3 ) pShaderShadow->EnableTexture( SHADER_SAMPLER7, true );
			if ( bHasBump4 ) pShaderShadow->EnableTexture( SHADER_SAMPLER8, true );

			if ( bHasEnvmap )
			{
				pShaderShadow->EnableTexture( SHADER_SAMPLER9, true );
				pShaderShadow->EnableSRGBRead( SHADER_SAMPLER9, g_pHardwareConfig->GetHDRType() == HDR_TYPE_NONE );
			}
			if ( bHasDetail )
			{
				pShaderShadow->EnableTexture( SHADER_SAMPLER10, true );
				pShaderShadow->EnableSRGBRead( SHADER_SAMPLER10, false );
			}

			unsigned int flags = VERTEX_POSITION | VERTEX_COLOR;
			if ( bHasEnvmap )
			{
				flags |= VERTEX_NORMAL | VERTEX_TANGENT_S | VERTEX_TANGENT_T;
			}
			int numTexCoords = bHasAnyBump ? 3 : 2;
			pShaderShadow->VertexShaderVertexFormat( flags, numTexCoords, 0, 0 );

			DECLARE_STATIC_VERTEX_SHADER( lightmapped_4wayblend_vs20 );
			SET_STATIC_VERTEX_SHADER_COMBO( BUMPMAP, bHasAnyBump ? 1 : 0 );
			SET_STATIC_VERTEX_SHADER_COMBO( CUBEMAP, bHasEnvmap ? 1 : 0 );
			SET_STATIC_VERTEX_SHADER( lightmapped_4wayblend_vs20 );

			if ( g_pHardwareConfig->SupportsPixelShaders_2_b() )
			{
				DECLARE_STATIC_PIXEL_SHADER( lightmapped_4wayblend_ps20b );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP, bHasBump1 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP2, bHasBump2 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP3, bHasBump3 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP4, bHasBump4 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( CUBEMAP, bHasEnvmap ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( DETAILTEXTURE, bHasDetail ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER( lightmapped_4wayblend_ps20b );
			}
			else
			{
				DECLARE_STATIC_PIXEL_SHADER( lightmapped_4wayblend_ps20 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP, bHasBump1 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP2, bHasBump2 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP3, bHasBump3 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( BUMPMAP4, bHasBump4 ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( CUBEMAP, bHasEnvmap ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER_COMBO( DETAILTEXTURE, bHasDetail ? 1 : 0 );
				SET_STATIC_PIXEL_SHADER( lightmapped_4wayblend_ps20 );
			}

			DefaultFog();
		}

		DYNAMIC_STATE
		{
			if ( mat_fullbright.GetInt() == 2 )
			{
				pShaderAPI->BindStandardTexture( SHADER_SAMPLER0, TEXTURE_GREY );
				pShaderAPI->BindStandardTexture( SHADER_SAMPLER2, TEXTURE_GREY );
				pShaderAPI->BindStandardTexture( SHADER_SAMPLER3, TEXTURE_GREY );
				pShaderAPI->BindStandardTexture( SHADER_SAMPLER4, TEXTURE_GREY );
			}
			else
			{
				if ( bHasBase1 ) BindTexture( SHADER_SAMPLER0, BASETEXTURE, FRAME );
				else pShaderAPI->BindStandardTexture( SHADER_SAMPLER0, TEXTURE_WHITE );

				if ( bHasBase2 ) BindTexture( SHADER_SAMPLER2, BASETEXTURE2, FRAME2 );
				else if ( bHasBase1 ) BindTexture( SHADER_SAMPLER2, BASETEXTURE, FRAME );
				else pShaderAPI->BindStandardTexture( SHADER_SAMPLER2, TEXTURE_WHITE );

				if ( bHasBase3 ) BindTexture( SHADER_SAMPLER3, BASETEXTURE3, FRAME3 );
				else if ( bHasBase1 ) BindTexture( SHADER_SAMPLER3, BASETEXTURE, FRAME );
				else pShaderAPI->BindStandardTexture( SHADER_SAMPLER3, TEXTURE_WHITE );

				if ( bHasBase4 ) BindTexture( SHADER_SAMPLER4, BASETEXTURE4, FRAME4 );
				else if ( bHasBase1 ) BindTexture( SHADER_SAMPLER4, BASETEXTURE, FRAME );
				else pShaderAPI->BindStandardTexture( SHADER_SAMPLER4, TEXTURE_WHITE );
			}

			pShaderAPI->BindStandardTexture( SHADER_SAMPLER1, TEXTURE_LIGHTMAP );

			if ( bHasBump1 ) BindTexture( SHADER_SAMPLER5, BUMPMAP, BUMPFRAME );
			if ( bHasBump2 ) BindTexture( SHADER_SAMPLER6, BUMPMAP2, BUMPFRAME2 );
			if ( bHasBump3 ) BindTexture( SHADER_SAMPLER7, BUMPMAP3, BUMPFRAME3 );
			if ( bHasBump4 ) BindTexture( SHADER_SAMPLER8, BUMPMAP4, BUMPFRAME4 );
			if ( bHasEnvmap ) BindTexture( SHADER_SAMPLER9, ENVMAP, ENVMAPFRAME );
			if ( bHasDetail ) BindTexture( SHADER_SAMPLER10, DETAIL, DETAILFRAME );

			// Vertex shader constants
			SetVertexShaderTextureTransform( VERTEX_SHADER_SHADER_SPECIFIC_CONST_0, BASETEXTURETRANSFORM );

			float uv2[2], uv3[2], uv4[2], uvDet[2];
			ReadUVScaleParam( params[TEXTURE2_UVSCALE], uv2 );
			ReadUVScaleParam( params[TEXTURE3_UVSCALE], uv3 );
			ReadUVScaleParam( params[TEXTURE4_UVSCALE], uv4 );
			ReadUVScaleParam( params[DETAILSCALE], uvDet );
			if ( !params[DETAILSCALE]->IsDefined() )
			{
				uvDet[0] = 4.0f; uvDet[1] = 4.0f;
			}
			float vUV23[4] = { uv2[0], uv2[1], uv3[0], uv3[1] };
			float vUV4D[4] = { uv4[0], uv4[1], uvDet[0], uvDet[1] };
			pShaderAPI->SetVertexShaderConstant( VERTEX_SHADER_SHADER_SPECIFIC_CONST_2, vUV23, 1 );
			pShaderAPI->SetVertexShaderConstant( VERTEX_SHADER_SHADER_SPECIFIC_CONST_3, vUV4D, 1 );

			// Pixel shader constants
			// c0: envmapTint + baseAlphaEnvmapMask
			float vEnvTint[4] = { 1.0f, 1.0f, 1.0f, IS_FLAG_SET( MATERIAL_VAR_BASEALPHAENVMAPMASK ) ? 1.0f : 0.0f };
			if ( bHasEnvmap && mat_fullbright.GetInt() != 2 )
			{
				params[ENVMAPTINT]->GetVecValue( vEnvTint, 3 );
				float flEnvScale = 1.0f;
				if ( g_pHardwareConfig->GetHDRType() == HDR_TYPE_INTEGER )
				{
					ITexture *pEnvTex = params[ENVMAP]->GetTextureValue();
					if ( pEnvTex )
					{
						ImageFormat fmt = pEnvTex->GetImageFormat();
						bool bIsHDR = ( fmt == IMAGE_FORMAT_RGBA16161616F || fmt == IMAGE_FORMAT_RGBA16161616 );
						if ( !bIsHDR )
							flEnvScale *= ( 1.0f / 16.0f );
					}
				}
				if ( params[ENVMAPLIGHTSCALE]->IsDefined() )
				{
					float flLS = params[ENVMAPLIGHTSCALE]->GetFloatValue();
					if ( flLS > 0.0f )
					{
						float flMax = 1.0f;
						if ( params[ENVMAPLIGHTSCALEMINMAX]->IsDefined() )
						{
							flMax = clamp( params[ENVMAPLIGHTSCALEMINMAX]->GetVecValue()[1], 0.0f, 1.0f );
						}
						flEnvScale *= Lerp( clamp( flLS, 0.0f, 1.0f ), 1.0f, flMax );
					}
				}
				vEnvTint[0] *= flEnvScale;
				vEnvTint[1] *= flEnvScale;
				vEnvTint[2] *= flEnvScale;
			}
			else
			{
				vEnvTint[0] = vEnvTint[1] = vEnvTint[2] = 0.0f;
			}
			pShaderAPI->SetPixelShaderConstant( 0, vEnvTint, 1 );

			// c1: envmap contrast, saturation, 1-fresnel, fresnel
			float flFresnel = clamp( params[FRESNELREFLECTION]->GetFloatValue(), 0.0f, 1.0f );
			float vEnvParams[4] = {
				params[ENVMAPCONTRAST]->GetFloatValue(),
				params[ENVMAPSATURATION]->GetFloatValue(),
				1.0f - flFresnel,
				flFresnel
			};
			pShaderAPI->SetPixelShaderConstant( 1, vEnvParams, 1 );

			// c2..c4: layer 2..4 lumstart, lumend, blendstart, blendend
			float vTex2[4] = {
				params[TEXTURE2_LUMSTART]->GetFloatValue(),
				params[TEXTURE2_LUMEND]->GetFloatValue(),
				params[TEXTURE2_BLENDSTART]->GetFloatValue(),
				params[TEXTURE2_BLENDEND]->GetFloatValue()
			};
			float vTex3[4] = {
				params[TEXTURE3_LUMSTART]->GetFloatValue(),
				params[TEXTURE3_LUMEND]->GetFloatValue(),
				params[TEXTURE3_BLENDSTART]->GetFloatValue(),
				params[TEXTURE3_BLENDEND]->GetFloatValue()
			};
			float vTex4[4] = {
				params[TEXTURE4_LUMSTART]->GetFloatValue(),
				params[TEXTURE4_LUMEND]->GetFloatValue(),
				params[TEXTURE4_BLENDSTART]->GetFloatValue(),
				params[TEXTURE4_BLENDEND]->GetFloatValue()
			};
			pShaderAPI->SetPixelShaderConstant( 2, vTex2, 1 );
			pShaderAPI->SetPixelShaderConstant( 3, vTex3, 1 );
			pShaderAPI->SetPixelShaderConstant( 4, vTex4, 1 );

			// c5: bump blend factors + normalMapAlphaEnvmapMask
			float vBumpBlend[4] = {
				clamp( params[TEXTURE2_BUMPBLENDFACTOR]->GetFloatValue(), 0.0f, 1.0f ),
				clamp( params[TEXTURE3_BUMPBLENDFACTOR]->GetFloatValue(), 0.0f, 1.0f ),
				clamp( params[TEXTURE4_BUMPBLENDFACTOR]->GetFloatValue(), 0.0f, 1.0f ),
				IS_FLAG_SET( MATERIAL_VAR_NORMALMAPALPHAENVMAPMASK ) ? 1.0f : 0.0f
			};
			pShaderAPI->SetPixelShaderConstant( 5, vBumpBlend, 1 );

			// c6: per-layer detail blend factors
			float df1 = params[DETAILBLENDFACTOR]->GetFloatValue();
			float vDetailFactors[4] = {
				df1,
				params[DETAILBLENDFACTOR2]->IsDefined() ? params[DETAILBLENDFACTOR2]->GetFloatValue() : df1,
				params[DETAILBLENDFACTOR3]->IsDefined() ? params[DETAILBLENDFACTOR3]->GetFloatValue() : df1,
				params[DETAILBLENDFACTOR4]->IsDefined() ? params[DETAILBLENDFACTOR4]->GetFloatValue() : df1
			};
			pShaderAPI->SetPixelShaderConstant( 6, vDetailFactors, 1 );

			// c7: detailTint + mode
			float vDetailTint[4] = { 1.0f, 1.0f, 1.0f, (float)params[DETAILBLENDMODE]->GetIntValue() };
			params[DETAILTINT]->GetVecValue( vDetailTint, 3 );
			pShaderAPI->SetPixelShaderConstant( 7, vDetailTint, 1 );

			// c10: eye pos, c11: fog params, c12: modulation * lightmap scale
			float vEyePos[4];
			pShaderAPI->GetWorldSpaceCameraPosition( vEyePos );
			vEyePos[3] = 0.0f;
			pShaderAPI->SetPixelShaderConstant( 10, vEyePos, 1 );
			pShaderAPI->SetPixelShaderFogParams( 11 );

			float vModColor[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
			ComputeModulationColor( vModColor );
			float flLScale = pShaderAPI->GetLightMapScaleFactor();
			vModColor[0] *= flLScale;
			vModColor[1] *= flLScale;
			vModColor[2] *= flLScale;
			pShaderAPI->SetPixelShaderConstant( 12, vModColor, 1 );

			MaterialFogMode_t fogType = pShaderAPI->GetSceneFogMode();
			DECLARE_DYNAMIC_VERTEX_SHADER( lightmapped_4wayblend_vs20 );
			SET_DYNAMIC_VERTEX_SHADER_COMBO( DOWATERFOG, fogType == MATERIAL_FOG_LINEAR_BELOW_FOG_Z );
			SET_DYNAMIC_VERTEX_SHADER( lightmapped_4wayblend_vs20 );

			if ( g_pHardwareConfig->SupportsPixelShaders_2_b() )
			{
				DECLARE_DYNAMIC_PIXEL_SHADER( lightmapped_4wayblend_ps20b );
				SET_DYNAMIC_PIXEL_SHADER_COMBO( PIXELFOGTYPE, pShaderAPI->GetPixelFogCombo() );
				SET_DYNAMIC_PIXEL_SHADER_COMBO( WRITE_DEPTH_TO_DESTALPHA, pShaderAPI->ShouldWriteDepthToDestAlpha() ? 1 : 0 );
				SET_DYNAMIC_PIXEL_SHADER( lightmapped_4wayblend_ps20b );
			}
			else
			{
				DECLARE_DYNAMIC_PIXEL_SHADER( lightmapped_4wayblend_ps20 );
				SET_DYNAMIC_PIXEL_SHADER_COMBO( PIXELFOGTYPE, pShaderAPI->GetPixelFogCombo() );
				SET_DYNAMIC_PIXEL_SHADER( lightmapped_4wayblend_ps20 );
			}
		}

		Draw();
	}
END_SHADER
