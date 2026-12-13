// SPDX-License-Identifier: MIT
#pragma once

template<typename TFrame>
bool TLiveModuleHost<TFrame>::TryAdopt( TUniquePtr<ILiveModule> Candidate )
{
	if ( !Candidate )
	{
		return false;
	}
	using FQuery = const FAPI* ( * )() noexcept; // このホスト専用の入口。
	const auto Query = reinterpret_cast<FQuery>( Candidate->FindExport( TFrame::EntryPoint ) ); // 別用途の関数は呼び出さない。
	const FAPI* Next = Query ? Query() : nullptr; // 候補の寿命を超えて保持しない。
	if ( !Next || Next->InterfaceVersion != FAPI::Version || Next->ByteSize != sizeof( FAPI ) || !Next->Prepare || !Next->Update )
	{
		return false;
	}

	double Pending[FAPI::Capacity]{}; // 移行と準備の双方が成功するまでは旧版の状態を更新しない。
	bool bRestored = false; // 初回または変換関数がない別の版では初期化する。
	if ( API && API->StateVersion == Next->StateVersion )
	{
		for ( unsigned Index = 0; Index < FAPI::Capacity; ++Index )
		{
			Pending[Index] = Values[Index];
		}
		bRestored = true;
	}
	else if ( API )
	{
		const auto Migrate = reinterpret_cast<FMigrateLiveModuleState>( Candidate->FindExport( TFrame::Migration ) ); // 変換は新しい世代が担当する。
		if ( Migrate )
		{
			if ( !Migrate( API->StateVersion, Values, Pending ) )
			{
				return false;
			}
			bRestored = true;
		}
	}
	if ( !Next->Prepare( Pending, bRestored ) )
	{
		return false;
	}
	ReleaseActive();
	for ( unsigned Index = 0; Index < FAPI::Capacity; ++Index )
	{
		Values[Index] = Pending[Index];
	}
	Active = MoveTemp( Candidate );
	API = Next;
	++Generation;
	return true;
}

template<typename TFrame>
bool TLiveModuleHost<TFrame>::Tick( TFrame& Frame )
{
	TUniquePtr<ILiveModule> Candidate; // 本フレームでビルドが終了したときだけ受け取る。
	if ( Build.Poll( Candidate ) )
	{
		const bool bApplied = TryAdopt( MoveTemp( Candidate ) ); // 失敗したフレームでも旧版の更新は継続する。
		Build.Report( bApplied, Generation );
	}
	if ( !API )
	{
		return false;
	}
	API->Update( Values, &Frame );
	return true;
}

template<typename TFrame>
void TLiveModuleHost<TFrame>::ReleaseActive()
{
	if ( API && API->Shutdown )
	{
		API->Shutdown( Values );
	}
	API = nullptr;
	Active.Reset();
}

template<typename TFrame>
void TLiveModuleHost<TFrame>::Shutdown()
{
	Build.Shutdown();
	ReleaseActive();
}
