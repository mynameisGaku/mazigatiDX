// SPDX-License-Identifier: MIT

// 画面を囲む四平面の内側だけに光線の区間を絞る。
bool MatGlassClipRay( float4 start, float4 direction, inout float first, inout float last )
{
	float4 edge = start.w + float4( start.x, -start.x, start.y, -start.y );
	float4 speed = direction.w + float4( direction.x, -direction.x, direction.y, -direction.y );
	[unroll] for ( int plane = 0; plane < 4; ++plane )
	{
		if ( abs( speed[plane] ) < 1.0e-6 )
		{
			if ( edge[plane] < 0.0 ) { return false; }
		}
		else
		{
			float crossing = -edge[plane] / speed[plane];
			if ( speed[plane] > 0.0 ) { first = max( first, crossing ); }
			else { last = min( last, crossing ); }
		}
	}
	return last > first;
}

// 透視除算前の同じ直線から、途中の画面座標を求める。
float2 MatGlassRayUv( float4 start, float4 direction, float lengthAlongRay )
{
	float4 projected = start + direction * lengthAlongRay;
	return ( projected.xy / max( projected.w, 1.0e-4 ) ) * float2( 0.5, -0.5 ) + 0.5;
}

// 不透明物の補間なしの線形深度を読む。
float MatGlassDepthAt( float2 uv, uint2 size )
{
	int2 pixel = clamp( int2( uv * size ), int2( 0, 0 ), int2( size ) - 1 );
	return g_OpaqueDepthMap.Load( int3( pixel, 0 ) ).r * g_Time.z;
}

// 出射位置からの深度交差を探す。見つからなければ色画像を読まない。
bool MatGlassFindBackground( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, int steps, out float2 target )
{
	float rate = dot( outgoing, g_CameraForward.xyz );
	target = 0.0;
	if ( rate <= 0.01 || exitDepth >= g_Time.z ) { return false; }

	float4 start = mul( float4( exitPoint, 1.0 ), g_ViewProjection );
	float4 direction = mul( float4( outgoing, 0.0 ), g_ViewProjection );
	float first = max( 0.0, ( g_Time.y - exitDepth ) / rate );
	float limit = min( g_Time.z - exitDepth, max( 2.8, ( originalDepth - exitDepth ) * 1.65 ) ) / rate;
	if ( !MatGlassClipRay( start, direction, first, limit ) ) { return false; }

	float before = first;
	[loop] for ( int step = 1; step <= steps; ++step )
	{
		float fraction = (float)step / steps;
		float after = lerp( first, limit, fraction * fraction ); // ガラス付近の深度を細かく調べる。
		float2 uv = MatGlassRayUv( start, direction, after );
		float depth = MatGlassDepthAt( uv, size );
		if ( depth > minimumDepth && depth < g_Time.z && exitDepth + after * rate >= depth )
		{
			[unroll] for ( int refinement = 0; refinement < 3; ++refinement )
			{
				float middle = 0.5 * ( before + after );
				float nearbyDepth = MatGlassDepthAt( MatGlassRayUv( start, direction, middle ), size );
				if ( nearbyDepth > minimumDepth && nearbyDepth < g_Time.z && exitDepth + middle * rate >= nearbyDepth ) { after = middle; }
				else { before = middle; }
			}
			target = MatGlassRayUv( start, direction, after );
			float hitDepth = MatGlassDepthAt( target, size );
			float planarHit = ( hitDepth - exitDepth ) / rate;
			if ( planarHit >= before && planarHit <= after )
			{
				float2 refined = MatGlassRayUv( start, direction, planarHit );
				if ( abs( MatGlassDepthAt( refined, size ) - hitDepth ) < 0.006 ) { target = refined; }
			}
			return true;
		}
		before = after;
	}
	return false;
}

// 色を得られた割合をAに、重みを掛けた線形HDR色をRGBに返す。
float4 MatGlassReadRayPixel( float2 uv, uint2 size, float minimumDepth, float referenceDepth )
{
	float2 edge = min( uv, 1.0 - uv ) * size;
	float edgeDistance = min( edge.x, edge.y );
	if ( edgeDistance <= 0.0 ) { return 0.0; }
	float depth = MatGlassDepthAt( uv, size );
	if ( depth >= g_Time.z || depth <= minimumDepth ) { return 0.0; }
	float fadePixels = max( 8.0, min( size.x, size.y ) * 0.06 );
	float depthTolerance = max( 0.14, 0.045 * referenceDepth );
	float sameSurface = 1.0 - smoothstep( depthTolerance, 2.0 * depthTolerance, abs( depth - referenceDepth ) );
	float weight = smoothstep( 0.0, fadePixels, edgeDistance ) * smoothstep( minimumDepth, minimumDepth + 0.045, depth ) * sameSurface;
	return float4( weight * g_OpaqueColorMap.SampleLevel( g_Sampler, uv, 0 ).rgb, weight );
}

// 光線が代表する画素範囲を、近い深度の色から再構成する。
float4 MatGlassGatherFootprint( float2 target, uint2 size, float minimumDepth, float depth, float2 axisX, float2 axisY )
{
	float4 color = MatGlassReadRayPixel( target, size, minimumDepth, depth );
	float extent = max( length( axisX ), length( axisY ) );
	float amount = smoothstep( 0.6, 2.0, extent );
	if ( amount <= 0.0 ) { return color; }

	// 各区間の中央と四方で色を積算し、手前の物体や深度の切れ目をまたぐ色は省く。
	const float2 offsets[4] = { float2( 0.91, 0.41 ), float2( -0.41, 0.91 ), float2( -0.91, -0.41 ), float2( 0.41, -0.91 ) };
	float limitScale = min( 1.0, 28.0 / extent );
	float4 nearby = 0.0;
	[unroll] for ( int sampleIndex = 0; sampleIndex < 4; ++sampleIndex )
	{
		float2 uv = target + ( offsets[sampleIndex].x * axisX + offsets[sampleIndex].y * axisY ) * limitScale / size;
		nearby += MatGlassReadRayPixel( uv, size, minimumDepth, depth );
	}
	return lerp( color, nearby * 0.25, 0.65 * amount );
}

// 1標本が受け持つ角度の広がりを、背景の位置での画素半径に換算する。
float MatGlassRoughRadius( uint2 size, float depth, float distance, float roughness )
{
	float focalPixels = 0.5 * size.y * length( float3( g_ViewProjection[0][1], g_ViewProjection[1][1], g_ViewProjection[2][1] ) );
	float eyeScale = g_CameraForward.w > 0.5 ? 1.0 : 1.0 / max( depth, 0.1 );
	return min( 28.0, focalPixels * eyeScale * distance * roughness * roughness * 0.42 );
}

// 画面の色が欠けた割合は、同じ出射方向の環境光で補う。
float3 MatGlassCompleteRay( float4 scene, float3 outgoing, float roughness, SubstrateLighting lighting )
{
	if ( scene.a >= 1.0 ) { return scene.rgb; }
	return scene.rgb + ( 1.0 - scene.a ) * SubstrateEnvironment( outgoing, roughness * 0.35, lighting );
}

// 粗い面の複数の光線は、それぞれが受け持つ範囲を近い深度の色から再構成する。
float3 MatGlassSampleRay( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, SubstrateLighting lighting, float roughness )
{
	float2 target;
	float4 scene = 0.0;
	if ( MatGlassFindBackground( exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, 7, target ) )
	{
		float depth = MatGlassDepthAt( target, size );
		float distance = max( depth - exitDepth, 0.0 ) / max( dot( outgoing, g_CameraForward.xyz ), 0.01 );
		float radius = MatGlassRoughRadius( size, depth, distance, roughness );
		scene = MatGlassGatherFootprint( target, size, minimumDepth, depth, float2( radius, 0.0 ), float2( 0.0, radius ) );
	}
	return MatGlassCompleteRay( scene, outgoing, roughness, lighting );
}

struct MatGlassRayDifferentials
{
	float4 startX; // 隣の画素へ進んだときの出射位置の変化。
	float4 startY;
	float4 directionX; // 隣の画素へ進んだときの出射方向の変化。
	float4 directionY;
};

// 画素対の変化量は、探索の分岐や画素を捨てる処理より前に計算する。
MatGlassRayDifferentials MatGlassDifferentiateRay( float4 start, float4 direction )
{
	MatGlassRayDifferentials differential;
	differential.startX = ddx( start );
	differential.startY = ddy( start );
	differential.directionX = ddx( direction );
	differential.directionY = ddy( direction );
	return differential;
}

// 透視除算での変化量を、片側半画素分の背景上の移動量に直す。
float2 MatGlassProjectDifferential( float4 hit, float4 differential, uint2 size )
{
	float inverseW = rcp( max( hit.w, 0.0001 ) );
	return ( differential.xy - hit.xy * ( differential.w * inverseW ) ) * ( inverseW * float2( 0.25, -0.25 ) * size );
}

// 画素の投影と材質のぼけを二次モーメントで合成し、楕円の二軸に戻す。
float4 MatGlassGatherEllipse( float2 target, uint2 size, float minimumDepth, float depth, float2 pixelX, float2 pixelY, float2 roughX, float2 roughY )
{
	float xx = pixelX.x * pixelX.x + pixelY.x * pixelY.x + roughX.x * roughX.x + roughY.x * roughY.x;
	float xy = pixelX.x * pixelX.y + pixelY.x * pixelY.y + roughX.x * roughX.y + roughY.x * roughY.y;
	float yy = pixelX.y * pixelX.y + pixelY.y * pixelY.y + roughX.y * roughX.y + roughY.y * roughY.y;
	float width = sqrt( max( xx, 1.0e-8 ) );
	float shear = xy / width;
	return MatGlassGatherFootprint( target, size, minimumDepth, depth, float2( width, shear ), float2( 0.0, sqrt( max( yy - shear * shear, 0.0 ) ) ) );
}

// 磨いた面の代表光線では、1画素内で光線が広がる方向を背景のフィルターに反映する。
float3 MatGlassSampleCentral( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, float roughness, SubstrateLighting lighting, MatGlassRayDifferentials differential )
{
	float2 target;
	float4 scene = 0.0;
	if ( MatGlassFindBackground( exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, 10, target ) )
	{
		float depth = MatGlassDepthAt( target, size );
		float distance = max( depth - exitDepth, 0.0 ) / max( dot( outgoing, g_CameraForward.xyz ), 0.01 );
		float4 hit = mul( float4( exitPoint + distance * outgoing, 1.0 ), g_ViewProjection );
		float2 axisX = MatGlassProjectDifferential( hit, differential.startX + distance * differential.directionX, size );
		float2 axisY = MatGlassProjectDifferential( hit, differential.startY + distance * differential.directionY, size );
		float radius = MatGlassRoughRadius( size, depth, distance, roughness );
		scene = MatGlassGatherEllipse( target, size, minimumDepth, depth, axisX, axisY, float2( radius, 0.0 ), float2( 0.0, radius ) );
	}
	return MatGlassCompleteRay( scene, outgoing, roughness, lighting );
}

// 反射の代表光線を不透明シーンまで追い、取得できた線形HDR色とその割合を返す。
float4 MatGlassScreenReflection( float3 world, float3 normal, float3 view, float3 reflected, float roughness, float strength )
{
	float4 start = mul( float4( world, 1.0 ), g_ViewProjection );
	float4 direction = mul( float4( reflected, 0.0 ), g_ViewProjection );
	MatGlassRayDifferentials differential = MatGlassDifferentiateRay( start, direction );

	float rate = dot( reflected, g_CameraForward.xyz );
	float confidence = saturate( strength ) * smoothstep( 0.02, 0.30, rate );
	if ( confidence <= 0.0 ) { return 0.0; }

	uint2 size;
	g_OpaqueColorMap.GetDimensions( size.x, size.y );
	float frontDepth = MatViewDepth( world );
	float originalDepth = MatGlassDepthAt( MatGlassRayUv( start, direction, 0.0 ), size );
	float minimumDepth = frontDepth + max( 0.006, frontDepth * 0.001 );
	float2 target;
	if ( !MatGlassFindBackground( world, reflected, size, frontDepth, originalDepth, minimumDepth, 10, target ) ) { return 0.0; }

	float depth = MatGlassDepthAt( target, size );
	float distance = max( depth - frontDepth, 0.0 ) / rate;
	float4 hit = start + direction * distance;
	float2 pixelX = MatGlassProjectDifferential( hit, differential.startX + distance * differential.directionX, size );
	float2 pixelY = MatGlassProjectDifferential( hit, differential.startY + distance * differential.directionY, size );

	// 反射式を法線で微分し、微細面の傾きが背景上で広がる方向を求める。
	float cosine = saturate( dot( normal, view ) );
	float3 inPlane = SubstrateSafeNormalize( view - normal * cosine, SubstrateMakeTangent( normal, float3( 1.0, 0.0, 0.0 ) ) );
	float3 acrossPlane = cross( normal, inPlane );
	float slope = roughness * roughness;
	float3 lobeAlong = slope * ( dot( view, inPlane ) * normal + cosine * inPlane );
	float3 lobeAcross = slope * ( dot( view, acrossPlane ) * normal + cosine * acrossPlane );
	float2 roughX = MatGlassProjectDifferential( hit, mul( float4( 4.0 * distance * lobeAlong, 0.0 ), g_ViewProjection ), size );
	float2 roughY = MatGlassProjectDifferential( hit, mul( float4( 4.0 * distance * lobeAcross, 0.0 ), g_ViewProjection ), size );
	// 取得できる範囲より広いぼけは、欠けた光を前計算した環境へ渡す。
	float lobeExtent = max( length( roughX ), length( roughY ) );
	confidence *= 1.0 - smoothstep( 22.0, 100.0, lobeExtent );
	return confidence * MatGlassGatherEllipse( target, size, minimumDepth, depth, pixelX, pixelY, roughX, roughY );
}

// Dupuy・Benyoubの球冠から、視線に対して見えるGGX法線を求める。
float3 MatGlassVisibleNormal( float3 samplePoint, float alpha, float3 stretchedView, float3 normal, float3 tangent, float3 bitangent )
{
	float capZ = 1.0 - samplePoint.z * ( 1.0 + stretchedView.z );
	float3 cap = float3( samplePoint.xy * sqrt( saturate( 1.0 - capZ * capZ ) ), capZ );
	float3 halfVector = stretchedView + cap;
	return normalize( alpha * ( halfVector.x * tangent + halfVector.y * bitangent ) + max( halfVector.z, 1.0e-5 ) * normal );
}

// 出射面の微細な向きに応じて光線を曲げ、出る先の色と出られた光の割合を積算する。
float3 MatGlassRoughExit( float3 inGlass, float3 inwardNormal, float3 exitPoint, uint2 size, float exitDepth, float originalDepth, float minimumDepth, float ior, float roughness, SubstrateLighting lighting, out float transmitted )
{
	// 同じ面で毎回同じ分布を使う。時間方向の蓄積が無くても粒が移動しない。
	static const float3 samples[16] = {
		float3( 1.000000, 0.000000, 0.031250 ), float3( -0.737369, 0.675490, 0.093750 ), float3( 0.087426, -0.996171, 0.156250 ), float3( 0.608439, 0.793601, 0.218750 ),
		float3( -0.984713, -0.174182, 0.281250 ), float3( 0.843755, -0.536728, 0.343750 ), float3( -0.259604, 0.965715, 0.406250 ), float3( -0.460907, -0.887448, 0.468750 ),
		float3( 0.939321, 0.343039, 0.531250 ), float3( -0.924346, 0.381556, 0.593750 ), float3( 0.423846, -0.905734, 0.656250 ), float3( 0.299284, 0.954164, 0.718750 ),
		float3( -0.865211, -0.501408, 0.781250 ), float3( 0.976676, -0.214719, 0.843750 ), float3( -0.575129, 0.818062, 0.906250 ), float3( -0.128511, -0.991708, 0.968750 )
	};
	float alpha = roughness * roughness;
	float3 right = float3( g_ViewProjection[0][0], g_ViewProjection[1][0], g_ViewProjection[2][0] );
	float3 tangent = SubstrateMakeTangent( inwardNormal, SubstrateSafeNormalize( right, float3( 1.0, 0.0, 0.0 ) ) );
	float3 bitangent = cross( inwardNormal, tangent );
	// カメラの水平軸から基底を作り、垂直入射の近くでサンプルの並びが回らないようにする。
	float3 view = float3( dot( -inGlass, tangent ), dot( -inGlass, bitangent ), max( -dot( inGlass, inwardNormal ), 1.0e-5 ) );
	float3 stretchedView = normalize( float3( view.xy * alpha, view.z ) );
	float3 result = 0.0;
	transmitted = 0.0;
	[loop] for ( int tap = 0; tap < 16; ++tap )
	{
		float3 microNormal = MatGlassVisibleNormal( samples[tap], alpha, stretchedView, inwardNormal, tangent, bitangent );
		float3 direction = refract( inGlass, microNormal, ior );
		float outgoingCos = -dot( direction, inwardNormal );
		if ( outgoingCos > 1.0e-4 )
		{
			float fresnel = SubstrateGlassFresnel( saturate( -dot( inGlass, microNormal ) ), ior ).x;
			float masking = 2.0 * outgoingCos / ( outgoingCos + sqrt( alpha * alpha + ( 1.0 - alpha * alpha ) * outgoingCos * outgoingCos ) );
			float weight = ( 1.0 - fresnel ) * masking / 16.0;
			result += weight * MatGlassSampleRay( exitPoint, direction, size, exitDepth, originalDepth, minimumDepth, lighting, roughness );
			transmitted += weight;
		}
	}
	return result;
}

// 規定したフレネルと透過率を使い、ガラス越しに届いた線形HDRの色を返す。
float3 MatGlassTransmission( VertexOutput input, float3 shadingNormal, float3 transmittance, float4 optics, float sphereRadius )
{
	uint2 size;
	g_OpaqueColorMap.GetDimensions( size.x, size.y );
	float2 uv = input.Position.xy / size;
	float3 viewRay = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : normalize( input.World - g_CameraPosition.xyz );
	float3 geometryNormal = SubstrateSafeNormalize( input.Normal, -viewRay );
	float3 normal = SubstrateGlassNormal( SubstrateSafeNormalize( shadingNormal, geometryNormal ), geometryNormal, -viewRay );
	float ior = clamp( optics.x, 1.0, 2.5 );
	float roughness = saturate( optics.w );
	float3 inGlass = refract( viewRay, normal, 1.0 / ior );
	if ( dot( inGlass, geometryNormal ) >= -1.0e-4 ) { inGlass = refract( viewRay, geometryNormal, 1.0 / ior ); }

	// 球は実際の弦、板は法線方向の厚みから、ガラス内部を通り抜ける距離を求める。
	float cosineInside = max( -dot( inGlass, geometryNormal ), 1.0e-3 );
	float pathLength = sphereRadius > 0.0 ? 2.0 * sphereRadius * cosineInside : max( optics.y, 0.0 ) / cosineInside;
	float3 exitPoint = input.World + inGlass * pathLength;
	float3 inwardExitNormal = sphereRadius > 0.0 ? -normalize( geometryNormal + inGlass * ( 2.0 * cosineInside ) ) : geometryNormal;
	float3 outgoing = refract( inGlass, inwardExitNormal, ior );
	// 画素対の変化量は、全反射や材質ごとの分岐で画素を落とす前に求める。
	float4 clipExit = mul( float4( exitPoint, 1.0 ), g_ViewProjection );
	float4 clipDirection = mul( float4( outgoing, 0.0 ), g_ViewProjection );
	MatGlassRayDifferentials differential = MatGlassDifferentiateRay( clipExit, clipDirection );
	clip( -dot( geometryNormal, viewRay ) );
	float3 attenuation = pow( clamp( transmittance, 1.0e-4, 1.0 ), pathLength / max( optics.z, 1.0e-3 ) );
	if ( ior <= 1.00001 ) { return g_OpaqueColorMap.Load( int3( int2( input.Position.xy ), 0 ) ).rgb * attenuation; }

	float entryReflection = SubstrateGlassFresnel( saturate( dot( normal, -viewRay ) ), 1.0 / ior ).x;
	float exitReflection = SubstrateGlassFresnel( saturate( dot( inwardExitNormal, -inGlass ) ), ior ).x;
	SubstrateLighting lighting = MatLighting( input.World, geometryNormal );
	float frontDepth = MatViewDepth( input.World );
	float exitDepth = MatViewDepth( exitPoint );
	float originalDepth = MatGlassDepthAt( uv, size );
	float minimumDepth = max( frontDepth, exitDepth ) + max( 0.006, frontDepth * 0.001 );
	float transmitted = 0.0;
	float3 direct = 0.0;
	// 中間の粗さで色と透過率を同じ割合でつなぐ。範囲の外では片方の経路だけを実行する。
	float distributionWeight = smoothstep( 0.05, 0.115, roughness );
	if ( distributionWeight < 1.0 && dot( outgoing, outgoing ) > 0.001 )
	{
		transmitted = 1.0 - exitReflection;
		direct = transmitted * MatGlassSampleCentral( exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, roughness, lighting, differential );
	}
	if ( distributionWeight > 0.0 )
	{
		float multipleRayTransmission;
		float3 multipleRayColor = MatGlassRoughExit( inGlass, inwardExitNormal, exitPoint, size, exitDepth, originalDepth, minimumDepth, ior, roughness, lighting, multipleRayTransmission );
		direct = lerp( direct, multipleRayColor, distributionWeight );
		transmitted = lerp( transmitted, multipleRayTransmission, distributionWeight );
	}

	// 残った光の範囲で、内部で一度反射して次の面から出る寄与を足す。
	float3 internalReflection = 0.0;
	float bounceWeight = min( exitReflection, 1.0 - transmitted );
	if ( bounceWeight > 0.005 )
	{
		float3 internalRay = reflect( inGlass, inwardExitNormal );
		float3 inwardNextNormal = sphereRadius > 0.0 ? -normalize( -inwardExitNormal + 2.0 * dot( internalRay, inwardExitNormal ) * internalRay ) : -geometryNormal;
		float3 nextOutgoing = refract( internalRay, inwardNextNormal, ior );
		if ( dot( nextOutgoing, nextOutgoing ) > 0.001 )
		{
			float nextReflection = SubstrateGlassFresnel( saturate( dot( inwardNextNormal, -internalRay ) ), ior ).x;
			internalReflection = attenuation * bounceWeight * ( 1.0 - nextReflection ) * SubstrateEnvironment( nextOutgoing, roughness, lighting );
		}
	}
	return attenuation * ( 1.0 - entryReflection ) * ( direct + internalReflection );
}
