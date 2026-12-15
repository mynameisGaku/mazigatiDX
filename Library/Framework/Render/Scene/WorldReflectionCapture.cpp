// SPDX-License-Identifier: MIT
#include "WorldReflectionCapture.h"

#include "Library/Core/Interfaces/Render/IRenderTextureResources.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Gpu/Shader.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Draw/DrawContext.h"
#include "Library/Framework/Render/Draw/DrawScopes.h"
#include "MazigatiEngineShaderSources.generated.h"

namespace
{
	constexpr int32 FaceSize = 128; // 一面の幅と高さ。
	constexpr int32 Columns = 3; // 横に並べる面の数。
	constexpr int32 Rows = 2; // 縦に並べる面の数。

	// 反射を読むシェーダーと同じ順序で、隣の面と端の方向が重なる画角にする。
	FCamera MakeFaceCamera( const FVector3& Origin, float32 FarPlane, int32 Index )
	{
		static const FVector3 Directions[] = { FVector3::Right, -FVector3::Right, FVector3::Up, -FVector3::Up, FVector3::Forward, -FVector3::Forward }; // +X、-X、+Y、-Y、+Z、-Z。
		FCamera Camera = FCamera::MakePerspective( Origin, Origin + Directions[Index], NMath::PI * 0.5f ); // 正方形の投影面に水平・垂直とも九十度を収める。
		Camera.Up = Index == 2 ? -FVector3::Forward : Index == 3 ? FVector3::Forward : FVector3::Up;
		Camera.Near = NMath::Min( 0.01f, FarPlane * 0.01f );
		Camera.Far = FarPlane;
		return Camera;
	}
}

bool CWorldReflectionCapture::Prepare( CAssetSubsystem& Assets, const CRenderTarget& View )
{
	if ( Face && Atlas && CopyPixel )
	{
		return true;
	}
	auto* Resources = GetAppSubsystem<IRenderTextureResources>(); // 実行中の描画先で使える色形式を調べる。
	FRenderTargetCapabilities Caps; // 標準表示では撮影した色を線形に戻す。
	if ( !Resources || !Resources->GetRenderTargetCapabilities( Caps ) || !Caps.bRGBA8RenderTarget || !Caps.bRGBA16FRenderTarget )
	{
		return false;
	}
	if ( !CopyPixel )
	{
		CopyPixel = CShader::Compile( EShaderStage::Pixel, NEngineShaderSources::Material_WorldReflectionCapture, Caps.bSceneLinear3D ? "CopyFaceSRGB" : "CopyFace" );
		if ( !CopyPixel )
		{
			return false;
		}
	}
	const FString Name = View.GetPath() + ".WorldReflection"; // ゲーム画面と編集画面の反射像を分ける。
	FRenderTargetDesc Desc; // 撮影は通常のワールドと同じ色形式で行い、深度は面ごとに消去する。
	Desc.Width = FaceSize;
	Desc.Height = FaceSize;
	Desc.bDepth = true;
	Desc.Format = ERenderTargetFormat::Color8;
	Face = Assets.CreateRenderTarget( Name + ".Face", Desc );
	Desc.Width = FaceSize * Columns;
	Desc.Height = FaceSize * Rows;
	Desc.bDepth = false;
	Desc.bAlpha = true;
	Desc.Format = ERenderTargetFormat::Float16;
	Atlas = Assets.CreateRenderTarget( Name + ".Atlas", Desc );
	return Face && Atlas;
}

TSharedPtr<CRenderTarget> CWorldReflectionCapture::Record( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FVector3& Origin, float32 FarPlane, const TCallable<bool( const FCamera&, int32 )>& DrawScene )
{
	if ( !IsInGameThread() || !DrawScene || !NMath::IsFinite( FarPlane ) || FarPlane <= 0.0f || !Prepare( Assets, View ) || &View == Face.Get() || &View == Atlas.Get() )
	{
		return nullptr;
	}
	const FBlendState PreviousBlend = Draw.GetBlendState(); // 撮影は不透明面の終了後、次の材質を開始する前に行う。
	const EDrawCulling PreviousCulling = Draw.GetCulling(); // 画面への転送時だけ表裏の判定を外す。
	// 一面でも欠けたら、完成済みの画像の一部だけを書き換えないようにする。
	const auto RecordFaces = [&]()
	{
		for ( int32 Index = 0; Index < Columns * Rows; ++Index )
		{
			const FCamera Camera = MakeFaceCamera( Origin, FarPlane, Index ); // 同じ時点・同じ原点で方向だけを替える。
			if ( !Camera.IsValid() || !Draw.PushTarget( Face ) )
			{
				return false;
			}
			Draw.Clear( FColor32::Black );
			Draw.ClearDepth();
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Disabled() );
			Draw.Culling( PreviousCulling );
			bool bDrawn = false; // 撮影失敗時も描画先と変換を元に戻す。
			{
				FWorldMatrixScope Transform( Draw, FMatrix4x4::Identity ); // 撮影した最後の物体の変換を外へ残さない。
				Draw.WorldMatrix( FMatrix4x4::Identity );
				bDrawn = DrawScene( Camera, FaceSize );
			}
			Draw.PopTarget();
			if ( !bDrawn || !Draw.PushTarget( Atlas ) )
			{
				return false;
			}
			Draw.Blend( EDrawBlend::Opaque );
			Draw.Depth( FDepthState::Disabled() );
			Draw.Culling( EDrawCulling::None );
			const float32 X = static_cast<float32>( Index % Columns * FaceSize ); // 転送先の左端。
			const float32 Y = static_cast<float32>( Index / Columns * FaceSize ); // 転送先の上端。
			const bool bCopied = Draw.ShaderTexture( 0, Face ) && Draw.UsePixelShader( CopyPixel ) && Draw.ShaderRect( X, Y, FaceSize, FaceSize ); // 一面を写してから撮影領域を再利用する。
			Draw.StopUsingShaderTexture( 0 );
			Draw.StopUsingPixelShader();
			Draw.PopTarget();
			if ( !bCopied )
			{
				return false;
			}
		}
		return true;
	};
	if ( !Draw.TryRecord( RecordFaces ) )
	{
		return nullptr;
	}
	Draw.Culling( PreviousCulling );
	Draw.SetBlendState( PreviousBlend );
	Draw.Depth( FDepthState::Normal() );
	return Atlas;
}
