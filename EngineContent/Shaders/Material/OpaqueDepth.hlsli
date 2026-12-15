// SPDX-License-Identifier: MIT

// The length of the view ray between this surface and the opaque surface behind it (world units): the water depth for a water surface.
// The depth map (CMaterialSceneDepth) holds the depth of the opaque scene divided by far; it is as far as the far plane where nothing is drawn, and when there is no map at all.
// The depth is measured along the camera's forward axis, so the difference is divided by the cosine between the view ray and that axis to get the length of the ray itself.
float MatOpaqueThickness( float4 svPosition, float3 world )
{
	if ( g_OpaqueDepth.x < 0.5 )
	{
		return g_Time.z;
	}
#ifdef MAT_SPLIT_WATER
	// ガラスのない画素は奥側の描画に含め、屈折で参照する水面に穴を空けない。
	if ( g_OpaqueDepth.w != 0.0 )
	{
		float glass = g_GlassDepthMap.Load( int3( int2( svPosition.xy ), 0 ) ).r; // クリア値 1 はガラスのない方向。
		bool inFront = glass < 1.0 && MatViewDepth( world ) < glass * g_Time.z; // 同じ深度ならガラスを優先する。
		if ( inFront != ( g_OpaqueDepth.w > 0.0 ) )
		{
			discard;
		}
	}
#endif
	float scene = g_OpaqueDepthMap.Load( int3( int2( svPosition.xy * g_OpaqueDepth.yz ), 0 ) ).r * g_Time.z;
	float3 ray = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : normalize( world - g_CameraPosition.xyz );
	float cosine = max( dot( ray, g_CameraForward.xyz ), 0.05 );
	return max( scene - MatViewDepth( world ), 0.0 ) / cosine;
}
