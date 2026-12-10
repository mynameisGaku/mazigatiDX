// SPDX-License-Identifier: MIT
#include "StaticModelSceneView.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/Core/Interfaces/Render/IStaticModelSource.h"
#include "Library/Core/Interfaces/Render/ITextureDrawSource.h"
#include "Library/Core/Log/Log.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Model/Model.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "Library/Framework/Scene/Scene.h"

namespace
{
	// 左の模型。シーンの通常のゲームオブジェクト描画から一個体を記録する。
	class CStaticModelSceneObject final : public CGameObject
	{
	public:
		// シーンが所有するビューを参照し、モデルの個体を生存させる。
		CStaticModelSceneObject( const CStaticModelSceneView& InView, const TSharedPtr<CModelInstance>& InModel ) : View( InView ), Model( InModel ) {}
		// 現在のワールド変換で模型を描く。
		void Draw( FDrawContext& Output ) override
		{
			if ( const auto* Transform = GetComponent<CTransformComponent>() )
			{
				View.RecordModel( Output, Model->GetHandle(), Transform->GetWorldTransform().ToMatrix() );
			}
		}

	private:
		const CStaticModelSceneView& View; // 所属するシーンのカメラと照明。
		TSharedPtr<CModelInstance> Model; // このオブジェクトが描く模型。
	};

	// 右の模型。並列の描画システムが、エンティティのワールド変換と一緒に読む。
	struct FStaticModelPlacement
	{
		TSharedPtr<CModelInstance> Model; // 元形状を左の模型と共有する別の個体。
	};
}

bool CStaticModelSceneView::Open( CScene& GameScene, ESceneRenderPath InPath, FString& OutError )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // 元モデルを読み込む窓口。
	const TSharedPtr<CModel> Source = Assets ? Assets->LoadModel( "StaticModel/Pyramid.obj" ) : nullptr; // 左右で共有する元形状。
	const TSharedPtr<CModelInstance> Left = Source ? Source->CreateInstance() : nullptr; // 通常オブジェクト側の個体。
	const TSharedPtr<CModelInstance> Right = Source ? Source->CreateInstance() : nullptr; // ECS 側の個体。
	if ( !Left || !Right )
	{
		OutError = "Could not create two model instances from StaticModel/Pyramid.obj.";
		return false;
	}
	Path = InPath;
	Camera = FCamera::MakePerspective( FVector3( 1.0f, 3.0f, -7.0f ), FVector3( 0.0f, 0.9f, 0.0f ) );
	Camera.Near = 0.1f;
	Camera.Far = 30.0f;
	Warm = FLight::MakePoint( FVector3( -1.8f, 2.4f, -2.0f ), 4.2f, FColor( 2.5f, 0.58f, 0.12f ) );
	Warm.QuadraticAttenuation = 0.20f;
	const FVector3 SpotPosition( 1.5f, 2.5f, -2.5f ); // 模型とカメラの間に置く。
	const FVector3 SpotTarget( 1.5f, 0.9f, 0.0f ); // 青い斜面の中心を狙う。
	Cool = FLight::MakeSpot( SpotPosition, SpotTarget - SpotPosition, 1.6f, 1.05f, 5.5f, FColor( 0.12f, 0.65f, 2.5f ) );
	Cool.QuadraticAttenuation = 0.18f;

	const FTransform LeftPose( FVector3( -1.5f, 0.0f, 0.0f ), FQuaternion::FromAxisAngle( FVector3::Up, 1.95f ) ); // 金色の面をカメラへ向ける。
	GameScene.SpawnObject<CStaticModelSceneObject>( *this, Left )->AddComponent<CTransformComponent>()->SetLocalTransform( LeftPose );
	const FTransform RightPose( FVector3( 1.5f, 0.0f, 0.0f ), FQuaternion::FromAxisAngle( FVector3::Up, -0.79f ) ); // 青い面をカメラへ向ける。
	GameScene.SpawnEntityTransform( RightPose, FStaticModelPlacement { Right } );
	GameScene.AddDrawSystem( "StaticModel.Draw", [this]( FDrawContext& Draw, const FTransformView& Transform, const FStaticModelPlacement& Placement )
	{
		RecordModel( Draw, Placement.Model->GetHandle(), Transform.GetWorldMatrix() );
	} );
	GameScene.SetObjectDrawPass( [this]( TArrayView<const FDrawSpan> Spans, FDrawContext& Output )
	{
		FString Reason; // 今のフレームで通常の描画へ戻る理由。
		if ( !RecordView( Spans, Output, Reason ) )
		{
			if ( Reason != DrawError ) { LOG( LogTemp, Error, "StaticModel: model scene path '%s' failed: %s", NSceneRenderPath::GetName( Path ), *Reason ); }
			DrawError = MoveTemp( Reason );
			bReportedReady = false;
			return false;
		}
		if ( !bReportedReady )
		{
			LOG( LogTemp, Log, "StaticModel: prepared model scene path '%s' with %d placements from %d object/system spans and 2 local lights", NSceneRenderPath::GetName( Path ), Commands.GetNumModels(), Spans.Num() );
			bReportedReady = true;
		}
		DrawError.Reset();
		return true;
	} );
	OutError.Reset();
	return true;
}

void CStaticModelSceneView::RecordModel( FDrawContext& Draw, int32 Handle, const FMatrix4x4& World ) const
{
	// オブジェクトだけを撮影する場合も、ほかのオブジェクトのカメラや照明には依存しない。
	const FCameraScope CameraScope( Draw, Camera );
	Draw.DefaultLight( false );
	Draw.AmbientLight( FColor( 0.12f, 0.12f, 0.12f ) );
	const FLightScope WarmScope( Draw, Warm );
	const FLightScope CoolScope( Draw, Cool );
	Draw.Model( Handle, World );
}

bool CStaticModelSceneView::RecordView( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FString& OutError )
{
	const IPlatform* Platform = GetAppSubsystem<IPlatform>(); // 現在の画面サイズ。
	IStaticModelSource* Models = GetAppSubsystem<IStaticModelSource>(); // 描画命令のモデル番号を解決する窓口。
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // サイズ変更時に新しい描画先を用意する窓口。
	if ( !Platform || !Models || !Assets )
	{
		OutError = "The backend must provide model geometry, asset loading and a drawable window.";
		return false;
	}
	const FCameraViewport Viewport { Platform->GetScreenWidth(), Platform->GetScreenHeight() }; // 撮影による描き直しにはこの画面用のビューを使わない。
	const auto& Color = Renderer.GetColor(); // 初回または寸法が変わった時だけ描画先を作る。
	if ( !Color || Color->GetDesc().Width != Viewport.Width || Color->GetDesc().Height != Viewport.Height )
	{
		const FString ViewName = FString::Printf( "StaticModel.Scene.%p.%dx%d", static_cast<void*>( this ), Viewport.Width, Viewport.Height ); // 同じ見本を二つ開いた場合やサイズ変更時に描画先の名前が重ならないようにする。
		if ( !Renderer.Initialize( *Assets, ViewName, Path, Viewport, &OutError ) ) { return false; }
	}
	// 通常経路用のカメラと光は各範囲に記録済みなので、ビューに追加する状態は空。
	if ( !Commands.CaptureSpans( Spans, FDrawSpan{}, Camera, Viewport, *Models, GetAppSubsystem<ITextureDrawSource>(), &OutError ) ) { return false; }
	if ( !Renderer.Record( Output, Commands, FColor32( 22, 27, 37 ), &OutError ) ) { return false; }
	Output.Image( 0.0f, 0.0f, Renderer.GetColor() );
	return true;
}
