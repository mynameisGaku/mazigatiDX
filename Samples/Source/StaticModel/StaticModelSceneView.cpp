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

void CStaticModelSceneView::OnSpawn()
{
	if ( !PrepareScene() )
	{
		LOG( LogTemp, Error, "StaticModel: model scene path '%s' failed: %s", NSceneRenderPath::GetName( Path ), *Error );
	}
	else
	{
		LOG( LogTemp, Log, "StaticModel: prepared model scene path '%s' with 2 placements and 2 local lights", NSceneRenderPath::GetName( Path ) );
	}
}

bool CStaticModelSceneView::PrepareScene()
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>(); // モデルと描画先を作る窓口。
	IStaticModelSource* Models = GetAppSubsystem<IStaticModelSource>(); // モデル番号から固定した形状を取得する窓口。
	const IPlatform* Platform = GetAppSubsystem<IPlatform>(); // 現在の画面の描画幅と高さ。
	if ( !Assets || !Models || !Platform )
	{
		Error = "The backend must provide model geometry, asset loading and a drawable window.";
		return false;
	}
	const FCameraViewport Viewport { Platform->GetScreenWidth(), Platform->GetScreenHeight() }; // 描画先とライトの区画を同じ大きさにする。
	if ( !Renderer.Initialize( *Assets, "StaticModel.Scene", Path, Viewport, &Error ) )
	{
		return false;
	}

	const TSharedPtr<CModel> Source = Assets->LoadModel( "StaticModel/Pyramid.obj" ); // 他の比較にも使う金色と青色の模型。
	const TSharedPtr<CModelInstance> Model = Source ? Source->CreateInstance() : nullptr; // 同じ形状を左右に配置する。
	if ( !Model )
	{
		Error = "Could not create a model instance from StaticModel/Pyramid.obj.";
		return false;
	}
	FDrawBuffer Input; // 捕捉が終わるまで通常のゲーム命令を保持する。
	FDrawContext Draw( Input ); // 描画方式にかかわらず同じ命令を記録する。
	Draw.DefaultLight( false );
	Draw.AmbientLight( FColor( 0.12f, 0.12f, 0.12f ) );
	FLight Warm = FLight::MakePoint( FVector3( -1.8f, 2.4f, -2.0f ), 4.2f, FColor( 2.5f, 0.58f, 0.12f ) ); // 左の金色の斜面を手前から照らす。
	Warm.QuadraticAttenuation = 0.20f; // 半径内では距離2で約56%の明るさを残す。
	const FVector3 SpotPosition( 1.5f, 2.5f, -2.5f ); // 右の模型とカメラの間に置く。
	const FVector3 SpotTarget( 1.5f, 0.9f, 0.0f ); // 右の斜面が内側の明るい円錐に収まる狙い点。
	FLight Cool = FLight::MakeSpot( SpotPosition, SpotTarget - SpotPosition, 1.6f, 1.05f, 5.5f, FColor( 0.12f, 0.65f, 2.5f ) ); // 青い斜面の正面から照らす。
	Cool.QuadraticAttenuation = 0.18f; // 距離3でも中心の光量の約38%を保つ。
	if ( !Draw.PushLight( Warm ) || !Draw.PushLight( Cool ) )
	{
		Error = "Could not record the model scene lights.";
		return false;
	}
	Draw.Model( Model->GetHandle(), FMatrix4x4::RotateY( 1.95f ) * FMatrix4x4::Translate( FVector3( -1.5f, 0.0f, 0.0f ) ) );
	Draw.Model( Model->GetHandle(), FMatrix4x4::RotateY( -0.79f ) * FMatrix4x4::Translate( FVector3( 1.5f, 0.0f, 0.0f ) ) );
	Draw.PopLight();
	Draw.PopLight();
	FCamera Camera = FCamera::MakePerspective( FVector3( 1.0f, 3.0f, -7.0f ), FVector3( 0.0f, 0.9f, 0.0f ) ); // 左右の模型と接地位置を見渡す。
	Camera.Near = 0.1f;
	Camera.Far = 30.0f;
	return Scene.Capture( Draw.GetCommands(), Camera, Viewport, *Models, GetAppSubsystem<ITextureDrawSource>(), &Error );
}

void CStaticModelSceneView::Draw( FDrawContext& CommandList )
{
	if ( Error.IsEmpty() && !Renderer.Record( CommandList, Scene, FColor32( 22, 27, 37 ), &Error ) )
	{
		LOG( LogTemp, Error, "StaticModel: model scene path '%s' failed: %s", NSceneRenderPath::GetName( Path ), *Error );
	}
	if ( !Error.IsEmpty() )
	{
		CommandList.Text( 16, 64, *Error, FColor32::White );
		return;
	}
	CommandList.Image( 0.0f, 0.0f, Renderer.GetColor() );
}
