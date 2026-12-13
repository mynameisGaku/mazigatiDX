#include "WorldSampleView.h"

#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/Effect/EffectComponent.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Render/Mesh/MeshRender.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Framework/World/Runtime/WorldRender.h"
#include "Source/Common/SoftLighting.h"
#include "Source/World/WorldSampleActor.h"
#include "Source/World/WorldSampleState.h"

namespace
{
	const FColor32 SkyTop( 92, 148, 252 );
	const FColor32 SkyBottom( 196, 226, 255 );
}

CWorldSampleView::CWorldSampleView( const TSharedPtr<FWorldSampleState>& InState )
	: State( InState )
{}

void CWorldSampleView::Tick( float32 DeltaTime )
{
	State->Time += DeltaTime;
}

void CWorldSampleView::RecordLitObjects( FDrawContext& CommandList )
{
	for ( const TSharedPtr<CGameObject>& Object : State->Scenery )
	{
		const CTransformComponent* Transform = Object->GetComponent<CTransformComponent>();
		const FMeshRenderer* Mesh = Object->GetData<FMeshRenderer>();
		if ( Mesh != nullptr && Transform != nullptr )
		{
			Mesh->Record( CommandList, Transform->GetWorldTransform() );
		}
	}
	for ( const TSharedPtr<CWorldSampleActor>& Actor : GetScene()->FindObjects<CWorldSampleActor>() )
	{
		Actor->Record3D( CommandList );
	}
}

void CWorldSampleView::Draw( FDrawContext& CommandList )
{
	const FWorldEnvironment& Environment = State->Environment; // 編集画面と同じ設定を使う。
	const FWorldEnvironment Post = State->PostProcess.Resolve( Environment, State->Camera.Position ); // 主人公を追うカメラが入った領域を使う。
	const bool bOffscreen = ( Post.bOverrideBloom || NWorld::HasPostProcess( Post ) ) && State->SceneTarget.IsValid() && ( Post.bOverrideBloom ? CommandList.PushTargetWithBloom( State->SceneTarget, Post.Bloom ) : CommandList.PushTarget( State->SceneTarget ) ); // 後処理を行えるときだけ絵を分ける。
	if ( bOffscreen )
	{
		CommandList.Clear( SkyBottom );
		CommandList.ClearDepth();
	}
	if ( Environment.bEnabled )
	{
		NWorld::DrawSky( CommandList, Environment, FWorldSampleState::ScreenWidth, FWorldSampleState::ScreenHeight, State->Camera.GetForward().y, State->Camera.FovY );
		CommandList.Depth( FDepthState() );
	}
	else
	{
		// 環境設定のない従来のワールドでは空の配色と帯の分割数を維持する。
		const int32 Bands = 8; // 従来の空の分割数。
		for ( int32 Band = 0; Band < Bands; ++Band )
		{
			const float32 T = static_cast<float32>( Band ) / static_cast<float32>( Bands - 1 ); // 上端を 0、下端を 1 とした高さ。
			const FColor32 Color( static_cast<uint8>( NMath::Lerp( static_cast<float32>( SkyTop.r ), static_cast<float32>( SkyBottom.r ), T ) ), static_cast<uint8>( NMath::Lerp( static_cast<float32>( SkyTop.g ), static_cast<float32>( SkyBottom.g ), T ) ), static_cast<uint8>( NMath::Lerp( static_cast<float32>( SkyTop.b ), static_cast<float32>( SkyBottom.b ), T ) ) );
			CommandList.Box( 0, FWorldSampleState::ScreenHeight * Band / Bands, FWorldSampleState::ScreenWidth, FWorldSampleState::ScreenHeight * ( Band + 1 ) / Bands, Color );
		}
	}

	// ① 光を受けるもの: メッシュの置き物と、コードのアクター
	{
		FCameraScope Scope( CommandList, State->Camera );
		if ( Scope.IsPushed() )
		{
			CommandList.DefaultLight( false );
			if ( Environment.bEnabled )
			{
				FLightScope Sun( CommandList, NWorld::MakeSunLight( Environment ) ); // 太陽の直射光。
				FLightScope Sky( CommandList, NWorld::MakeSkyLight( Environment ) ); // 日陰の明るさを補う光。
				RecordLitObjects( CommandList );
			}
			else
			{
				FLightScope Sun( CommandList, FLight::MakeDirectionalLux( FVector3( -0.45f, -0.8f, 0.4f ), 123500.0f, FColor( 1.0f, 0.96f, 0.88f ) ) );
				FSoftLightingScope Soft( CommandList );
				RecordLitObjects( CommandList );
			}
		}
	}
	// ② 粒子のエフェクト: 自分で光るので、ライトを切って、深度は見るが書かずに描く
	{
		FCameraScope Scope( CommandList, State->Camera );
		if ( Scope.IsPushed() )
		{
			FDepthState DepthState;
			DepthState.bTestDepth = true;
			DepthState.bWriteDepth = false;
			CommandList.Depth( DepthState );
			CommandList.WorldMatrix( FMatrix4x4::Identity );
			CommandList.Blend( EDrawBlend::Opaque );
			CommandList.Tint( FColor32( 255, 255, 255 ) );
			CommandList.UseLighting( false );
			for ( const TSharedPtr<CGameObject>& Object : State->Scenery )
			{
				const FEffectPlayer* Effect = Object->GetData<FEffectPlayer>();
				if ( Effect != nullptr && Effect->Playback.IsValid() )
				{
					Effect->Playback->Record( CommandList );
				}
			}
			CommandList.UseLighting( true );
		}
	}

	// 操作表示は別のオブジェクトで重ねる。後処理が使えなければ元の絵を渡す。
	if ( bOffscreen )
	{
		CommandList.PopTarget();
		FDepthState NoDepth; // 画面全体への合成を奥行きに左右させない。
		NoDepth.bTestDepth = false;
		NoDepth.bWriteDepth = false;
		CommandList.Depth( NoDepth );
		CommandList.Blend( EDrawBlend::Opaque );
		CommandList.Tint( FColor32::White );
		if ( !NWorld::DrawWorldPostProcess( CommandList, Post, State->SceneTarget, State->PostMaterial, FWorldSampleState::ScreenWidth, FWorldSampleState::ScreenHeight ) )
		{
			CommandList.Image( 0.0f, 0.0f, State->SceneTarget );
		}
	}
}
