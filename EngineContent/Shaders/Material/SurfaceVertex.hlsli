// SPDX-License-Identifier: MIT

struct VertexInput
{
	float3 Position : POSITION;
	float4 SubPosition : POSITION1;
	float3 Normal : NORMAL;
	float3 Tangent : TANGENT;
	float3 Binormal : BINORMAL;
	float4 Diffuse : COLOR0;
	float4 Specular : COLOR1;
	float2 Uv : TEXCOORD0;
	float2 SubUv : TEXCOORD1;
};

// 頂点を動かす前の、標準の頂点の値（ワールドの位置・法線・UV・色・局所の位置と法線）
VertexOutput MatSurfaceVertexRest( VertexInput i )
{
	VertexOutput o;
	float4 world = mul( float4( i.Position, 1 ), g_World );
	o.Position = mul( world, g_ViewProjection );
	// 非一様な拡大や鏡映でも法線が面に垂直になるよう、逆転置で変換する。
	float3 x = g_World[0].xyz, y = g_World[1].xyz, z = g_World[2].xyz; // 個体の変換後の局所軸。
	float3 cx = cross( y, z ), cy = cross( z, x ), cz = cross( x, y ); // 逆転置の分子。
	float determinant = dot( x, cx ); // 鏡映と特異変換の判定。
	float3 normal = ( i.Normal.x * cx + i.Normal.y * cy + i.Normal.z * cz ) * ( determinant < 0.0 ? -1.0 : 1.0 ); // ワールド法線。
	float normalLength = dot( normal, normal ); // 退化した法線の判定。
	// 長さを保って補間し、画素側で正規化する。
	o.Normal = abs( determinant ) > 1.0e-8 && normalLength > 1.0e-12 ? normal : float3( 0, 1, 0 );
	o.LocalNormal = i.Normal;
	// 板の裏から見たときも入口をカメラへ向ける。深度の選別と色の計算で同じ法線を使う。
	if ( g_Options.z > 0.5 )
	{
		float3 viewRay = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : world.xyz - g_CameraPosition.xyz; // 視点から板へ入る向き。
		if ( dot( o.Normal, viewRay ) > 0.0 )
		{
			o.Normal = -o.Normal;
			o.LocalNormal = -o.LocalNormal; // 凹凸の計算で元の向きへ戻さない。
		}
	}
	o.World = world.xyz;
	o.ForwardDepth = MatViewDepth( o.World );
	o.Uv = i.Uv;
	o.Color = i.Diffuse * g_Color;
	o.LocalPosition = i.Position;
	return o;
}

#ifdef MATERIAL_WORLD_POSITION_OFFSET
// MatWorldPositionOffset( VertexOutput i )（頂点を動かす量。ワールドの長さ）は、マテリアルのグラフ（WorldPositionOffset の出力）から、このファイルの前に生成される

// 局所の位置 local を、ワールドへ置いて動かした点（局所の位置・ワールドの位置を、グラフの入力にする）
float3 MatDisplacedPoint( VertexOutput rest, float3 local )
{
	VertexOutput i = rest;
	i.LocalPosition = local;
	i.World = mul( float4( local, 1 ), g_World ).xyz;
	return i.World + MatWorldPositionOffset( i );
}

// 面に沿う 2 つの向き（局所）。メッシュの接線が無ければ、法線から作る
void MatSurfaceDirections( VertexInput v, out float3 tangent, out float3 bitangent )
{
	float3 n = dot( v.Normal, v.Normal ) > 1.0e-12 ? normalize( v.Normal ) : float3( 0, 1, 0 );
	float3 t = v.Tangent - n * dot( v.Tangent, n );
	if ( dot( t, t ) < 1.0e-8 )
	{
		t = abs( n.y ) < 0.99 ? cross( float3( 0, 1, 0 ), n ) : cross( float3( 1, 0, 0 ), n );
	}
	tangent = normalize( t );
	bitangent = cross( n, tangent );
}

VertexOutput main( VertexInput v )
{
	VertexOutput o = MatSurfaceVertexRest( v );
	float3 displaced = o.World + MatWorldPositionOffset( o );
	// 動かしたあとの面の法線: 面に沿う 2 つの向きへ、少し（局所の長さ MAT_VERTEX_NORMAL_STEP）ずらした点も動かして、その差の外積（中心差分）
	float3 tangent, bitangent;
	MatSurfaceDirections( v, tangent, bitangent );
	const float step = MAT_VERTEX_NORMAL_STEP;
	float3 alongTangent = MatDisplacedPoint( o, v.Position + tangent * step ) - MatDisplacedPoint( o, v.Position - tangent * step );
	float3 alongBitangent = MatDisplacedPoint( o, v.Position + bitangent * step ) - MatDisplacedPoint( o, v.Position - bitangent * step );
	float3 normal = cross( alongBitangent, alongTangent );
	if ( dot( normal, normal ) > 1.0e-20 )
	{
		normal = normalize( normal );
		// 向きは、動かす前の法線の側にそろえる（鏡映の変換や、接線の巻き方に依らない）
		o.Normal = dot( normal, o.Normal ) < 0.0 ? -normal : normal;
	}
	o.World = displaced;
	o.ForwardDepth = MatViewDepth( displaced );
	o.Position = mul( float4( displaced, 1 ), g_ViewProjection );
	return o;
}
#else
VertexOutput main( VertexInput i )
{
	return MatSurfaceVertexRest( i );
}
#endif
