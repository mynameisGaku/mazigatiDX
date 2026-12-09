// SPDX-License-Identifier: MIT
#include "GeometryViewCulling.h"
#include "Library/Core/Types/Numeric.h"

namespace
{
	constexpr float32 GuardPixels = 4.0f; // 画面の縁の外へ、これだけ（画素）広げて比べる。線の太さと丸めの誤差で、縁の画素が欠けないようにする。
	constexpr float32 RoundingFactor = 1.0e-6f; // 面との距離の計算に使った値の大きさのこの割合まで、外に出ていても、外とは見なさない（行列を掛ける順序の違いによる丸めの誤差。float の 8 単位ほど）。透視射影では、遠くの深度が極端に詰まるので、W の割合で広げると、遠い面の判定が効かなくなる。

	// クリップ座標の面 1 枚。内側が、Sign * (列 Column) + WeightW * (列 3) >= 0。
	struct FClipPlane
	{
		int32 Column; // 使うクリップ座標の成分（0 = x、1 = y、2 = z）。
		float32 Sign; // その成分の符号（+1 は下限、-1 は上限）。
		float32 WeightW; // W にかける重み（1 なら、ちょうどクリップの面。大きいほど、外へ広げる）。
	};
}

CGeometryViewCulling::CGeometryViewCulling( FGeometryExecution& InRun )
	: Run( InRun )
{
}

void CGeometryViewCulling::UpdateViewProjection( int32 Width, int32 Height ) const
{
	Run.ViewProjectionWidth = Width;
	Run.ViewProjectionHeight = Height;
	Run.bViewProjectionValid = true;
	Run.bViewProjectionUsable = Run.Camera.IsValid();
	if ( !Run.bViewProjectionUsable )
	{
		return;
	}
	const FCameraViewport Viewport = { Width, Height };
	const FMatrix4x4 View = Run.Camera.GetViewMatrix();
	const FMatrix4x4 Projection = Run.Camera.GetProjectionMatrix( Viewport );
	FMatrix4x4 ViewProjection = View * Projection;
	// 画面のずれは、頂点の提出と同じく、クリップ座標の x・y に W の倍数を足す。
	const float32 ShiftX = 2.0f * Run.Camera.ScreenOffset.x / static_cast<float32>( Width );
	const float32 ShiftY = 2.0f * Run.Camera.ScreenOffset.y / static_cast<float32>( Height );
	for ( int32 Row = 0; Row < 4; ++Row )
	{
		ViewProjection.m[Row][0] += ShiftX * ViewProjection.m[Row][3];
		ViewProjection.m[Row][1] -= ShiftY * ViewProjection.m[Row][3];
	}
	Run.ViewProjection = ViewProjection;
	if ( Run.Occlusion != nullptr )
	{
		// |V| |P| |S|（S は画面のずれ: x に w * ShiftX を足し、y から w * ShiftY を引く）。倍精度で求める。
		for ( int32 Row = 0; Row < 4; ++Row )
		{
			float64 Product[4] = {};
			for ( int32 Column = 0; Column < 4; ++Column )
			{
				for ( int32 Inner = 0; Inner < 4; ++Inner )
				{
					Product[Column] += NMath::Abs( static_cast<float64>( View.m[Row][Inner] ) ) * NMath::Abs( static_cast<float64>( Projection.m[Inner][Column] ) );
				}
			}
			Run.ViewProjectionMagnitude[Row][0] = Product[0] + Product[3] * NMath::Abs( static_cast<float64>( ShiftX ) );
			Run.ViewProjectionMagnitude[Row][1] = Product[1] + Product[3] * NMath::Abs( static_cast<float64>( ShiftY ) );
			Run.ViewProjectionMagnitude[Row][2] = Product[2];
			Run.ViewProjectionMagnitude[Row][3] = Product[3];
		}
	}
	++Run.ViewProjectionSerial;
}

bool CGeometryViewCulling::PrepareViewProjection() const
{
	if ( Run.Geometry == nullptr )
	{
		return false;
	}
	const int32 Width = Run.Geometry->GetWidth();
	const int32 Height = Run.Geometry->GetHeight();
	if ( Width <= 0 || Height <= 0 )
	{
		return false;
	}
	if ( !Run.bViewProjectionValid || Run.ViewProjectionWidth != Width || Run.ViewProjectionHeight != Height )
	{
		UpdateViewProjection( Width, Height );
	}
	return Run.bViewProjectionUsable;
}

bool CGeometryViewCulling::IsOutsideView( const FVector3& Min, const FVector3& Max ) const
{
	if ( !Run.bViewCulling || Run.bShadowCasting || !PrepareViewProjection() )
	{
		return false;
	}
	const int32 Width = Run.ViewProjectionWidth; // PrepareViewProjection が、いまの描画先の大きさにそろえた。
	const int32 Height = Run.ViewProjectionHeight;
	const FMatrix4x4 Clip = Run.World * Run.ViewProjection; // ローカルからクリップへの変換。
	const FVector3 Center = ( Min + Max ) * 0.5f;
	const FVector3 Extent( NMath::Abs( Max.x - Min.x ) * 0.5f, NMath::Abs( Max.y - Min.y ) * 0.5f, NMath::Abs( Max.z - Min.z ) * 0.5f );
	const float32 GuardX = 1.0f + 2.0f * GuardPixels / static_cast<float32>( Width ); // 画面の幅方向の、縁の外への広げ方。
	const float32 GuardY = 1.0f + 2.0f * GuardPixels / static_cast<float32>( Height );
	const FClipPlane Planes[6] = {
		{ 0, 1.0f, GuardX }, // 左。
		{ 0, -1.0f, GuardX }, // 右。
		{ 1, 1.0f, GuardY }, // 下。
		{ 1, -1.0f, GuardY }, // 上。
		{ 2, 1.0f, 0.0f }, // 近い面。
		{ 2, -1.0f, 1.0f }, // 遠い面。
	};
	for ( const FClipPlane& Plane : Planes )
	{
		// 面は、ローカルの座標 (x, y, z, 1) への 1 次式 A x + B y + C z + D >= 0。箱の全体が外なら、中心の値に、箱の端までの届く量を足しても、負のまま。
		const float32 A = Plane.Sign * Clip.m[0][Plane.Column] + Plane.WeightW * Clip.m[0][3];
		const float32 B = Plane.Sign * Clip.m[1][Plane.Column] + Plane.WeightW * Clip.m[1][3];
		const float32 C = Plane.Sign * Clip.m[2][Plane.Column] + Plane.WeightW * Clip.m[2][3];
		const float32 D = Plane.Sign * Clip.m[3][Plane.Column] + Plane.WeightW * Clip.m[3][3];
		const float32 Distance = A * Center.x + B * Center.y + C * Center.z + D;
		const float32 Reach = NMath::Abs( A ) * Extent.x + NMath::Abs( B ) * Extent.y + NMath::Abs( C ) * Extent.z;
		const float32 Magnitude = NMath::Abs( A ) * ( NMath::Abs( Center.x ) + Extent.x ) + NMath::Abs( B ) * ( NMath::Abs( Center.y ) + Extent.y ) + NMath::Abs( C ) * ( NMath::Abs( Center.z ) + Extent.z ) + NMath::Abs( D ); // 計算に使った値の大きさ（丸めの誤差の目安）。
		if ( Distance + Reach < -RoundingFactor * Magnitude )
		{
			return true;
		}
	}
	return false; // 値が有限でないときも、ここへ来る（比べが偽になる）。描く側の検査に任せる。
}
