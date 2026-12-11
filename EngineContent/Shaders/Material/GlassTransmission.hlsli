// SPDX-License-Identifier: MIT

// 透視除算前の同じ直線から、途中の画面座標を求める。
float2 MatGlassRayUv( float4 start, float4 direction, float lengthAlongRay )
{
	float4 projected = start + direction * lengthAlongRay; // 奥に進むにつれて、画面の移動量は透視投影で変わる。
	return ( projected.xy / max( projected.w, 1.0e-4 ) ) * float2( 0.5, -0.5 ) + 0.5;
}

// 屈折方向を横切る画素が、ガラス面より手前の物を示す場合は読み飛ばす。
float MatGlassDepthAt( float2 uv, uint2 size )
{
	int2 pixel = clamp( int2( uv * size ), int2( 0, 0 ), int2( size ) - 1 ); // 画面端を越えない、補間なしの深度。
	return g_OpaqueDepthMap.Load( int3( pixel, 0 ) ).r * g_Time.z;
}

// 出射線に沿って深度を探し、背景を越えた前後の区間を細分して交点を求める。
bool MatGlassFindBackground( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, out float2 target )
{
	float4 start = mul( float4( exitPoint, 1.0 ), g_ViewProjection ); // 出射位置を画面へ投影する。
	float4 direction = mul( float4( outgoing, 0.0 ), g_ViewProjection ); // 奥行きの増加と画面上の進み方。
	float rate = max( dot( outgoing, g_CameraForward.xyz ), 0.02 );
	float gap = max( originalDepth - exitDepth, 0.0 );
	float limit = max( 0.0, min( g_Time.z - exitDepth, max( 2.8, gap * 1.65 ) ) ) / rate;
	target = 0.0; // 実際に深度を横切ったときだけ、色の読み取り先を返す。
	float before = 0.0; // 背景より手前だと確認できた距離。
	const int steps = 10; // 交差を見つけた区間だけ、後でさらに細かく探す。
	[loop] for ( int step = 1; step <= steps; ++step )
	{
		float fraction = (float)step / steps;
		float after = limit * fraction * fraction; // ガラスの近くは短い間隔で調べる。
		float2 uv = MatGlassRayUv( start, direction, after );
		if ( any( uv < 0.0 ) || any( uv > 1.0 ) ) { break; }
		float depth = MatGlassDepthAt( uv, size );
		if ( depth > exitDepth + 0.006 && exitDepth + after * rate >= depth )
		{
			[unroll] for ( int refinement = 0; refinement < 4; ++refinement )
			{
				float middle = 0.5 * ( before + after );
				float nearbyDepth = MatGlassDepthAt( MatGlassRayUv( start, direction, middle ), size );
				if ( nearbyDepth > exitDepth + 0.006 && exitDepth + middle * rate >= nearbyDepth ) { after = middle; }
				else { before = middle; }
			}
			target = MatGlassRayUv( start, direction, after );
			return true;
		}
		before = after;
	}
	return false;
}

// 規定したフレネルと透過率を使い、ガラス越しに届いた線形HDRの色を返す。
float3 MatGlassTransmission( VertexOutput input, float3 shadingNormal, float3 transmittance, float4 optics, float sphereRadius )
{
	uint2 size; // 不透明色と深度は同じ寸法で登録する。
	g_OpaqueColorMap.GetDimensions( size.x, size.y );
	float2 uv = input.Position.xy / size; // 探索距離の目安に使う元の画素位置。

	float3 viewRay = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : normalize( input.World - g_CameraPosition.xyz );
	float3 geometryNormal = SubstrateSafeNormalize( input.Normal, -viewRay ); // 球や平行な二面の幾何形状の法線。
	clip( -dot( geometryNormal, viewRay ) ); // 入射側だけを描き、球の出射側を二重に合成しない。
	float3 normal = SubstrateGlassNormal( SubstrateSafeNormalize( shadingNormal, geometryNormal ), geometryNormal, -viewRay ); // 鏡面と透過光で同じ入射法線を使う。
	float ior = clamp( optics.x, 1.0, 2.5 ); // 空気を 1 とした屈折率。
	float roughness = saturate( optics.w );
	float3 inGlass = refract( viewRay, normal, 1.0 / ior ); // スネルの法則でガラス内を進む方向。
	if ( dot( inGlass, geometryNormal ) >= -1.0e-4 ) { inGlass = refract( viewRay, geometryNormal, 1.0 / ior ); }

	// 球は実際の弦、板は法線方向の厚みから、ガラス内部を通り抜ける距離を求める。
	float cosineInside = max( -dot( inGlass, geometryNormal ), 1.0e-3 );
	float pathLength = sphereRadius > 0.0 ? 2.0 * sphereRadius * cosineInside : max( optics.y, 0.0 ) / cosineInside;
	float3 exitPoint = input.World + inGlass * pathLength;
	float3 inwardExitNormal = sphereRadius > 0.0 ? -normalize( geometryNormal + inGlass * ( 2.0 * cosineInside ) ) : geometryNormal;
	float3 outgoing = refract( inGlass, inwardExitNormal, ior );
	float3 attenuation = pow( clamp( transmittance, 1.0e-4, 1.0 ), pathLength / max( optics.z, 1.0e-3 ) ); // Beer–Lambertの波長別の吸収。
	if ( ior <= 1.00001 ) { return g_OpaqueColorMap.Load( int3( int2( input.Position.xy ), 0 ) ).rgb * attenuation; } // 屈折率が空気と同じ場合の直進光。
	float entryReflection = SubstrateGlassFresnel( saturate( dot( normal, -viewRay ) ), 1.0 / ior ).x;
	float exitReflection = SubstrateGlassFresnel( saturate( dot( inwardExitNormal, -inGlass ) ), ior ).x;
	float3 transmission = attenuation * ( 1.0 - entryReflection ) * ( 1.0 - exitReflection );
	if ( dot( outgoing, outgoing ) < 0.001 ) { return 0.0; } // 全反射では背景からの光が届かない。

	// 出射面で一度反射してから、次の界面を通り抜ける光も求める。
	float3 internalReflection = 0.0;
	float3 internalRay = reflect( inGlass, inwardExitNormal );
	float3 inwardNextNormal = sphereRadius > 0.0 ? -normalize( -inwardExitNormal + 2.0 * dot( internalRay, inwardExitNormal ) * internalRay ) : -geometryNormal;
	float3 nextOutgoing = refract( internalRay, inwardNextNormal, ior );
	if ( exitReflection > 0.005 && dot( nextOutgoing, nextOutgoing ) > 0.001 )
	{
		float nextReflection = SubstrateGlassFresnel( saturate( dot( inwardNextNormal, -internalRay ) ), ior ).x;
		// 球と平行な板では、内部で鏡面反射した次の区間も最初と同じ長さ。
		internalReflection = attenuation * attenuation * ( 1.0 - entryReflection ) * exitReflection * ( 1.0 - nextReflection ) * SubstrateEnvironment( nextOutgoing, roughness, MatLighting( input.World, geometryNormal ) );
	}

	float frontDepth = MatViewDepth( input.World ); // この面より手前の景色を、屈折先から取り込まない。
	float exitDepth = MatViewDepth( exitPoint );
	float depth = MatGlassDepthAt( uv, size );
	float rayDepth = dot( outgoing, g_CameraForward.xyz );
	float directionWeight = smoothstep( 0.035, 0.30, rayDepth ); // 画面に投影しにくい出射方向ほど環境光を使う。
	float2 target = 0.0; // 深度を実際に横切った点。
	bool hit = false;
	if ( directionWeight > 0.0 ) { hit = MatGlassFindBackground( exitPoint, outgoing, size, exitDepth, depth, target ); }
	float fineDepth = hit ? MatGlassDepthAt( target, size ) : exitDepth;
	float depthGuard = max( frontDepth, exitDepth ) + max( 0.002, frontDepth * 0.001 );
	float blurPixels = min( 28.0, roughness * roughness * size.y * 0.16 * saturate( ( fineDepth - exitDepth ) / 1.2 ) );
	float centerWeight = 0.0;
	if ( hit )
	{
		float2 edge = min( target, 1.0 - target ) * size;
		float fadePixels = max( 12.0, min( size.x, size.y ) * 0.18 ) + blurPixels; // ぼかしが画面から欠ける前に環境光へ移す。
		float edgeWeight = smoothstep( 0.0, fadePixels, min( edge.x, edge.y ) );
		centerWeight = directionWeight * edgeWeight * smoothstep( depthGuard, depthGuard + 0.07, fineDepth );
	}

	// 画面上で見つからない光は、同じ出射方向と粗さで環境から求める。
	float3 fallback = 0.0;
	if ( centerWeight < 1.0 ) { fallback = SubstrateEnvironment( outgoing, roughness, MatLighting( input.World, geometryNormal ) ); }
	if ( centerWeight <= 0.0 ) { return fallback * transmission + internalReflection; }
	float3 center = g_OpaqueColorMap.SampleLevel( g_Sampler, target, 0 ).rgb;
	if ( blurPixels < 0.65 ) { return lerp( fallback, center, centerWeight ) * transmission + internalReflection; }

	// 粗い面の周囲を円形に標本化する。各画素で手前の物体の色を省き、残った重みで正規化する。
	static const float2 offsets[24] = {
		float2( 0.14434, 0.00000 ), float2( -0.18434, 0.16887 ), float2( 0.02822, -0.32151 ),
		float2( 0.23235, 0.30306 ), float2( -0.42639, -0.07542 ), float2( 0.40392, -0.25694 ),
		float2( -0.13510, 0.50257 ), float2( -0.25765, -0.49610 ), float2( 0.55901, 0.20415 ),
		float2( -0.58155, 0.24006 ), float2( 0.28035, -0.59909 ), float2( 0.20717, 0.66049 ),
		float2( -0.62441, -0.36186 ), float2( 0.73251, -0.16104 ), float2( -0.44704, 0.63586 ),
		float2( -0.10328, -0.79697 ), float2( 0.63401, 0.53435 ), float2( -0.85318, 0.03528 ),
		float2( 0.62233, -0.61930 ), float2( -0.04164, 0.90043 ), float2( -0.59215, -0.70959 ),
		float2( 0.93803, 0.12621 ), float2( -0.79479, 0.55300 ), float2( 0.21718, -0.96540 )
	};
	float3 accumulated = center;
	float sumWeight = 1.0;
	[unroll] for ( int tap = 0; tap < 24; ++tap )
	{
		float2 sampleUv = target + offsets[tap] * blurPixels / size;
		float sampleDepth = MatGlassDepthAt( sampleUv, size );
		float weight = ( all( sampleUv >= 0.0 ) && all( sampleUv <= 1.0 ) ) ? smoothstep( depthGuard, depthGuard + 0.035, sampleDepth ) * ( 1.0 - 0.65 * dot( offsets[tap], offsets[tap] ) ) : 0.0;
		accumulated += weight * g_OpaqueColorMap.SampleLevel( g_Sampler, saturate( sampleUv ), 0 ).rgb;
		sumWeight += weight;
	}
	return lerp( fallback, accumulated / sumWeight, centerWeight ) * transmission + internalReflection;
}
