// SPDX-License-Identifier: MIT

Texture2D<float4> Source : register(t0);

cbuffer SurfaceCapture : register(b4)
{
    float4 Planes; // Near、Far、正射影なら 1、sRGB を線形に戻す場合は 1。
};

// D32 の値からカメラ前方の距離を求め、遠い面を 1 にそろえる。
float4 ReadDepth( float4 Position : SV_POSITION ) : SV_Target0
{
    float Depth = Source.Load( int3( int2( Position.xy ), 0 ) ).r;
    float Distance = Planes.z > 0.5 ? lerp( Planes.x, Planes.y, Depth ) / Planes.y : Planes.x / ( Planes.x + ( Planes.y - Planes.x ) * ( 1.0 - Depth ) );
    return float4( Distance, 0.0, 0.0, 1.0 );
}

// ガラスの入力は線形の RGBA16F。隣の面の色が混ざらないよう同じ画素を直接読む。
float4 ReadColor( float4 Position : SV_POSITION ) : SV_Target0
{
    float3 Color = Source.Load( int3( int2( Position.xy ), 0 ) ).rgb;
    if ( Planes.w > 0.5 )
    {
        float3 High = pow( ( Color + 0.055 ) / 1.055, 2.4 );
        Color = lerp( Color / 12.92, High, step( 0.04045, Color ) );
    }
    return float4( Color, 1.0 );
}
