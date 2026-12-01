//========= Sauce Engine — Physically Based Rendering (DX9 SM3.0) ============//
//
// Purpose: Shared Cook-Torrance GGX BRDF, Schlick Fresnel, IBL roughness
//          approximation, and Parallax Occlusion Mapping helpers for PBR.
//
//==========================================================================//

#ifndef LUX_PBR_COMMON_H_
#define LUX_PBR_COMMON_H_

static const float PBR_PI = 3.14159265359f;

float PBR_DistributionGGX( float f1NdotH, float f1Roughness )
{
	float a  = f1Roughness * f1Roughness;
	float a2 = max( a * a, 0.0001f );
	float f1NdotH2 = f1NdotH * f1NdotH;
	float denom = f1NdotH2 * ( a2 - 1.0f ) + 1.0f;
	return a2 / max( PBR_PI * denom * denom, 0.0001f );
}

float PBR_GeometrySchlickGGX( float f1NdotV, float f1Roughness )
{
	float r = f1Roughness + 1.0f;
	float k = ( r * r ) * 0.125f;
	return f1NdotV / max( f1NdotV * ( 1.0f - k ) + k, 0.0001f );
}

float PBR_GeometrySmith( float f1NdotV, float f1NdotL, float f1Roughness )
{
	return PBR_GeometrySchlickGGX( f1NdotV, f1Roughness ) * PBR_GeometrySchlickGGX( f1NdotL, f1Roughness );
}

float3 PBR_FresnelSchlick( float f1CosTheta, float3 f3F0 )
{
	float t = saturate( 1.0f - f1CosTheta );
	float t2 = t * t;
	return f3F0 + ( 1.0f - f3F0 ) * ( t2 * t2 * t );
}

float3 PBR_FresnelSchlickRoughness( float f1CosTheta, float3 f3F0, float f1Roughness )
{
	float t = saturate( 1.0f - f1CosTheta );
	float t2 = t * t;
	float3 f3Max = max( (float3)( 1.0f - f1Roughness ), f3F0 );
	return f3F0 + ( f3Max - f3F0 ) * ( t2 * t2 * t );
}

float3 PBR_EvaluateDirectLight(
	float3 f3N,
	float3 f3V,
	float3 f3L,
	float3 f3Albedo,
	float  f1Metallic,
	float  f1Roughness,
	float3 f3F0,
	float3 f3LightColor )
{
	float f1NdotL = saturate( dot( f3N, f3L ) );
	if ( f1NdotL <= 0.0001f )
		return float3( 0.0f, 0.0f, 0.0f );

	float f1NdotV = max( dot( f3N, f3V ), 0.001f );
	float3 f3H = normalize( f3V + f3L );
	float f1NdotH = saturate( dot( f3N, f3H ) );
	float f1HdotV = saturate( dot( f3H, f3V ) );

	float  NDF = PBR_DistributionGGX( f1NdotH, f1Roughness );
	float  G   = PBR_GeometrySmith( f1NdotV, f1NdotL, f1Roughness );
	float3 F   = PBR_FresnelSchlick( f1HdotV, f3F0 );

	float3 f3Spec = ( NDF * G * F ) / max( 4.0f * f1NdotV * f1NdotL, 0.001f );
	float3 f3kD   = ( 1.0f - F ) * ( 1.0f - f1Metallic );
	float3 f3Diff = f3kD * f3Albedo / PBR_PI;

	return ( f3Diff + f3Spec ) * f3LightColor * f1NdotL;
}

// Parallax Occlusion Mapping using height stored in alpha channel of height sampler
float2 PBR_ParallaxOcclusionUV(
	sampler sHeightMap,
	float2 f2UV,
	float3 f3ViewTS,
	float  f1Depth,
	float  f1Center )
{
	const int kSteps = 8;
	float f1LayerDepth = 1.0f / (float)kSteps;
	float2 f2P = ( f3ViewTS.xy / max( abs( f3ViewTS.z ), 0.25f ) ) * f1Depth;
	float2 f2DeltaUV = f2P / (float)kSteps;

	float2 f2CurUV = f2UV + f2P * f1Center;
	float f1CurLayerDepth = 0.0f;
	float f1CurMapDepth = 1.0f - tex2D( sHeightMap, f2CurUV ).a;

	[unroll]
	for ( int i = 0; i < kSteps; ++i )
	{
		if ( f1CurLayerDepth < f1CurMapDepth )
		{
			f2CurUV -= f2DeltaUV;
			f1CurMapDepth = 1.0f - tex2Dlod( sHeightMap, float4( f2CurUV, 0.0f, 0.0f ) ).a;
			f1CurLayerDepth += f1LayerDepth;
		}
	}

	float2 f2PrevUV = f2CurUV + f2DeltaUV;
	float f1AfterDepth  = f1CurMapDepth - f1CurLayerDepth;
	float f1BeforeDepth = ( 1.0f - tex2Dlod( sHeightMap, float4( f2PrevUV, 0.0f, 0.0f ) ).a ) - ( f1CurLayerDepth - f1LayerDepth );
	float f1Weight = saturate( f1AfterDepth / max( f1AfterDepth - f1BeforeDepth, 0.0001f ) );

	return lerp( f2CurUV, f2PrevUV, f1Weight );
}

#endif // LUX_PBR_COMMON_H_
