// SPDX-License-Identifier: MIT
#include "LiveGameClassSubsystem.h"

#include "Library/Core/Interfaces/Input/IInput.h"
#include "Library/Core/Log/Log.h"
#include "Library/Core/Memory/AlignedAllocation.h"
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/CString.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"
#include "Library/Framework/Scene/Scene.h"
#include "Library/Json/JsonObject.h"
#include "Library/Platform/System/CommandLine.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Platform/System/LiveModule.h"
#include "Library/Platform/System/PlayProcess.h"
#include "Library/Platform/System/ProjectPaths.h"

DEFINE_LOG_CATEGORY_STATIC( LogLiveClasses, Log )
REGISTER_SUBSYSTEM( CLiveGameClassSubsystem )

// 本体と DLL が別のランタイムを使っても、フレームワークの配列は本体で確保する。
extern "C" void* MazigatiHostMalloc( usize Size, usize Alignment )
{
	return NAlignedAllocation::Malloc( Size, Alignment );
}

// 前の世代から残っている配列も本体で伸縮する。失敗時は元の領域を残す。
extern "C" void* MazigatiHostRealloc( void* Ptr, usize Size, usize Alignment )
{
	return NAlignedAllocation::Realloc( Ptr, Size, Alignment );
}

// DLL で文字列や描画バッファの寿命が終わった場合も本体の確保元へ返す。
extern "C" void MazigatiHostFree( void* Ptr )
{
	NAlignedAllocation::Free( Ptr );
}

// ゲームの更新と描画を行うスレッドでだけ設定する。
thread_local CLiveGameClassSubsystem* CLiveGameClassSubsystem::Current = nullptr;

bool CLiveGameClassSubsystem::ShouldCreateSubsystem( CGameInstance& GameInstance ) const
{
	if ( !FLiveGameClass::Head() || NCommandLine::HasFlag( "no-live-coding" ) || NCommandLine::GetValue( "selftest" ).IsSet() || NCString::Find( *NCommandLine::Get(), "--export-models" ) )
	{
		return false;
	}
	const FString Directory = NFileSystem::GetExecutableDirectory(); // 配布物にはビルドの記録と開発用ライブラリを含めない。
	const FString Base = Directory / NFileSystem::GetExecutableName(); // 実行中のゲームの名前だけを使う。
	const FString Root = FProjectPaths::GetBuildProjectRoot(); // 配布先ではゲームのソースを探さない。
	return !Root.IsEmpty() && NFileSystem::DirectoryExists( Root / "Source" ) && NFileSystem::FileExists( Base + ".live.json" ) && NFileSystem::FileExists( Base + ".live.lib" );
}

void CLiveGameClassSubsystem::Initialize( FSubsystemCollection& Collection )
{
	const FString Root = FProjectPaths::GetBuildProjectRoot(); // ビルド元は単体起動でも再生中でも同じ。
	Session = NLiveModule::OpenGameSession( NCommandLine::GetValue( "play-session" ).IsSet() ? NPlayProcess::LiveKey( Root ) : Root, true );
	if ( NCommandLine::HasFlag( "live-coding" ) )
	{
		Compile();
	}
}

bool CLiveGameClassSubsystem::Compile()
{
	if ( !IsInGameThread() || Build.IsBuilding() )
	{
		return false;
	}
	const FString Directory = NFileSystem::GetExecutableDirectory(); // 標準の出力先はゲームの Intermediate/Binaries/x64/構成。
	const FString Root = FProjectPaths::GetBuildProjectRoot(); // ゲーム側のソースを持つ場所。
	bRequested = true;
	const TOptional<FString> Override = NCommandLine::GetValue( "live-framework" ); // 開発環境を移動した場合だけ手動指定する。
	FString Framework = Override.Get( FString() ); // 本体をビルドしたフレームワークと同じツールを使う。
	if ( Framework.IsEmpty() )
	{
		NJson::CJsonObject Manifest; // プロジェクトを作成した場所や作業ディレクトリには依存しない。
		if ( Manifest.LoadFromFile( Directory / ( NFileSystem::GetExecutableName() + ".live.json" ) ) )
		{
			Framework = Manifest.GetValue<FString>( "FrameworkRoot" );
		}
	}
	return !Directory.IsEmpty() && Build.StartGameClasses( Root, Framework.IsEmpty() ? Root : Framework, NCommandLine::HasFlag( "live-coding-watch" ) );
}

void CLiveGameClassSubsystem::Tick( float32 DeltaTime )
{
	GAME_THREAD_ONLY();
	const IInput* Input = GetAppSubsystem<IInput>(); // 入力がない環境でも保存監視と反映を続ける。
	const bool bIDE = NLiveModule::IsIDECompileShortcutDown(); // エディターを使わずに開発ツールで押したときにも反映する。
	const bool bLocal = Input && Input->IsKeyPressed( EKey::F11 ) && ( Input->IsKeyDown( EKey::LeftControl ) || Input->IsKeyDown( EKey::RightControl ) ) && ( Input->IsKeyDown( EKey::LeftAlt ) || Input->IsKeyDown( EKey::RightAlt ) ); // ゲーム内の手動操作。
	const bool bEditor = Session && Session->TakeRequest(); // 進行中のコンパイルには重複要求をまとめる。
	if ( bLocal || ( bIDE && !bIDEChordDown ) || bEditor )
	{
		Compile();
		if ( bEditor )
		{
			Session->Report( Build.GetBuildId(), Build.IsBuilding() ? 0 : -1 );
		}
	}
	bIDEChordDown = bIDE;

	TUniquePtr<ILiveModule> Candidate; // 完了した世代は、この更新の先頭でしか採用しない。
	if ( Build.Poll( Candidate ) )
	{
		const bool bApplied = TryAdopt( MoveTemp( Candidate ) ); // 全クラスを同時に確定する。
		Build.Report( bApplied, Generation );
		if ( Session )
		{
			Session->Report( Build.GetBuildId(), bApplied ? Generation : -1 );
		}
		LOG( LogLiveClasses, Log, "Live classes %s #%d (%d): %s", bApplied ? "loaded" : "rejected", Generation, Classes.Num(), *Build.GetLogPath() );
	}
}

bool CLiveGameClassSubsystem::TryAdopt( TUniquePtr<ILiveModule> Candidate )
{
	if ( !Candidate )
	{
		return false;
	}
	using FGetClasses = const FLiveGameClass* ( * )( unsigned, unsigned, unsigned, unsigned ) noexcept; // 本体と DLL の境界。
	const auto Query = reinterpret_cast<FGetClasses>( Candidate->FindExport( "GetLiveGameClasses" ) ); // この世代が所有する登録リスト。
#if defined( _DEBUG )
	constexpr unsigned BuildMode = 1; // デバッグ構成。
#else
	constexpr unsigned BuildMode = 0; // リリース構成。
#endif
	const FLiveGameClass* First = Query ? Query( FLiveGameClass::Version, sizeof( FLiveGameClass ), sizeof( CGameObject ), BuildMode ) : nullptr; // 規約が異なると空。
	if ( !First )
	{
		LOG( LogLiveClasses, Warning, "Missing or incompatible class table. Rebuild the game." );
		return false;
	}

	TMap<const std::type_info*, const FLiveGameClass*> Pending; // 検証中の表。旧世代の参照は成功まで維持する。
	int32 Expected = 0; // 本体と同数のクラスが必要。
	for ( const FLiveGameClass* Host = FLiveGameClass::Head(); Host; Host = Host->Next )
	{
		++Expected;
	}
	for ( const FLiveGameClass* Entry = First; Entry; Entry = Entry->Next )
	{
		if ( !Entry->Type || !Entry->Tick || Pending.Num() >= Expected )
		{
			return false;
		}
		const FLiveGameClass* Host = FLiveGameClass::Head(); // 本体の型情報と名前で比較してから、検索には本体のアドレスを使う。
		while ( Host && *Host->Type != *Entry->Type )
		{
			Host = Host->Next;
		}
		if ( !Host || Host->BaseSize != Entry->BaseSize || Host->Size != Entry->Size || Host->Alignment != Entry->Alignment || Pending.Contains( Host->Type ) )
		{
			LOG( LogLiveClasses, Warning, "Class layout or registration changed. Rebuild the game." );
			return false;
		}
		// 登録の種類に応じた必須の処理と、使ってはいけない処理の両方を照合する。
		if ( ( Host->Draw != nullptr ) != ( Entry->Draw != nullptr ) || ( Host->CanTick != nullptr ) != ( Entry->CanTick != nullptr ) || ( Host->DrawScene != nullptr ) != ( Entry->DrawScene != nullptr ) )
		{
			LOG( LogLiveClasses, Warning, "Class callbacks changed. Rebuild the game." );
			return false;
		}
		Pending.Add( Host->Type, Entry );
	}
	if ( Pending.Num() != Expected )
	{
		LOG( LogLiveClasses, Warning, "Missing live class. Rebuild the game." );
		return false;
	}
	Classes = MoveTemp( Pending );
	Active = MoveTemp( Candidate );
	Current = this;
	++Generation;
	return true;
}

const FLiveGameClass* CLiveGameClassSubsystem::Find( const CGameObject& Owner, const CComponent* Component )
{
	if ( !Current || !Owner.GetScene() || Owner.GetScene()->GetGameInstance() != Current->GetGameInstance() || ( Component && Component->GetOwner() != &Owner ) )
	{
		return nullptr;
	}
	const auto* Entry = Current->Classes.Find( Component ? &typeid( *Component ) : &typeid( Owner ) ); // 未登録の派生型は従来の仮想関数を使う。
	return Entry ? *Entry : nullptr;
}

const FLiveGameClass* CLiveGameClassSubsystem::Find( const CScene& Scene )
{
	if ( !Current || Scene.GetGameInstance() != Current->GetGameInstance() )
	{
		return nullptr;
	}
	const auto* Entry = Current->Classes.Find( &typeid( Scene ) ); // 派生型への誤適用を防ぐ。
	return Entry ? *Entry : nullptr;
}

FString CLiveGameClassSubsystem::GetStatus() const
{
	const char* State = Build.IsBuilding() ? "Building" : Build.HasFailed() ? ( Active ? "Failed, previous active" : "Build failed" ) : "Active"; // 短い診断をゲーム画面に渡す。
	return FString::Printf( "Classes #%d   %s", Generation, State );
}

void CLiveGameClassSubsystem::Deinitialize()
{
	if ( Current == this )
	{
		Current = nullptr;
	}
	Classes.Empty();
	Session.Reset();
	Active.Reset();
	Build.Shutdown();
}
