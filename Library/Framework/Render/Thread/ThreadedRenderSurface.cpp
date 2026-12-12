// SPDX-License-Identifier: MIT
#include "ThreadedRenderSurface.h"

#include "RenderCommandThread.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Thread/RenderThread.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/SharedPtr.h"

DEFINE_LOG_CATEGORY_STATIC( LogThreadedSurface, Log )

namespace
{
	// 描画先パスの組み合わせを表す値と、書き込み先の画像（確かめ済みの判定に使う）。
	uint64 MakePassKey( const FRenderTargetPassDesc &Desc, TArray<FTextureResourceHandle> &OutWritten )
	{
		uint64 Key = 0x9E3779B97F4A7C15ull;
		const auto Add = [&]( FTextureResourceHandle Texture )
		{
			Key = ( Key ^ Texture.Value ) * 0xFF51AFD7ED558CCDull;
			OutWritten.Add( Texture );
		};
		if ( Desc.ColorTargets.IsEmpty() )
		{
			Add( Desc.ColorTarget );
		}
		for ( const FRenderTargetColorAttachment &Attachment : Desc.ColorTargets )
		{
			Add( Attachment.Target );
		}
		Add( Desc.DepthTarget );
		return Key | 1ull; // 通常の画面（0）と区別する。
	}
}

CThreadedRenderSurface::CThreadedRenderSurface( IRenderSurface &InTarget, CRenderCommandThread &InThread ) : Target( InTarget ), Thread( InThread ) {}
CThreadedRenderSurface::~CThreadedRenderSurface() { EndFrame(); }

bool CThreadedRenderSurface::BeginFrame( int32 InWidth, int32 InHeight )
{
	GAME_THREAD_ONLY( false );
	if ( bActive || !Thread.IsReady() || InWidth <= 0 || InHeight <= 0 || InWidth > 16384 || InHeight > 16384 )
	{
		return false;
	}
	// 実行先の生きた状態をゲーム側から直接読まない。
	auto Probe = [this]()
	{ bRejectedPass = false; bHasCanvas = Target.GetCanvas2D() != nullptr; bHasGeometry = Target.GetGeometry3D() != nullptr; };
	if ( !Thread.Execute( MoveTemp( Probe ), "Render.SurfaceBegin" ) )
	{
		return false;
	}
	bFrameHasCanvas = bHasCanvas;
	bFrameHasGeometry = bHasGeometry;
	Width = FrameWidth = InWidth;
	Height = FrameHeight = InHeight;
	NumCommands = TextBytes = 0;
	bReportedCommandOverflow = false;
	bFailed.Store( false );
	bCapture = false;
	bRenderTargetPass = false;
	ColorFormat = ERenderTargetColorFormat::RGBA8;
	bFilterSupportKnown = false;
	FilterKey = 0;
	Gate.BeginFrame();
	++DepthVersion; // 新しいフレームの深度（前のフレームで覚えた面は、使えない）。
	bActive = true;
	return true;
}

bool CThreadedRenderSurface::EndFrame()
{
	GAME_THREAD_ONLY( false );
	if ( !bActive )
	{
		return true;
	}
	++DepthVersion;
	if ( bRenderTargetPass )
	{
		EndRenderTargetPass();
		bFailed.Store( true );
	}
	// 空の区切りも同じ実行列へ積み、既に渡した全件が終わるまで所有者を生存させる。
	const bool bFlushed = Flush();
	const bool bDone = Thread.WaitForCommands();
	Thread.NotifyFrameEnd();
	bActive = false;
	return bFlushed && bDone && !bFailed.Load();
}

bool CThreadedRenderSurface::Flush()
{
	GAME_THREAD_ONLY( false );
	if ( Pending.IsEmpty() )
	{
		return true;
	}
	// 配列ごと所有権を移し、記録側が次のバッチを変更しても実行側へ影響させない。
	// 共有の持ち物にして渡すので、待ち行列が満杯で断られても、同じ命令を、待ってから出し直せる（出し直しのコピーは、持ち主の数を増やすだけ）。
	const TSharedPtr<TArray<FCommand>> Commands = MakeShared<TArray<FCommand>>( MoveTemp( Pending ) );
	const auto Batch = [this, Commands]()
	{ ExecuteBatch( *Commands ); };
	// 描画スレッドが追いつかず、待ち行列が満杯（4096 件）のとき、フレームごと捨てずに、描画スレッドが追いつくまで待って出し直す（同期呼び出しの Execute と同じ）。
	// 満杯でも、待てば空くので、出し直しは数回で足りる。待てない（描画スレッドが無い・終了中）ときだけ失敗にする
	constexpr int32 MaxAttempts = 4;
	for ( int32 Attempt = 0; Attempt < MaxAttempts; ++Attempt )
	{
		if ( Thread.Enqueue( Batch, "Render.CanvasBatch" ).IsValid() )
		{
			return true;
		}
		if ( !Thread.WaitForCommands() )
		{
			break;
		}
	}
	bFailed.Store( true );
	return false;
}

void CThreadedRenderSurface::Queue( FCommand Command )
{
	GAME_THREAD_ONLY();
	if ( !bActive || NumCommands >= MaxCommandsPerFrame )
	{
		if ( bActive && !bReportedCommandOverflow )
		{
			// 理由を出さずに、フレームごと捨てると、原因が分からない。1 フレームに 1 回だけ知らせる
			bReportedCommandOverflow = true;
			LOG( LogThreadedSurface, Warning, "more than %d render commands were recorded in one frame, so the rest are dropped and the frame is not presented (draw fewer objects, for example by not drawing the ones outside the view)", MaxCommandsPerFrame );
		}
		bFailed.Store( true );
		return;
	}
	++NumCommands;
	Pending.Add( MoveTemp( Command ) );
	if ( Pending.Num() >= 64 )
	{
		Flush();
	}
}

bool CThreadedRenderSurface::Execute( TCallable<void()> Command, const char *Caller )
{
	GAME_THREAD_ONLY( false );
	return Flush() && Thread.Execute( MoveTemp( Command ), Caller );
}

IRenderCanvas2D *CThreadedRenderSurface::GetCanvas2D()
{
	GAME_THREAD_ONLY( nullptr );
	return bActive && bHasCanvas ? this : nullptr;
}
IRenderGeometry3D *CThreadedRenderSurface::GetGeometry3D()
{
	GAME_THREAD_ONLY( nullptr );
	return bActive && bHasGeometry ? this : nullptr;
}
int32 CThreadedRenderSurface::GetWidth() const
{
	GAME_THREAD_ONLY( 0 );
	return Width;
}
int32 CThreadedRenderSurface::GetHeight() const
{
	GAME_THREAD_ONLY( 0 );
	return Height;
}

uint64 CThreadedRenderSurface::GetDepthVersion() const
{
	GAME_THREAD_ONLY( 0 );
	return DepthVersion;
}

void CThreadedRenderSurface::MarkDepthChanged()
{
	GAME_THREAD_ONLY();
	++DepthVersion;
}

bool CThreadedRenderSurface::WaitForGPU()
{
	bool bResult = false;
	auto Wait = [&]()
	{ bResult = Target.WaitForGPU(); };
	return Execute( MoveTemp( Wait ) ) && bResult;
}

bool CThreadedRenderSurface::BeginOffscreenCapture( const FOffscreenCaptureDesc &Desc )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion; // 描画先（とその深度）が替わりうる。
	if ( !bActive || bCapture || bRenderTargetPass )
	{
		return false;
	}
	bool bResult = false;
	auto Begin = [&]()
	{ bResult = Target.BeginOffscreenCapture( Desc ); };
	if ( !Execute( MoveTemp( Begin ) ) || !bResult )
	{
		return false;
	}
	Width = Desc.Width;
	Height = Desc.Height;
	bCapture = true;
	bFilterSupportKnown = false;
	FilterKey = 0x8000000000000000ull ^ ( static_cast<uint64>( Desc.Width ) << 32 ) ^ static_cast<uint64>( Desc.Height );
	Gate.SetTarget( FilterKey, TArrayView<const FTextureResourceHandle>() );
	return true;
}

bool CThreadedRenderSurface::EndOffscreenCapture( TArray<FColor32> &Out )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive || !bCapture || bRenderTargetPass )
	{
		return false;
	}
	bool bResult = false;
	auto End = [&]()
	{ bResult = Target.EndOffscreenCapture( Out ); };
	const bool bExecuted = Execute( MoveTemp( End ) );
	Width = FrameWidth;
	Height = FrameHeight;
	bCapture = false;
	bFilterSupportKnown = false;
	FilterKey = 0;
	Gate.SetTarget( 0, TArrayView<const FTextureResourceHandle>() );
	return bExecuted && bResult;
}

bool CThreadedRenderSurface::BeginRenderTargetPass( const FRenderTargetPassDesc &Desc )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive || bCapture || bRenderTargetPass )
	{
		return false;
	}
	TArray<FTextureResourceHandle> Written; // この描画先パスが書き込む画像。これらを読む描画は、いつも同期で確かめる。
	const uint64 PassKey = MakePassKey( Desc, Written );
	if ( bQueuedDrawsEnabled )
	{
		// 同期で成功した組み合わせの繰り返しは、結果を待たずに積む。描画スレッドが始めている間も、ゲーム側は記録を続けられる。
		if ( const FPassProof *Found = FindPassProof( Desc, PassKey ) )
		{
			const FPassProof Proof = *Found;
			if ( QueueRenderTargetPassBegin( Desc ) )
			{
				EnterRenderTargetPass( Proof, PassKey, Written );
				return true;
			}
		}
	}
	bool bResult = false;
	bool bPassCanvas = false, bPassGeometry = false; // パス開始後のMRT有無に応じて有効窓口を更新する。
	int32 TargetWidth = 0, TargetHeight = 0; // 描画先の実寸を描画スレッド側で取得する。
	ERenderTargetColorFormat PassFormat = ERenderTargetColorFormat::RGBA8; // 描画先の色の形式も、描画スレッド側で取得する。
	auto Begin = [&]()
	{
		bRejectedPass = false;
		bResult = Target.BeginRenderTargetPass( Desc );
		if ( bResult )
		{
			bPassCanvas = Target.GetCanvas2D() != nullptr;
			bPassGeometry = Target.GetGeometry3D() != nullptr;
			if ( IRenderGeometry3D *Geometry = Target.GetGeometry3D() )
			{
				TargetWidth = Geometry->GetWidth();
				TargetHeight = Geometry->GetHeight();
				PassFormat = Geometry->GetColorFormat();
			}
		}
	};
	if ( !Execute( MoveTemp( Begin ) ) || !bResult || TargetWidth <= 0 || TargetHeight <= 0 )
	{
		return false;
	}
	RememberPassProof( Desc, PassKey, TargetWidth, TargetHeight, PassFormat, bPassCanvas, bPassGeometry );
	FPassProof Proof;
	Proof.Width = TargetWidth;
	Proof.Height = TargetHeight;
	Proof.Format = PassFormat;
	Proof.bCanvas = bPassCanvas;
	Proof.bGeometry = bPassGeometry;
	EnterRenderTargetPass( Proof, PassKey, Written );
	return true;
}

const CThreadedRenderSurface::FPassProof *CThreadedRenderSurface::FindPassProof( const FRenderTargetPassDesc &Desc, uint64 PassKey ) const
{
	const float32 ClearDepth = Desc.bClearDepth ? Desc.ClearDepth : -1.0f;
	for ( const FPassProof &Proof : PassProofs )
	{
		if ( Proof.PassKey == PassKey && Proof.ColorTarget == Desc.ColorTarget.Value && Proof.NumColorTargets == Desc.ColorTargets.Num() && Proof.Scale == Desc.Scale && Proof.ClearDepth == ClearDepth )
		{
			return &Proof;
		}
	}
	return nullptr;
}

void CThreadedRenderSurface::RememberPassProof( const FRenderTargetPassDesc &Desc, uint64 PassKey, int32 InWidth, int32 InHeight, ERenderTargetColorFormat InFormat, bool bInCanvas, bool bInGeometry )
{
	constexpr int32 MaxProofs = 64; // 描画先の組み合わせは少ない。溢れたら、最初から捨てて覚え直す。
	if ( PassProofs.Num() >= MaxProofs )
	{
		PassProofs.Empty();
	}
	FPassProof Proof;
	Proof.PassKey = PassKey;
	Proof.ColorTarget = Desc.ColorTarget.Value;
	Proof.NumColorTargets = Desc.ColorTargets.Num();
	Proof.Scale = Desc.Scale;
	Proof.ClearDepth = Desc.bClearDepth ? Desc.ClearDepth : -1.0f;
	Proof.Width = InWidth;
	Proof.Height = InHeight;
	Proof.Format = InFormat;
	Proof.bCanvas = bInCanvas;
	Proof.bGeometry = bInGeometry;
	PassProofs.Add( Proof );
}

bool CThreadedRenderSurface::TrackPassResult( bool bSucceeded )
{
	if ( !bSucceeded && bRenderTargetPass )
	{
		bPassTainted = true; // 終わりが失敗しうる（自己参照の競合など）。終わりは、同期で実行して、本当の結果を返す。
	}
	return bSucceeded;
}

bool CThreadedRenderSurface::QueueRenderTargetPassBegin( const FRenderTargetPassDesc &Desc )
{
	GAME_THREAD_ONLY( false );
	if ( !Flush() )
	{
		return false;
	}
	// 描画スレッドで始めるまで、記述が指す配列は残らない。複数指定の描画先は、複写して持つ。
	FRenderTargetPassDesc Owned = Desc;
	TArray<FRenderTargetColorAttachment> Colors;
	for ( const FRenderTargetColorAttachment &Attachment : Desc.ColorTargets )
	{
		Colors.Add( Attachment );
	}
	Owned.ColorTargets = TArrayView<const FRenderTargetColorAttachment>();
	auto Begin = [this, Owned, Colors = MoveTemp( Colors )]()
	{
		RENDER_THREAD_ONLY();
		FRenderTargetPassDesc Pass = Owned;
		Pass.ColorTargets = TArrayView<const FRenderTargetColorAttachment>( Colors.GetData(), Colors.Num() );
		bRejectedPass = !Target.BeginRenderTargetPass( Pass );
		if ( bRejectedPass )
		{
			const int32 Count = NumRejectedPasses.FetchAdd( 1 ) + 1;
			if ( Count <= 8 || ( Count & ( Count - 1 ) ) == 0 ) // 繰り返しても、ログが溢れないように、最初の数件と、2 の冪乗の回だけ。
			{
				LOG( LogThreadedSurface, Warning, "a queued render target pass was rejected by the GPU path, so its draws are dropped (%d rejected so far)", Count );
			}
		}
	};
	return Thread.Enqueue( MoveTemp( Begin ), "Render.PassBegin" ).IsValid();
}

void CThreadedRenderSurface::EnterRenderTargetPass( const FPassProof &Proof, uint64 PassKey, const TArray<FTextureResourceHandle> &Written )
{
	Width = Proof.Width;
	Height = Proof.Height;
	ColorFormat = Proof.Format;
	bHasCanvas = Proof.bCanvas;
	bHasGeometry = Proof.bGeometry;
	bRenderTargetPass = true;
	bPassTainted = false;
	NumOpenPassTimestamps = 0;
	bFilterSupportKnown = false;
	FilterKey = PassKey;
	Gate.SetTarget( PassKey, TArrayView<const FTextureResourceHandle>( Written.GetData(), Written.Num() ) );
}

void CThreadedRenderSurface::RestoreFilterSupport()
{
	for ( const FFilterProof &Proof : FilterProofs )
	{
		if ( Proof.Key == FilterKey )
		{
			bFilterSupported = Proof.bSupported;
			bFilterSupportKnown = true;
			return;
		}
	}
}

void CThreadedRenderSurface::RememberFilterSupport( bool bSupported )
{
	constexpr int32 MaxProofs = 64; // 描画先の組み合わせは少ない。溢れたら、最初から捨てて覚え直す。
	if ( FilterProofs.Num() >= MaxProofs )
	{
		FilterProofs.Empty();
	}
	FFilterProof Proof;
	Proof.Key = FilterKey;
	Proof.bSupported = bSupported;
	FilterProofs.Add( Proof );
}

IRenderCanvas2D *CThreadedRenderSurface::GetTargetCanvas() const
{
	RENDER_THREAD_ONLY( nullptr );
	return bRejectedPass ? nullptr : Target.GetCanvas2D();
}

IRenderGeometry3D *CThreadedRenderSurface::GetTargetGeometry() const
{
	RENDER_THREAD_ONLY( nullptr );
	return bRejectedPass ? nullptr : Target.GetGeometry3D();
}

bool CThreadedRenderSurface::CopyColorRegion( int32 X0, int32 Y0, int32 X1, int32 Y1, FTextureResourceHandle Dest )
{
	GAME_THREAD_ONLY( false );
	if ( !bActive || bCapture )
	{
		return false;
	}
	bool bResult = false;
	auto Copy = [&]() { bResult = !bRejectedPass && Target.CopyColorRegion( X0, Y0, X1, Y1, Dest ); };
	return TrackPassResult( Execute( MoveTemp( Copy ) ) && bResult );
}

bool CThreadedRenderSurface::RecordTextureCopy( FTextureResourceHandle Source, FTextureResourceHandle Destination )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion; // 写す先が深度の画像のこともある。
	if ( !bActive || bCapture || bRenderTargetPass )
	{
		return false;
	}
	bool bRecorded = false; // GPUの完了ではなく、描画スレッドでの記録結果。
	auto Copy = [&]() { bRecorded = Target.RecordTextureCopy( Source, Destination ); };
	return Execute( MoveTemp( Copy ) ) && bRecorded;
}

bool CThreadedRenderSurface::RecordCompute( TArrayView<const FComputeDispatch> Dispatches )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion; // 計算が、深度の画像へ書くこともある。
	if ( !bActive || bCapture || bRenderTargetPass || Dispatches.Num() <= 0 )
	{
		return false;
	}
	bool bRecorded = false; // GPUの完了ではなく、描画スレッドでの提出結果。
	auto Submit = [&]() { bRecorded = Target.RecordCompute( Dispatches ); };
	return Execute( MoveTemp( Submit ) ) && bRecorded;
}

bool CThreadedRenderSurface::EndRenderTargetPass()
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive || bCapture || !bRenderTargetPass )
	{
		return false;
	}
	if ( bQueuedDrawsEnabled && !bPassTainted && NumOpenPassTimestamps == 0 && Flush() )
	{
		// 待たずに積む。ゲーム側は、描画スレッドがパスの描画を終えるのを待たずに、次の記録へ進める。
		auto End = [this]()
		{
			RENDER_THREAD_ONLY();
			const bool bWasRejected = bRejectedPass; // 断られた描画先パスは、実行先で始まっていない（始まりを断ったときに、数えて、ログへ出した）。
			bRejectedPass = false;
			if ( bWasRejected || Target.EndRenderTargetPass() )
			{
				return;
			}
			const int32 Count = NumFailedPassEnds.FetchAdd( 1 ) + 1;
			if ( Count <= 8 || ( Count & ( Count - 1 ) ) == 0 ) // 繰り返しても、ログが溢れないように、最初の数件と、2 の冪乗の回だけ。
			{
				LOG( LogThreadedSurface, Warning, "a queued render target pass failed to finish on the GPU path, so its result is dropped (%d failed so far)", Count );
			}
		};
		if ( Thread.Enqueue( MoveTemp( End ), "Render.PassEnd" ).IsValid() )
		{
			Width = FrameWidth;
			Height = FrameHeight;
			bHasCanvas = bFrameHasCanvas;
			bHasGeometry = bFrameHasGeometry;
			bRenderTargetPass = false;
			ColorFormat = ERenderTargetColorFormat::RGBA8;
			bFilterSupportKnown = false;
			FilterKey = 0;
			Gate.SetTarget( 0, TArrayView<const FTextureResourceHandle>() );
			return true;
		}
	}
	bool bResult = false;
	bool bAfterCanvas = false, bAfterGeometry = false; // 通常描画へ戻した後の窓口状態を復元する。
	auto End = [&]()
	{
		bResult = !bRejectedPass && Target.EndRenderTargetPass(); // 断られた描画先パスは、実行先で始まっていない。
		bRejectedPass = false;
		bAfterCanvas = Target.GetCanvas2D() != nullptr;
		bAfterGeometry = Target.GetGeometry3D() != nullptr;
	};
	const bool bExecuted = Execute( MoveTemp( End ) );
	Width = FrameWidth;
	Height = FrameHeight;
	bHasCanvas = bAfterCanvas;
	bHasGeometry = bAfterGeometry;
	bRenderTargetPass = false;
	ColorFormat = ERenderTargetColorFormat::RGBA8;
	bFilterSupportKnown = false;
	FilterKey = 0;
	Gate.SetTarget( 0, TArrayView<const FTextureResourceHandle>() );
	return bExecuted && bResult;
}

bool CThreadedRenderSurface::BeginGpuTimestamp( FGpuTimestampHandle Query )
{
	GAME_THREAD_ONLY( false );
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Work = [&]()
	{ bResult = !bRejectedPass && Target.BeginGpuTimestamp( Query ); };
	const bool bBegun = TrackPassResult( Execute( MoveTemp( Work ) ) && bResult );
	if ( bBegun && bRenderTargetPass )
	{
		++NumOpenPassTimestamps;
	}
	return bBegun;
}

bool CThreadedRenderSurface::EndGpuTimestamp( FGpuTimestampHandle Query )
{
	GAME_THREAD_ONLY( false );
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Work = [&]()
	{ bResult = !bRejectedPass && Target.EndGpuTimestamp( Query ); };
	const bool bEnded = TrackPassResult( Execute( MoveTemp( Work ) ) && bResult );
	if ( bEnded && bRenderTargetPass && NumOpenPassTimestamps > 0 )
	{
		--NumOpenPassTimestamps;
	}
	return bEnded;
}

bool CThreadedRenderSurface::DrawGeometry( const FGeometryVertex *Vertices, int32 Count, const FGeometryDrawState &State )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion; // 3D の描画は、深度を書きうる（遮蔽カリングは、自分で描いた分だけを引き取る）。
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Draw = [&]()
	{
		if ( IRenderGeometry3D* Geometry = GetTargetGeometry() )
		{
			bResult = Geometry->DrawGeometry( Vertices, Count, State );
		}
	};
	return TrackPassResult( Execute( MoveTemp( Draw ) ) && bResult );
}

bool CThreadedRenderSurface::DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 Count, const FGeometryDrawState &State, const FTextureDrawView &Texture )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Draw = [&]()
	{
		if ( IRenderGeometry3D* Geometry = GetTargetGeometry() )
		{
			bResult = Geometry->DrawTexturedGeometry( Vertices, Count, State, Texture );
		}
	};
	return TrackPassResult( Execute( MoveTemp( Draw ) ) && bResult );
}

bool CThreadedRenderSurface::DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Work = [&]()
	{
		if ( IRenderGeometry3D* Geometry = GetTargetGeometry() )
		{
			bResult = Geometry->DrawBufferGeometry( Draw, State, Texture );
		}
	};
	return TrackPassResult( Execute( MoveTemp( Work ) ) && bResult );
}

bool CThreadedRenderSurface::DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Work = [&]()
	{
		if ( IRenderGeometry3D *Geometry = GetTargetGeometry() )
		{
			bResult = Geometry->DrawGraphicsPipeline( Draw );
		}
	};
	return TrackPassResult( Execute( MoveTemp( Work ) ) && bResult );
}

bool CThreadedRenderSurface::DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	bool bResult = false;
	auto Work = [&]()
	{
		if ( IRenderGeometry3D *Geometry = GetTargetGeometry() )
		{
			bResult = Geometry->DrawGraphicsPipelineTransient( Draw );
		}
	};
	return TrackPassResult( Execute( MoveTemp( Work ) ) && bResult );
}

void CThreadedRenderSurface::SetQueuedDrawsEnabled( bool bEnabled )
{
	GAME_THREAD_ONLY();
	bQueuedDrawsEnabled = bEnabled;
}

void CThreadedRenderSurface::InvalidateDrawProofs()
{
	GAME_THREAD_ONLY();
	Gate.InvalidateVerified();
	PassProofs.Empty();
	FilterProofs.Empty();
}

bool CThreadedRenderSurface::EnqueueDraw( FQueuedGraphicsDraw Draw )
{
	GAME_THREAD_ONLY( false );
	if ( !Flush() )
	{
		return false;
	}
	auto Work = [this, Owned = MoveTemp( Draw )]()
	{
		RENDER_THREAD_ONLY();
		if ( bRejectedPass )
		{
			return; // 断られた描画先パスの描画は、捨てる（主画面へ流さない）。
		}
		IRenderGeometry3D *Geometry = Target.GetGeometry3D();
		if ( Geometry && Owned.Execute( *Geometry ) )
		{
			return;
		}
		const int32 Count = NumRejectedQueuedDraws.FetchAdd( 1 ) + 1;
		if ( Count <= 8 || ( Count & ( Count - 1 ) ) == 0 ) // 繰り返しても、ログが溢れないように、最初の数件と、2 の冪乗の回だけ。
		{
			LOG( LogThreadedSurface, Warning, "a queued %s draw was rejected by the GPU path and dropped (pipeline %llu, %d rejected so far)", Owned.IsTransient() ? "transient" : "shared-buffer", static_cast<unsigned long long>( Owned.GetPipeline().Value ), Count );
		}
	};
	return Thread.Enqueue( MoveTemp( Work ), "Render.QueuedDraw" ).IsValid();
}

bool CThreadedRenderSurface::QueueGraphicsPipeline( const FGraphicsPipelineDraw &Draw )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	if ( bQueuedDrawsEnabled && Gate.Admit( Draw ) == CAsyncDrawGate::EAdmission::Queue )
	{
		if ( EnqueueDraw( FQueuedGraphicsDraw::Copy( Draw ) ) )
		{
			return true;
		}
	}
	const bool bAccepted = DrawGraphicsPipeline( Draw );
	Gate.NoteExecuted( Draw, bAccepted );
	return bAccepted;
}

bool CThreadedRenderSurface::QueueGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw )
{
	GAME_THREAD_ONLY( false );
	++DepthVersion;
	if ( !bActive )
	{
		return false;
	}
	if ( bQueuedDrawsEnabled && Gate.AdmitTransient( Draw ) == CAsyncDrawGate::EAdmission::Queue )
	{
		if ( EnqueueDraw( FQueuedGraphicsDraw::Copy( Draw ) ) )
		{
			return true;
		}
	}
	const bool bAccepted = DrawGraphicsPipelineTransient( Draw );
	Gate.NoteExecutedTransient( Draw, bAccepted );
	return bAccepted;
}

void CThreadedRenderSurface::Box( float32 X0, float32 Y0, float32 X1, float32 Y1, FColor32 Color, bool bFill, float32 Thickness )
{
	GAME_THREAD_ONLY();
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::Box;
	Command.Values[0] = X0;
	Command.Values[1] = Y0;
	Command.Values[2] = X1;
	Command.Values[3] = Y1;
	Command.Values[4] = Thickness;
	Command.Color = Color;
	Command.bEnabled = bFill;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Line( float32 X0, float32 Y0, float32 X1, float32 Y1, FColor32 Color, float32 Thickness )
{
	GAME_THREAD_ONLY();
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::Line;
	Command.Values[0] = X0;
	Command.Values[1] = Y0;
	Command.Values[2] = X1;
	Command.Values[3] = Y1;
	Command.Values[4] = Thickness;
	Command.Color = Color;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Circle( float32 X, float32 Y, float32 Radius, FColor32 Color, bool bFill, float32 Thickness, int32 Segments )
{
	GAME_THREAD_ONLY();
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::Circle;
	Command.Values[0] = X;
	Command.Values[1] = Y;
	Command.Values[2] = Radius;
	Command.Values[3] = Thickness;
	Command.Color = Color;
	Command.bEnabled = bFill;
	Command.Integers[0] = Segments;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::PushClip( int32 X0, int32 Y0, int32 X1, int32 Y1 )
{
	GAME_THREAD_ONLY();
	++DepthVersion; // 切り取りが替わると、前の描画が深度を書いた範囲と、後の描画が書ける範囲がずれる。
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::PushClip;
	Command.Integers[0] = X0;
	Command.Integers[1] = Y0;
	Command.Integers[2] = X1;
	Command.Integers[3] = Y1;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::PopClip()
{
	GAME_THREAD_ONLY();
	++DepthVersion;
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::PopClip;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::SetBlend( EGeometryBlend Blend )
{
	GAME_THREAD_ONLY();
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::Blend;
	Command.Integers[0] = static_cast<int32>( Blend );
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::SetCustomBlend( const FGeometryCustomBlend &Blend )
{
	GAME_THREAD_ONLY();
	FCommand Command;
	Command.Type = ECommand::CustomBlend;
	Command.CustomBlend = Blend;
	Queue( MoveTemp( Command ) );
}

bool CThreadedRenderSurface::SetMask( const FTextureDrawView *Mask, int32 Channel, bool bInvert )
{
	GAME_THREAD_ONLY( false );
	if ( !bActive || !bHasCanvas )
	{
		return false;
	}
	FCommand Command;
	Command.Type = ECommand::Mask;
	Command.bEnabled = Mask != nullptr;
	if ( Mask )
	{
		Command.Texture = *Mask;
	}
	Command.Integers[0] = Channel;
	Command.Integers[1] = bInvert ? 1 : 0;
	Queue( MoveTemp( Command ) );
	return true;
}

void CThreadedRenderSurface::SetAntiAlias( bool bEnabled )
{
	GAME_THREAD_ONLY();
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::AntiAlias;
	Command.bEnabled = bEnabled;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::RecordClear( FColor32 Color )
{
	GAME_THREAD_ONLY();
	++DepthVersion; // 実行先によっては、色といっしょに深度も消す。
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::ClearColor;
	Command.Color = Color;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::ClearDepth()
{
	GAME_THREAD_ONLY();
	++DepthVersion;
	// この操作だけの値を保持し、呼出し元の変数を参照しない。
	FCommand Command;
	Command.Type = ECommand::ClearDepth;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Triangle( const float32 ( &Points )[6], FColor32 Color, bool bFill, float32 Thickness )
{
	GAME_THREAD_ONLY();
	// 参照された点列を固定長の命令へ所有コピーする。
	FCommand Command;
	Command.Type = ECommand::Triangle;
	for ( int32 Index = 0; Index < 6; ++Index )
	{
		Command.Values[Index] = Points[Index];
	}
	Command.Values[6] = Thickness;
	Command.Color = Color;
	Command.bEnabled = bFill;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Quad( const float32 ( &Points )[8], FColor32 Color, bool bFill, float32 Thickness )
{
	GAME_THREAD_ONLY();
	// 参照された点列を固定長の命令へ所有コピーする。
	FCommand Command;
	Command.Type = ECommand::Quad;
	for ( int32 Index = 0; Index < 8; ++Index )
	{
		Command.Values[Index] = Points[Index];
	}
	Command.Values[8] = Thickness;
	Command.Color = Color;
	Command.bEnabled = bFill;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Polygon( const float32 *Points, int32 Count, FColor32 Color, bool bFill, float32 Thickness )
{
	GAME_THREAD_ONLY();
	if ( !Points || Count < 3 || Count > 512 )
	{
		return;
	}
	// 参照された点列を、命令が所有する配列へコピーする。
	FCommand Command;
	Command.Type = ECommand::Polygon;
	Command.Points.Append( Points, Count * 2 );
	Command.Values[0] = Thickness;
	Command.Color = Color;
	Command.bEnabled = bFill;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Text( float32 X, float32 Y, FColor32 Color, const char *Begin, const char *End )
{
	GAME_THREAD_ONLY();
	if ( !bActive || !Begin || Begin == End || Begin[0] == 0 || Color.a == 0 )
	{
		return;
	}
	// ネイティブの64KiB制限と、終端省略時の読み方を保つ。
	int32 Length = 0;
	if ( End )
	{
		if ( End < Begin || End - Begin > 65536 )
		{
			return;
		}
		Length = static_cast<int32>( End - Begin );
	}
	else
	{
		while ( Length < 65536 && Begin[Length] )
		{
			++Length;
		}
		if ( Length == 65536 )
		{
			return;
		}
	}
	if ( Length > 8 * 1024 * 1024 - TextBytes )
	{
		bFailed.Store( true );
		return;
	}
	// 範囲の内容をこの操作だけが所有し、呼出し元が書き換えても使わない。
	FCommand Command;
	Command.Type = ECommand::Text;
	Command.Values[0] = X;
	Command.Values[1] = Y;
	Command.Color = Color;
	Command.String = FString( Begin, Length );
	TextBytes += Length;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::TextFont( const FRenderTextFont &Font, const float32 ( &Transform )[6], FColor32 Color, FColor32 EdgeColor, const char *Begin, const char *End )
{
	GAME_THREAD_ONLY();
	if ( !bActive || !Begin || !End || End <= Begin || End - Begin > 65536 || Color.a == 0 )
	{
		return;
	}
	const int32 Length = static_cast<int32>( End - Begin );
	if ( Length > 8 * 1024 * 1024 - TextBytes )
	{
		bFailed.Store( true );
		return;
	}
	// フォントの値・変換・範囲の内容を、この操作だけが所有する。
	FCommand Command;
	Command.Type = ECommand::TextFont;
	for ( int32 Index = 0; Index < 6; ++Index )
	{
		Command.Values[Index] = Transform[Index];
	}
	Command.Color = Color;
	Command.EdgeColor = EdgeColor;
	Command.Font = Font;
	Command.String = FString( Begin, Length );
	TextBytes += Length;
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::Image( const FTextureDrawView &Texture, const float32 ( &Points )[8], const float32 ( &UV )[4], FColor32 Color )
{
	GAME_THREAD_ONLY();
	// bindingは借用値、点列とUVはこの命令が保持する。
	FCommand Command;
	Command.Type = ECommand::Image;
	Command.Texture = Texture;
	Command.Color = Color;
	for ( int32 Index = 0; Index < 8; ++Index )
	{
		Command.Values[Index] = Points[Index];
	}
	for ( int32 Index = 0; Index < 4; ++Index )
	{
		Command.Values[8 + Index] = UV[Index];
	}
	Queue( MoveTemp( Command ) );
}

void CThreadedRenderSurface::ImagePolygon( const FTextureDrawView &Texture, const float32 *Vertices, int32 Count, FColor32 Color )
{
	GAME_THREAD_ONLY();
	if ( !Vertices || Count < 3 || Count > 128 )
	{
		return;
	}
	// 頂点列を、命令が所有する配列へコピーする（画像の借用値は、そのまま持つ）。
	FCommand Command;
	Command.Type = ECommand::ImagePolygon;
	Command.Texture = Texture;
	Command.Color = Color;
	Command.Points.Append( Vertices, Count * 4 );
	Queue( MoveTemp( Command ) );
}

bool CThreadedRenderSurface::SetTextureFilter( bool bLinear )
{
	GAME_THREAD_ONLY( false );
	if ( !bActive )
	{
		return false;
	}
	if ( !bFilterSupportKnown )
	{
		RestoreFilterSupport(); // 同じ描画先で確かめ済みなら、往復しない。
	}
	if ( bFilterSupportKnown )
	{
		if ( !bFilterSupported )
		{
			return false;
		}
		FCommand Command; // 対応は確かめ済み。往復せずに、後続の描画と同じ順序で設定する。
		Command.Type = ECommand::TextureFilter;
		Command.bEnabled = bLinear;
		Queue( MoveTemp( Command ) );
		return true;
	}
	bool bResult = false;
	auto Set = [&]()
	{
		if ( IRenderCanvas2D* Canvas = GetTargetCanvas() )
		{
			bResult = Canvas->SetTextureFilter( bLinear );
		}
	};
	if ( !Execute( MoveTemp( Set ) ) )
	{
		return false;
	}
	bFilterSupported = bResult; // 同じ描画先では、答えは同じ。
	bFilterSupportKnown = true;
	RememberFilterSupport( bResult );
	return bResult;
}

void CThreadedRenderSurface::ExecuteBatch( const TArray<FCommand> &Commands )
{
	RENDER_THREAD_ONLY();
	if ( bRejectedPass )
	{
		return; // 断られた描画先パスの描画は、捨てる（主画面へ流さない）。
	}
	for ( const FCommand &Command : Commands )
	{
		if ( Command.Type == ECommand::ClearColor )
		{
			Target.RecordClear( Command.Color );
			continue;
		}
		if ( Command.Type == ECommand::ClearDepth )
		{
			if ( IRenderGeometry3D *Geometry = Target.GetGeometry3D() )
			{
				Geometry->ClearDepth();
			}
			else
			{
				bFailed.Store( true );
			}
			continue;
		}
		// 実行先は描画スレッド上でだけ借り、ゲーム側へ公開しない。
		IRenderCanvas2D *Canvas = Target.GetCanvas2D();
		if ( !Canvas )
		{
			bFailed.Store( true );
			continue;
		}
		switch ( Command.Type )
		{
		case ECommand::Box:
			Canvas->Box( Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Color, Command.bEnabled, Command.Values[4] );
			break;
		case ECommand::Line:
			Canvas->Line( Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Color, Command.Values[4] );
			break;
		case ECommand::Circle:
			Canvas->Circle( Command.Values[0], Command.Values[1], Command.Values[2], Command.Color, Command.bEnabled, Command.Values[3], Command.Integers[0] );
			break;
		case ECommand::Triangle:
		{
			const float32 Points[6] = { Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Values[4], Command.Values[5] };
			Canvas->Triangle( Points, Command.Color, Command.bEnabled, Command.Values[6] );
			break;
		}
		case ECommand::Quad:
		{
			const float32 Points[8] = { Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Values[4], Command.Values[5], Command.Values[6], Command.Values[7] };
			Canvas->Quad( Points, Command.Color, Command.bEnabled, Command.Values[8] );
			break;
		}
		case ECommand::Polygon:
			Canvas->Polygon( Command.Points.GetData(), Command.Points.Num() / 2, Command.Color, Command.bEnabled, Command.Values[0] );
			break;
		case ECommand::Text:
			Canvas->Text( Command.Values[0], Command.Values[1], Command.Color, *Command.String, *Command.String + Command.String.Len() );
			break;
		case ECommand::TextFont:
		{
			const float32 Transform[6] = { Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Values[4], Command.Values[5] };
			Canvas->TextFont( Command.Font, Transform, Command.Color, Command.EdgeColor, *Command.String, *Command.String + Command.String.Len() );
			break;
		}
		case ECommand::Image:
		{
			const float32 Points[8] = { Command.Values[0], Command.Values[1], Command.Values[2], Command.Values[3], Command.Values[4], Command.Values[5], Command.Values[6], Command.Values[7] };
			const float32 UV[4] = { Command.Values[8], Command.Values[9], Command.Values[10], Command.Values[11] };
			Canvas->Image( Command.Texture, Points, UV, Command.Color );
			break;
		}
		case ECommand::ImagePolygon:
			Canvas->ImagePolygon( Command.Texture, Command.Points.GetData(), Command.Points.Num() / 4, Command.Color );
			break;
		case ECommand::PushClip:
			Canvas->PushClip( Command.Integers[0], Command.Integers[1], Command.Integers[2], Command.Integers[3] );
			break;
		case ECommand::PopClip:
			Canvas->PopClip();
			break;
		case ECommand::AntiAlias:
			Canvas->SetAntiAlias( Command.bEnabled );
			break;
		case ECommand::Blend:
			Canvas->SetBlend( static_cast<EGeometryBlend>( Command.Integers[0] ) );
			break;
		case ECommand::CustomBlend:
			Canvas->SetCustomBlend( Command.CustomBlend );
			break;
		case ECommand::TextureFilter:
			Canvas->SetTextureFilter( Command.bEnabled );
			break;
		case ECommand::Mask:
			Canvas->SetMask( Command.bEnabled ? &Command.Texture : nullptr, Command.Integers[0], Command.Integers[1] != 0 );
			break;
		default:
			bFailed.Store( true );
			break;
		}
	}
}
