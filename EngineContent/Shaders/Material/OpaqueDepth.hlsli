// SPDX-License-Identifier: MIT

// 同じ水面を複数の層で評価しても、手前を含み奥を含まない区間に一度だけ描く。
void MatSelectLayer( float4 position, float forwardDepth )
{
	uint bounds = ( uint )g_OpaqueDepth.w; // 各境界を使う場合だけ対応する画像を読む。
	if ( bounds == 0 )
	{
		return;
	}
	int3 pixel = int3( int2( position.xy ), 0 ); // 描画先と深度画像は同じ解像度。
	float depth = forwardDepth / g_Time.z; // 補間後のワールド位置から近い二値を引くと、広い板に縞が生じる。
#ifdef SUBSTRATE_GLASS_TRANSMISSION
	float layer = g_GlassDepthMap.Load( pixel ).r; // ガラスが尽きた画素は 0。
	if ( layer <= 0.0 || abs( depth - layer ) > layer * 5.0e-7 )
	{
		discard;
	}
#else
	// この画素にガラスのない群でも、変形した水面が属する区間でだけ色を足す。
	if ( depth < g_WaterDepthRange.x || depth >= g_WaterDepthRange.y )
	{
		discard;
	}
	if ( ( bounds & 1 ) != 0 && depth < g_GlassDepthMap.Load( pixel ).r )
	{
		discard;
	}
	if ( ( bounds & 2 ) != 0 && depth >= g_PreviousGlassDepthMap.Load( pixel ).r )
	{
		discard;
	}
#endif
}

// The length of the view ray between this surface and the opaque surface behind it (world units): the water depth for a water surface.
// The depth map (CMaterialSceneDepth) holds the depth of the opaque scene divided by far; it is as far as the far plane where nothing is drawn, and when there is no map at all.
// The depth is measured along the camera's forward axis, so the difference is divided by the cosine between the view ray and that axis to get the length of the ray itself.
float MatOpaqueThickness( float4 svPosition, float3 world )
{
	if ( g_OpaqueDepth.x < 0.5 )
	{
		return g_Time.z;
	}
	float scene = g_OpaqueDepthMap.Load( int3( int2( svPosition.xy * g_OpaqueDepth.yz ), 0 ) ).r * g_Time.z;
	float3 ray = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : normalize( world - g_CameraPosition.xyz );
	float cosine = max( dot( ray, g_CameraForward.xyz ), 0.05 );
	return max( scene - MatViewDepth( world ), 0.0 ) / cosine;
}
