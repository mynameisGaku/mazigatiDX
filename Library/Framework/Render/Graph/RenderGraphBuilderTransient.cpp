// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"
#include "Library/Core/Interfaces/Render/IRenderBufferResources.h"
#include "Library/Core/Render/RenderResourceSerial.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Framework/Render/Draw/DrawContext.h"

// 初期値のない計算用の領域だけを管理する。実体の番号をパスの宣言に書き戻さない。
struct CRenderGraphBuilder::FTransientBuffers
{
	TMap<uint64, FScratchBuffer> Requests; // 宣言時の作成元と必要な長さ。
	TMap<uint64, FBufferResourceHandle> Assigned; // 論理番号から今回の実行に使う実体への対応。
	FDrawResourceOwners Owners; // 各実体を一度だけ手放すための共有参照。
	bool bPrepared = false; // パスの変更後は次の準備が成功するまで以前の対応を使わない。
};

FRenderGraphBufferHandle CRenderGraphBuilder::DeclareTransientBuffer( IRenderBufferResources& Owner, int32 NumBytes )
{
	if ( bExecuting || !IsScratchSizeValid( NumBytes ) || Buffers.Num() + GetTransientRequestCount() >= MaxResources )
	{
		return {};
	}
	const FRenderGraphBufferHandle Buffer{ NRenderResourceSerial::Allocate() }; // 別のグラフや Reset 前の宣言と混同しない。
	if ( Buffer.IsValid() )
	{
		if ( !Transients )
		{
			Transients = MakeShared<FTransientBuffers>();
		}
		Transients->Requests.Add( Buffer.Value, FScratchBuffer{ &Owner, NumBytes } );
	}
	return Buffer;
}

int32 CRenderGraphBuilder::GetTransientRequestCount() const
{
	return Transients ? Transients->Requests.Num() : 0;
}

int32 CRenderGraphBuilder::GetTransientBufferCount() const
{
	return Transients && Transients->bPrepared ? Transients->Owners.References.Num() : 0;
}

int32 CRenderGraphBuilder::GetReuseCount() const
{
	return ReuseCount + ( Transients && Transients->bPrepared ? Transients->Assigned.Num() - GetTransientBufferCount() : 0 );
}

bool CRenderGraphBuilder::AcceptsBuffers( const FRenderGraphComputePassDesc& Pass ) const
{
	for ( const auto& Slot : Pass.Buffers )
	{
		if ( Slot.Transient.IsValid() && ( !Transients || !Transients->Requests.Contains( Slot.Transient.Value ) ) )
		{
			return false;
		}
	}
	return true;
}

void CRenderGraphBuilder::InvalidateTransientBuffers()
{
	if ( Transients )
	{
		Transients->bPrepared = false;
	}
}

bool CRenderGraphBuilder::ValidateTransientBuffers( FString* OutError ) const
{
	if ( !Transients || Transients->bPrepared )
	{
		return true;
	}
	TMap<uint64, bool> Written; // 実体を共有する場合も、最初の書き込みは用途ごとに必要。
	for ( const auto& Pass : Passes )
	{
		if ( !Pass.Compute )
		{
			continue;
		}
		for ( const auto& Slot : Pass.Compute->Buffers )
		{
			if ( !Slot.Transient.IsValid() || Written.Contains( Slot.Transient.Value ) )
			{
				continue;
			}
			if ( Slot.Access != FRenderGraphComputePassDesc::EAccess::Write )
			{
				if ( OutError )
				{
					*OutError = FString::Printf( "%s: transient buffer needs a full write", *Pass.GetName() );
				}
				return false;
			}
			Written.Add( Slot.Transient.Value, true );
		}
	}
	return true;
}

bool CRenderGraphBuilder::PrepareTransientBuffers( FString* OutError )
{
	if ( bExecuting )
	{
		if ( OutError )
		{
			*OutError = "Cannot prepare a running render graph.";
		}
		return false;
	}
	if ( !Validate( OutError ) )
	{
		return false;
	}
	if ( !Transients || Transients->bPrepared )
	{
		return true;
	}

	// 登録順ではなく、挿入・置換・並べ替え後の実行順で最後の利用を確定する。
	TMap<uint64, int32> LastUse; // 同じパスの入出力はどちらもそのパスの終了まで使う。
	// 作業領域の開始位置は最初の利用時に一度だけ決まる。
	struct FFirstUse
	{
		uint64 Key; // 宣言した用途の番号。
		int32 Index; // この用途に初めて書き込むパス。
	};
	TArray<FFirstUse> FirstUseOrder; // 最初に使用する順で割り当て、未使用の宣言を除く。
	for ( int32 Index = 0; Index < Passes.Num(); ++Index )
	{
		const auto& Compute = Passes[Index].Compute; // 作業領域は計算パスにしか渡せない。
		if ( !Compute )
		{
			continue;
		}
		for ( const auto& Slot : Compute->Buffers )
		{
			if ( Slot.Transient.IsValid() )
			{
				const uint64 Key = Slot.Transient.Value; // この用途だけの番号。
				if ( !LastUse.Contains( Key ) )
				{
					FirstUseOrder.Add( { Key, Index } );
				}
				LastUse.Add( Key, Index );
			}
		}
	}
	if ( !FirstUseOrder.IsEmpty() && !IsInGameThread() )
	{
		if ( OutError )
		{
			*OutError = "Prepare transient buffers on the game thread before recording on a worker.";
		}
		return false;
	}

	// 同じパスで終わる領域はその次から使用可能。作成元やサイズが違えば共用しない。
	struct FAllocation
	{
		FScratchBuffer Spec; // 作成元とバイト数。
		int32 Last; // この実体を使用する最後のパス。
		FBufferResourceHandle Buffer; // 提出する計算命令だけが使う実体の番号。
	};
	TArray<FAllocation> Allocations; // 最初の利用順に確保した実体。
	TMap<uint64, FBufferResourceHandle> Assigned; // 全件成功後に確定する対応。
	FDrawResourceOwners Owners; // 確保途中の失敗ではこの呼び出しで追加した分だけ返す。
	bExecuting = true;
	// 以前の割り当てを先に手放し、同じ容量で再準備できるようにする。記録済み命令は自分の参照を保持する。
	Transients->Assigned.Reset();
	Transients->Owners.References.Reset();
	for ( const auto& Use : FirstUseOrder )
	{
		const uint64 Key = Use.Key; // この用途の最終位置と作成条件を引く番号。
		const auto& Spec = Transients->Requests[Key]; // 登録時に所属を確認した作業領域。
		const int32 First = Use.Index; // 他の用途がこれより前に終わったときだけ再利用する。
		FBufferResourceHandle Buffer; // 未割り当ての場合だけ新しく作る。
		for ( auto& Allocation : Allocations )
		{
			if ( Allocation.Last < First && Allocation.Spec.Owner == Spec.Owner && Allocation.Spec.Size == Spec.Size )
			{
				Allocation.Last = LastUse[Key];
				Buffer = Allocation.Buffer;
				break;
			}
		}
		if ( !Buffer.IsValid() )
		{
			TArray<uint8> Bytes; // 作成元が要求する初期データ。グラフでは未初期化として扱う。
			Bytes.Init( 0, Spec.Size );
			Buffer = Spec.Owner->CreateBuffer( Bytes, ERenderBufferShaderAccess::ReadWrite );
			if ( !Buffer.IsValid() )
			{
				if ( OutError )
				{
					*OutError = FString::Printf( "%s: cannot allocate transient buffer (%d bytes)", *Passes[First].GetName(), Spec.Size );
				}
				Owners.References.Reset();
				bExecuting = false;
				return false;
			}
			KeepResource( Owners, [Owner = Spec.Owner, Buffer]() { Owner->ReleaseBuffer( Buffer ); } );
			Allocations.Add( { Spec, LastUse[Key], Buffer } );
		}
		Assigned.Add( Key, Buffer );
	}
	Transients->Assigned = MoveTemp( Assigned );
	Transients->Owners = MoveTemp( Owners );
	Transients->bPrepared = true;
	bExecuting = false;
	return true;
}

FBufferResourceHandle CRenderGraphBuilder::ResolveTransientBuffer( FRenderGraphBufferHandle Buffer ) const
{
	return Transients->Assigned[Buffer.Value];
}

bool CRenderGraphBuilder::RetainTransientBuffers( FDrawContext& Draw ) const
{
	return !Transients || Transients->Owners.References.IsEmpty() || Draw.RetainResources( Transients->Owners );
}
