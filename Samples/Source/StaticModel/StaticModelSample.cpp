// SPDX-License-Identifier: MIT
#include "StaticModelSample.h"

#include "Library/Core/Log/Log.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/GameInstance/GameInstance.h"
#include "Library/Framework/Render/Extensions/RenderPassSubsystem.h"
#include "Library/Framework/Render/Graph/RenderGraphBuilder.h"
#include "Library/Framework/Render/Draw/ImmediateDraw.h"
#include "Library/Framework/Render/LightCulling/TileLightGrid.h"
#include "Library/Platform/System/CommandLine.h"
#include "Source/Catalog/SampleCatalog.h"
#include "Source/StaticModel/StaticModelGallery.h"

namespace
{
	// ゲーム側は読み込み・描画・見た目の共通窓口だけを使う。
	const TSampleRegistrar<CStaticModelSample> Registrar( FSampleInfo { "StaticModel", "StaticModel: shared geometry", "Load an OBJ, create two instances and change opacity independently. On DX12, --model-scene-path=forward|forward+|deferred|deferred+ compares one game object and one ECS model under the same lights. Add --model-scene-transparency=layers to view overlapping translucent models, cutout for a masked grate, or mixed-glass for transparent materials interleaved across models. Use --model-scene-surface=lit, metal, masked, unlit or fade to compare a model material slot. Add --model-scene-refraction=front to include a Substrate glass surface. --model-scene-timings displays lights and GPU time per pass. --model-scene-lights=24 or 25 compares the cluster limit with fixed point lights.", 17 } );
}

void CStaticModelSample::OnEnter()
{
	PathError.Reset();
	TOptional<FString> Request; // 未指定なら従来の見本を開く。
	bool bShowTimings = false; // 指定時だけビューの GPU 計測と表示を有効にする。
	TOptional<FString> RequestedLights; // 明示した灯数で同じ位置に光を置き、一覧の上限を比較する。
	TOptional<FString> Transparency; // 指定された場合は不透明な板にガラスを重ねる。
	TOptional<FString> ForwardMaterial; // 同じビューへ追加する不透明な特殊材質の位置。
	TOptional<FString> GraphMode; // 標準パスのまま、追加、置換を比較する。
	TOptional<FString> Surface; // 固定モデルの一部に割り当てる標準材質。
	TOptional<FString> Refraction; // モデルに重ねる Substrate ガラスの位置。
	for ( const FString& Argument : NCommandLine::Split( NCommandLine::Get() ) )
	{
		if ( Argument == "--model-scene-timings" )
		{
			if ( bShowTimings )
			{
				PathError = "Specify --model-scene-timings only once.";
				break;
			}
			bShowTimings = true;
			continue;
		}
		if ( Argument.StartsWith( "--model-scene-timings=" ) )
		{
			PathError = "--model-scene-timings takes no value.";
			break;
		}
		// 値なしと重複は明示指定の誤りとして画面に出す。
		const auto ReadOption = [&]( const FString& Name, TOptional<FString>& Value )
		{
			const FString Prefix = Name + "="; // 値に先行する区切りを含む名前。
			if ( Argument != Name && !Argument.StartsWith( Prefix ) )
			{
				return;
			}
			if ( Value.IsSet() )
			{
				PathError = FString::Printf( "Specify %s only once.", *Name );
				return;
			}
			Value = Argument.Mid( Prefix.Len() );
		};
		ReadOption( "--model-scene-path", Request );
		ReadOption( "--model-scene-transparency", Transparency );
		ReadOption( "--model-scene-lights", RequestedLights );
		ReadOption( "--model-scene-forward-material", ForwardMaterial );
		ReadOption( "--model-scene-refraction", Refraction );
		ReadOption( "--model-scene-surface", Surface );
		ReadOption( "--model-scene-graph", GraphMode );
		if ( !PathError.IsEmpty() )
		{
			break;
		}
	}
	if ( PathError.IsEmpty() && !Request.IsSet() )
	{
		const CGameInstance* Game = GetGameInstance(); // 他の対応ビューと共通の起動設定。
		const TOptional<ESceneRenderPath> Path = Game ? Game->GetSceneRenderPath() : TOptional<ESceneRenderPath>(); // 見本独自の指定が空のときに継承する。
		if ( Path.IsSet() )
		{
			Request = FString( NSceneRenderPath::GetName( Path.GetValue() ) );
		}
	}
	if ( PathError.IsEmpty() && bShowTimings && !Request.IsSet() )
	{
		PathError = "--model-scene-timings needs --model-scene-path or --scene-render-path.";
	}
	if ( PathError.IsEmpty() && Transparency.IsSet() && ( !Request.IsSet() || Transparency.GetValue().IsEmpty() ) )
	{
		PathError = "--model-scene-transparency needs a layout and a scene render path.";
	}
	TOptional<int32> LightCount; // 指定がなければ元の二灯を使う。
	if ( PathError.IsEmpty() && RequestedLights.IsSet() )
	{
		const TOptional<int64> Count = RequestedLights.GetValue().TryParseInt(); // int32 への変換前にビューの上限を確かめる。
		if ( !Request.IsSet() || !Count.IsSet() || Count.GetValue() < 0 || Count.GetValue() > CTileLightGrid::MaxLights )
		{
			PathError = FString::Printf( "--model-scene-lights needs a scene render path and a count from 0 to %d.", CTileLightGrid::MaxLights );
		}
		else
		{
			LightCount = static_cast<int32>( Count.GetValue() );
			// 奥の大きなガラス板の外周と、手前の小さな不透明板を別々に比較できる配置。
			if ( !Transparency.IsSet() )
			{
				Transparency = FString( "behind" );
			}
		}
	}
	if ( PathError.IsEmpty() && ForwardMaterial.IsSet() )
	{
		const FString& Position = ForwardMaterial.GetValue(); // 不透明板の手前か奥を選ぶ。
		if ( !Request.IsSet() || ( Position != "front" && Position != "behind" ) )
		{
			PathError = "--model-scene-forward-material needs a scene render path and front or behind.";
		}
		else if ( !Transparency.IsSet() )
		{
			Transparency = FString( "behind" );
		}
	}
	if ( PathError.IsEmpty() && GraphMode.IsSet() )
	{
		const FString& Mode = GraphMode.GetValue(); // 名前付きパスの操作を選ぶ。
		if ( !Request.IsSet() || ( Mode != "standard" && Mode != "depth" && Mode != "depth-direct" && Mode != "insert" && Mode != "temporary" && Mode != "replace" ) )
		{
			PathError = "--model-scene-graph needs a scene render path and standard, depth, depth-direct, insert, temporary or replace.";
		}
	}
	if ( PathError.IsEmpty() && Surface.IsSet() )
	{
		const FString& Kind = Surface.GetValue(); // 同じ面で材質と切り抜きの効果を比較する。
		if ( !Request.IsSet() || Refraction.IsSet() || ( Kind != "lit" && Kind != "metal" && Kind != "unlit" && Kind != "masked" && Kind != "fade" ) )
		{
			PathError = "--model-scene-surface needs a scene path, no refraction and lit, metal, unlit, masked or fade.";
		}
		else if ( !Transparency.IsSet() )
		{
			Transparency = FString( "refraction" );
		}
	}
	if ( PathError.IsEmpty() && Refraction.IsSet() )
	{
		const FString& Position = Refraction.GetValue(); // 板の前後関係と中性ガラスの対照を切り替える。
		if ( !Request.IsSet() || ( Position != "front" && Position != "middle" && Position != "behind" && Position != "neutral" && Position != "layers" && Position != "slot" && Position != "slot-base" && Position != "slot-zero" && Position != "slot-fade" ) )
		{
			PathError = "--model-scene-refraction needs a scene render path and front, middle, behind, neutral, layers, slot, slot-base, slot-zero or slot-fade.";
		}
		else if ( !Transparency.IsSet() )
		{
			Transparency = FString( "refraction" );
		}
	}
	if ( !Request.IsSet() )
	{
		if ( PathError.IsEmpty() )
		{
			SpawnObject<CStaticModelGallery>();
		}
		else
		{
			LOG( LogTemp, Error, "StaticModel: %s", *PathError );
		}
		return;
	}
	ESceneRenderPath Path {}; // 有効な名前を確認してから描画へ渡す。
	if ( PathError.IsEmpty() && NSceneRenderPath::TryParse( Request.GetValue(), Path ) )
	{
		if ( !ModelView.Open( *this, Path, Transparency.IsSet() ? Transparency.GetValue() : FString(), LightCount, bShowTimings, ForwardMaterial.Get( FString() ), Refraction.Get( FString() ), Surface.Get( FString() ), GraphMode.Get( FString() ), PathError ) )
		{
			LOG( LogTemp, Error, "StaticModel: model scene path '%s' failed: %s", NSceneRenderPath::GetName( Path ), *PathError );
		}
		else if ( GraphMode.IsSet() && GraphMode.GetValue() == "replace" )
		{
			// 半透明の登録直後にこのシーンの標準パスだけを空にする。他のビューや UI には影響しない。
			if ( auto* Passes = GetAppSubsystem<CRenderPassSubsystem>() )
			{
				TranslucencyHandle = Passes->GetTranslucencyDelegate().Add( [this]( CRenderGraphBuilder& Graph, const FSceneRenderInputs& Inputs )
				{
					if ( Inputs.Scene != this || !Inputs.Color.IsValid() )
					{
						return true;
					}
					return Graph.ReplaceDrawPass( "Model.Translucency", []( FDrawContext& ) { return true; } );
				} );
			}
			if ( !TranslucencyHandle )
			{
				PathError = "Could not register the scene translucency override.";
				LOG( LogTemp, Error, "StaticModel: %s", *PathError );
			}
		}
		return;
	}
	if ( PathError.IsEmpty() )
	{
		PathError = FString::Printf( "Unknown model scene path '%s'. Use --model-scene-path=forward, forward+, deferred or deferred+.", *Request.GetValue() );
	}
	LOG( LogTemp, Error, "StaticModel: %s", *PathError );
}

void CStaticModelSample::OnExit()
{
	if ( TranslucencyHandle )
	{
		if ( auto* Passes = GetAppSubsystem<CRenderPassSubsystem>() )
		{
			Passes->GetTranslucencyDelegate().Remove( TranslucencyHandle );
		}
		TranslucencyHandle = 0;
	}
}

void CStaticModelSample::OnSampleDraw( FImmediateDraw& Screen )
{
	const FString& Error = PathError.IsEmpty() ? ModelView.GetDrawError() : PathError; // 通常描画へ戻った場合も理由を表示する。
	if ( !Error.IsEmpty() )
	{
		Screen.Text( 16, 64, *Error, FColor32::White );
		return;
	}
	if ( !ModelView.GetTimingText().IsEmpty() )
	{
		Screen.Text( 16, 64, *ModelView.GetTimingText(), FColor32::White );
	}
	if ( ModelView.HasForwardMaterial() )
	{
		Screen.Text( 16, 108, "Forward opaque pass: Substrate / RustedMetal", FColor32::White );
	}
	if ( !ModelView.GetLightListText().IsEmpty() )
	{
		Screen.Text( 16, ModelView.GetTimingText().IsEmpty() ? 64 : 86, *ModelView.GetLightListText(), FColor32::White );
	}
}
