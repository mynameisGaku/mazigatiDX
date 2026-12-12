// SPDX-License-Identifier: MIT
#include "RenderPassDelegate.h"

#include "Library/Core/Thread/GameThread.h"

uint64 CRenderPassDelegate::Add( ModelSceneGraphSetup Handler )
{
	if ( !IsInGameThread() || !Handler || !NextHandle ) { return 0; }
	const uint64 Handle = NextHandle++; // 配列中の位置が変わっても同じ番号で解除できる。
	Entries.Add( { Handle, MakeShared<ModelSceneGraphSetup>( MoveTemp( Handler ) ) } );
	return Handle;
}

bool CRenderPassDelegate::Remove( uint64 Handle )
{
	if ( !IsInGameThread() || !Handle ) { return false; }
	for ( int32 Index = 0; Index < Entries.Num(); ++Index )
	{
		if ( Entries[Index].Handle != Handle ) { continue; }
		Entries.RemoveAt( Index );
		return true;
	}
	return false;
}

bool CRenderPassDelegate::IsBound() const
{
	return IsInGameThread() && !Entries.IsEmpty();
}

bool CRenderPassDelegate::Broadcast( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Inputs ) const
{
	if ( !IsInGameThread() ) { return false; }
	if ( Entries.IsEmpty() ) { return true; }
	const uint64 Last = Entries.Last().Handle; // 呼び出し中に追加された番号は対象外。
	uint64 Previous = 0; // 解除による詰め直しを考慮して番号順に進める。
	for ( int32 Index = 0; Index < Entries.Num(); )
	{
		const uint64 Handle = Entries[Index].Handle; // 呼び出し後は配列の参照を使わない。
		if ( Handle > Last ) { break; }
		if ( Handle <= Previous ) { ++Index; continue; }
		const auto Handler = Entries[Index].Handler; // 登録者が自分を外しても処理を保持する。
		Previous = Handle;
		if ( !( *Handler )( Graph, Inputs ) ) { return false; }
		if ( Index >= Entries.Num() || Entries[Index].Handle != Handle ) { Index = 0; }
		else { ++Index; }
	}
	return true;
}

void CRenderPassDelegate::Clear()
{
	if ( IsInGameThread() ) { Entries.Reset(); }
}
