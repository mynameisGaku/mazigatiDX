// SPDX-License-Identifier: MIT
#include "StaticModelGallery.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Model/Lod/StaticModelLodSource.h"
#include "Library/Framework/Asset/Texture/DynamicTexture.h"
#include "Library/Framework/Asset/Model/ModelAppearance.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Platform/System/CommandLine.h"

void CStaticModelGallery::OnSpawn()
{
	const TOptional<FString> InstanceCount = NCommandLine::GetValue( "static-instance-count" ); // 比較撮影でだけ同じ形状を繰り返し描く。
	InstanceComparisonCount = InstanceCount.IsSet() ? NMath::Clamp( InstanceCount.GetValue().ToInt( 0 ), 0, 2048 ) : 0;
	if ( CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>() )
	{
		Source = Assets->LoadModel( "StaticModel/Pyramid.obj" );
		if ( Source.IsValid() && NCommandLine::HasFlag( "static-model-lod" ) )
		{
			const TSharedPtr<CModel> Coarse = Assets->LoadModel( "StaticModel/PyramidLow.obj" ); // 遠景で使う四面体。通常の個体と同じ位置・大きさで作ってある。
			// 投影した箱の長辺が画面高さの22%未満なら下位形状を使う。
			if ( !Coarse.IsValid() || !Source->SetStaticModelLods( { { Coarse, 0.22f } } ) )
			{
				LOG( LogTemp, Warning, "StaticModel: could not register PyramidLow.obj as LOD1. Drawing the base model" );
			}
		}
	}
	if ( Source.IsValid() )
	{
		Solid = Source->CreateInstance();
		Faded = Source->CreateInstance();
		const TOptional<FString> ModelOpacity = NCommandLine::GetValue( "static-model-opacity" ); // 効果と個体の不透明度を比較する。
		if ( Solid.IsValid() && ModelOpacity.IsSet() )
		{
			Solid->GetAppearance().SetOpacity( static_cast<float32>( ModelOpacity.GetValue().ToFloat( 1.0 ) ) );
		}
		const TOptional<FString> EffectOption = NCommandLine::GetValue( "static-material-opacity" ); // 一材質の選択効果を比べる。
		bMaterialEffectRequested = EffectOption.IsSet();
		if ( bMaterialEffectRequested )
		{
			CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
			IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
			FMeshMaterialEffectDefinition Definition;
			Definition.Material.bEnabled = true;
			Definition.Opacity = static_cast<float32>( EffectOption.GetValue().ToFloat( 1.0 ) );
			if ( Assets && Executor && MaterialEffect.Prepare( Source, 0, Definition, [Assets]( const FString& Path ) -> TSharedPtr<CTexture> { return Path == "Effects/material_white.tga" ? TSharedPtr<CTexture>( Assets->CreateDynamicTexture( "static.effect.white", FPixelImage( 1, 1, FColor32::White ) ) ) : Assets->LoadTexture( Path ); }, *Executor ) )
			{
				MaterialEffect.Play();
			}
		}
		if ( Faded.IsValid() )
		{
			Faded->GetAppearance().SetOpacity( 0.4f );
		}
	}
}

void CStaticModelGallery::Tick( float32 DeltaTime )
{
	// 絵を比べる検査のために、--model-time=<秒> で、時計を固定できる（GPU が変換と光を計算する経路と、CPU の経路を、同じ姿で比べる）。
	static const TOptional<FString> FixedTime = NCommandLine::GetValue( "model-time" );
	if ( FixedTime.IsSet() )
	{
		Time = static_cast<float32>( FixedTime.GetValue().ToFloat( 0.0 ) );
		return;
	}
	Time += DeltaTime;
}

void CStaticModelGallery::Draw( FDrawContext& Draw )
{
	if ( InstanceComparisonCount > 0 )
	{
		DrawInstanceComparison( Draw );
		return;
	}
	const FVector3 Target( 0, 0.6f, 0 ); // 二つの個体の中心。
	FVector3 Eye( 5, 4, -9 ); // 距離を指定しないときの通常の視点。
	static const TOptional<FString> Distance = NCommandLine::GetValue( "static-model-distance" ); // 同じ視線のまま近景と遠景を比較する。
	if ( Distance.IsSet() )
	{
		const float32 Units = static_cast<float32>( Distance.GetValue().ToFloat( 0.0 ) ); // モデルの中心からカメラまでの距離。
		if ( NMath::IsFinite( Units ) && Units > 0.0f )
		{
			Eye = Target + ( Eye - Target ).Normalized() * Units;
		}
	}
	const FCamera Camera = FCamera::MakePerspective( Eye, Target ); // 両方の個体に同じ画角を使う。
	if ( Draw.PushCamera( Camera ) )
	{
		static const bool bLit = NCommandLine::HasFlag( "model-lit" ); // 検査用: 光を使う（既定は、光なし）。
		Draw.UseLighting( bLit );
		if ( NCommandLine::HasFlag( "static-translucent-layers" ) )
		{
			FDepthState Translucent; // 重なる半透明面の合成順を比較する。
			Translucent.bWriteDepth = false;
			Draw.Depth( Translucent );
			Draw.Culling( EDrawCulling::None );
		}

		const TOptional<FString> ForwardOption = NCommandLine::GetValue( "forward-case" ); // 組み合わせの比較撮影用。
		if ( ForwardOption.IsSet() )
		{
			const FString Case = ForwardOption.GetValue(); // CPUとGPUへ同じ描画命令を記録する。
			Draw.UseLighting( true );
			FLightingOptions Options;
			Options.bPixelLighting = Case == "pixel" || Case == "combined";
			Draw.LightingOptions( Options );
			const FColor32 DistanceColor( 70, 100, 160 ); // 距離フォグの比較色。
			const FColor32 HeightColor( 130, 90, 50 ); // 高さフォグの比較色。
			if ( Case == "distance-linear" || Case == "combined" )
			{
				Draw.Fog( FFogSettings::MakeLinear( DistanceColor, 4.0f, 20.0f ) );
			}
			if ( Case == "distance-exp" )
			{
				Draw.Fog( FFogSettings::MakeExponential( DistanceColor, 0.08f ) );
			}
			if ( Case == "distance-exp2" )
			{
				Draw.Fog( FFogSettings::MakeExponentialSquared( DistanceColor, 0.08f ) );
			}
			if ( Case == "height-linear" )
			{
				Draw.HeightFog( FFogSettings::MakeLinear( HeightColor, -1.0f, 3.0f ) );
			}
			if ( Case == "height-exp" || Case == "combined" )
			{
				Draw.HeightFog( FFogSettings::MakeExponential( HeightColor, 0.3f, 2.0f ) );
			}
			if ( Case == "height-exp2" )
			{
				Draw.HeightFog( FFogSettings::MakeExponentialSquared( HeightColor, 0.3f, 2.0f ) );
			}
		}
		if ( Solid.IsValid() )
		{
			const FMatrix4x4 World = FMatrix4x4::RotateY( Time * 0.5f ) * FMatrix4x4::Translate( FVector3( -1.5f, 0, 0 ) ); // 通常描画と効果の配置を揃える。
			if ( bMaterialEffectRequested )
			{
				MaterialEffect.Record( Draw, Solid, World ); // 準備に失敗した場合は比較で検出する。
			}
			else
			{
				Draw.Model( Solid->GetHandle(), World );
			}
		}
		if ( Faded.IsValid() )
		{
			FDepthState Translucent; // 半透明の面を、後の面の深度へ書き込まない。
			Translucent.bWriteDepth = false;
			Draw.Depth( Translucent );
			Draw.Model( Faded->GetHandle(), FMatrix4x4::RotateY( Time * 0.5f ) * FMatrix4x4::Translate( FVector3( 1.5f, 0, 0 ) ) );
		}
		Draw.PopCamera();
	}
	Draw.Text( 20, 80, Solid.IsValid() ? "Shared OBJ geometry / independent opacity" : "Model unavailable on this backend", FColor32( 255, 255, 255 ) );
}

void CStaticModelGallery::DrawInstanceComparison( FDrawContext& Draw )
{
	if ( !Solid.IsValid() )
	{
		Draw.Text( 20, 80, "Instancing comparison model unavailable", FColor32::White );
		return;
	}
	const int32 Columns = NMath::Max( 1, NMath::RoundToInt( NMath::Sqrt( 1.6f * InstanceComparisonCount ) ) ); // おおむね画面の縦横比に合わせる。
	const int32 Rows = ( InstanceComparisonCount + Columns - 1 ) / Columns; // 端数の行も画面に納める。
	constexpr float32 Spacing = 3.0f; // 拡大率と向きを変えた個体の間にすき間を残す。
	const float32 ViewHeight = NMath::Max( static_cast<float32>( Rows ), Columns / 1.6f ) * Spacing + 4.0f; // 背景まで見える余白を取る。
	const FCamera Camera = FCamera::MakeOrthographic( FVector3( 0, 0, -25 ), FVector3::Zero, ViewHeight ); // 遠近の大きさを揃えて比較する。
	if ( !Draw.PushCamera( Camera ) )
	{
		return;
	}
	const bool bCoplanar = NCommandLine::HasFlag( "static-instance-coplanar" ); // 同じ深度で重なる材質の描画順を比較する。
	Draw.UseLighting( !bCoplanar );
	if ( bCoplanar )
	{
		const TOptional<FString> CullOption = NCommandLine::GetValue( "static-instance-cull" ); // 同じ配置で片面ずつ描き、表示結果と GPU の面判定を比べる。
		const FString Cull = CullOption.Get( FString() ); // 指定を省いた比較では両面を描く。
		Draw.Culling( Cull == "back" ? EDrawCulling::BackFaces : Cull == "front" ? EDrawCulling::FrontFaces : EDrawCulling::None );
	}
	Draw.DefaultLight( false );
	Draw.AmbientLight( FColor( 0.28f, 0.28f, 0.28f ) );
	const bool bLightPushed = !bCoplanar && Draw.PushLight( FLight::MakeDirectional( FVector3( 0.25f, -0.6f, 1.0f ) ) ); // 法線の変換が異なると光の当たり方が変わる。
	Draw.Blend( EDrawBlend::Opaque );
	Draw.Depth( FDepthState::Normal() );
	const bool bBreaks = NCommandLine::HasFlag( "static-instance-breaks" ); // 立方体と半透明を間に挟み、描画順も比較する。
	Draw.BeginScene3D();
	for ( int32 Index = 0; Index < InstanceComparisonCount; ++Index )
	{
		const float32 X = ( Index % Columns - ( Columns - 1 ) * 0.5f ) * Spacing; // 画面内の列。
		const float32 Y = ( ( Rows - 1 ) * 0.5f - Index / Columns ) * Spacing - 0.65f; // 画面内の行と形状の原点を合わせる。
		const float32 Angle = ( Index % 8 ) * 0.31f + Time * 0.5f; // 同じ形状でも頂点と法線の向きを変える。
		const FVector3 Scale( 0.65f + ( Index % 3 ) * 0.1f, 0.74f + ( Index % 4 ) * 0.075f, 0.7f ); // 法線に逆転置行列を使う条件。
		const float32 Z = bCoplanar ? 0.0f : ( Index % 7 ) * 0.09f; // 比較時はすべて同じ深度に置く。
		const FVector3 Position = bCoplanar ? FVector3( Index % 2 == 0 ? -0.75f : 0.75f, 0, Z ) : FVector3( X, Y, Z ); // 重なる箇所では別々の材質が競合する。
		const FMatrix4x4 World = bCoplanar ? FMatrix4x4::Translate( Position ) : FMatrix4x4::Scale( Scale ) * FMatrix4x4::RotateY( Angle ) * FMatrix4x4::Translate( Position ); // 重なる面は回転させない。
		Draw.SceneDrawKey3D( ESceneDrawClass::Opaque, Z - Camera.Position.z );
		Draw.Model( Solid->GetHandle(), World );
		if ( bBreaks && Index + 1 == InstanceComparisonCount / 2 )
		{
			Draw.Cube3D( FVector3( X - 0.4f, Y - 0.15f, -2.5f ), FVector3( X + 0.4f, Y + 0.4f, -2.0f ), FColor32( 76, 205, 184 ) );
			if ( Faded.IsValid() )
			{
				Draw.Blend( EDrawBlend::Alpha );
				Draw.Depth( FDepthState::ReadOnly() );
				Draw.SceneDrawKey3D( ESceneDrawClass::Translucent, Z - 2.8f - Camera.Position.z );
				Draw.Model( Faded->GetHandle(), World * FMatrix4x4::Translate( FVector3( 1.0f, 0, -2.8f ) ) );
				Draw.Depth( FDepthState::Normal() );
				Draw.Blend( EDrawBlend::Opaque );
			}
		}
	}
	Draw.EndScene3D();
	if ( bLightPushed )
	{
		Draw.PopLight();
	}
	Draw.PopCamera();
}
