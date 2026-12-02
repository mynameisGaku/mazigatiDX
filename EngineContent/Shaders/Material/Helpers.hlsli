// SPDX-License-Identifier: MIT

#define MatMod( a, b ) ( ( a ) - ( b ) * floor( ( a ) / ( b ) ) )

float MatHash( float2 p )
{
	p = frac( p * float2( 123.34, 456.21 ) );
	p += dot( p, p + 45.32 );
	return frac( p.x * p.y );
}

float MatNoise( float2 p )
{
	float2 i = floor( p );
	float2 f = frac( p );
	float a = MatHash( i );
	float b = MatHash( i + float2( 1.0, 0.0 ) );
	float c = MatHash( i + float2( 0.0, 1.0 ) );
	float d = MatHash( i + float2( 1.0, 1.0 ) );
	float2 u = f * f * ( 3.0 - 2.0 * f );
	return lerp( lerp( a, b, u.x ), lerp( c, d, u.x ), u.y );
}

// 格子点の値から、連続した3次元ノイズと座標に対する勾配を返す。
float MatHash3D( float3 p )
{
	p = frac( p * float3( 0.1031, 0.1030, 0.0973 ) );
	p += dot( p, p.yxz + 33.33 );
	return frac( ( p.x + p.y ) * p.z );
}

float4 MatNoise3DGradient( float3 p )
{
	float3 i = floor( p ); // 格子の原点。
	float3 f = frac( p ); // 格子内の位置。
	float3 u = f * f * ( 3.0 - 2.0 * f ); // 値をなめらかにつなぐ補間率。
	float3 du = 6.0 * f * ( 1.0 - f ); // 補間率の勾配。
	float a = MatHash3D( i ); // 以降の8値は格子の各頂点。
	float b = MatHash3D( i + float3( 1, 0, 0 ) );
	float c = MatHash3D( i + float3( 0, 1, 0 ) );
	float d = MatHash3D( i + float3( 1, 1, 0 ) );
	float e = MatHash3D( i + float3( 0, 0, 1 ) );
	float g = MatHash3D( i + float3( 1, 0, 1 ) );
	float h = MatHash3D( i + float3( 0, 1, 1 ) );
	float j = MatHash3D( i + float3( 1, 1, 1 ) );
	float z0 = lerp( lerp( a, b, u.x ), lerp( c, d, u.x ), u.y ); // 下側の補間値。
	float z1 = lerp( lerp( e, g, u.x ), lerp( h, j, u.x ), u.y ); // 上側の補間値。
	float dx = lerp( lerp( b - a, d - c, u.y ), lerp( g - e, j - h, u.y ), u.z ) * du.x; // X方向の勾配。
	float dy = lerp( lerp( c - a, d - b, u.x ), lerp( h - e, j - g, u.x ), u.z ) * du.y; // Y方向の勾配。
	return float4( lerp( z0, z1, u.z ), dx, dy, ( z1 - z0 ) * du.z );
}

// 1画素が覆う格子の大きさから、細部を表示できる割合を返す。
float MatNoise3DVisibility( float3 position )
{
	float footprint = max( length( ddx( position ) ), length( ddy( position ) ) ); // 画面上の1画素に対応する座標の広がり。
	return 1.0 - smoothstep( 0.25, 1.0, footprint );
}

// 画素より細かい模様は平均値へ近づけ、点状のちらつきを抑える。
float MatNoise3DFiltered( float3 position )
{
	return lerp( 0.5, MatNoise3DGradient( position ).x, MatNoise3DVisibility( position ) );
}

// 個体の非一様な拡大や鏡映を考慮して局所法線を変換する。
float3 MatTransformLocalNormal( float3 localNormal, row_major float4x4 world, float3 fallback )
{
	float3 x = world[0].xyz, y = world[1].xyz, z = world[2].xyz; // 個体の変換後の局所軸。
	float3 cx = cross( y, z ), cy = cross( z, x ), cz = cross( x, y ); // 逆転置の分子。
	float determinant = dot( x, cx ); // 鏡映と特異変換の判定。
	float3 transformed = ( localNormal.x * cx + localNormal.y * cy + localNormal.z * cz ) * ( determinant < 0.0 ? -1.0 : 1.0 ); // ワールド法線。
	float lengthSquared = dot( transformed, transformed ); // 変換後の長さの二乗。
	float fallbackLength = dot( fallback, fallback ); // 代替法線の長さの二乗。
	float3 safeFallback = fallbackLength > 1.0e-12 ? fallback * rsqrt( fallbackLength ) : float3( 0, 1, 0 ); // 特異変換時の代替。
	return abs( determinant ) > 1.0e-8 && lengthSquared > 1.0e-12 ? transformed * rsqrt( lengthSquared ) : safeFallback;
}

// 凹凸の勾配を局所面へ投影し、逆転置でワールド法線へ変換する。
float3 MatNoise3DNormal( float3 position, float3 localNormal, float strength, row_major float4x4 world, float3 fallback )
{
	float normalLength = dot( localNormal, localNormal ); // 入力法線の長さの二乗。
	float3 n = normalLength > 1.0e-12 ? localNormal * rsqrt( normalLength ) : float3( 0, 1, 0 ); // 単位法線。
	float3 gradient = MatNoise3DGradient( position ).yzw * MatNoise3DVisibility( position ); // 表示できる細かさに抑えた局所勾配。
	float3 perturbed = n - strength * ( gradient - n * dot( gradient, n ) ); // 面に沿う勾配で傾けた法線。
	return MatTransformLocalNormal( perturbed, world, fallback );
}

// 進む波の和（6 本）。頂点を動かす量（WorldPositionOffset）にも、色・模様にも使える（水面・旗・草のなびき・布）。
//   - 波 i の波長 L_i = wavelength * 0.7^i、振幅 A_i = amplitude * 0.7^i（振幅と波長の比は一定）。向きは direction を中心に spread（度）の範囲。位相はずらして、原点で重ならない
//   - 速さ: 深い水の分散 omega = sqrt( g k )（g = 9.81。長さはメートル）を speed 倍。speed = 0 で止まる
//   - steepness: 横への動き。1 は、深い水の Gerstner 波（水の粒が、振幅と同じ半径の円を描く。山がとがり、谷が広い）。0 は上下だけ（正弦波）。
//     どの点でも面が折り重ならないよう、steepness * Σ k_i A_i を 1 までに抑える（面の写像のヤコビアンの最小の固有値が 0 以上になる条件）
//   - spacing: 頂点の間隔（0 は、使わない）。波長が間隔の 4 倍より短い波を弱め、2 倍以下で消す（GPU Gems 1 章。粗い格子で、波が乱れない）
//   - up: 上の向き（長さ 0 なら +Y）。波は up に垂直な面を進み、高さは up の向き。direction 0 度は、up が +Y のとき +X、90 度は +Z
static const float MatWaveDirectionOffset[6] = { 0.0, 0.62, -0.81, 0.37, -0.47, 0.93 };
static const float MatWavePhase[6] = { 0.0, 2.1, 4.3, 1.2, 5.4, 3.3 };

float3 MatTravelingWaves( float3 position, float time, float amplitude, float wavelength, float steepness, float direction, float spread, float speed, float spacing, float3 up )
{
	if ( wavelength <= 0.0 )
	{
		return float3( 0, 0, 0 );
	}
	float upLength = dot( up, up );
	float3 u = upLength > 1.0e-12 ? up * rsqrt( max( upLength, 1.0e-12 ) ) : float3( 0, 1, 0 ); // 長さ 0 で割らない（三項演算子は、両方の枝を計算する）
	float3 e1 = normalize( cross( u, abs( u.z ) < 0.99 ? float3( 0, 0, 1 ) : float3( 1, 0, 0 ) ) );
	float3 e2 = cross( e1, u );
	float2 p = float2( dot( position, e1 ), dot( position, e2 ) );
	float heights[6];
	float slopeSum = 0.0;
	[unroll]
	for ( int index = 0; index < 6; ++index )
	{
		float scale = pow( 0.7, ( float )index );
		float waveLength = wavelength * scale;
		float ramp = saturate( ( waveLength - 2.0 * spacing ) / max( 2.0 * spacing, 1.0e-6 ) );
		float fade = spacing > 0.0 ? ramp * ramp * ( 3.0 - 2.0 * ramp ) : 1.0;
		heights[index] = amplitude * scale * fade;
		slopeSum += 6.28318531 / waveLength * abs( heights[index] );
	}
	// 面が折り重ならない限界（横の写像のヤコビアンの最小の固有値 1 - q Σ k A が 0 以上）
	float wanted = max( steepness, 0.0 );
	float q = slopeSum > 1.0e-6 ? min( wanted, 1.0 / slopeSum ) : wanted;
	float3 offset = float3( 0, 0, 0 );
	[unroll]
	for ( int wave = 0; wave < 6; ++wave )
	{
		float waveLength = wavelength * pow( 0.7, ( float )wave );
		float k = 6.28318531 / waveLength;
		float angle = radians( direction + spread * MatWaveDirectionOffset[wave] );
		float2 d = float2( cos( angle ), sin( angle ) );
		float omega = sqrt( 9.81 * k ) * speed;
		float phase = k * dot( d, p ) - omega * time + MatWavePhase[wave];
		float horizontal = q * heights[wave] * cos( phase );
		offset += ( e1 * d.x + e2 * d.y ) * horizontal + u * ( heights[wave] * sin( phase ) );
	}
	return offset;
}

// 何層も重ねた 3 次元ノイズ（fBm）の、層 index の重み。octaves は 1〜8（小数なら、最後の層を、その割合だけ足す。スライダーで動かしても、見た目が跳ばない）
float MatFractalWeight( int index, float octaves, float gain )
{
	float count = clamp( octaves, 1.0, 8.0 );
	float presence = saturate( count - ( float )index );
	return presence * pow( max( gain, 0.0 ), ( float )index );
}

// 何層も重ねた 3 次元ノイズの値（0〜1）。層 i の座標は lacunarity^i 倍、重みは gain^i（重みの和で割るので、平均 0.5 のまま）。
// filtered なら、層ごとに、画素より細かい層を平均へ近づける（画素シェーダー。遠くでちらつかず、近づくと細部が出る）
float MatNoise3DFractalCore( float3 position, float octaves, float lacunarity, float gain, bool filtered )
{
	float sum = 0.0;
	float total = 0.0;
	float scale = 1.0;
	[unroll]
	for ( int index = 0; index < 8; ++index )
	{
		float weight = MatFractalWeight( index, octaves, gain );
		float3 p = position * scale;
		float value = MatNoise3DGradient( p ).x;
		if ( filtered )
		{
			value = lerp( 0.5, value, MatNoise3DVisibility( p ) );
		}
		sum += weight * ( value - 0.5 );
		total += weight;
		scale *= lacunarity;
	}
	return 0.5 + sum / max( total, 1.0e-6 );
}

float MatNoise3DFractalFiltered( float3 position, float octaves, float lacunarity, float gain )
{
	return MatNoise3DFractalCore( position, octaves, lacunarity, gain, true );
}

float MatNoise3DFractal( float3 position, float octaves, float lacunarity, float gain )
{
	return MatNoise3DFractalCore( position, octaves, lacunarity, gain, false );
}

// 何層も重ねた 3 次元ノイズの勾配から、凹凸の法線を作る（MatNoise3DNormal の層つき。層 i の勾配は、座標を lacunarity^i 倍したぶん、lacunarity^i 倍になる）
float3 MatNoise3DNormalFractal( float3 position, float3 localNormal, float strength, row_major float4x4 world, float3 fallback, float octaves, float lacunarity, float gain )
{
	float normalLength = dot( localNormal, localNormal );
	float3 n = normalLength > 1.0e-12 ? localNormal * rsqrt( normalLength ) : float3( 0, 1, 0 );
	float3 gradient = float3( 0, 0, 0 );
	float total = 0.0;
	float scale = 1.0;
	[unroll]
	for ( int index = 0; index < 8; ++index )
	{
		float weight = MatFractalWeight( index, octaves, gain );
		float3 p = position * scale;
		gradient += weight * scale * MatNoise3DGradient( p ).yzw * MatNoise3DVisibility( p );
		total += weight;
		scale *= lacunarity;
	}
	gradient /= max( total, 1.0e-6 );
	float3 perturbed = n - strength * ( gradient - n * dot( gradient, n ) );
	return MatTransformLocalNormal( perturbed, world, fallback );
}

// The version for the 3D part of the standard look (SCENE_LINEAR_OUTPUT, Docs/R7_COLOR_SPACE.md stage B2b) computes the light in linear light:
// the color outputs of the material (BaseColor, Emissive, Subsurface, the Color of a particle), the light colors, the environment and the vertex color are
// sRGB values, so MAT_COLOR turns them into linear light before the shading (the math of the graph itself still works on the values as they are).
// In the other versions MAT_COLOR does nothing.
// An sRGB value into linear light (values above 1 extend the same curve; they are not clamped).
float3 MatSrgbToLinear( float3 c )
{
	c = max( c, 0.0 );
	return c <= 0.04045 ? c / 12.92 : pow( ( c + 0.055 ) / 1.055, 2.4 );
}
#if defined( SCENE_LINEAR_OUTPUT )
#define MAT_COLOR( c ) MatSrgbToLinear( c )
#else
#define MAT_COLOR( c ) ( c )
#endif
// The color the pixel shader writes: the computed color as it is (the scene-linear version computed it in linear light).
float4 MatSceneOutput( float4 color )
{
#ifdef SCENE_LINEAR_OUTPUT
	// HDR 描画先の半精度で表せる範囲に収め、極端な発光や反射が無限大になるのを防ぐ。
	color.rgb = clamp( color.rgb, -65504.0, 65504.0 );
#endif
	return color;
}
