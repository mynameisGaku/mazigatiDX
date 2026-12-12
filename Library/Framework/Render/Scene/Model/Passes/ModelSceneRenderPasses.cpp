// SPDX-License-Identifier: MIT
#include "ModelSceneRenderPasses.h"
#include "ModelScenePassSubsystem.h"

#include "Library/Framework/Render/Deferred/GBuffer.h"

// この関数の上から下が、モデルビューの描画順。各 Broadcast から Graph.AddPass で直後に追加できる。
bool BuildModelSceneRenderGraph( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images, FModelSceneRenderPasses& Passes, CModelScenePassSubsystem* Extensions, FString* OutMessage )
{
	const auto Fail = [&]( const char* Stage )
	{
		if ( OutMessage )
		{
			*OutMessage = FString::Printf( "Could not build model render pass at %s.", Stage );
		}
		return false;
	};

	if ( !Graph.ImportImage( Images.Color, false ) )
	{
		return Fail( "SceneColor" );
	}

	// 1. ライトと、必要な場合だけ区画ごとの一覧を用意する。
	FRenderGraphDrawPassDesc Lights; // 一覧を使わない場合は定数だけを設定する。
	Lights.Name = "Model.Lights";
	if ( Images.LightList.IsValid() )
	{
		if ( !Graph.ImportImage( Images.LightList, false ) )
		{
			return Fail( "LightList" );
		}
		Lights.Writes.Add( Images.LightList );
	}
	if ( !Graph.AddPass( Lights, MoveTemp( Passes.Lights ) ) )
	{
		return Fail( "Lights" );
	}
	if ( Extensions && !Extensions->GetPostLightsDelegate().Broadcast( Graph, Images ) )
	{
		return Fail( "PostLights" );
	}

	// 2. 深度先行描画。Deferred では G-buffer の一枚が深度を所有する。
	FRenderGraphDrawPassDesc Geometry; // 深度先行描画と不透明照明で同じ登録済み画像を使う。
	Geometry.Name = "Model.GBuffer";
	if ( Images.GBuffer )
	{
		for ( int32 Index = 0; Index < CGBuffer::NumTargets; ++Index )
		{
			const auto Target = Images.GBuffer->GetTarget( static_cast<EGBufferTarget>( Index ) )->GetImageHandle(); // 面情報の一枚。
			if ( !Graph.ImportImage( Target, false ) )
			{
				return Fail( "GBuffer target" );
			}
			if ( Passes.DepthPrepass && Target == Images.DepthOwner )
			{
				Geometry.Loads.Add( Target );
			}
			else
			{
				Geometry.Writes.Add( Target );
			}
		}
	}
	const bool bPrepass = !!Passes.DepthPrepass; // コールバックを移した後も初期化状態を参照する。
	if ( bPrepass )
	{
		FRenderGraphDrawPassDesc Depth; // 最初に深度を確定する。
		Depth.Name = "Model.DepthPrepass";
		Depth.Writes.Add( Images.DepthOwner );
		if ( !Graph.AddPass( Depth, MoveTemp( Passes.DepthPrepass ) ) )
		{
			return Fail( "DepthPrepass" );
		}
		if ( Extensions && !Extensions->GetPostDepthPrepassDelegate().Broadcast( Graph, Images ) )
		{
			return Fail( "PostDepthPrepass" );
		}
	}

	// 3. Deferred 系で面情報を描く。照明を適用する前に画面空間の効果を挟める。
	if ( Images.GBuffer )
	{
		if ( !Graph.AddPass( Geometry, MoveTemp( Passes.Geometry ) ) )
		{
			return Fail( "GBuffer" );
		}
		if ( Extensions && !Extensions->GetPostGBufferDelegate().Broadcast( Graph, Images ) )
		{
			return Fail( "PostGBuffer" );
		}
	}

	// 4. 通常の不透明照明と、共通の深度を使う特殊材質。
	FRenderGraphDrawPassDesc Opaque; // Forward はここで直接描く。Deferred は面情報を読む。
	Opaque.Name = "Model.Opaque";
	if ( bPrepass && !Images.GBuffer )
	{
		Opaque.Loads.Add( Images.Color );
	}
	else
	{
		Opaque.Writes.Add( Images.Color );
	}
	if ( Images.LightList.IsValid() )
	{
		Opaque.Reads.Add( Images.LightList );
	}
	for ( const auto Image : Geometry.Writes )
	{
		Opaque.Reads.Add( Image );
	}
	for ( const auto Image : Geometry.Loads )
	{
		Opaque.Reads.Add( Image );
	}
	if ( !Graph.AddPass( Opaque, MoveTemp( Passes.Opaque ) ) )
	{
		return Fail( "Opaque" );
	}

	FRenderGraphDrawPassDesc Special; // 通常の不透明面に追記する。
	Special.Name = "Model.SpecialOpaque";
	Special.Loads.Add( Images.Color );
	if ( Images.GBuffer )
	{
		Special.Loads.Add( Images.DepthOwner );
	}
	if ( !Graph.AddPass( Special, MoveTemp( Passes.SpecialOpaque ) ) )
	{
		return Fail( "SpecialOpaque" );
	}
	if ( Extensions && !Extensions->GetPostOpaqueRenderDelegate().Broadcast( Graph, Images ) )
	{
		return Fail( "PostOpaqueRender" );
	}

	// 5. 必要なら不透明面の深度を読み取り用に変換する。
	if ( Passes.OpaqueDepth )
	{
		FRenderGraphDrawPassDesc Depth; // 屈折などから読めるカメラ前方距離。
		Depth.Name = "Model.OpaqueDepth";
		Depth.Reads.Add( Images.DepthOwner );
		Depth.Writes.Add( Images.OpaqueDepth );
		if ( !Graph.ImportImage( Images.OpaqueDepth, false ) || !Graph.AddPass( Depth, MoveTemp( Passes.OpaqueDepth ) ) )
		{
			return Fail( "OpaqueDepth" );
		}
	}
	if ( Extensions && !Extensions->GetPreTranslucencyDelegate().Broadcast( Graph, Images ) )
	{
		return Fail( "PreTranslucency" );
	}

	// 6. 半透明を重ねる。合成前の色を使う効果はこの直後に追加する。
	FRenderGraphDrawPassDesc Translucency; // 不透明面の色と深度を保持する。
	Translucency.Name = "Model.Translucency";
	Translucency.Loads.Add( Images.Color );
	if ( Images.GBuffer )
	{
		Translucency.Reads.Add( Images.DepthOwner );
	}
	if ( Images.LightList.IsValid() )
	{
		Translucency.Reads.Add( Images.LightList );
	}
	if ( Images.OpaqueDepth.IsValid() )
	{
		Translucency.Reads.Add( Images.OpaqueDepth );
	}
	if ( !Graph.AddPass( Translucency, MoveTemp( Passes.Translucency ) ) )
	{
		return Fail( "Translucency" );
	}
	if ( Extensions && !Extensions->GetPreCompositeDelegate().Broadcast( Graph, Images ) )
	{
		return Fail( "PreComposite" );
	}

	// 7. 呼び出し元へ合成し、最後に表示を重ねる処理へ渡す。
	if ( Images.bCompositeToOutput )
	{
		FRenderGraphDrawPassDesc Output; // 元の描画先にビューの色を貼る。
		Output.Name = "Model.Composite";
		Output.Reads.Add( Images.Color );
		if ( !Graph.AddPass( Output, MoveTemp( Passes.Composite ) ) )
		{
			return Fail( "Composite" );
		}
	}
	if ( Extensions && !Extensions->GetPostViewDelegate().Broadcast( Graph, Images ) )
	{
		return Fail( "PostView" );
	}
	return true;
}
