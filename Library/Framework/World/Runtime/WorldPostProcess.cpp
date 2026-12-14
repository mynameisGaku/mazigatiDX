// SPDX-License-Identifier: MIT
#include "WorldPostProcess.h"
#include "Library/Core/Interfaces/Render/IRenderLookSettings.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Math/MathUtils.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldSpawner.h"
#include "Library/Framework/World/Definition/WorldDefinition.h"

namespace
{
	// 露出とブルームは別々にゲーム設定を引き継ぐ。起動前は定義の既定値を使う。
	FWorldEnvironment BeginView( FWorldEnvironment Base )
	{
		if ( const auto* Look = GetAppSubsystem<IRenderLookSettings>() )
		{
			if ( !Base.bOverrideBloom )
			{
				Base.Bloom = Look->GetSceneBloom();
			}
			if ( !Base.bOverrideExposure )
			{
				Base.Exposure = Look->GetSceneExposure();
			}
		}
		return Base;
	}

	// 方向別の速さが未指定なら、共通の速さを直線と指数が切り替わる位置での段数に換算する。
	float32 BlendAdaptationSpeed( float32 Current, float32 Common, float32 Target, float32 Weight )
	{
		const float64 Base = Current < 0.0f ? static_cast<float64>( Common ) * FSceneExposure::TransitionEv : Current; // ゲームから指定した大きな値も換算中にあふれさせない。
		const float64 Speed = Base * ( 1.0 - Weight ) + Target * Weight; // 重みが 1 なら元の速さに関係なく指定値になる。
		return static_cast<float32>( NMath::Min( Speed, static_cast<float64>( TNumericLimits<float32>::Max() ) ) );
	}

	// 画面内の同じ位置の重みを混ぜる。領域の内側などで強さが最大ならそのままコピーする。
	void BlendMeteringMask( FSceneMeteringMask& Current, const FSceneMeteringMask& Target, float32 Weight )
	{
		if ( Weight >= 1.0f )
		{
			Current = Target;
			return;
		}
		for ( int32 Y = 0; Y < FSceneMeteringMask::Size; ++Y )
		{
			for ( int32 X = 0; X < FSceneMeteringMask::Size; ++X )
			{
				const float32 Base = Current.GetWeight( X, Y ); // この位置で下位の領域まで合成した重み。
				const float32 Value = NMath::Lerp( Base, static_cast<float32>( Target.GetWeight( X, Y ) ), Weight ); // 領域の縁とカメラの混合比を反映する。
				Current.SetWeight( X, Y, static_cast<uint8>( NMath::RoundToInt( Value ) ) );
			}
		}
	}

	// 露出の方式は重みが正の領域で切り替え、数値は個別に混ぜる。ゲームが設定した補正の段数は保つ。
	void BlendAutoExposure( FWorldEnvironment& InOut, const FWorldPostProcessSettings& Settings, float32 Weight )
	{
		if ( !Settings.HasAutoExposureOverrides() )
		{
			return;
		}
		InOut.bOverrideExposure = true;
		FSceneExposure& Exposure = InOut.Exposure; // この視点だけに反映し、アプリの設定は変更しない。
		if ( Settings.bOverrideAutoExposure )
		{
			const ESceneExposureMode AutoMode = Settings.bHistogramExposure ? ESceneExposureMode::Histogram : ESceneExposureMode::Auto; // 旧ワールドは基本測光を維持する。
			Exposure.Mode = Settings.bAutoExposure ? AutoMode : ESceneExposureMode::Fixed;
		}
		// 重みが 1 のときは、元の値が大きくても指定した小さな目標輝度を失わない。
		const auto Blend = [Weight]( float32 Current, float32 Target ) { return Current * ( 1.0f - Weight ) + Target * Weight; };
		if ( Settings.bOverrideAutoMinEv )
		{
			Exposure.AutoMinEv = Blend( Exposure.AutoMinEv, Settings.AutoMinEv );
		}
		if ( Settings.bOverrideAutoMaxEv )
		{
			Exposure.AutoMaxEv = Blend( Exposure.AutoMaxEv, Settings.AutoMaxEv );
		}
		// 片側の補間結果が既存の範囲を越えたら、指定した側にもう片方を合わせる。
		if ( Exposure.AutoMinEv > Exposure.AutoMaxEv )
		{
			if ( Settings.bOverrideAutoMinEv )
			{
				Exposure.AutoMaxEv = Exposure.AutoMinEv;
			}
			else
			{
				Exposure.AutoMinEv = Exposure.AutoMaxEv;
			}
		}
		if ( Settings.bOverrideAutoKey )
		{
			Exposure.AutoKey = Blend( Exposure.AutoKey, Settings.AutoKey );
		}
		if ( Settings.bOverrideAutoSpeed )
		{
			Exposure.AutoSpeed = Blend( Exposure.AutoSpeed, Settings.AutoSpeed );
		}
		if ( Settings.bOverrideAutoSpeedUp )
		{
			Exposure.AutoSpeedUp = BlendAdaptationSpeed( Exposure.AutoSpeedUp, Exposure.AutoSpeed, Settings.AutoSpeedUp, Weight );
		}
		if ( Settings.bOverrideAutoSpeedDown )
		{
			Exposure.AutoSpeedDown = BlendAdaptationSpeed( Exposure.AutoSpeedDown, Exposure.AutoSpeed, Settings.AutoSpeedDown, Weight );
		}
		if ( Settings.bOverrideMeteringMask )
		{
			BlendMeteringMask( Exposure.MeteringMask, Settings.MeteringMask, Weight );
		}
		// 上位のカメラで測光方式だけを切り替える場合に備え、領域の設定値は方式を問わず合成する。
		if ( Settings.bOverrideAutoLowPercent )
		{
			Exposure.AutoLowPercent = Blend( Exposure.AutoLowPercent, Settings.AutoLowPercent );
		}
		if ( Settings.bOverrideAutoHighPercent )
		{
			Exposure.AutoHighPercent = Blend( Exposure.AutoHighPercent, Settings.AutoHighPercent );
		}
		if ( Settings.bOverrideAutoLowPercent || Settings.bOverrideAutoHighPercent )
		{
			FWorldPostProcessSettings::ConstrainHistogramRange( Exposure.AutoLowPercent, Exposure.AutoHighPercent, Settings.bOverrideAutoLowPercent );
		}
	}

	// カメラも領域も同じ式で、チェックを入れた項目だけを重ねる。
	void BlendSettings( FWorldEnvironment& InOut, const FWorldPostProcessSettings& Settings, float32 Weight )
	{
		if ( Weight <= 0.0f )
		{
			return;
		}
		BlendAutoExposure( InOut, Settings, Weight );
		if ( Settings.bOverrideBloomIntensity )
		{
			InOut.Bloom.Intensity = NMath::Lerp( InOut.Bloom.Intensity, Settings.BloomIntensity, Weight );
			InOut.bOverrideBloom = true;
		}
		if ( Settings.bOverrideBloomThreshold )
		{
			InOut.Bloom.Threshold = NMath::Lerp( InOut.Bloom.Threshold, Settings.BloomThreshold, Weight );
			InOut.bOverrideBloom = true;
		}
		if ( !( Settings.bOverrideExposure || Settings.bOverrideVignette || Settings.bOverrideDesaturation ) )
		{
			return;
		}
		if ( !InOut.bEnabled || !InOut.bPostProcess )
		{
			// 従来の全域補正が無効なら未指定の項目は何も変えない。照明には元の環境を使う。
			InOut.bEnabled = true;
			InOut.bPostProcess = true;
			InOut.ExposureEV = 0.0f;
			InOut.Vignette = 0.0f;
			InOut.Desaturation = 0.0f;
		}
		if ( Settings.bOverrideExposure )
		{
			InOut.ExposureEV += ( Settings.ExposureEV - InOut.ExposureEV ) * Weight;
		}
		if ( Settings.bOverrideVignette )
		{
			InOut.Vignette += ( Settings.Vignette - InOut.Vignette ) * Weight;
		}
		if ( Settings.bOverrideDesaturation )
		{
			InOut.Desaturation += ( Settings.Desaturation - InOut.Desaturation ) * Weight;
		}
	}
}

// 有効な親を持つ領域だけを配置時に並べる。同順位ならワールド内で後の設定を優先する。
void CWorldPostProcess::Bind( const FWorldInstance& World, const FWorldDefinition& Definition )
{
	Volumes.Reset();
	for ( const FWorldObject& Object : Definition.Objects )
	{
		if ( !Object.bEnabled || !Object.PostProcessVolume.IsSet() || !Object.PostProcessVolume->bEnabled || !Object.PostProcessVolume->IsValid() )
		{
			continue;
		}
		if ( const auto Placed = World.FindById( Object.Id ) )
		{
			Volumes.Add( FVolume{ Placed, Object.PostProcessVolume.GetValue() } );
		}
	}
	Volumes.StableSort( []( const FVolume& A, const FVolume& B ) { return A.Settings.Priority < B.Settings.Priority; } );
}

// 追跡中の領域が移動しても、描画する時点の位置とカメラで合成する。
FWorldEnvironment CWorldPostProcess::Resolve( const FWorldEnvironment& Environment, const FVector3& Eye ) const
{
	FWorldEnvironment Result = BeginView( Environment ); // 照明や元の環境設定を変更しない。
	for ( const FVolume& Volume : Volumes )
	{
		if ( const auto Object = Volume.Owner.Pin(); Object && Object->IsAlive() )
		{
			if ( const auto* Transform = Object->GetComponent<CTransformComponent>() )
			{
				NWorld::BlendPostProcess( Result, Volume.Settings, Transform->GetWorldTransform(), Eye );
			}
		}
	}
	return Result;
}

namespace
{
	// 親を含めて有効な領域だけを対象にする。循環する親は配置されない。
	bool IsPlaced( const FWorldDefinition& World, const FWorldObject& Object )
	{
		const FWorldObject* Current = &Object; // 対象から最上位まで順に確認する。
		for ( int32 Count = 0; Current && Count < World.Objects.Num(); ++Count )
		{
			if ( !Current->bEnabled )
			{
				return false;
			}
			Current = Current->Parent == WorldNoId ? nullptr : World.FindObject( Current->Parent );
		}
		return !Current;
	}

	// 回転だけを取り除き、各面の外に出た長さをワールド単位で測る。辺や隅では最短距離になる。
	float32 DistanceToBox( const FWorldPostProcessVolume& Volume, const FTransform& Pose, const FVector3& Eye )
	{
		const FVector3 Offset = Pose.InverseTransformDirection( Eye - Pose.Position ); // 箱の軸に沿った距離。
		const FVector3 Extent = Volume.HalfExtent * Pose.Scale; // 反転した軸でも両面までの距離は等しい。
		const auto Outside = []( float32 Position, float32 Edge ) { return NMath::Max( NMath::Abs( Position ) - NMath::Abs( Edge ), 0.0f ); };
		return FVector3( Outside( Offset.x, Extent.x ), Outside( Offset.y, Extent.y ), Outside( Offset.z, Extent.z ) ).Length();
	}
}

void NWorld::AddDefaultEnvironment( FWorldDefinition& World )
{
	World.Settings.Environment.bEnabled = true;
	World.Settings.Environment.bPostProcess = false; // 削除した後に同じ補正を二重に残さない。
	FWorldObject Object; // アウトライナーで通常の配置物と同じように選べる全域設定。
	Object.Id = World.AllocateId();
	Object.Name = "PostProcessVolume";
	FWorldPostProcessVolume Settings; // 後から置く領域は既定の優先度 0 でも上書きできる。
	Settings.bUnbound = true;
	Settings.Priority = -1.0f;
	Settings.bOverrideExposure = true;
	Settings.bOverrideVignette = true;
	Settings.bOverrideDesaturation = true;
	Object.PostProcessVolume = Settings;
	World.Objects.Add( MoveTemp( Object ) );
}

void NWorld::BlendPostProcess( FWorldEnvironment& InOut, const FWorldPostProcessVolume& Volume, const FTransform& Pose, const FVector3& Eye )
{
	if ( !Volume.bEnabled || !Volume.IsValid() || Volume.BlendWeight <= 0.0f || !Volume.HasOverrides() )
	{
		return;
	}
	float32 Weight = Volume.BlendWeight; // 箱の中では指定の強さをそのまま使う。
	if ( !Volume.bUnbound )
	{
		const float32 Distance = DistanceToBox( Volume, Pose, Eye ); // 表面から外側だけで効果を弱める。
		if ( !NMath::IsFinite( Distance ) || ( Distance > 0.0f && Distance >= Volume.BlendRadius ) )
		{
			return;
		}
		if ( Distance > 0.0f )
		{
			Weight *= 1.0f - Distance / Volume.BlendRadius;
		}
	}
	BlendSettings( InOut, Volume, Weight );
}

void NWorld::BlendCameraPostProcess( FWorldEnvironment& InOut, const FWorldPostProcessSettings& Settings )
{
	if ( Settings.BlendWeight > 0.0f && Settings.IsValid() && Settings.HasOverrides() )
	{
		BlendSettings( InOut, Settings, Settings.BlendWeight );
	}
}

FWorldEnvironment NWorld::ResolvePostProcess( const FWorldDefinition& World, const TArray<FTransform>& Transforms, const FVector3& Eye )
{
	FWorldEnvironment Result = BeginView( World.Settings.Environment ); // 既存ワールドの全域設定を下地にする。
	TArray<int32> Order; // 優先度の低い領域から合成し、同順位では定義の順を保つ。
	for ( int32 Index = 0; Index < World.Objects.Num() && Index < Transforms.Num(); ++Index )
	{
		const FWorldObject& Object = World.Objects[Index]; // 画面効果を持たない物体では親を調べない。
		if ( Object.PostProcessVolume.IsSet() && Object.PostProcessVolume->bEnabled && Object.PostProcessVolume->IsValid() && IsPlaced( World, Object ) )
		{
			Order.Add( Index );
		}
	}
	Order.StableSort( [&]( int32 A, int32 B ) { return World.Objects[A].PostProcessVolume->Priority < World.Objects[B].PostProcessVolume->Priority; } );
	for ( const int32 Index : Order )
	{
		BlendPostProcess( Result, World.Objects[Index].PostProcessVolume.GetValue(), Transforms[Index], Eye );
	}
	return Result;
}

bool NWorld::HasPostProcess( const FWorldEnvironment& Environment )
{
	return Environment.bEnabled && Environment.bPostProcess && ( Environment.ExposureEV != 0.0f || Environment.Vignette != 0.0f || Environment.Desaturation != 0.0f );
}
