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
	void AddDependencies( const TArray<FUse>& Uses, bool bInitialized, int32 Count, TArray<uint8>& Edges )
	{
		int32 Writer = INDEX_NONE; // 初期内容がない場合は、最初の全面上書きで初期化する。
		if ( !bInitialized )
		{
			for ( const FUse& Use : Uses )
			{
				if ( Use.Access == EAccess::Write ) { Writer = Use.Index; break; }
			}
		}
		const int32 Initializer = Writer; // 既に先頭へ移した書き込みは二度扱わない。
		TArray<int32> Readers; // 次の書き込みより前に完了すべき読み取り。
		for ( const FUse& Use : Uses )
		{
			if ( Use.Index == Initializer && Use.Access == EAccess::Write ) { continue; }
			if ( Writer != INDEX_NONE ) { Edges[Writer * Count + Use.Index] = 1; }
			if ( Use.Access == EAccess::Read )
			{
				Readers.Add( Use.Index );
				continue;
			}
			for ( const int32 Reader : Readers ) { Edges[Reader * Count + Use.Index] = 1; }
			Readers.Reset();
			Writer = Use.Index;
		}
	}
}

bool CRenderGraphBuilder::SortByDependencies( FString* OutError )
{
	if ( bExecuting )
	{
		if ( OutError ) { *OutError = "Cannot reorder a graph during execution."; }
		return false;
	}
	if ( Validate() ) // すでに成立する並びは、画像に表れない利用者の順序も含めて維持する。
	{
		if ( OutError ) { OutError->Empty(); }
		return true;
	}

	const int32 Count = Passes.Num(); // 登録上限 256 のため依存表は最大 64 KiB。
	TMap<uint64, TArray<FUse>> ImageUses; // 記録用グラフはアセット番号、直接実行は GPU 画像番号。
	TMap<uint64, TArray<FUse>> BufferUses; // 画像とバッファは同じ数値を持てる。
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		const FPass& Pass = Passes[Index]; // 描画の種類ごとに同じ三種類の用途へ変換する。
		const auto UseTexture = [&]( uint64 Key, EAccess Access ) { ImageUses.FindOrAdd( Key ).Add( { Index, Access } ); };
		if ( Pass.Compute )
		{
			for ( const auto& Slot : Pass.Compute->Buffers ) { BufferUses.FindOrAdd( Slot.Resource.Value ).Add( { Index, Slot.Access } ); }
			for ( const auto& Slot : Pass.Compute->Textures )
			{
				if ( Path != EPath::Draw ) { UseTexture( Slot.Resource.Value, Slot.Access ); }
				else if ( const int32* Image = ComputeImages.Find( Slot.Resource.Value ) ) { UseTexture( *Image, Slot.Access ); }
			}
		}
		else if ( Pass.Draw )
		{
			for ( const auto Image : Pass.DrawDesc.Reads ) { UseTexture( Image.Value, EAccess::Read ); }
			for ( const auto Image : Pass.DrawDesc.Writes ) { UseTexture( Image.Value, EAccess::Write ); }
			for ( const auto Image : Pass.DrawDesc.Loads ) { UseTexture( Image.Value, EAccess::ReadWrite ); }
		}
		else if ( Pass.CopySource.IsValid() )
		{
			UseTexture( Pass.CopySource.Value, EAccess::Read );
			UseTexture( Pass.CopyDestination.Value, EAccess::Write );
		}
		else
		{
			for ( const auto Image : Pass.Desc.Reads ) { UseTexture( Image.Value, EAccess::Read ); }
			for ( const auto& Color : Pass.Desc.Colors ) { UseTexture( Color.Target.Value, Color.bClear ? EAccess::Write : EAccess::ReadWrite ); }
			if ( Pass.Desc.Depth.IsValid() ) { UseTexture( Pass.Desc.Depth.Value, Pass.Desc.bClearDepth ? EAccess::Write : EAccess::ReadWrite ); }
		}
	}
	TArray<uint8> Edges; // 行のパスを列のパスより先に実行する場合だけ 1。
	Edges.Init( 0, Count * Count );
	for ( const auto& Pair : ImageUses )
	{
		const bool* Initial = Path == EPath::Draw ? Images.Find( static_cast<int32>( Pair.Key ) ) : Textures.Find( Pair.Key ); // 外部からの内容があれば先行する書き込みは不要。
		AddDependencies( Pair.Value, Initial && *Initial, Count, Edges );
	}
	for ( const auto& Pair : BufferUses )
	{
		const bool* Initial = Buffers.Find( Pair.Key ); // バッファの取り込み時点の状態。
		AddDependencies( Pair.Value, Initial && *Initial, Count, Edges );
	}
	TArray<int32> Pending; // 各パスが待つ先行パス数。選択済みは負にする。
	Pending.Init( 0, Count );
	for ( int32 Index = 0; Index < Edges.Num(); ++Index ) { Pending[Index % Count] += Edges[Index]; }
	TArray<int32> Order; // 実行可能なパスのうち登録位置が最も早いものを選ぶ。
	Order.Reserve( Count );
	while ( Order.Num() < Count )
	{
		int32 Next = 0; // 未選択で待ちのないパスを探す。
		while ( Next < Count && Pending[Next] != 0 ) { ++Next; }
		if ( Next == Count )
		{
			int32 Blocked = 0; // 循環または読み書きの衝突により先へ進めないパス。
			while ( Pending[Blocked] < 0 ) { ++Blocked; }
			if ( OutError ) { *OutError = FString::Printf( "%s: blocked by a dependency cycle or conflicting access", *Passes[Blocked].GetName() ); }
			return false;
		}
		Order.Add( Next );
		Pending[Next] = -1;
		for ( int32 To = 0; To < Count; ++To ) { Pending[To] -= Edges[Next * Count + To]; }
	}

	// 既存の検査で未登録・初期化漏れも確認する。失敗したらコールバックを複製せず元の位置へ戻す。
	TArray<FPass> Original = MoveTemp( Passes );
	Passes.Reserve( Count );
	for ( const int32 Index : Order ) { Passes.Add( MoveTemp( Original[Index] ) ); }
	if ( Validate( OutError ) ) { return true; }
	for ( int32 Index = 0; Index < Count; ++Index ) { Original[Order[Index]] = MoveTemp( Passes[Index] ); }
	Passes = MoveTemp( Original );
	return false;
}
