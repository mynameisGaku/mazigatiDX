// SPDX-License-Identifier: MIT

// 画面を囲む四平面の内側だけに光線の区間を絞る。
bool MatGlassClipRay( float4 start, float4 direction, inout float first, inout float last )
{
	float4 edge = start.w + float4( start.x, -start.x, start.y, -start.y );
	float4 speed = direction.w + float4( direction.x, -direction.x, direction.y, -direction.y );
	// 平行な面の外側を通る光線は、画面には入らない。
	bool4 parallel = abs( speed ) < 1.0e-6;
	if ( any( parallel & ( edge < 0.0 ) ) )
	{
		return false;
	}
	// 四平面の交点のうち、入る区間の始点と出る区間の終点を絞る。
	float4 crossing = -edge / ( parallel ? 1.0 : speed );
	float4 entry = ( speed >= 1.0e-6 ) ? crossing : first;
	float4 exit = ( speed <= -1.0e-6 ) ? crossing : last;
	first = max( first, max( max( entry.x, entry.y ), max( entry.z, entry.w ) ) );
	last = min( last, min( min( exit.x, exit.y ), min( exit.z, exit.w ) ) );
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

// 出射位置からの交点と、そこで読み取った深度を返す。交点がなければ色画像を読まない。
bool MatGlassFindBackground( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, int steps, out float2 target, out float hitDepth )
{
	float rate = dot( outgoing, g_CameraForward.xyz );
	target = 0.0;
	hitDepth = 0.0;
	if ( rate <= 0.01 || exitDepth >= g_Time.z )
	{
		return false;
	}

	float4 start = mul( float4( exitPoint, 1.0 ), g_ViewProjection );
	float4 direction = mul( float4( outgoing, 0.0 ), g_ViewProjection );
	float first = max( 0.0, ( g_Time.y - exitDepth ) / rate );
	float limit = min( g_Time.z - exitDepth, max( 2.8, ( originalDepth - exitDepth ) * 1.65 ) ) / rate;
	if ( !MatGlassClipRay( start, direction, first, limit ) )
	{
		return false;
	}

	float before = first;
	[loop] for ( int step = 1; step <= steps; ++step )
	{
		float fraction = (float)step / steps;
		float after = lerp( first, limit, fraction * fraction ); // ガラス付近の深度を細かく調べる。
		float2 uv = MatGlassRayUv( start, direction, after );
		float depth = MatGlassDepthAt( uv, size );
		if ( depth > minimumDepth && depth < g_Time.z && exitDepth + after * rate >= depth )
		{
			// 区間の奥側を更新するときだけ、交点の座標と深度を対で差し替える。
			target = uv;
			hitDepth = depth;
			[loop] for ( int refinement = 0; refinement < 3; ++refinement )
			{
				float middle = 0.5 * ( before + after );
				float2 middleUv = MatGlassRayUv( start, direction, middle ); // 探索区間の中央を投影した位置。
				float nearbyDepth = MatGlassDepthAt( middleUv, size );
				if ( nearbyDepth > minimumDepth && nearbyDepth < g_Time.z && exitDepth + middle * rate >= nearbyDepth )
				{
					after = middle;
					target = middleUv;
					hitDepth = nearbyDepth;
				}
				else
				{
					before = middle;
				}
			}
			float planarHit = ( hitDepth - exitDepth ) / rate;
			if ( planarHit >= before && planarHit <= after )
			{
				float2 refined = MatGlassRayUv( start, direction, planarHit );
				float refinedDepth = MatGlassDepthAt( refined, size ); // 平面との交点にある実際の深度。
				if ( abs( refinedDepth - hitDepth ) < 0.006 )
				{
					target = refined;
					hitDepth = refinedDepth;
				}
			}
			return true;
		}
		before = after;
	}
	return false;
}

// 色を得られた割合をAに、重みを掛けた線形HDR色をRGBに返す。
float4 MatGlassReadRayPixel( float2 uv, uint2 size, float minimumDepth, float referenceDepth, float depth )
{
	float2 edge = min( uv, 1.0 - uv ) * size;
	float edgeDistance = min( edge.x, edge.y );
	if ( edgeDistance <= 0.0 )
	{
		return 0.0;
	}
	if ( depth >= g_Time.z || depth <= minimumDepth )
	{
		return 0.0;
	}
	float fadePixels = max( 8.0, min( size.x, size.y ) * 0.06 );
	float depthTolerance = max( 0.14, 0.045 * referenceDepth );
	float sameSurface = 1.0 - smoothstep( depthTolerance, 2.0 * depthTolerance, abs( depth - referenceDepth ) );
	float weight = smoothstep( 0.0, fadePixels, edgeDistance ) * smoothstep( minimumDepth, minimumDepth + 0.045, depth ) * sameSurface;
	return float4( weight * g_OpaqueColorMap.SampleLevel( g_Sampler, uv, 0 ).rgb, weight );
}

// 光線が代表する画素範囲を、近い深度の色から再構成する。
float4 MatGlassGatherFootprint( float2 target, uint2 size, float minimumDepth, float depth, float2 axisX, float2 axisY )
{
	float4 color = MatGlassReadRayPixel( target, size, minimumDepth, depth, depth );
	float extent = max( length( axisX ), length( axisY ) );
	float amount = smoothstep( 0.6, 2.0, extent );
	if ( amount <= 0.0 )
	{
		return color;
	}

	// 各区間の中央と四方で色を積算し、手前の物体や深度の切れ目をまたぐ色は省く。
	const float2 offsets[4] = { float2( 0.91, 0.41 ), float2( -0.41, 0.91 ), float2( -0.91, -0.41 ), float2( 0.41, -0.91 ) };
	float limitScale = min( 1.0, 28.0 / extent );
	float4 nearby = 0.0;
	[loop] for ( int sampleIndex = 0; sampleIndex < 4; ++sampleIndex )
	{
		float2 uv = target + ( offsets[sampleIndex].x * axisX + offsets[sampleIndex].y * axisY ) * limitScale / size;
		nearby += MatGlassReadRayPixel( uv, size, minimumDepth, depth, MatGlassDepthAt( uv, size ) );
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
	if ( scene.a >= 1.0 )
	{
		return scene.rgb;
	}
	return scene.rgb + ( 1.0 - scene.a ) * SubstrateEnvironment( outgoing, roughness * 0.35, lighting );
}

// 平行な板では出射光がほぼ元の視線に戻る。空や画面端も現在の視点にある色で補う。
float3 MatGlassCompleteTransmission( float4 scene, float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, float roughness, SubstrateLighting lighting )
{
	if ( g_Options.z > 0.5 && scene.a < 1.0 )
	{
		float rate = dot( outgoing, g_CameraForward.xyz ); // カメラの前方へ進む速さ。
		if ( rate > 0.01 && originalDepth > minimumDepth )
		{
			float distance = ( originalDepth - exitDepth ) / rate; // 空なら遠い面まで伸ばす。
			float4 projected = mul( float4( exitPoint + distance * outgoing, 1.0 ), g_ViewProjection ); // 板の厚みによる横ずれも含めた位置。
			float2 target = projected.xy / max( projected.w, 1.0e-4 ) * float2( 0.5, -0.5 ) + 0.5; // 出射光が通る画面上の位置。
			float2 halfPixel = 0.5 / size; // 折り返し設定のサンプラーが反対端を読むのを避ける。
			if ( all( target >= -halfPixel ) && all( target <= 1.0 + halfPixel ) && MatGlassDepthAt( target, size ) > minimumDepth )
			{
				return scene.rgb + ( 1.0 - scene.a ) * g_OpaqueColorMap.SampleLevel( g_Sampler, clamp( target, halfPixel, 1.0 - halfPixel ), 0 ).rgb;
			}
		}
	}
	return MatGlassCompleteRay( scene, outgoing, roughness, lighting );
}

// 粗い面の複数の光線は、それぞれが受け持つ範囲を近い深度の色から再構成する。
float3 MatGlassSampleRay( float3 exitPoint, float3 outgoing, uint2 size, float exitDepth, float originalDepth, float minimumDepth, SubstrateLighting lighting, float roughness )
{
	float2 target;
	float depth; // 交点の深度を周辺画素との比較にも使う。
	float4 scene = 0.0;
	if ( MatGlassFindBackground( exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, 7, target, depth ) )
	{
		float distance = max( depth - exitDepth, 0.0 ) / max( dot( outgoing, g_CameraForward.xyz ), 0.01 );
		float radius = MatGlassRoughRadius( size, depth, distance, roughness );
		scene = MatGlassGatherFootprint( target, size, minimumDepth, depth, float2( radius, 0.0 ), float2( 0.0, radius ) );
	}
	return MatGlassCompleteTransmission( scene, exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, roughness, lighting );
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
	float depth; // 交点の深度を周辺画素との比較にも使う。
	float4 scene = 0.0;
	if ( MatGlassFindBackground( exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, 10, target, depth ) )
	{
		float distance = max( depth - exitDepth, 0.0 ) / max( dot( outgoing, g_CameraForward.xyz ), 0.01 );
		float4 hit = mul( float4( exitPoint + distance * outgoing, 1.0 ), g_ViewProjection );
		float2 axisX = MatGlassProjectDifferential( hit, differential.startX + distance * differential.directionX, size );
		float2 axisY = MatGlassProjectDifferential( hit, differential.startY + distance * differential.directionY, size );
		float radius = MatGlassRoughRadius( size, depth, distance, roughness );
		scene = MatGlassGatherEllipse( target, size, minimumDepth, depth, axisX, axisY, float2( radius, 0.0 ), float2( 0.0, radius ) );
	}
	return MatGlassCompleteTransmission( scene, exitPoint, outgoing, size, exitDepth, originalDepth, minimumDepth, roughness, lighting );
}

struct MatGlassReflectionOrigin
{
	float3 world; // 反射光線が出るワールド位置。
	uint2 size; // 不透明色と深度の寸法。
	float depth; // 表面の線形深度。
	float originalDepth; // 同じ画素の不透明深度。探索距離の目安に使う。
	float minimumDepth; // 反射として読める深度の下限。
};

// 反射の代表光線を不透明シーンまで追い、取得できた線形HDR色とその割合を返す。
float4 MatGlassMirrorReflection( MatGlassReflectionOrigin origin, float3 normal, float3 view, float3 reflected, float roughness, float4 start, float4 direction, MatGlassRayDifferentials differential )
{
	float rate = dot( reflected, g_CameraForward.xyz );
	float confidence = smoothstep( 0.02, 0.30, rate );
	if ( confidence <= 0.0 )
	{
		return 0.0;
	}

	float2 target;
	float depth; // 交点の深度を周辺画素との比較にも使う。
	if ( !MatGlassFindBackground( origin.world, reflected, origin.size, origin.depth, origin.originalDepth, origin.minimumDepth, 10, target, depth ) )
	{
		return 0.0;
	}

	float distance = max( depth - origin.depth, 0.0 ) / rate;
	float4 hit = start + direction * distance;
	float2 pixelX = MatGlassProjectDifferential( hit, differential.startX + distance * differential.directionX, origin.size );
	float2 pixelY = MatGlassProjectDifferential( hit, differential.startY + distance * differential.directionY, origin.size );

	// 反射式を法線で微分し、微細面の傾きが背景上で広がる方向を求める。
	float cosine = saturate( dot( normal, view ) );
	float3 inPlane = SubstrateSafeNormalize( view - normal * cosine, SubstrateMakeTangent( normal, float3( 1.0, 0.0, 0.0 ) ) );
	float3 acrossPlane = cross( normal, inPlane );
	float slope = roughness * roughness;
	float3 lobeAlong = slope * ( dot( view, inPlane ) * normal + cosine * inPlane );
	float3 lobeAcross = slope * ( dot( view, acrossPlane ) * normal + cosine * acrossPlane );
	float2 roughX = MatGlassProjectDifferential( hit, mul( float4( 4.0 * distance * lobeAlong, 0.0 ), g_ViewProjection ), origin.size );
	float2 roughY = MatGlassProjectDifferential( hit, mul( float4( 4.0 * distance * lobeAcross, 0.0 ), g_ViewProjection ), origin.size );
	// 取得できる範囲より広いぼけは、欠けた光を前計算した環境へ渡す。
	float lobeExtent = max( length( roughX ), length( roughY ) );
	confidence *= 1.0 - smoothstep( 22.0, 100.0, lobeExtent );
	return confidence * MatGlassGatherEllipse( target, origin.size, origin.minimumDepth, depth, pixelX, pixelY, roughX, roughY );
}

// Dupuy・Benyoubの球冠から、視線に対して見えるGGX法線を求める。
float3 MatGlassVisibleNormal( float3 samplePoint, float alpha, float3 stretchedView, float3 normal, float3 tangent, float3 bitangent )
{
	float capZ = 1.0 - samplePoint.z * ( 1.0 + stretchedView.z );
	float3 cap = float3( samplePoint.xy * sqrt( saturate( 1.0 - capZ * capZ ) ), capZ );
	float3 halfVector = stretchedView + cap;
	return normalize( alpha * ( halfVector.x * tangent + halfVector.y * bitangent ) + max( halfVector.z, 1.0e-5 ) * normal );
}

// 各方向が受け持つ不透明シーンの色と取得できた割合を求める。
float4 MatGlassSampleReflectionRay( MatGlassReflectionOrigin origin, float3 outgoing, float roughness )
{
	float rate = dot( outgoing, g_CameraForward.xyz );
	float confidence = smoothstep( 0.02, 0.30, rate );
	if ( confidence <= 0.0 )
	{
		return 0.0;
	}
	float2 target;
	float depth; // 交点の深度を周辺画素との比較にも使う。
	if ( !MatGlassFindBackground( origin.world, outgoing, origin.size, origin.depth, origin.originalDepth, origin.minimumDepth, 5, target, depth ) )
	{
		return 0.0;
	}

	float distance = max( depth - origin.depth, 0.0 ) / rate;
	float radius = MatGlassRoughRadius( origin.size, depth, distance, roughness );
	return confidence * MatGlassGatherFootprint( target, origin.size, origin.minimumDepth, depth, float2( radius, 0.0 ), float2( 0.0, radius ) );
}

// 視線から見えるGGX法線を8方向選び、反射できた色とその重みを積算する。
float3 MatGlassRoughReflection( MatGlassReflectionOrigin origin, float3 normal, float3 view, float3 eta, float roughness, out float3 coverage )
{
	// 同じ面では同じ位置を取る。方位を一定角ずつ回し、球冠の高さを8区間で分ける。
	static const float3 samples[8] = {
		float3( 1.000000, 0.000000, 0.0625 ), float3( -0.737369, 0.675490, 0.1875 ),
		float3( 0.087426, -0.996171, 0.3125 ), float3( 0.608439, 0.793601, 0.4375 ),
		float3( -0.984713, -0.174182, 0.5625 ), float3( 0.843755, -0.536728, 0.6875 ),
		float3( -0.259604, 0.965715, 0.8125 ), float3( -0.460907, -0.887448, 0.9375 )
	};
	float alpha = roughness * roughness;
	float alphaSquared = alpha * alpha;
	float3 right = float3( g_ViewProjection[0][0], g_ViewProjection[1][0], g_ViewProjection[2][0] );
	float3 tangent = SubstrateMakeTangent( normal, SubstrateSafeNormalize( right, float3( 1.0, 0.0, 0.0 ) ) );
	float3 bitangent = cross( normal, tangent );
	float ndv = max( dot( normal, view ), 1.0e-4 );
	float3 stretchedView = normalize( float3( dot( view, tangent ) * alpha, dot( view, bitangent ) * alpha, ndv ) );
	float viewRoot = sqrt( lerp( ndv * ndv, 1.0, alphaSquared ) );
	float3 totalWeight = 0.0;
	float3 sceneColor = 0.0;
	float3 sceneWeight = 0.0;
	[loop] for ( int tap = 0; tap < 8; ++tap )
	{
		float3 microNormal = MatGlassVisibleNormal( samples[tap], alpha, stretchedView, normal, tangent, bitangent );
		float3 outgoing = reflect( -view, microNormal );
		float ndl = dot( normal, outgoing );
		if ( ndl > 0.0 )
		{
			// 可視法線の標本に含まれる入射側の遮蔽を除き、Smithの両側の遮蔽との比を掛ける。
			float lightRoot = sqrt( lerp( ndl * ndl, 1.0, alphaSquared ) );
			float visibility = ndl * ( ndv + viewRoot ) / max( ndl * viewRoot + ndv * lightRoot, 1.0e-6 );
			float3 weight = visibility * SubstrateGlassFresnel( saturate( dot( view, microNormal ) ), eta );
			float4 sampleColor = MatGlassSampleReflectionRay( origin, outgoing, roughness );
			sceneColor += weight * sampleColor.rgb;
			sceneWeight += weight * sampleColor.a;
			totalWeight += weight;
		}
	}
	// 画面内で外れた方向の重みも分母に残し、環境マップが埋める割合として返す。
	float3 divisor = max( totalWeight, 1.0e-6 );
	coverage = saturate( sceneWeight / divisor );
	return sceneColor / divisor;
}

// 細い反射は代表光線、広い反射は複数方向の分布で計算し、粗さの途中で滑らかにつなぐ。
float3 MatGlassScreenReflection( float3 world, float3 normal, float3 view, float3 reflected, float roughness, float strength, float3 eta, out float3 coverage )
{
	float4 start = mul( float4( world, 1.0 ), g_ViewProjection );
	float4 direction = mul( float4( reflected, 0.0 ), g_ViewProjection );
	MatGlassRayDifferentials differential = MatGlassDifferentiateRay( start, direction );
	coverage = 0.0;
	float distributed = smoothstep( 0.16, 0.32, roughness );
	float rate = dot( reflected, g_CameraForward.xyz );
	// 代表光線が画面奥を向く輪郭付近に複数方向の探索を絞り、残りは環境マップで補う。
	float roughWeight = distributed * smoothstep( 0.32, 0.70, rate );
	if ( strength <= 0.0 || rate <= 0.02 || ( distributed >= 1.0 && roughWeight <= 0.0 ) )
	{
		return 0.0;
	}

	MatGlassReflectionOrigin origin;
	origin.world = world;
	g_OpaqueColorMap.GetDimensions( origin.size.x, origin.size.y );
	origin.depth = MatViewDepth( world );
	origin.originalDepth = MatGlassDepthAt( MatGlassRayUv( start, direction, 0.0 ), origin.size );
	origin.minimumDepth = origin.depth + max( 0.006, origin.depth * 0.001 );

	float4 mirror = 0.0;
	if ( distributed < 1.0 )
	{
		mirror = MatGlassMirrorReflection( origin, normal, view, reflected, roughness, start, direction, differential );
	}
	float3 sceneColor = mirror.rgb * ( 1.0 - distributed );
	coverage = mirror.a * ( 1.0 - distributed );
	if ( roughWeight > 0.0 )
	{
		float3 roughCoverage;
		float3 roughColor = MatGlassRoughReflection( origin, normal, view, eta, roughness, roughCoverage );
		sceneColor += roughWeight * roughColor;
		coverage += roughWeight * roughCoverage;
	}
	return sceneColor;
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

// 一番手前のガラスの反射を記録する。透明な部分では奥の面の深度を保つ。
float4 MatGlassSurfaceOutput( float4 color )
{
	if ( g_ReflectionOrigin.w > 0.5 )
	{
		clip( color.a - 1.0e-5 );
		color.rgb *= saturate( color.a );
	}
	return MatSceneOutput( color );
}

// 規定したフレネルと透過率を使い、ガラス越しに届いた線形HDRの色を返す。
float3 MatGlassTransmission( VertexOutput input, float3 shadingNormal, float3 transmittance, float4 optics, float sphereRadius )
{
	uint2 size;
	g_OpaqueColorMap.GetDimensions( size.x, size.y );
	float2 uv = input.Position.xy / size;
	float3 viewRay = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : normalize( input.World - g_CameraPosition.xyz );
	float3 geometryNormal = SubstrateSafeNormalize( input.Normal, -viewRay );
	[branch]
	if ( g_ReflectionOrigin.w > 0.5 )
	{
		// 透過の寄与だけを除く。反射と直接光は通常と同じ材質グラフで評価する。
		clip( -dot( geometryNormal, viewRay ) );
		return 0.0;
	}
	float3 normal = SubstrateGlassNormal( SubstrateSafeNormalize( shadingNormal, geometryNormal ), geometryNormal, -viewRay );
	float ior = clamp( optics.x, 1.0, 2.5 );
	float roughness = saturate( optics.w );
	float3 inGlass = refract( viewRay, normal, 1.0 / ior );
	if ( dot( inGlass, geometryNormal ) >= -1.0e-4 )
	{
		inGlass = refract( viewRay, geometryNormal, 1.0 / ior );
	}

	// 同じ材質を球と板で共有しても、平面上に球の裏側を作らない。
	sphereRadius = g_Options.z > 0.5 ? 0.0 : sphereRadius;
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
	float entryReflection = SubstrateGlassFresnel( saturate( dot( normal, -viewRay ) ), 1.0 / ior ).x;
	float exitReflection = SubstrateGlassFresnel( saturate( dot( inwardExitNormal, -inGlass ) ), ior ).x;
	if ( ior <= 1.00001 )
	{
		return g_OpaqueColorMap.Load( int3( int2( input.Position.xy ), 0 ) ).rgb * attenuation;
	}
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
