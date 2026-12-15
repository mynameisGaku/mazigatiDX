// SPDX-License-Identifier: MIT

Texture2D<float4> Face : register(t0); // 描画を終えた一面の色。

// 矩形の左上を原点とする座標から、隣の画素と混ぜずに一面の色を読む。
float4 CopyFace( float4 Position : SV_POSITION ) : SV_Target0
{
    uint Width, Height; // 転送元の幅と高さ。
    Face.GetDimensions( Width, Height );
    int2 Pixel = int2( uint2( Position.xy ) % uint2( Width, Height ) ); // 配置した矩形の左上からの画素番号を求める。
    return float4( Face.Load( int3( Pixel, 0 ) ).rgb, 1.0 );
}

// 標準表示の描画先に書き戻された sRGB を、反射の計算に使う線形色へ戻す。
float4 CopyFaceSRGB( float4 Position : SV_POSITION ) : SV_Target0
{
    float3 Color = CopyFace( Position ).rgb; // 表示用の色。
    float3 High = pow( ( Color + 0.055 ) / 1.055, 2.4 ); // 暗部を除く成分の変換値。
    return float4( lerp( Color / 12.92, High, step( 0.04045, Color ) ), 1.0 );
}
