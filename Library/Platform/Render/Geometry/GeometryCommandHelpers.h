// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Memory/Memory.h"
#include "Library/Core/Render/GeometryVertex.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Render/Draw/DrawCommand.h"
#include "Library/Math/Color.h"
#include "Library/Math/Matrix4x4.h"

// 3D の命令の実行が共有する、値の検査・変換・フォグの見え方。
namespace NGeometryCommand
{
	// 値の列に、非有限値がないか。
	bool AreFinite( const float32* Values, int32 Count );
	// ワールド座標や行列に非有限値がないか。
	template<usize Count>
	FORCEINLINE bool Finite( const float32 ( &Values )[Count] )
	{
		return AreFinite( Values, static_cast<int32>( Count ) );
	}
	// 共通の12要素形式からアフィン行列へ戻す。
	FMatrix4x4 ToMatrix( const FDrawMatrixData& Data );
	// 図形の座標と色を共通頂点へ移す。
	FDrawVertex3D Vertex( const float32 ( &Position )[3], FDrawRgb Color );
	// 図形の鏡面色を、全頂点へ付ける（光の計算で使う）。
	void SetSpecular( TArray<FDrawVertex3D>& Vertices, FDrawRgb Specular );
	// 3成分の色の命令の値を、色にする。
	FColor ToColor( const float32 ( &Values )[3] );
	// 距離 Depth（カメラから見た奥行き。カメラの後ろは負）での、フォグに隠れない割合を、0..1 に丸めずに返す（1 を超えることも、負になることもある）。
	// DxLib は、頂点ごとに、この丸めない値を計算し、補間してから、画素ごとに 0..1 へ丸める。大きな多角形でも、画素ごとの式と同じになる。
	float32 GetFogFactor( const FDrawFogData& Fog, float32 Depth );
	// 距離 Depth（カメラから見た奥行き）での、フォグに隠れない割合（1 = 隠れない、0 = 完全にフォグの色）。GetFogFactor を 0..1 へ丸めた値。
	float32 GetFogVisibility( const FDrawFogData& Fog, float32 Depth );
	// 高さ Height（ワールドの Y）での、フォグに隠れない割合を、0..1 に丸めずに返す（Linear は、範囲の外で 0..1 を超える）。Exponential / ExponentialSquared は、Start より下だけ、低いほど濃い。Linear は、Start で 0、End で 1 の濃さ。
	float32 GetHeightFogFactor( const FDrawFogData& Fog, float32 Height );
	// 高さ Height（ワールドの Y）での、フォグに隠れない割合。GetHeightFogFactor を 0..1 へ丸めた値。
	float32 GetHeightFogVisibility( const FDrawFogData& Fog, float32 Height );
	// 0..1 の色の成分を、0..255 に丸める（範囲の外は端へ）。
	int32 ToByte( float32 Value );
	// DxLib の 3D の線の太さ（画素）の半分。DxLib は、線を、幅約 1.37 画素の長方形（端は延ばさない）として、画素の中心が入る画素だけを塗る（実測: 画素の中心から線までの距離が 0.6846 以下は塗り、0.6866 以上は塗らない。向きによらない）。
	constexpr float32 DxLibLineHalfWidth = 0.686f;
	// 線のリスト（クリップ座標の 2 頂点で 1 本）を、同じ幅の長方形（三角形 2 つ = 6 頂点）に展開して、Out へ足す。幅は、画面の画素（ViewportWidth x ViewportHeight）で、HalfWidth の 2 倍。
	// 近い面と、画面の 2 倍の外で切ってから広げる（画面の外の遠い端で、幅が潰れないように）。切った端の色と画像座標は、補間する。画面に入らない線と、長さ 0 の線は、足さない。
	// 頂点の深度と W は、線の端のままなので、深度は、線と同じ（幅の方向には変わらない）。向き（巻き方向）は、線ごとに違うので、Culling は切って描くこと。
	void ExpandLinesToQuads( const FGeometryVertex* Lines, int32 NumVertices, float32 ViewportWidth, float32 ViewportHeight, float32 HalfWidth, TArray<FGeometryVertex>& Out );
}
