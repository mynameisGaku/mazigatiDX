// SPDX-License-Identifier: MIT
#pragma once

template<typename TInputs>
uint64 TRenderPassDelegate<TInputs>::Add( Callback Handler )
{
	if ( !IsInGameThread() || !Handler || !NextHandle )
	{
		return 0;
	}
	const uint64 Handle = NextHandle++; // 配列中の位置が変わっても同じ番号で解除できる。
	Entries.Add( { Handle, MakeShared<Callback>( MoveTemp( Handler ) ) } );
	return Handle;
}

template<typename TInputs>
bool TRenderPassDelegate<TInputs>::Remove( uint64 Handle )
{
	if ( !IsInGameThread() || !Handle )
	{
		return false;
	}
	for ( int32 Index = 0; Index < Entries.Num(); ++Index )
	{
		if ( Entries[Index].Handle != Handle )
		{
			continue;
		}
		Entries.RemoveAt( Index );
		return true;
	}
	return false;
}

template<typename TInputs>
bool TRenderPassDelegate<TInputs>::IsBound() const
{
	return IsInGameThread() && !Entries.IsEmpty();
}

template<typename TInputs>
bool TRenderPassDelegate<TInputs>::Broadcast( CRenderGraphBuilder& Graph, const TInputs& Inputs ) const
{
	if ( !IsInGameThread() )
	{
		return false;
	}
	if ( Entries.IsEmpty() )
	{
		return true;
	}
	const uint64 Last = Entries.Last().Handle; // 呼び出し中に追加された番号は対象外。
	uint64 Previous = 0; // 解除による詰め直しを考慮して番号順に進める。
	for ( int32 Index = 0; Index < Entries.Num(); )
	{
		const uint64 Handle = Entries[Index].Handle; // 呼び出し後は配列の参照を使わない。
		if ( Handle > Last )
		{
			break;
		}
		if ( Handle <= Previous )
		{
			++Index;
			continue;
		}
		const auto Handler = Entries[Index].Handler; // 登録者が自分を外しても処理を保持する。
		Previous = Handle;
		if ( !( *Handler )( Graph, Inputs ) )
		{
			return false;
		}
		if ( Index >= Entries.Num() || Entries[Index].Handle != Handle )
		{
			Index = 0;
		}
		else
		{
			++Index;
		}
	}
	return true;
}

template<typename TInputs>
void TRenderPassDelegate<TInputs>::Clear()
{
	if ( IsInGameThread() )
	{
		Entries.Reset();
	}
}
