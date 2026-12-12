// SPDX-License-Identifier: MIT
#include "RenderGraphBuilder.h"

namespace
{
	using EAccess = FRenderGraphComputePassDesc::EAccess; // 読み取り、全面上書き、保持して更新の三種類。

	// 一つの資源を使うパスの登録位置と用途。
	struct FUse
	{
		int32 Index; // 登録順の位置。
		EAccess Access; // この資源に対する操作。
	};

	// 同じ資源への書き込みの前後で、読み取りが別の版を参照しないようにする。
	int32 AddDependencies( const TArray<FUse>& Uses, bool bInitialized, int32 Count, TArray<uint8>& Edges )
	{
		int32 Writer = INDEX_NONE; // 初期内容がない場合は、最初の全面上書きで初期化する。
		if ( !bInitialized )
		{
			for ( const FUse& Use : Uses )
			{
				if ( Use.Access == EAccess::Write )
				{
					Writer = Use.Index;
					break;
				}
			}
		}
		const int32 Initializer = Writer; // 既に先頭へ移した書き込みは二度扱わない。
		TArray<int32> Readers; // 次の書き込みより前に完了すべき読み取り。
		for ( const FUse& Use : Uses )
		{
			if ( Use.Index == Initializer && Use.Access == EAccess::Write )
			{
				continue;
			}
			if ( Writer != INDEX_NONE )
			{
				Edges[Writer * Count + Use.Index] = 1;
			}
			if ( Use.Access == EAccess::Read )
			{
				Readers.Add( Use.Index );
				continue;
			}
			for ( const int32 Reader : Readers )
			{
				Edges[Reader * Count + Use.Index] = 1;
			}
			Readers.Reset();
			Writer = Use.Index;
		}
		return Initializer;
	}
}

template<typename TVisitor>
void CRenderGraphBuilder::VisitUses( const FPass& Pass, TVisitor Visit ) const
{
	const auto UseTexture = [&]( uint64 Key, EAccess Access ) { Visit( Key, false, Access ); }; // 画像とバッファは別の番号体系。
	if ( Pass.Compute )
	{
		for ( const auto& Slot : Pass.Compute->Buffers )
		{
			if ( !Slot.Transient.IsValid() )
			{
				Visit( Slot.Resource.Value, true, Slot.Access );
			}
		}
		for ( const auto& Slot : Pass.Compute->Textures )
		{
			if ( Path != EPath::Draw )
			{
				UseTexture( Slot.Resource.Value, Slot.Access );
			}
			else if ( const int32* Image = ComputeImages.Find( Slot.Resource.Value ) )
			{
				UseTexture( *Image, Slot.Access );
			}
		}
	}
	else if ( Pass.Draw )
	{
		for ( const auto Image : Pass.DrawDesc.Reads )
		{
			UseTexture( Image.Value, EAccess::Read );
		}
		for ( const auto Image : Pass.DrawDesc.Writes )
		{
			UseTexture( Image.Value, EAccess::Write );
		}
		for ( const auto Image : Pass.DrawDesc.Loads )
		{
			UseTexture( Image.Value, EAccess::ReadWrite );
		}
	}
	else if ( Pass.CopySource.IsValid() )
	{
		UseTexture( Pass.CopySource.Value, EAccess::Read );
		UseTexture( Pass.CopyDestination.Value, EAccess::Write );
	}
	else
	{
		for ( const auto Image : Pass.Desc.Reads )
		{
			UseTexture( Image.Value, EAccess::Read );
		}
		for ( const auto& Color : Pass.Desc.Colors )
		{
			UseTexture( Color.Target.Value, Color.bClear ? EAccess::Write : EAccess::ReadWrite );
		}
		if ( Pass.Desc.Depth.IsValid() )
		{
			UseTexture( Pass.Desc.Depth.Value, Pass.Desc.bClearDepth ? EAccess::Write : EAccess::ReadWrite );
		}
	}
}

bool CRenderGraphBuilder::CloseLifetime( uint64 Key, bool bBuffer )
{
	if ( bExecuting )
	{
		return false;
	}
	auto& Histories = bBuffer ? BufferLifetimes : ImageLifetimes; // 画像とバッファの同じ番号を区別する。
	const auto* Previous = Histories.Find( Key ); // 初回はグラフの先頭から調べる。
	const int32 Start = Previous ? Previous->Start : 0; // 最後に再取得した時点の登録数。
	if ( Start == INDEX_NONE )
	{
		return false;
	}
	for ( int32 Index = Passes.Num() - 1; Index >= 0; --Index )
	{
		const FPass& Pass = Passes[Index]; // 登録順と配置順は異なる場合がある。
		if ( Pass.Serial < Start )
		{
			continue;
		}
		bool bUsed = false; // 今の用途で一度は使われたか。
		VisitUses( Pass, [&]( uint64 Number, bool bIsBuffer, EAccess )
		{
			if ( Key == Number && bBuffer == bIsBuffer )
			{
				bUsed = true;
			}
		} );
		if ( !bUsed )
		{
			continue;
		}
		auto& History = Histories.FindOrAdd( Key ); // 返却に成功した資源だけ履歴を作る。
		History.Closed.Add( { Start, Passes.Num() } );
		History.Start = INDEX_NONE;
		return true;
	}
	return false;
}

bool CRenderGraphBuilder::ValidateLifetimes( FString* OutError ) const
{
	if ( !ImageLifetimes.Num() && !BufferLifetimes.Num() )
	{
		return true;
	}
	TMap<uint64, int32> ImageUses; // 実行順で直前に使った画像の世代に 1 を足した値。
	TMap<uint64, int32> BufferUses; // 0 はまだ使っていないことを示す。
	for ( const FPass& Pass : Passes )
	{
		bool bValid = true; // このパスの全資源について前の世代を読まないか。
		VisitUses( Pass, [&]( uint64 Key, bool bBuffer, EAccess Access )
		{
			const auto* History = ( bBuffer ? BufferLifetimes : ImageLifetimes ).Find( Key ); // 返却歴がない場合は通常の初期化検査に任せる。
			if ( !History )
			{
				return;
			}
			int32& Previous = ( bBuffer ? BufferUses : ImageUses ).FindOrAdd( Key ); // 世代は前にしか進めない。
			int32 Generation = Previous ? Previous - 1 : 0; // 終了済み区間の次が現在の用途。
			while ( Generation < History->Closed.Num() && Pass.Serial >= History->Closed[Generation].End )
			{
				++Generation;
			}
			const int32 First = Generation < History->Closed.Num() ? History->Closed[Generation].First : History->Start; // 返却中は使用を禁止する。
			if ( First == INDEX_NONE || Pass.Serial < First || ( Generation + 1 != Previous && Access != EAccess::Write ) )
			{
				bValid = false;
			}
			Previous = Generation + 1;
		} );
		if ( !bValid )
		{
			if ( OutError )
			{
				*OutError = FString::Printf( "%s: resource lifetime overlaps, has ended or needs a full write", *Pass.GetName() );
			}
			return false;
		}
	}
	return true;
}

bool CRenderGraphBuilder::SortByDependencies( FString* OutError )
{
	if ( bExecuting )
	{
		if ( OutError )
		{
			*OutError = "Cannot reorder a graph during execution.";
		}
		return false;
	}
	if ( Validate() ) // すでに成立する並びは、画像に表れない利用者の順序も含めて維持する。
	{
		if ( OutError )
		{
			OutError->Empty();
		}
		return true;
	}

	const int32 Count = Passes.Num(); // 登録上限 256 のため依存表は最大 64 KiB。
	TMap<uint64, TArray<FUse>> ImageUses; // 記録用グラフはアセット番号、直接実行は GPU 画像番号。
	TMap<uint64, TArray<FUse>> TransientUses; // 論理番号は外部のバッファ番号と区別する。
	TMap<uint64, TArray<FUse>> BufferUses; // 画像とバッファは同じ数値を持てる。
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		if ( Transients && Passes[Index].Compute )
		{
			for ( const auto& Slot : Passes[Index].Compute->Buffers )
			{
				if ( Slot.Transient.IsValid() )
				{
					TransientUses.FindOrAdd( Slot.Transient.Value ).Add( { Index, Slot.Access } );
				}
			}
		}
		VisitUses( Passes[Index], [&]( uint64 Key, bool bBuffer, EAccess Access )
		{
			( bBuffer ? BufferUses : ImageUses ).FindOrAdd( Key ).Add( { Index, Access } );
		} );
	}
	TArray<uint8> Edges; // 行のパスを列のパスより先に実行する場合だけ 1。
	Edges.Init( 0, Count * Count );
	// 再利用した場合は世代ごとに初期化を解決し、前の世代の全利用が終わるまで次の初期化を待つ。
	const auto OrderUses = [&]( const TArray<FUse>& Uses, const FLifetime* History, bool bInitialized )
	{
		if ( !History )
		{
			AddDependencies( Uses, bInitialized, Count, Edges );
			return;
		}
		TArray<FUse> Previous; // 一つ前の、利用がある世代。
		TArray<FUse> Current; // 同じ世代の中では通常の依存規則を使う。
		const auto OrderInterval = [&]( int32 First, int32 End )
		{
			Current.Reset();
			for ( const auto& Use : Uses )
			{
				const int32 Serial = Passes[Use.Index].Serial; // 配置を変えても所属する世代は変わらない。
				if ( Serial >= First && Serial < End )
				{
					Current.Add( Use );
				}
			}
			if ( Current.IsEmpty() )
			{
				return;
			}
			const int32 Writer = AddDependencies( Current, false, Count, Edges ); // 全面書き込みがない場合は最後の検査で拒否する。
			if ( Writer != INDEX_NONE )
			{
				for ( const auto& Use : Previous )
				{
					Edges[Use.Index * Count + Writer] = 1;
				}
			}
			Previous = MoveTemp( Current );
		};
		for ( const auto& Interval : History->Closed )
		{
			OrderInterval( Interval.First, Interval.End );
		}
		if ( History->Start != INDEX_NONE )
		{
			OrderInterval( History->Start, Count );
		}
	};
	for ( const auto& Pair : ImageUses )
	{
		const bool* Initial = Path == EPath::Draw ? Images.Find( static_cast<int32>( Pair.Key ) ) : Textures.Find( Pair.Key ); // 外部からの内容があれば先行する書き込みは不要。
		OrderUses( Pair.Value, ImageLifetimes.Find( Pair.Key ), Initial && *Initial );
	}
	for ( const auto& Pair : BufferUses )
	{
		const bool* Initial = Buffers.Find( Pair.Key ); // バッファの取り込み時点の状態。
		OrderUses( Pair.Value, BufferLifetimes.Find( Pair.Key ), Initial && *Initial );
	}
	for ( const auto& Pair : TransientUses )
	{
		AddDependencies( Pair.Value, false, Count, Edges );
	}
	TArray<int32> Pending; // 各パスが待つ先行パス数。選択済みは負にする。
	Pending.Init( 0, Count );
	for ( int32 Index = 0; Index < Edges.Num(); ++Index )
	{
		Pending[Index % Count] += Edges[Index];
	}
	TArray<int32> Order; // 実行可能なパスのうち登録位置が最も早いものを選ぶ。
	Order.Reserve( Count );
	while ( Order.Num() < Count )
	{
		int32 Next = 0; // 未選択で待ちのないパスを探す。
		while ( Next < Count && Pending[Next] != 0 )
		{
			++Next;
		}
		if ( Next == Count )
		{
			int32 Blocked = 0; // 循環または読み書きの衝突により先へ進めないパス。
			while ( Pending[Blocked] < 0 )
			{
				++Blocked;
			}
			if ( OutError )
			{
				*OutError = FString::Printf( "%s: blocked by a dependency cycle or conflicting access", *Passes[Blocked].GetName() );
			}
			return false;
		}
		Order.Add( Next );
		Pending[Next] = -1;
		for ( int32 To = 0; To < Count; ++To )
		{
			Pending[To] -= Edges[Next * Count + To];
		}
	}

	// 既存の検査で未登録・初期化漏れも確認する。失敗したらコールバックを複製せず元の位置へ戻す。
	TArray<FPass> Original = MoveTemp( Passes );
	Passes.Reserve( Count );
	for ( const int32 Index : Order )
	{
		Passes.Add( MoveTemp( Original[Index] ) );
	}
	if ( Validate( OutError ) )
	{
		InvalidateTransientBuffers();
		return true;
	}
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		Original[Order[Index]] = MoveTemp( Passes[Index] );
	}
	Passes = MoveTemp( Original );
	return false;
}
