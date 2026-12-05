#include "AmbientOcclusionParameters.h"

#include "Library/Core/Memory/Memory.h"

bool FAmbientOcclusionSettings::IsValid() const
{
	return NMath::IsFinite( Radius ) && Radius > 0.0f && NMath::IsFinite( MaxScreenRadiusRatio ) && MaxScreenRadiusRatio > 0.0f && MaxScreenRadiusRatio <= 1.0f && NMath::IsFinite( MipBias ) &&
		NMath::IsFinite( MaxSlopeCompensation ) && MaxSlopeCompensation >= 1.0f && NMath::IsFinite( BackfaceThreshold ) && BackfaceThreshold >= 0.0f && BackfaceThreshold <= 1.0f &&
		NMath::IsFinite( BackfaceBoost ) && BackfaceBoost >= 0.0f && NMath::IsFinite( FilterDepthSensitivity ) && FilterDepthSensitivity > 0.0f && NMath::IsFinite( FilterNormalSensitivity ) &&
		FilterNormalSensitivity > 0.0f;
}

int32 NAmbientOcclusion::GetMipCount( int32 Width, int32 Height )
{
	if ( Width < MinSize || Height < MinSize || Width > MaxSize || Height > MaxSize )
	{
		return 0;
	}
	int32 Shortest = Width < Height ? Width : Height;
	int32 Levels = 0; // 短い辺の log2 の切り捨て
	while ( Shortest > 1 )
	{
		Shortest >>= 1;
		++Levels;
	}
	return NMath::Clamp( Levels, 1, MaxMips );
}

bool NAmbientOcclusion::MakeConstants( const FCamera& Camera, const FCameraViewport& Viewport, const FAmbientOcclusionSettings& Settings, int32 MipCount, FAmbientOcclusionConstants& Out )
{
	if ( !Camera.IsValid() || Camera.Projection != ECameraProjection::Perspective || Camera.ScreenOffset.x != 0.0f || Camera.ScreenOffset.y != 0.0f || !Viewport.IsValid() ||
		Viewport.Width < MinSize || Viewport.Height < MinSize || Viewport.Width > MaxSize || Viewport.Height > MaxSize || MipCount < 1 || MipCount > MaxMips || !Settings.IsValid() )
	{
		return false;
	}
	const float32 Width = static_cast<float32>( Viewport.Width );
	const float32 Height = static_cast<float32>( Viewport.Height );
	const uint32 PackedResolution = static_cast<uint32>( Viewport.Width ) | ( static_cast<uint32>( Viewport.Height ) << 16u );

	// 射影の拡大（遮蔽の計算の、右手系の透視射影と同じ。縦 = 1 / tan( 視野角 / 2 )、横 = 縦 / 縦横比。横の拡大が大きいほど、横が広がる）
	const float32 ProjectionY = 1.0f / NMath::Tan( Camera.FovY * 0.5f );
	const float32 ProjectionX = ProjectionY / ( Viewport.GetAspect() / Camera.HorizontalStretch );
	const float32 InverseX = 1.0f / ProjectionX;
	const float32 InverseY = 1.0f / ProjectionY;
	if ( !NMath::IsFinite( ProjectionX ) || !NMath::IsFinite( ProjectionY ) || !NMath::IsFinite( InverseX ) || !NMath::IsFinite( InverseY ) )
	{
		return false;
	}

	FAmbientOcclusionConstants Result;

	// 前処理: 有限の近い面・遠い面の、透視射影のデバイス深度（近い面 0・遠い面 1）から、前向きの奥行きへ
	Result.Prepass.PackedResolution = PackedResolution;
	Result.Prepass.DepthScale = ( Camera.Near - Camera.Far ) / ( Camera.Near * Camera.Far );
	Result.Prepass.DepthOffset = 1.0f / Camera.Near;
	Result.Prepass.Seed = Settings.Seed;
	Result.Prepass.MipCount = static_cast<uint32>( MipCount );

	// 主処理: 画像の上が先の並び（Y を反転）で、画面の位置 <-> 視点空間の変換の係数（レンズのずらしは 0）
	Result.Main.PackedResolution = PackedResolution;
	Result.Main.Seed = Settings.Seed;
	Result.Main.NormalBias = InverseX / Width * NMath::Sqrt( 2.0f );
	Result.Main.Radius = Settings.Radius;
	Result.Main.Unproject[0] = +2.0f * InverseX;
	Result.Main.Unproject[1] = -2.0f * InverseY;
	Result.Main.Unproject[2] = -InverseX + 0.0f;
	Result.Main.Unproject[3] = +InverseY + 0.0f;
	Result.Main.Projection[0] = +0.5f * ProjectionX;
	Result.Main.Projection[1] = -0.5f * ProjectionY;
	Result.Main.Projection[2] = -0.5f + 0.5f * 0.0f;
	Result.Main.Projection[3] = -0.5f - 0.5f * 0.0f;
	const float32 MaxApparentCircleRadius = InverseY * Settings.MaxScreenRadiusRatio * 2.0f;
	Result.Main.MaxApparentCircleRadiusCoefficient = MaxApparentCircleRadius / NMath::Sqrt( MaxApparentCircleRadius * MaxApparentCircleRadius + 1.0f );
	Result.Main.MipBias = NMath::Log2( ProjectionY * Height * 0.5f ) + Settings.MipBias;
	Result.Main.InverseMaxSlopeCompensation = 1.0f / Settings.MaxSlopeCompensation;
	Result.Main.BackfaceThreshold = Settings.BackfaceThreshold;
	Result.Main.BackfaceBoost = Settings.BackfaceBoost;

	// ぼかし
	Result.Filter.PackedResolution = PackedResolution;
	Result.Filter.DepthSensitivity = Settings.FilterDepthSensitivity;
	Result.Filter.NormalSensitivity = Settings.FilterNormalSensitivity;

	Out = Result;
	return true;
}

bool NAmbientOcclusion::AreConstantsEqual( const FAmbientOcclusionConstants& A, const FAmbientOcclusionConstants& B )
{
	return FMemory::Memcmp( &A, &B, sizeof( FAmbientOcclusionConstants ) ) == 0;
}
