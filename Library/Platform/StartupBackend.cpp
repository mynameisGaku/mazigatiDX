// SPDX-License-Identifier: MIT
#include "StartupBackend.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Core/Thread/Atomic.h"
#include "Library/Platform/System/CommandLine.h"

namespace
{
	thread_local const CStartupBackend* Owner = nullptr; // 同じ起動スレッドの入れ子だけが公開中の選択を借りられる。
	// 描画実装と描画品質はともに uint8。起動中の一組を一回の読み取りで公開する。
	constexpr int32 LookShift = 8; // 下位 8 ビットを実装の番号に使う。
	constexpr int32 BackendMask = ( 1 << LookShift ) - 1; // 描画品質を除く部分。
	TAtomic<int32> ActiveBackend{ INDEX_NONE }; // 起動していないときは両方とも未指定。

#if !MAZIGATI_BACKEND_IS_FIXED
	// 同じ引数の重複と値なしの指定を区別する。先頭の実行ファイル名は対象外。
	bool ReadOption( const TArray<FString>& Args, const FString& Key, TOptional<FString>& Out, FString& OutError )
	{
		const FString Prefix = Key + "="; // ほかの引数による前方一致を避ける。
		for ( int32 Index = 1; Index < Args.Num(); ++Index )
		{
			const auto& Argument = Args[Index]; // 引用符を除いた引数。
			if ( Argument != Key && !Argument.StartsWith( Prefix ) )
			{
				continue;
			}
			if ( Out.IsSet() || Argument.Len() <= Prefix.Len() )
			{
				OutError = FString::Printf( "Specify %s once with a value.", *Key );
				return false;
			}
			Out = Argument.Mid( Prefix.Len() );
		}
		return true;
	}
#endif
}

EPlatformBackend NBackendSelection::GetRequested()
{
	const int32 Active = ActiveBackend.Load(); // 全サブシステムが同じ起動先を使う。
	if ( Active != INDEX_NONE )
	{
		return static_cast<EPlatformBackend>( Active & BackendMask );
	}
#if MAZIGATI_BACKEND_IS_FIXED
	return GetAvailable()[0];
#else
	return GetRequested( NCommandLine::Get() );
#endif
}

ERenderLook CStartupBackend::GetProjectLook()
{
	const int32 Active = ActiveBackend.Load(); // エンジンの終了時に公開も終わる。
	return Active == INDEX_NONE ? ERenderLook::Compat : static_cast<ERenderLook>( Active >> LookShift );
}

CStartupBackend::~CStartupBackend()
{
	if ( Owner == this )
	{
		Owner = nullptr;
		ActiveBackend.Store( INDEX_NONE );
	}
}

bool CStartupBackend::Select( const FString& CommandLine, const FString& ProjectAPI, FString& OutError, ERenderLook ProjectLook, const FString& PreferredAPI )
{
	OutError = FString();
	if ( Source[0] )
	{
		OutError = "This startup already selected its graphics API.";
		return false;
	}
	const auto Available = NBackendSelection::GetAvailable(); // 組み込まれた実装に限って選択する。
	if ( Available.IsEmpty() )
	{
		OutError = "No backend is included in this build.";
		return false;
	}
	EPlatformBackend Selected = Available[0]; // 指定がなければ登録順に先頭の描画実装を使う。
	const char* Origin = "fixed at build time"; // 確定に成功した後だけ記録する。
#if !MAZIGATI_BACKEND_IS_FIXED
	const auto Args = NCommandLine::Split( CommandLine ); // プロジェクトを変えずに今回だけ指定する場合を優先する。
	TOptional<FString> Override; // 明示的な起動引数。
	TOptional<FString> Default; // ソリューションから起動する場合の既定値。
	if ( !ReadOption( Args, "--backend", Override, OutError ) || !ReadOption( Args, "--backend-default", Default, OutError ) )
	{
		return false;
	}
	const bool bAuto = ProjectAPI.Equals( "Auto", ESearchCase::IgnoreCase ); // 設定を省略したプロジェクトも Auto として扱う。
	const FString Name = Override.IsSet() ? Override.GetValue() : ( bAuto ? Default.Get( FString() ) : ProjectAPI ); // 優先順位の最も高い指定。
	Origin = Override.IsSet() ? "--backend" : ( !bAuto ? "Rendering.GraphicsAPI" : ( Default.IsSet() ? "--backend-default" : "Auto" ) );
	if ( Override.IsSet() || !bAuto || Default.IsSet() )
	{
		if ( !NBackendSelection::TryParse( Name, Selected ) || !NBackendSelection::IsAvailable( Selected ) )
		{
			FString Choices; // このビルドで使える候補だけを示す。
			for ( const auto Backend : Available )
			{
				if ( !Choices.IsEmpty() )
				{
					Choices += ", ";
				}
				Choices += NBackendSelection::GetName( Backend );
			}
			OutError = FString::Printf( "Invalid or unavailable graphics API '%s' from %s. Available: %s.", *Name, Origin, *Choices );
			return false;
		}
	}
	else if ( const auto* Preferred = Available.FindByPredicate( [&]( EPlatformBackend Backend ) { return PreferredAPI.Equals( NBackendSelection::GetName( Backend ), ESearchCase::IgnoreCase ); } ) )
	{
		Selected = *Preferred;
		Origin = "Auto (application preference)";
	}
	else if ( Selected == EPlatformBackend::Null )
	{
		OutError = "No graphics API is included. Use --backend=null for headless operation.";
		return false;
	}
#endif
	const int32 Choice = static_cast<int32>( Selected ) | ( static_cast<int32>( ProjectLook ) << LookShift ); // 初期化する全サービスが同じ一組を読む。
	int32 Previous = INDEX_NONE; // 別のゲームが起動中なら公開中の値を変えない。
	if ( !ActiveBackend.CompareExchangeStrong( Previous, Choice, EMemoryOrder::SequentiallyConsistent, EMemoryOrder::SequentiallyConsistent ) )
	{
		// 設定読み込みなどで Run のコールバックが入れ子になっても、親と同じ実装なら再利用できる。
		if ( Owner && ( Previous & BackendMask ) == static_cast<int32>( Selected ) )
		{
			Source = Origin;
			return true;
		}
		OutError = "A backend is already selected for a running engine.";
		return false;
	}
	Owner = this;
	Source = Origin;
	return true;
}
