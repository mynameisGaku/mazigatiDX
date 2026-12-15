// SPDX-License-Identifier: MIT

Texture2D<float4> Face : register(t0); // 描画を終えた一面の色。
Texture2D<float> FaceDepth : register(t1); // 同じ撮影位置で不透明面が書いた深度。

Texture2D<float4> Background : register(t2); // 合成する前の不透明な六面。透明度成分に元の距離を保持する。
Texture2D<float4> Reflection : register(t3); // 手前のガラスで反射した光。色は不透明度を掛けた線形値。

Texture2D<float4> LinearColorMap : register(t4); // 露出を適用する前の合成色。反射と透過の光量比を求める。

cbuffer ReflectionCapture : register(b4)
{
    float4 Planes; // xy は近い面と遠い面までの距離、z は線形の合成色の有無。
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

// ガラスのない方向には不透明な背景の色と距離をそのまま使う。
float4 InitializeLayers( float4 Position : SV_POSITION ) : SV_Target0
{
    return Face.Load( int3( int2( Position.xy ), 0 ) );
}

// 完成した光量を保つため、手前の成分は合成済みの色を超えないよう同じ色空間で分ける。
float4 SeparateLight( float4 Position, float4 Composite )
{
    uint2 Size; // 一方向の縦横の画素数。
    int2 Pixel = FacePixel( Position.xy, Size ); // 同じ方向にある反射光の位置。
    float4 Surface = Reflection.Load( int3( Pixel, 0 ) ); // 透明度がゼロなら反射を記録していない。
    float3 Total = Planes.z > 0.5 ? LinearColorMap.Load( int3( Pixel, 0 ) ).rgb : Composite.rgb; // 表示用の色変換前に比率を求める。
    float3 NearColor = Composite.rgb * saturate( Surface.rgb / max( Total, 1.0e-6 ) ); // 色変換の差を透過像と誤認しない。
    uint LayerHeight = 2 * Size.y; // 六面を並べた一段の高さ。
    bool Covered = Surface.a > 0.0 && Composite.a > 0.0; // 手前の位置を復元できる画素だけを補正する。
    if ( Position.y >= LayerHeight && Position.y < 2 * LayerHeight )
    {
        return float4( NearColor, Covered ? Composite.a : 0.0 );
    }
    int2 Coordinate = int2( Position.x, uint( Position.y ) % LayerHeight ); // どの段でも撮影時の同じ画素を読む。
    float4 Opaque = Background.Load( int3( Coordinate, 0 ) ); // ガラスを描く前の背景と距離。
    float3 Transmitted = Composite.rgb - NearColor; // ガラス越しに見える奥の光。
    if ( Position.y >= 2 * LayerHeight )
    {
        // ガラスが外れた場所で背景を復元する。黒い背景でも除算せず、屈折で明るくなった差も残す。
        return Covered ? float4( Opaque.rgb - Transmitted, 1.0 ) : 0.0;
    }
    return float4( Transmitted, Opaque.a );
}

// 互換表示では合成した色をそのまま分離する。
float4 SplitLayers( float4 Position : SV_POSITION ) : SV_Target0
{
    return SeparateLight( Position, CopyFaceDepth( Position ) );
}

// 標準表示では合成した色だけを線形に直す。反射の書き先は常に線形色。
float4 SplitLayersSRGB( float4 Position : SV_POSITION ) : SV_Target0
{
    return SeparateLight( Position, CopyFaceDepthSRGB( Position ) );
}
