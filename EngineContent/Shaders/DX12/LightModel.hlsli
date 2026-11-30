// SPDX-License-Identifier: MIT
// 組み込みの画素ごとの光（BuiltIn.hlsl）と、前方描画の模型（ForwardMesh.hlsl）の光の式。DxLib と同じ式で、CPU の CVertexLighting も同じ計算をする。
// C++ 側が、この 2 つのソースの前に、このファイルを置いてコンパイルする。
// SCENE_LINEAR_OUTPUT（標準見た目の 3D の区間の版。Docs/R7_COLOR_SPACE.md）: 色（材質・光・環境光・明るさ・頂点・画像・フォグ）は sRGB の値なので、線形の光へ直して計算する。
// 光は線形の光で足し、和は 0..1 に丸めない（1 を超える光も、そのまま HDR の描画先へ書き、書き戻しでトーンマップする）。角度・減衰・影の割合・フォグの係数は、割合なので、そのまま使う。
cbuffer cbLight : register( b6 )
{
	float4 g_LightEye;              // xyz = カメラの位置、w = ライトの数
	float4 g_LightBase;             // 自己発光 + 材質の環境色 x 全体の環境光
	float4 g_LightMaterialDiffuse;  // a > 0.5 なら、頂点の拡散色を使う
	float4 g_LightMaterialSpecular; // a > 0.5 なら、頂点の鏡面色を使う
	float4 g_LightMaterialAmbient;  // a = 鏡面の指数
	float4 g_LightOptions;          // x = 鏡面、y = 包む光（半ランバートの 2 乗）、z = 角度を使わない
	float4 g_LightBright;           // 描画の明るさ
	float4 g_Lights[42];            // ライトごとに 7 つ: 位置（w = 種類）・向き（w = 届く距離）・減衰（w = 外の角の cos）・スポット（x = 内の角の cos、y = 影のスロット）・拡散・鏡面・環境
};
// sRGB の値を、線形の光へ。1 を超える値（強い光の色）は、同じ式を延ばす（丸めない）。
float3 SceneSrgbToLinear( float3 c ) { c = max( c, 0.0 ); return c <= 0.04045 ? c / 12.92 : pow( ( c + 0.055 ) / 1.055, 2.4 ); }
#if defined( SCENE_LINEAR_OUTPUT )
#define LIGHT_COLOR( c ) SceneSrgbToLinear( c )
#else
#define LIGHT_COLOR( c ) ( c )
#endif
// 画像から読んだ色（フィルターは sRGB の値のまま。区間の版では、読んでから線形の光へ）。
float4 LightTexel( float4 t ) { return float4( LIGHT_COLOR( t.rgb ), t.a ); }
// 光の和。vertexDiffuse / vertexSpecular は、この版の色（区間の版では、線形の光）。
// 影を受けるライト（スポットの y の印が shadowMask と重なる）の分は shadowed へ、それ以外（と、環境光・自己発光）は戻り値へ。
// 従来の版は、それぞれを 0..1 に丸めてから明るさを掛ける（DxLib と同じ）。区間の版は丸めない（影の割合が、光の強さに比例する）。
float3 LightSum( float3 world, float3 n, float3 vertexDiffuse, float3 vertexSpecular, int shadowMask, out float3 shadowed )
{
	float3 toEye = normalize( g_LightEye.xyz - world );
	float3 diffuseColor = g_LightMaterialDiffuse.a > 0.5 ? vertexDiffuse : LIGHT_COLOR( g_LightMaterialDiffuse.rgb );
	float3 specularColor = g_LightMaterialSpecular.a > 0.5 ? vertexSpecular : LIGHT_COLOR( g_LightMaterialSpecular.rgb );
	float3 materialAmbient = LIGHT_COLOR( g_LightMaterialAmbient.rgb );
	float3 sum = LIGHT_COLOR( g_LightBase.rgb );
	float3 shadowedSum = float3( 0.0, 0.0, 0.0 );
	int count = int( g_LightEye.w );
	[loop] for ( int k = 0; k < count; ++k )
	{
		float4 position = g_Lights[k * 7];
		float4 direction = g_Lights[k * 7 + 1];
		float4 attenuation = g_Lights[k * 7 + 2];
		float4 spot = g_Lights[k * 7 + 3];
		float3 lightDiffuse = LIGHT_COLOR( g_Lights[k * 7 + 4].rgb );
		float3 lightSpecular = LIGHT_COLOR( g_Lights[k * 7 + 5].rgb );
		float3 lightAmbient = LIGHT_COLOR( g_Lights[k * 7 + 6].rgb );
		int type = int( position.w );
		float3 toLight = normalize( -direction.xyz );
		float reach = 1.0;
		if ( type != 0 )
		{
			float3 offset = world - position.xyz;
			float dist = length( offset );
			toLight = normalize( -offset );
			if ( dist > direction.w )
			{
				reach = 0.0;
			}
			else
			{
				reach = 1.0 / ( attenuation.x + attenuation.y * dist + attenuation.z * dist * dist );
				if ( type == 2 )
				{
					float cosAngle = dot( direction.xyz, offset ) / max( dist, 1.0e-6 );
					reach *= cosAngle <= attenuation.w ? 0.0 : ( cosAngle >= spot.x ? 1.0 : ( cosAngle - attenuation.w ) / ( spot.x - attenuation.w ) );
				}
			}
		}
		if ( reach == 0.0 )
		{
			continue;
		}
		float d = dot( n, toLight );
		float angle = max( d, 0.0 );
		if ( g_LightOptions.z > 0.5 )
		{
			angle = 1.0;
		}
		else if ( g_LightOptions.y > 0.5 )
		{
			float w = d * 0.5 + 0.5;
			angle = w * w;
		}
		float highlight = 0.0;
		if ( g_LightOptions.x > 0.5 && d > 0.0 )
		{
			float b = dot( n, normalize( toLight + toEye ) );
			if ( b > 0.0 )
			{
				highlight = pow( b, g_LightMaterialAmbient.a );
			}
		}
		float3 contribution = reach * ( diffuseColor * lightDiffuse * angle + materialAmbient * lightAmbient + specularColor * lightSpecular * highlight );
		if ( ( int( spot.y ) & shadowMask ) != 0 )
		{
			shadowedSum += contribution;
		}
		else
		{
			sum += contribution;
		}
	}
#if defined( SCENE_LINEAR_OUTPUT )
	float3 bright = LIGHT_COLOR( g_LightBright.rgb );
	shadowed = shadowedSum * bright;
	return sum * bright;
#else
	shadowed = saturate( shadowedSum ) * g_LightBright.rgb;
	return saturate( sum ) * g_LightBright.rgb;
#endif
}
