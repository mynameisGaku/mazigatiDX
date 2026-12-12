// SPDX-License-Identifier: MIT
#include "ModelSceneRenderPasses.h"
#include "ModelScenePassSubsystem.h"

#include "Library/Framework/Render/Deferred/GBuffer.h"

#include "Library/Framework/Render/Scene/SceneRenderer.h"
#include "Library/Framework/Render/Scene/SceneRenderPasses.h"
#include "Library/Framework/Render/Scene/SceneViewContext.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneCommands.h"

namespace
{
	// モデル固有の画像と描画命令を各段階へ提供する。描画順は CSceneRenderer が決める。
	class CModelViewPasses final : public ISceneRenderPasses
	{
	public:
		// 登録中だけ有効な画像と、呼び出し元の記録処理を借りる。
		CModelViewPasses( FSceneViewContext* InView, const FModelSceneGraphInputs& InImages, FModelSceneRenderPasses& InPasses, CModelScenePassSubsystem* InExtensions, FString* InMessage )
			: View( InView ), Images( InImages ), Passes( InPasses ), Extensions( InExtensions ), OutMessage( InMessage ), bPrepass( !!InPasses.DepthPrepass )
		{
		}

		// 画像を取り込み、光と区画ごとの一覧を準備する。
		bool PrepareView( CRenderGraphBuilder& Graph ) override
		{
			if ( View )
			{
				View->Inputs.Camera = Images.Scene ? &Images.Scene->GetCamera() : nullptr;
				View->Inputs.Color = Images.Color;
				View->Inputs.DepthOwner = Images.DepthOwner;
				View->Inputs.GBuffer = Images.GBuffer;
				View->Inputs.LightList = Images.LightList;
				View->Inputs.OpaqueDepth = Images.OpaqueDepth;
			}
			if ( !Graph.ImportImage( Images.Color, false ) )
			{
				return Fail( "SceneColor" );
			}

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
			return true;
		}

		// 面情報を登録し、必要なビューだけ深度を先に描く。
		bool RenderDepthPrepass( CRenderGraphBuilder& Graph ) override
		{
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
			return true;
		}

		// Deferred では面情報を書き、Forward では照明を含めて不透明面を描く。
		bool RenderBasePass( CRenderGraphBuilder& Graph ) override
		{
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
			else if ( !AddOpaque( Graph ) )
			{
				return false;
			}
			return true;
		}

		// Deferred 照明を適用し、特殊材質を同じ深度に重ねる。
		bool RenderLighting( CRenderGraphBuilder& Graph ) override
		{
			if ( Images.GBuffer && !AddOpaque( Graph ) )
			{
				return false;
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
			return true;
		}

		// 必要な場合だけ屈折用の深度を画像にする。
		bool PrepareTranslucency( CRenderGraphBuilder& Graph ) override
		{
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
			return true;
		}

		// 共有する色と深度に半透明を合成する。
		bool RenderTranslucency( CRenderGraphBuilder& Graph ) override
		{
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
			return true;
		}

		// 画面合成の前後で既存のビュー拡張を呼ぶ。
		bool RenderFinish( CRenderGraphBuilder& Graph ) override
		{
			if ( Extensions && !Extensions->GetPreCompositeDelegate().Broadcast( Graph, Images ) )
			{
				return Fail( "PreComposite" );
			}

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

	private:
		// 方式に合わせて不透明描画または照明計算の入力を宣言する。
		bool AddOpaque( CRenderGraphBuilder& Graph )
		{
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
			return true;
		}

		// 既存のビュー登録に失敗した位置を呼び出し元に伝える。
		bool Fail( const char* Stage ) const
		{
			if ( OutMessage )
			{
				*OutMessage = FString::Printf( "Could not build model render pass at %s.", Stage );
			}
			return false;
		}

		FSceneViewContext* View; // 主ビューのときだけ画像とカメラを渡す。
		const FModelSceneGraphInputs& Images; // 方式ごとの入出力画像。
		FModelSceneRenderPasses& Passes; // 記録する命令をグラフへ移す。
		CModelScenePassSubsystem* Extensions; // ビュー固有の既存の拡張。
		FString* OutMessage; // 最初に失敗した操作の詳細。
		const bool bPrepass; // コールバックを移した後も深度の初期化状態を保持する。
		FRenderGraphDrawPassDesc Geometry; // 深度と照明で共有する面情報の宣言。
	};
}

bool BuildModelSceneRenderGraph( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images, FModelSceneRenderPasses& Passes, CModelScenePassSubsystem* Extensions, FString* OutMessage, FSceneViewContext* View )
{
	CModelViewPasses Standard( View, Images, Passes, Extensions, OutMessage ); // グラフへの登録中だけ生存する。
	return CSceneRenderer::BuildView( Standard, Graph, View, OutMessage );
}
