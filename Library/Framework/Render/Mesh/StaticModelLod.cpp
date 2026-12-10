// SPDX-License-Identifier: MIT
#include "StaticModelLod.h"
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Render/StaticModelLodBinding.h"
#include "Library/Core/Render/StaticModelLodLevel.h"
#include "Library/Framework/Render/Camera/Camera.h"

int32 NStaticModelLod::SelectLevel( const FStaticModelDrawView& Model, const FMatrix4x4& LocalToClip, const FCameraViewport& Viewport )
{
	if ( !Model.LodLevels || Model.LodLevels->IsEmpty() || Model.LodLevels->Num() > FStaticModelLodBinding::MaxLevels || !Model.bHasBounds || !Viewport.IsValid() )
	{
		return 0;
	}
	for ( int32 Axis = 0; Axis < 3; ++Axis )
	{
		if ( !NMath::IsFinite( Model.BoundsMin[Axis] ) || !NMath::IsFinite( Model.BoundsMax[Axis] ) || Model.BoundsMin[Axis] > Model.BoundsMax[Axis] )
		{
			return 0;
		}
	}

	float64 MinX = TNumericLimits<float64>::Max(), MaxX = TNumericLimits<float64>::Lowest(); // 射影後の横の範囲。
	float64 MinY = TNumericLimits<float64>::Max(), MaxY = TNumericLimits<float64>::Lowest(); // 射影後の縦の範囲。
	for ( int32 Corner = 0; Corner < 8; ++Corner )
	{
		const FVector4 Point( ( Corner & 1 ) ? Model.BoundsMax[0] : Model.BoundsMin[0], ( Corner & 2 ) ? Model.BoundsMax[1] : Model.BoundsMin[1], ( Corner & 4 ) ? Model.BoundsMax[2] : Model.BoundsMin[2], 1.0f ); // ローカルの箱の角。
		const FVector4 Clip = LocalToClip.Transform( Point ); // 透視除算の前に、近い面をまたぐ箱を除く。
		if ( !NMath::IsFinite( Clip.x ) || !NMath::IsFinite( Clip.y ) || !NMath::IsFinite( Clip.z ) || !NMath::IsFinite( Clip.w ) || Clip.z <= 0.0f || Clip.w <= 0.0f )
		{
			return 0;
		}
		const float64 X = static_cast<float64>( Clip.x ) / Clip.w; // 画面の左右端を -1 と 1 とした座標。
		const float64 Y = static_cast<float64>( Clip.y ) / Clip.w; // 上下端を同じ単位で表す座標。
		MinX = NMath::Min( MinX, X );
		MaxX = NMath::Max( MaxX, X );
		MinY = NMath::Min( MinY, Y );
		MaxY = NMath::Max( MaxY, Y );
	}
	const float64 ScreenHeightRatio = 0.5 * NMath::Max( ( MaxX - MinX ) * Viewport.Width / Viewport.Height, MaxY - MinY ); // 横幅も画面高さの単位にそろえる。画面外に出る部分を切らない。
	int32 Level = 0; // 登録済みのしきい値は高い順。等しい場合は一段細かい側で描く。
	while ( Level < Model.LodLevels->Num() && ScreenHeightRatio < ( *Model.LodLevels )[Level].BelowScreenHeight )
	{
		++Level;
	}
	return Level;
}
