// SPDX-License-Identifier: MIT

Texture2D<float4> Face : register(t0); // 描画を終えた一面の色。
Texture2D<float> FaceDepth : register(t1); // 同じ撮影位置で不透明面が書いた深度。

cbuffer ReflectionCapture : register(b4)
{
    float4 Planes; // x は近い面、y は遠い面までの距離。
};

// 画面上の転送先から、元の面の画素番号を求める。
int2 FacePixel( float2 Position, out uint2 Size )
{
    Face.GetDimensions( Size.x, Size.y );
    return int2( uint2( Position ) % Size );
}

// 標準表示の描画先に書き戻された sRGB を、反射の計算に使う線形色へ戻す。
float3 LinearColor( float3 Color )
{
    float3 High = pow( ( Color + 0.055 ) / 1.055, 2.4 ); // 暗部を除く成分の変換値。
    return lerp( Color / 12.92, High, step( 0.04045, Color ) );
}

// 深度の読み取りに対応しない場合、距離をゼロにして方向だけで反射を求める。
float4 CopyFace( float4 Position : SV_POSITION ) : SV_Target0
{
    uint2 Size; // 転送元の幅と高さ。
    int2 Pixel = FacePixel( Position.xy, Size ); // 隣の画素の色を混ぜない。
    return float4( Face.Load( int3( Pixel, 0 ) ).rgb, 0.0 );
}

// 深度を取得できない標準表示の色だけを転送する。
float4 CopyFaceSRGB( float4 Position : SV_POSITION ) : SV_Target0
{
    return float4( LinearColor( CopyFace( Position ).rgb ), 0.0 );
}

// 透視投影の深度から前方距離を復元し、画角九十度の視線に沿った実距離に直す。
float4 CopyFaceDepth( float4 Position : SV_POSITION ) : SV_Target0
{
    uint2 Size; // 一面の幅と高さ。
    int2 Pixel = FacePixel( Position.xy, Size ); // 色と深度は同一画素から読む。
    float Depth = FaceDepth.Load( int3( Pixel, 0 ) ); // 消去時の値 1 は空を表す。
    float Distance = 0.0; // 空と半精度で表せない遠景には視差補正を掛けない。
    if ( Depth < 1.0 )
    {
        float Forward = Planes.x * Planes.y / ( Planes.x + ( Planes.y - Planes.x ) * ( 1.0 - Depth ) ); // 撮影した面の正面方向の距離。
        float2 Plane = ( float2( Pixel ) + 0.5 ) * ( 2.0 / float2( Size ) ) - 1.0; // 前方一単位での視線の横と縦の成分。
        float Radius = Forward * sqrt( 1.0 + dot( Plane, Plane ) ); // 六面の境界でも共通の原点から測る。
        Distance = Radius <= 65504.0 ? Radius : 0.0;
    }
    return float4( Face.Load( int3( Pixel, 0 ) ).rgb, Distance );
}

// 標準表示の色だけを線形に戻し、距離はワールド単位のまま保つ。
float4 CopyFaceDepthSRGB( float4 Position : SV_POSITION ) : SV_Target0
{
    float4 Sample = CopyFaceDepth( Position ); // 色と距離をまとめた一画素。
    return float4( LinearColor( Sample.rgb ), Sample.a );
}
