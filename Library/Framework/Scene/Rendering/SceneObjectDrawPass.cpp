// SPDX-License-Identifier: MIT
#include "SceneObjectDrawPass.h"
#include "Library/Framework/Render/Scene/SceneRenderer.h"
#include "Library/Framework/Render/Scene/SceneViewContext.h"

namespace
{
	constexpr int32 MaxCollectedWords = 4 * 1024 * 1024; // 一つのビューで一時保持するワード数（16 MiB）。
	constexpr int32 MaxCollectedSpans = 65536; // 一つのビューで保持する独立範囲の個数。
}

CSceneObjectDrawPass::CSceneObjectDrawPass( CScene::FObjectDrawPass InPass ) : Pass( MoveTemp( InPass ) ) {}

CSceneObjectDrawPass::CSceneObjectDrawPass( CScene::FSceneViewPass InPass ) : ViewPass( MoveTemp( InPass ) ) {}

void CSceneObjectDrawPass::Run( IDrawExecutor& Executor, const TCallable<void( IDrawExecutor*, FDrawBuffer& )>& DrawObjects, FSceneViewContext* View, FString* OutError )
{
	Destination = &Executor;
	struct FFrameScope
	{
		CSceneObjectDrawPass& Owner; // コールバックが例外で抜けても次のフレームに資源を持ち越さない。
		~FFrameScope() { Owner.End(); }
	} FrameScope { *this };
	DrawObjects( this, ObjectCommands );
	if ( bReplayDirectly )
	{
		// 上限を超えた範囲はすでに実行済み。深度を後から描いて画面を壊さない。
		if ( View )
		{
			View->bStarted = true;
			View->bSucceeded = false;
			if ( OutError && OutError->IsEmpty() )
			{
				*OutError = "Scene commands exceeded the collection limit. Replayed without view passes.";
			}
		}
		return;
	}
	// 主ビューは空や地形を自前で描ける。通常の置換処理は命令がある場合だけ呼ぶ。
	if ( Ranges.IsEmpty() && !ViewPass )
	{
		return;
	}
	MakeSpans();
	FDrawContext Draw( Output ); // 失敗時は途中の命令を一つも実行しない。
	const bool bRecorded = ViewPass ? ViewPass( Spans, Draw, View ) : Pass( Spans, Draw ); // 失敗した出力は破棄する。
	if ( View && View->bStarted && !bRecorded )
	{
		// 登録後の検査や記録にも失敗しうる。元の命令だけを再生し、登録処理は繰り返さない。
		View->bSucceeded = false;
		if ( OutError && OutError->IsEmpty() )
		{
			*OutError = "Scene view recording failed. Replayed the original commands.";
		}
	}
	const auto Submit = [&]()
	{
		if ( !bRecorded )
		{
			Replay();
		}
		else if ( Draw.GetNumWords() > 0 )
		{
			Executor.Execute( Draw.GetCommands() );
		}
	};
	if ( View && !View->bStarted )
	{
		CSceneRenderer::RenderDirectView( *View, Executor, Submit, OutError );
	}
	else
	{
		Submit();
	}
}

void CSceneObjectDrawPass::Execute( const FDrawSpan& Span )
{
	if ( Span.NumWords <= 0 )
	{
		return;
	}
	if ( !bReplayDirectly && ( !Span.Words || Span.NumWords > MaxCollectedWords - Words.Num() || Ranges.Num() >= MaxCollectedSpans ) )
	{
		MakeSpans();
		Replay();
		bReplayDirectly = true;
	}
	if ( bReplayDirectly )
	{
		Destination->Execute( Span );
		return;
	}
	Words.Append( Span.Words, Span.NumWords );
	FRange Range; // この範囲の付属データは、実行先の呼び出しが戻っても生存させる。
	Range.End = Words.Num();
	if ( Span.Resources )
	{
		Range.Resources = Owners.Add( *Span.Resources );
	}
	if ( Span.ShaderMesh )
	{
		Range.Mesh = Meshes.Add( *Span.ShaderMesh );
	}
	if ( Span.ModelPose )
	{
		Range.Pose = Poses.Add( *Span.ModelPose );
	}
	Ranges.Add( Range );
}

void CSceneObjectDrawPass::MakeSpans()
{
	Spans.Reserve( Ranges.Num() );
	int32 Begin = 0; // 直前の範囲の終端。
	for ( const FRange& Range : Ranges )
	{
		Spans.Add( FDrawSpan { Words.GetData() + Begin, Range.End - Begin, Range.Mesh != INDEX_NONE ? &Meshes[Range.Mesh] : nullptr, Range.Pose != INDEX_NONE ? &Poses[Range.Pose] : nullptr, Range.Resources != INDEX_NONE ? &Owners[Range.Resources] : nullptr } );
		Begin = Range.End;
	}
}

void CSceneObjectDrawPass::Replay() const
{
	for ( const FDrawSpan& Span : Spans )
	{
		Destination->Execute( Span );
	}
}

void CSceneObjectDrawPass::End()
{
	Spans.Reset();
	Owners.Reset();
	Poses.Reset();
	Meshes.Reset();
	Ranges.Reset();
	Words.Reset();
	Output.Clear();
	ObjectCommands.Clear();
	bReplayDirectly = false;
	Destination = nullptr;
}
