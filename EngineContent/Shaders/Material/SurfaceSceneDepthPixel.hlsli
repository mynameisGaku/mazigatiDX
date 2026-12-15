// SPDX-License-Identifier: MIT

// The depth of the opaque scene seen from the camera, divided by far (0 = at the camera, 1 = at the far plane or nothing).
float4 main( VertexOutput i ) : SV_Target
{
	return float4( MatViewDepth( i.World ) / g_Time.z, 0.0, 0.0, 1.0 );
}

Texture2D<float> PreviousDepth : register( t0 ); // 最初は不透明物、次からは直前のガラス層。

// 一つ前の面より手前にあるガラスのうち、最も奥の距離を選ぶ。
float4 PeelGlass( VertexOutput i ) : SV_Target
{
	// ガラス内部と出口の光路は入口の透過計算に含まれる。色側の MatGlassTransmission と同じ面だけを数える。
	float3 viewRay = g_CameraForward.w > 0.5 ? g_CameraForward.xyz : i.World - g_CameraPosition.xyz;
	clip( -dot( i.Normal, viewRay ) );
	float distance = MatViewDepth( i.World ); // 投影方法によらないカメラ前方の距離。
	float depth = distance / g_Time.z; // 水面の前後判定にも同じ値を使う。
	float previous = PreviousDepth.Load( int3( int2( i.Position.xy ), 0 ) );
	if ( depth >= previous * ( 1.0 - 5.0e-7 ) )
	{
		discard;
	}
	return float4( depth, 0.0, 0.0, 1.0 );
}
