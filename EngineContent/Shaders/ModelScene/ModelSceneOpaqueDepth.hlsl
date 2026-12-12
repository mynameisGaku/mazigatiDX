// SPDX-License-Identifier: MIT

Texture2D<float> OpaqueDeviceDepth : register(t0);

cbuffer ModelSceneOpaqueDepthPlanes : register(b4)
{
    float4 Planes; // Near, Far。残りは定数の大きさを揃えるために使う。
};

// 共通の描画パイプラインは四成分出力で、R32Float は赤だけを保存する。
float4 main( float4 Position : SV_POSITION ) : SV_Target0
{
    float Depth = OpaqueDeviceDepth.Load( int3( int2( Position.xy ), 0 ) );
    // D3D の透視投影を逆算し、カメラの前方距離を Far で割る。深度 1 は Far。
    float Distance = Planes.x / ( Planes.x + ( Planes.y - Planes.x ) * ( 1.0 - Depth ) );
    return float4( Distance, 0.0, 0.0, 1.0 );
}
