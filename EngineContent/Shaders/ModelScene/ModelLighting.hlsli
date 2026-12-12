// SPDX-License-Identifier: MIT
// 各配列は CModelSceneLighting が方向光、続いて点・スポットライトの順で渡す。
cbuffer ModelLightingView : register( b13 )
{
	float4 SceneAmbient; // rgb: シーンの環境色、w: 方向光の数。
	float4 SceneGrid; // x: タイル幅、y: 一覧の画素数、z: タイルの行数、w: 奥行きの層数。
	float4 SceneDepth; // x: Near、y: Far、z: ライト総数。
};
cbuffer ModelLightPositions : register( b7 ) { float4 LightPositions[MODEL_SCENE_MAX_LIGHTS]; }; // xyz: 位置、w: 到達距離。
cbuffer ModelLightDirections : register( b8 ) { float4 LightDirections[MODEL_SCENE_MAX_LIGHTS]; }; // xyz: 正規化済みの向き、w: 外角の cos（点光源は -2）。
cbuffer ModelLightAttenuations : register( b9 ) { float4 LightAttenuations[MODEL_SCENE_MAX_LIGHTS]; }; // xyz: 定数・一次・二次の減衰、w: 内角の cos。
cbuffer ModelLightColors : register( b10 ) { float4 LightColors[MODEL_SCENE_MAX_LIGHTS]; }; // rgb: 各光源の拡散色。
cbuffer ModelLightAmbients : register( b11 ) { float4 LightAmbients[MODEL_SCENE_MAX_LIGHTS]; }; // rgb: 各光源の環境色。

// 一画素の反射特性。従来のモデルには拡散光だけを加える。
struct ModelReflectance
{
	bool Standard;
	SubstrateSurface Surface;
};

// 一つのライトが面へ与える光。光源の中心では向きを決められないため拡散光を加えない。
float3 ModelIrradiance( int index, float3 world, ModelReflectance material, bool directional )
{
	float4 axis = LightDirections[index]; // 光の進む向き。
	float3 toLight = -axis.xyz; // 面から方向光へ向かう向き。
	float reach = 1.0; // 方向光は距離によらない。
	if ( !directional )
	{
		float4 position = LightPositions[index]; // 点・スポットの中心と半径。
		float3 offset = position.xyz - world; // 面から光源まで。
		float distance = length( offset ); // ワールド単位の距離。
		float rangeLimit = asfloat( min( asuint( position.w ) + 2u, 0x7f7fffffu ) ); // 深度から位置を復元する丸めを、正の有限半径の次の浮動小数点数二つまで許す。
		if ( distance > rangeLimit )
		{
			return 0.0;
		}
		bool hasDirection = distance > 1.0e-8; // FVector3::Normalized と FLight::GetSpotFactor の向きの下限。
		toLight = hasDirection ? offset / distance : float3( 0.0, 0.0, 0.0 );
		float4 attenuation = LightAttenuations[index]; // FLight の減衰と内角。
		float divisor = attenuation.x + distance * ( attenuation.y + distance * attenuation.z );
		reach = divisor > 0.0 ? rcp( divisor ) : 0.0;
		if ( axis.w > -1.0 )
		{
			if ( !hasDirection )
			{
				return 0.0;
			} // 円錐の頂点では環境色を含めて光は届かない。
			float cosine = dot( axis.xyz, -toLight ); // 光源から面が見える角度。
			if ( cosine <= axis.w )
			{
				return 0.0;
			}
			if ( cosine < attenuation.w )
			{
				reach *= ( cosine - axis.w ) / ( attenuation.w - axis.w );
			}
		}
	}
	float3 normal = material.Surface.N;
	if ( material.Standard )
	{
		float3 direct = 0.0; // DefaultLit と同じ等方性の GGX 反射。
		float3 coat = 0.0; // 単層の標準材質ではクリアコートを使わない。
		SubstrateAddLight( material.Surface, toLight, LightColors[index].rgb, direct, coat );
		return reach * ( direct + LightAmbients[index].rgb * material.Surface.DiffuseColor );
	}
	return reach * ( LightAmbients[index].rgb + LightColors[index].rgb * saturate( dot( normal, toLight ) ) );
}

// 方向光は常に加える。局所光は全件評価と一覧評価で同じ順に足す。
float3 EvaluateModelLights( ModelReflectance material, float3 world, float2 pixel, float viewDepth )
{
	float3 irradiance = material.Standard ? SceneAmbient.rgb * material.Surface.DiffuseColor : SceneAmbient.rgb; // 全面に届く環境光。
	int directional = (int)SceneAmbient.w; // 局所光の開始番号。
	[loop] for ( int i = 0; i < directional; ++i )
	{
		irradiance += ModelIrradiance( i, world, material, true );
	}
#if MODEL_SCENE_CLUSTERED
	int texels = (int)SceneGrid.y; // 区画一つ分の横幅。
	int2 cluster = ClusterOfPixel( pixel, (int)SceneGrid.x, viewDepth, (int)SceneGrid.z, (int)SceneGrid.w, SceneDepth.x, SceneDepth.y );
	if ( !IsClusterOverflowed( cluster, texels ) )
	{
		[loop] for ( int texel = 0; texel < texels; ++texel )
		{
			int3 ids = LoadClusterTexel( cluster, texels, texel ); // 局所光だけを数えた番号。
			if ( ids.x < 0 )
			{
				break;
			}
			irradiance += ModelIrradiance( directional + ids.x, world, material, false );
			if ( ids.y < 0 )
			{
				break;
			}
			irradiance += ModelIrradiance( directional + ids.y, world, material, false );
			if ( ids.z < 0 )
			{
				break;
			}
			irradiance += ModelIrradiance( directional + ids.z, world, material, false );
		}
	}
	else
#endif
	{
		[loop] for ( int local = directional; local < (int)SceneDepth.z; ++local )
		{
			irradiance += ModelIrradiance( local, world, material, false );
		}
	}
	return irradiance;
}

// 通常モデルの拡散面。光を全て足した後で一度だけ地色を掛ける。
float3 ShadeModelSurface( float3 albedo, float3 normal, float3 world, float2 pixel, float viewDepth )
{
	ModelReflectance material = (ModelReflectance)0;
	material.Surface.N = normal;
	return albedo * EvaluateModelLights( material, world, pixel, viewDepth );
}

// Forward と Deferred で同じ視線、粗さ、垂直入射時の反射率から標準材質を照らす。
float3 ShadeStandardModel( float3 albedo, float3 normal, float metallic, float roughness, float specular, float3 toCamera, float3 world, float2 pixel, float viewDepth )
{
	ModelReflectance material = (ModelReflectance)0;
	material.Standard = true;
	material.Surface.N = normal;
	material.Surface.V = SubstrateSafeNormalize( toCamera, normal );
	material.Surface.NdotV = max( dot( normal, material.Surface.V ), 1.0e-4 );
	material.Surface.T = SubstrateMakeTangent( normal, float3( 0.0, 0.0, 0.0 ) );
	material.Surface.B = cross( normal, material.Surface.T );
	material.Surface.AlphaT = max( roughness * roughness, 0.002 );
	material.Surface.AlphaB = material.Surface.AlphaT;
	material.Surface.CoatAlpha = 1.0;
	material.Surface.SpecularColor = lerp( (float3)( 0.08 * specular ), albedo, metallic );
	material.Surface.DiffuseColor = albedo * ( 1.0 - metallic );
	return EvaluateModelLights( material, world, pixel, viewDepth );
}
