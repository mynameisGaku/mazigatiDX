// SPDX-License-Identifier: MIT

// ---- Substrate (the full model). The same math as NMaterialSubstrate::ShadeSlab ----
struct SubstrateSlab
{
	float3 BaseColor;
	float3 F0;
	float Roughness;
	float Metallic;
	float3 Emissive;
	float ClearCoat;
	float ClearCoatRoughness;
	float3 Subsurface;
	float Anisotropy;
	float ThinFilm;
	float3 Normal;         // the normal of this slab (world). Zero: the normal of the surface
	float3 Throughput;     // how much of this slab shows through the slabs above it
	float3 DiffuseScale;   // how much of the light scatters inside this slab
};

struct SubstrateGeometry
{
	float3 Normal;
	float3 Tangent;
	float3 ToLight;
	float3 ToCamera;
	float3 Position;
};

struct SubstrateLighting
{
	float3 LightColor;
	float Shadow;
	float3 SkyColor;
	float3 GroundColor;
	float3 AmbientColor;
	int NumPointLights;
	float4 PointLightPositions[4];   // xyz, w = radius
	float4 PointLightColors[4];
	float4 Environment;              // xy は一面の幅と高さ、z はパノラマの段数（0 は六面の反射画像）、w は強度
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	float3 ReflectionOrigin;         // ガラスの反射に使う六面の撮影位置。
#endif
};

// What depends on the view only (shared by every light)
struct SubstrateSurface
{
	float3 N;
	float3 V;
	float3 T;
	float3 B;
	float NdotV;
	float3 SpecularColor;
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	float3 GlassEta; // 空気 / ガラスの屈折率。鏡面反射に使う。
	float GlassWeight; // 金属と薄膜の指定がある場合は、既存の鏡面反射と混ぜる。
#endif
	float AlphaT;
	float AlphaB;
	float3 DiffuseColor;
	float3 SubsurfaceColor;
	float Coat;
	float CoatAlpha;
};

float3 SubstrateSafeNormalize( float3 v, float3 fallback )
{
	float lengthSquared = dot( v, v );
	return lengthSquared > 1.0e-12 ? v * rsqrt( lengthSquared ) : fallback;
}

#ifdef SUBSTRATE_GLASS_TRANSMISSION
// 周囲の画像から、反射光のうち不透明シーンで取得できる色と割合を求める。
float3 MatGlassScreenReflection( float3 world, float3 normal, float3 view, float3 reflected, float roughness, float strength, float3 eta, out float3 coverage );

// 誘電体界面の反射率。屈折率の比は入射側 / 出射側で、全反射なら1。
float3 SubstrateGlassFresnel( float cosine, float3 eta )
{
	float3 transmittedSquared = 1.0 - eta * eta * ( 1.0 - cosine * cosine );
	float3 transmitted = sqrt( max( transmittedSquared, 0.0 ) );
	float3 perpendicular = ( eta * cosine - transmitted ) / max( eta * cosine + transmitted, 1.0e-6 );
	float3 parallel = ( cosine - eta * transmitted ) / max( cosine + eta * transmitted, 1.0e-6 );
	float3 reflectance = 0.5 * ( perpendicular * perpendicular + parallel * parallel );
	return lerp( 1.0, reflectance, step( 1.0e-8, transmittedSquared ) ) * step( 1.0e-5, abs( eta - 1.0 ) );
}

// 輪郭では細かな凹凸の向きを形状の法線へ近づけ、入射面と出射面の計算を安定させる。
float3 SubstrateGlassNormal( float3 normal, float3 geometryNormal, float3 toCamera )
{
	float strength = smoothstep( 0.04, 0.30, dot( geometryNormal, toCamera ) );
	return SubstrateSafeNormalize( lerp( geometryNormal, normal, strength ), geometryNormal );
}
#endif

// A tangent perpendicular to the normal (an arbitrary one when the given tangent is degenerate)
float3 SubstrateMakeTangent( float3 N, float3 tangent )
{
	float3 other = abs( N.y ) < 0.99 ? cross( float3( 0.0, 1.0, 0.0 ), N ) : float3( 1.0, 0.0, 0.0 );
	float3 fallback = SubstrateSafeNormalize( other - N * dot( N, other ), float3( 1.0, 0.0, 0.0 ) );
	return SubstrateSafeNormalize( tangent - N * dot( N, tangent ), fallback );
}

// The tangent of the pixel (the direction in which U grows), from the screen-space derivatives of the position and the UV
float3 SubstrateTangent( float3 N, float3 worldPosition, float2 uv )
{
	float3 dpx = ddx( worldPosition );
	float3 dpy = ddy( worldPosition );
	float2 dux = ddx( uv );
	float2 duy = ddy( uv );
	float side = dux.x * duy.y - dux.y * duy.x < 0.0 ? -1.0 : 1.0;
	return SubstrateMakeTangent( N, ( dpx * duy.y - dpy * dux.y ) * side );
}

// The bitangent of the pixel (the direction in which V grows)
float3 SubstrateBitangent( float3 N, float3 worldPosition, float2 uv )
{
	float3 dpx = ddx( worldPosition );
	float3 dpy = ddy( worldPosition );
	float2 dux = ddx( uv );
	float2 duy = ddy( uv );
	float side = dux.x * duy.y - dux.y * duy.x < 0.0 ? -1.0 : 1.0;
	return SubstrateMakeTangent( N, ( dpy * dux.x - dpx * duy.x ) * side );
}

float SubstratePow5( float v )
{
	float squared = v * v;
	return squared * squared * v;
}

// 標準見た目は GGX のピークを残し、互換見た目は従来の高さに抑える。
float SubstrateLimitSpecular( float lobe )
{
#ifdef SCENE_LINEAR_OUTPUT
	return lobe;
#else
	return min( lobe, 16.0 );
#endif
}

float SubstrateSpecularLobe( float ndh, float ndl, float ndv, float alpha )
{
	float alphaSquared = alpha * alpha;
	float ndhSquared = ndh * ndh;
#ifdef SCENE_LINEAR_OUTPUT
	// 正面付近で粗さの項が丸めで失われない順に足す。
	precise float denominator = ( 1.0 - ndhSquared ) + ndhSquared * alphaSquared;
#else
	float denominator = ndhSquared * ( alphaSquared - 1.0 ) + 1.0;
#endif
	float distribution = alphaSquared / ( 3.14159265 * denominator * denominator );
	float visibility = 0.5 / max( lerp( 2.0 * ndl * ndv, ndl + ndv, alpha ), 1.0e-4 );
	return SubstrateLimitSpecular( distribution * visibility * 3.14159265 );
}

#ifdef SUBSTRATE_ENVIRONMENT_MAP
// 六面の色と距離に共通の座標。上段は +X、-X、+Y、下段は -Y、+Z、-Z。
float2 SubstrateProbeUV( float3 direction, int axis, int size, out int2 origin )
{
	float side = direction[axis] >= 0.0 ? 1.0 : -1.0;
	int face = 2 * axis + ( side < 0.0 ? 1 : 0 );
	origin = int2( face % 3, face / 3 ) * size;
	float2 local = axis == 0 ? float2( -side * direction.z, -direction.y ) : ( axis == 1 ? float2( direction.x, side * direction.z ) : float2( side * direction.x, -direction.y ) );
	return local * ( 0.5 / abs( direction[axis] ) ) + 0.5;
}

#ifdef SUBSTRATE_GLASS_TRANSMISSION
// 撮影時の距離を半径とする球と、ガラス上の点から伸ばした光線の交点を撮影位置から見直す。
float3 SubstrateProbeParallax( float3 direction, float3 offset, float radius )
{
	float remaining = radius * radius - dot( offset, offset );
	if ( remaining <= 0.0 )
	{
		return direction;
	}
	float projection = dot( offset, direction );
	float travel = sqrt( projection * projection + remaining ) - projection;
	float3 corrected = SubstrateSafeNormalize( offset + travel * direction, direction );
	// 撮影した球の外に近づくほど推定が不安定になるため、元の方向へなめらかに戻す。
	return lerp( direction, corrected, smoothstep( 0.0, 0.5 * radius * radius, remaining ) );
}

// 距離そのものを補間すると空との間に存在しない壁ができるため、四隅ごとに求めた方向を補間する。
float3 SubstrateCorrectReflection( float3 direction, float3 offset, int size, int layerY, out float4 unchanged )
{
	float3 extent = abs( direction );
	int axis = extent.x >= max( extent.y, extent.z ) ? 0 : ( extent.y >= extent.z ? 1 : 2 );
	int2 origin;
	float2 uv = SubstrateProbeUV( direction, axis, size, origin );
	origin.y += layerY;
	float2 pixel = clamp( uv * size - 0.5, 0.0, ( float )( size - 1 ) );
	int2 first = origin + ( int2 )pixel;
	int2 last = min( first + 1, origin + size - 1 );
	float2 fraction = frac( pixel );
	// 四隅の実距離を一度だけ読む。遠景で距離の記録がなければ方向を変えない。
	float4 topLeft = SUBSTRATE_ENVIRONMENT_MAP.Load( int3( first, 0 ) ); // 左上の光と距離。
	float4 topRight = SUBSTRATE_ENVIRONMENT_MAP.Load( int3( last.x, first.y, 0 ) ); // 右上。
	float4 bottomLeft = SUBSTRATE_ENVIRONMENT_MAP.Load( int3( first.x, last.y, 0 ) ); // 左下。
	float4 bottomRight = SUBSTRATE_ENVIRONMENT_MAP.Load( int3( last, 0 ) ); // 右下。
	float4 radius = float4( topLeft.a, topRight.a, bottomLeft.a, bottomRight.a );
	unchanged = float4( 0.0, 0.0, 0.0, -1.0 ); // 負なら補正した向きで改めて色を読む。
	if ( !any( radius > 0.0 ) )
	{
		// 方向が変わらず、隣の面が混ざらない場合は、距離と一緒に読んだ四隅の光を使う。
		// 距離がなくても反射光は残り得るので、色をゼロ扱いしない。
		if ( ( 0.5 - max( abs( uv.x - 0.5 ), abs( uv.y - 0.5 ) ) ) * size > 1.0 )
		{
			unchanged = float4( lerp( lerp( topLeft.rgb, topRight.rgb, fraction.x ), lerp( bottomLeft.rgb, bottomRight.rgb, fraction.x ), fraction.y ), 0.0 );
		}
		return direction;
	}

	// 撮影面に平行な板では、光線の距離は位置で変わっても軸方向の深度は一定になる。
	// 撮影時の画素中心と同じ位置で実距離を軸方向へ戻し、半精度の丸め幅を考慮する。
	float4 plane = ( float4( first - origin, last - origin ) + 0.5 ) * ( 2.0 / size ) - 1.0;
	float4 depth = radius * rsqrt( 1.0 + plane.xzxz * plane.xzxz + plane.yyww * plane.yyww );
	float nearest = min( min( depth.x, depth.y ), min( depth.z, depth.w ) );
	float farthest = max( max( depth.x, depth.y ), max( depth.z, depth.w ) );
	float spread = ( farthest - nearest ) / max( farthest, 1.0e-6 );
	float confidence = 1.0 - smoothstep( 0.001, 0.003, spread );
	// 六面の境界や撮影点から大きく外れた場合は平面を延長しない。
	confidence *= saturate( ( 0.5 - max( abs( uv.x - 0.5 ), abs( uv.y - 0.5 ) ) ) * size - 0.5 );
	confidence *= 1.0 - smoothstep( 0.25, 0.5, dot( offset, offset ) / max( nearest * nearest, 1.0e-8 ) );
	float axial = dot( depth, float4( 0.25, 0.25, 0.25, 0.25 ) );
	float travel = ( axial * sign( direction[axis] ) - offset[axis] ) / direction[axis];
	float3 planar = SubstrateSafeNormalize( offset + travel * direction, direction );
	if ( confidence >= 1.0 )
	{
		return planar;
	}

	// 曲面や奥行きの切れ目では、隣の面の距離を使って存在しない平面を作らない。
	float3 top = lerp( SubstrateProbeParallax( direction, offset, radius.x ), SubstrateProbeParallax( direction, offset, radius.y ), fraction.x );
	float3 bottom = lerp( SubstrateProbeParallax( direction, offset, radius.z ), SubstrateProbeParallax( direction, offset, radius.w ), fraction.x );
	return SubstrateSafeNormalize( lerp( lerp( top, bottom, fraction.y ), planar, confidence ), direction );
}
#endif

// 距離を補間する前にガラスの有無へ変換し、色と同じ範囲で面積の割合を求める。
float4 SubstrateProbeTexel( int2 pixel )
{
	float4 texel = SUBSTRATE_ENVIRONMENT_MAP.Load( int3( pixel, 0 ) );
	return float4( texel.rgb, texel.a > 0.0 ? 1.0 : 0.0 );
}

// 同じ面の四隅で色とガラスが覆う割合を補間する。下段は上段と同じ座標と重みを使う。
float4 SubstrateProbeBilinear( int2 first, int2 last, float2 fraction )
{
	float4 top = lerp( SubstrateProbeTexel( first ), SubstrateProbeTexel( int2( last.x, first.y ) ), fraction.x );
	float4 bottom = lerp( SubstrateProbeTexel( int2( first.x, last.y ) ), SubstrateProbeTexel( last ), fraction.x );
	return lerp( top, bottom, fraction.y );
}

// 反射方向を撮影した面に投影する。境界の半画素だけ隣の面も読み、角では三面を混ぜる。
float4 SubstrateProbeDirection( float3 direction, int size, int layerY, int secondOffset, out float4 second )
{
	// 最大成分が 1 になるように揃え、各面の端までの距離から重みを求める。
	float3 extent = abs( direction );
	float major = max( extent.x, max( extent.y, extent.z ) );
	float3 weight = saturate( 1.0 - ( major - extent ) * ( ( float )size / major ) );
	// 二面の重みを正規化したとき、隣の画素の寄与が境界で 1/2、画素中心で 0 になる。
	weight /= 2.0 - weight;
	float4 color = 0.0;
	second = 0.0;
	[loop]
	for ( int axis = 0; axis < 3; ++axis )
	{
		[branch]
		if ( weight[axis] > 0.0 )
		{
			int2 origin;
			float2 local = SubstrateProbeUV( direction, axis, size, origin );
			origin.y += layerY;
			// 各面の内側で線形補間し、画像上で隣り合う別方向の面が混ざるのを防ぐ。
			float2 pixel = clamp( local * size - 0.5, 0.0, ( float )( size - 1 ) );
			int2 first = origin + ( int2 )pixel;
			int2 last = min( first + 1, origin + size - 1 );
			float2 fraction = frac( pixel );
			color += weight[axis] * SubstrateProbeBilinear( first, last, fraction );
			if ( secondOffset > 0 )
			{
				// 同じ方向の反射光または透過で失った光は、面と補間の重みをそのまま使う。
				int2 shift = int2( 0, secondOffset ); // 同じ画素に対応する別の段。
				second += weight[axis] * SubstrateProbeBilinear( first + shift, last + shift, fraction );
			}
		}
	}
	float sum = weight.x + weight.y + weight.z;
	second /= sum;
	return color / sum;
}

// 正四面体の頂点を接平面に移し、撮影面が変わっても同じ向きでぼかす。
float3 SubstrateProbeRay( float3 ray, float radius, int tap )
{
	float x = ( tap & 1 ) == 0 ? 1.0 : -1.0;
	float y = ( tap & 2 ) == 0 ? 1.0 : -1.0;
	float3 offset = float3( x, y, x * y );
	return ray + radius * ( offset - ray * dot( ray, offset ) );
}

// 内部反射と間接光では撮影方向を変えず、背景との差も読まない。
float3 SubstrateProbeEnvironment( float3 direction, float blur, int size, bool layered )
{
	float3 ray = SubstrateSafeNormalize( direction, float3( 0.0, 0.0, 1.0 ) );
	float roughness = saturate( blur );
	float radius = max( 0.0, 0.5 * roughness * roughness - 1.0 / size );
	int count = radius > 0.0 ? 4 : 1;
	float3 color = 0.0;
	float3 reflected = 0.0; // 二つの段を別々に平均し、透過と反射を足す順序を保つ。
	[loop]
	for ( int tap = 0; tap < count; ++tap )
	{
		float4 surface; // 同じ撮影方向にあるガラスの反射光。背景だけならゼロ。
		color += SubstrateProbeDirection( SubstrateProbeRay( ray, radius, tap ), size, 0, layered ? 2 * size : 0, surface ).rgb;
		reflected += surface.rgb;
	}
	return color / count + reflected / count;
}

// One level of the environment atlas, read with a bilinear filter (wraps around sideways, stops at the top and the bottom)
float3 SubstrateEnvironmentLevel( float3 direction, int level, float4 environment )
{
	int width = ( int )environment.x;
	int height = ( int )environment.y;
	float azimuth = abs( direction.x ) + abs( direction.z ) < 1.0e-6 ? 0.0 : atan2( direction.x, direction.z );
	float x = ( azimuth / ( 2.0 * 3.14159265 ) + 0.5 ) * environment.x - 0.5;
	float y = acos( clamp( direction.y, -1.0, 1.0 ) ) / 3.14159265 * environment.y - 0.5;
	float floorX = floor( x );
	float floorY = floor( y );
	int x0 = ( ( ( int )floorX % width ) + width ) % width;
	int x1 = ( x0 + 1 ) % width;
	int y0 = clamp( ( int )floorY, 0, height - 1 ) + level * height;
	int y1 = clamp( ( int )floorY + 1, 0, height - 1 ) + level * height;
	float3 top = lerp( SUBSTRATE_ENVIRONMENT_MAP.Load( int3( x0, y0, 0 ) ).rgb, SUBSTRATE_ENVIRONMENT_MAP.Load( int3( x1, y0, 0 ) ).rgb, x - floorX );
	float3 bottom = lerp( SUBSTRATE_ENVIRONMENT_MAP.Load( int3( x0, y1, 0 ) ).rgb, SUBSTRATE_ENVIRONMENT_MAP.Load( int3( x1, y1, 0 ) ).rgb, x - floorX );
	return lerp( top, bottom, y - floorY );
}
#endif

#if defined( SUBSTRATE_GLASS_TRANSMISSION ) && defined( SUBSTRATE_ENVIRONMENT_MAP )
// 背景の模様は奥の位置に残し、板の縁をまたいだ分だけ透過光を補正する。
float3 SubstrateCorrectTransmission( float3 transmitted, float4 loss, float3 nearRay, float coverage, int size )
{
	float change = coverage - loss.a; // 手前の板が新たに覆う割合。負なら背景が現れる。
	[branch]
	if ( change < 0.0 )
	{
		return max( 0.0, transmitted - loss.rgb * ( change / max( loss.a, 1.0e-6 ) ) );
	}
	[branch]
	if ( change > 0.0 )
	{
		// 手前の位置では色ごとの減衰率だけを測る。奥の模様の色差を板と一緒に移動させない。
		float4 nearLoss; // 手前の位置で失われた光と板が覆う割合。
		float3 nearLight = SubstrateProbeDirection( nearRay, size, 0, 4 * size, nearLoss ).rgb;
		float3 fraction = saturate( nearLoss.rgb / max( nearLight + nearLoss.rgb, 1.0e-6 ) );
		return transmitted * ( 1.0 - fraction * ( change / max( coverage, 1.0e-6 ) ) );
	}
	return transmitted;
}

// ぼけの各方向で板の有無を調べ、透過光と反射光を合成してから平均する。
// 中心の奥行きだけで全方向をずらすと、中心が板を外れたときに元の位置にもう一つ縁が出る。
float3 SubstrateGlassProbeReflection( float3 reflected, float3 offset, float roughness, float4 environment )
{
	int size = ( int )environment.x; // 一面の幅。
	bool layered = environment.y > size; // 他のガラスを撮影した地点だけが手前の距離を持つ。
	bool readLoss = environment.y > 2 * size; // 三段目に保存した背景との差を使えるか。
	float radius = max( 0.0, 0.5 * roughness * roughness - 1.0 / size ); // 半画素より狭ければ中心だけを読む。
	int count = radius > 0.0 ? 4 : 1;
	float3 color = 0.0;
	[loop]
	for ( int tap = 0; tap < count; ++tap )
	{
		float3 ray = SubstrateSafeNormalize( SubstrateProbeRay( reflected, radius, tap ), reflected ); // 距離の補正には単位方向を使う。
		float4 background; // 距離がない画素では補正前の色も取得済み。
		float3 farRay = SubstrateCorrectReflection( ray, offset, size, 0, background ); // 奥の不透明面を撮影した方向。
		float4 loss; // 奥の位置で失われた光とガラスが覆う割合。
		float3 light = background.rgb; // 下段の差分が必要なら上段と一緒に読む。
		loss = 0.0;
		[branch]
		if ( readLoss || background.a < 0.0 )
		{
			light = SubstrateProbeDirection( farRay, size, 0, readLoss ? 4 * size : 0, loss ).rgb;
		}
		if ( layered )
		{
			float4 surface; // 手前の反射光と板が覆う割合。
			float3 nearRay = SubstrateCorrectReflection( ray, offset, size, 2 * size, surface ); // 手前のガラスを撮影した方向。
			[branch]
			if ( surface.a < 0.0 )
			{
				float4 unused; // 手前の段に対応する差分画像はない。
				surface = SubstrateProbeDirection( nearRay, size, 2 * size, 0, unused );
			}
			if ( readLoss )
			{
				light = SubstrateCorrectTransmission( light, loss, nearRay, surface.a, size );
			}
			light += surface.rgb;
		}
		color += light;
	}
	return color * ( environment.w / count );
}
#endif

// The color of the environment in a direction (unit length). blur: 0 = a mirror, 1 = everything around
float3 SubstrateEnvironment( float3 direction, float blur, SubstrateLighting lighting )
{
#ifdef SUBSTRATE_ENVIRONMENT_MAP
	// 六方向の撮影結果はすでに線形の色なので、パノラマ用の色変換を通さない。
	[branch]
	if ( lighting.Environment.z == 0.0 )
	{
		// 内部反射や間接光は方向を変えず、分けた二つの光を元どおり足す。
		int size = ( int )lighting.Environment.x;
		float3 light = SubstrateProbeEnvironment( direction, blur, size, lighting.Environment.y > lighting.Environment.x );
		return light * lighting.Environment.w;
	}
	float position = saturate( blur ) * ( lighting.Environment.z - 1.0 );
	float lower = floor( position );
	int level0 = ( int )lower;
	int level1 = min( level0 + 1, ( int )lighting.Environment.z - 1 );
	// the atlas holds sRGB values (8 bits); the scene-linear version turns the filtered color into linear light (MAT_COLOR, Helpers.hlsli)
	return MAT_COLOR( lerp( SubstrateEnvironmentLevel( direction, level0, lighting.Environment ), SubstrateEnvironmentLevel( direction, level1, lighting.Environment ), position - lower ) ) * lighting.Environment.w;
#else
	float3 gradient = lerp( lighting.GroundColor, lighting.SkyColor, saturate( direction.y * 0.5 + 0.5 ) );
	return lerp( gradient, lighting.AmbientColor, saturate( blur ) );
#endif
}

// Adds one light (direction L, brightness radiance): direct = the slab itself, coatDirect = the highlight of the clear coat
void SubstrateAddLight( SubstrateSurface s, float3 L, float3 radiance, inout float3 direct, inout float3 coatDirect )
{
	float3 H = SubstrateSafeNormalize( L + s.V, s.N );
	float ndlRaw = dot( s.N, L );
	float ndl = saturate( ndlRaw );
	float ndh = saturate( dot( s.N, H ) );
	float vdh = saturate( dot( s.V, H ) );
	float3 fresnel = s.SpecularColor + ( 1.0 - s.SpecularColor ) * SubstratePow5( 1.0 - vdh );
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	fresnel = lerp( fresnel, SubstrateGlassFresnel( vdh, s.GlassEta ), s.GlassWeight );
#endif

	float tdh = dot( s.T, H );
	float bdh = dot( s.B, H );
	float denominator = tdh * tdh / ( s.AlphaT * s.AlphaT ) + bdh * bdh / ( s.AlphaB * s.AlphaB ) + ndh * ndh;
	float distribution = 1.0 / ( 3.14159265 * s.AlphaT * s.AlphaB * denominator * denominator );
	float visibility = 0.5 / max( lerp( 2.0 * ndl * s.NdotV, ndl + s.NdotV, sqrt( s.AlphaT * s.AlphaB ) ), 1.0e-4 );
	float3 specular = fresnel * ( SubstrateLimitSpecular( distribution * visibility * 3.14159265 ) * ndl );

	float3 diffuse = s.DiffuseColor * ( 1.0 - fresnel ) * ndl;
	float wrap = saturate( ( ndlRaw + 0.5 ) / 1.5 );
	float backLight = saturate( -dot( s.V, L ) );
	float3 subsurface = s.SubsurfaceColor * ( ( wrap - ndl ) + 0.25 * backLight * backLight * backLight * backLight );
	direct += ( diffuse + subsurface + specular ) * radiance;

	float coatFresnel = ( 0.04 + 0.96 * SubstratePow5( 1.0 - vdh ) ) * s.Coat;
	coatDirect += radiance * ( SubstrateSpecularLobe( ndh, ndl, s.NdotV, s.CoatAlpha ) * ndl * coatFresnel );
}

float3 SubstrateShadeSlab( SubstrateSlab slab, SubstrateGeometry geometry, SubstrateLighting lighting )
{
	SubstrateSurface s;
	float3 geometryNormal = SubstrateSafeNormalize( geometry.Normal, float3( 0.0, 0.0, -1.0 ) );
	s.N = SubstrateSafeNormalize( slab.Normal, geometryNormal );
	s.V = SubstrateSafeNormalize( geometry.ToCamera, s.N );
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	s.N = SubstrateGlassNormal( s.N, geometryNormal, s.V );
#endif
	s.T = SubstrateMakeTangent( s.N, geometry.Tangent );
	s.B = cross( s.N, s.T );
	s.NdotV = max( dot( s.N, s.V ), 1.0e-4 );

	float roughness = saturate( slab.Roughness );
	float metallic = saturate( slab.Metallic );

	s.SpecularColor = lerp( slab.F0, slab.BaseColor, metallic );
	float film = saturate( slab.ThinFilm );
	float phase = 2.0 * 3.14159265 * ( 1.0 + 2.0 * film ) * s.NdotV;
	float3 filmColor = 0.5 + 0.5 * cos( phase + float3( 0.0, 2.0943951, 4.1887902 ) );
	s.SpecularColor = lerp( s.SpecularColor, filmColor, film );
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	// 垂直入射時のF0から界面の屈折率を戻し、点光源と環境光で同じ式を使う。
	float3 rootF0 = sqrt( saturate( slab.F0 ) );
	s.GlassEta = ( 1.0 - rootF0 ) / ( 1.0 + rootF0 );
	s.GlassWeight = 1.0 - saturate( metallic + film );
#endif

	float alpha = max( roughness * roughness, 0.002 );
	float anisotropy = clamp( slab.Anisotropy, -1.0, 1.0 );
	float aspect = sqrt( 1.0 - 0.9 * abs( anisotropy ) );
	s.AlphaT = min( anisotropy >= 0.0 ? alpha / aspect : alpha * aspect, 1.0 );
	s.AlphaB = min( anisotropy >= 0.0 ? alpha * aspect : alpha / aspect, 1.0 );

	s.DiffuseColor = slab.BaseColor * ( 1.0 - metallic ) * slab.DiffuseScale;
	s.SubsurfaceColor = max( slab.Subsurface, 0.0 ) * slab.DiffuseScale;
	s.Coat = saturate( slab.ClearCoat );
	float coatRoughness = saturate( slab.ClearCoatRoughness );
	s.CoatAlpha = max( coatRoughness * coatRoughness, 0.002 );

	float3 direct = ( float3 )0.0;
	float3 coatDirect = ( float3 )0.0;
	SubstrateAddLight( s, SubstrateSafeNormalize( geometry.ToLight, s.N ), lighting.LightColor * saturate( lighting.Shadow ), direct, coatDirect );
	int numPointLights = clamp( lighting.NumPointLights, 0, 4 );
	for ( int index = 0; index < numPointLights; ++index )
	{
		float3 offset = lighting.PointLightPositions[index].xyz - geometry.Position;
		float radius = lighting.PointLightPositions[index].w;
		float falloff = saturate( 1.0 - dot( offset, offset ) / max( radius * radius, 1.0e-6 ) );
		// 標準見た目では、影響範囲の窓に、距離の逆二乗を掛ける。
#ifdef SCENE_LINEAR_OUTPUT
		falloff *= rsqrt( max( dot( offset, offset ), 1.0e-4 ) );
#endif
		// w は強さから 1 を引いた値。以前の未使用値 0 は強さ 1 のまま扱う。
		float intensity = max( 1.0 + lighting.PointLightColors[index].w, 0.0 );
		SubstrateAddLight( s, SubstrateSafeNormalize( offset, s.N ), lighting.PointLightColors[index].rgb * ( falloff * falloff * intensity ), direct, coatDirect );
	}

	float3 reflected = s.N * ( 2.0 * dot( s.N, s.V ) ) - s.V;
	// With a perturbed normal (a normal map, waves) the reflection can point below the surface of the geometry. That ray would hit the surface again and leave upward, so fold it back to the side the viewer is on
	// (otherwise the bumps reflect the ground, and water gets dark stains at grazing angles). The geometry normal is flipped when the surface is seen from behind.
	float3 viewSideNormal = dot( geometryNormal, s.V ) < 0.0 ? -geometryNormal : geometryNormal;
	float belowSurface = dot( reflected, viewSideNormal );
	reflected = belowSurface < 0.0 ? reflected - viewSideNormal * ( 2.0 * belowSurface ) : reflected;
	float3 environmentFresnel = s.SpecularColor + ( 1.0 - s.SpecularColor ) * ( SubstratePow5( 1.0 - s.NdotV ) * ( 1.0 - roughness ) );
	float3 environmentReflection;
#if defined( SUBSTRATE_GLASS_TRANSMISSION ) && defined( SUBSTRATE_ENVIRONMENT_MAP )
	[branch]
	if ( lighting.Environment.z == 0.0 )
	{
		environmentReflection = SubstrateGlassProbeReflection( reflected, geometry.Position - lighting.ReflectionOrigin, roughness, lighting.Environment );
	}
	else
#endif
	{
		environmentReflection = SubstrateEnvironment( reflected, roughness, lighting );
	}
	float3 ambientSpecular = environmentFresnel * environmentReflection;
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	float3 glassFresnel = SubstrateGlassFresnel( saturate( dot( s.N, s.V ) ), s.GlassEta );
	// 近くの場面の色で環境光の一部を置き換え、フレネル反射の重みは共通にする。
	float reflectionStrength = step( 1.0e-5, max( glassFresnel.r, max( glassFresnel.g, glassFresnel.b ) ) ) * step( 1.0e-5, s.GlassWeight );
	float3 sceneCoverage;
	float3 sceneReflection = MatGlassScreenReflection( geometry.Position, s.N, s.V, reflected, roughness, reflectionStrength, s.GlassEta, sceneCoverage );
	float3 glassReflection = sceneReflection + ( 1.0 - sceneCoverage ) * environmentReflection;
	ambientSpecular = lerp( ambientSpecular, glassFresnel * glassReflection, s.GlassWeight );
	environmentFresnel = lerp( environmentFresnel, glassFresnel, s.GlassWeight );
#endif
	// the diffuse light from the surroundings is only what the specular did not reflect (1 - Fresnel); without it a white surface returns 1.58 times the light around it at grazing angles
	// 純粋なガラスでは拡散光がなく、上塗りがないときはその反射も撮影画像から読む必要がない。
	float3 ambient = ambientSpecular;
	[branch]
	if ( any( s.DiffuseColor != 0.0 ) )
	{
		ambient += s.DiffuseColor * ( 1.0 - environmentFresnel ) * SubstrateEnvironment( s.N, 1.0, lighting );
	}
	float3 color = direct + ambient;

	float coatFresnelView = ( 0.04 + 0.96 * SubstratePow5( 1.0 - s.NdotV ) ) * s.Coat;
	float3 coatLight = 0.0;
	[branch]
	if ( coatFresnelView != 0.0 )
	{
		coatLight = SubstrateEnvironment( reflected, coatRoughness, lighting ) * coatFresnelView;
	}
	color = color * ( 1.0 - coatFresnelView ) + coatDirect + coatLight;

	return ( color + slab.Emissive ) * slab.Throughput;
}
