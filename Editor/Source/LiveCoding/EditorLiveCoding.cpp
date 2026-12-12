// SPDX-License-Identifier: MIT
#include "EditorLiveCoding.h"

#include "Library/Core/Log/Log.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditor.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/World/Definition/WorldEdit.h"
#include "Library/Math/MathUtils.h"
#include "Library/Platform/System/FileSystem.h"

DEFINE_LOG_CATEGORY_STATIC( LogLiveCoding, Log )

CEditorLiveCoding::~CEditorLiveCoding()
{
	Shutdown();
}

bool CEditorLiveCoding::Compile( const FString& ProjectRoot )
{
	if ( bBuilding || ProjectRoot.IsEmpty() )
	{
		return false;
	}
	// プロジェクトから任意のスクリプトを拾わず、エディターをビルドしたツリーのツールを使う。
	const FString Script = NFileSystem::GetFullPath( NFileSystem::GetExecutableDirectory() / "../../Tools/BuildLiveModule.ps1" ); // x64/構成/Editor.exe が基準。
	const FString Root = NFileSystem::GetFullPath( ProjectRoot ); // --assets で選んだゲームのルート。
	Directory.Empty();
	bFailed = true;
	if ( !NFileSystem::FileExists( Script ) || !NFileSystem::DirectoryExists( Root / "LiveCoding" ) )
	{
		LOG( LogLiveCoding, Warning, "Missing LiveCoding sources or editor tools: %s, %s", *Root, *Script );
		return false;
	}
	Directory = Root / "Saved/LiveCoding" / FString::Printf( "%lld", static_cast<long long>( NPlatformTime::GetTicks() ) );
	const int32 Candidate = Active == 0 ? 1 : 0; // ビルド中も旧世代の更新を続ける。
	bBuilding = !NFileSystem::DirectoryExists( Directory ) && NFileSystem::EnsureDirectory( Directory ) && Slots[Candidate].StartBuild( Script, Root, Directory );
	bFailed = !bBuilding;
	if ( bFailed )
	{
		LOG( LogLiveCoding, Warning, "Could not start C++ build (%u): %s", Slots[Candidate].GetLastErrorCode(), *Directory );
	}
	return bBuilding;
}

FString CEditorLiveCoding::GetLogPath() const
{
	return Directory.IsEmpty() ? FString() : Directory / "Build.log";
}

FString CEditorLiveCoding::GetStatus() const
{
	using NEditorCulture::Text;
	if ( bBuilding )
	{
		return Text( "C++ ビルド中", "Building C++" );
	}
	if ( bFailed )
	{
		return IsLoaded() ? Text( "C++ 失敗・旧版を使用中", "C++ failed, previous version active" ) : Text( "C++ ビルド失敗", "C++ build failed" );
	}
	return IsLoaded() ? FString::Printf( "C++  #%d   %s", Generation, *Caption ) : FString();
}

void CEditorLiveCoding::ReleaseActive()
{
	if ( !IsLoaded() )
	{
		return;
	}
	if ( API->Shutdown )
	{
		API->Shutdown( Values );
	}
	API = nullptr;
	Slots[Active].Unload();
	Active = INDEX_NONE;
}

bool CEditorLiveCoding::Activate( int32 Slot )
{
	CWindowsLiveModule& Candidate = Slots[Slot]; // 使用中の DLL とは別のファイルを読み込む。
	if ( !Candidate.Load( Directory / "ProjectModule.dll" ) )
	{
		return false;
	}
	const auto Query = reinterpret_cast<FGetLiveModuleAPI>( Candidate.FindExport( "GetLiveModuleAPI" ) ); // 宣言のないモジュールを拒否する。
	const FLiveModuleAPI* Next = Query ? Query() : nullptr; // 新しい関数表は DLL の生存中だけ参照可能。
	if ( Next == nullptr || Next->InterfaceVersion != FLiveModuleAPI::Version || Next->ByteSize != sizeof( FLiveModuleAPI ) || !Next->Prepare || !Next->Update )
	{
		Candidate.Unload();
		return false;
	}
	double Pending[FLiveModuleAPI::Capacity]{}; // 失敗時に旧版の値を変えないための作業用。
	const bool bRestore = API && Next->StateVersion == API->StateVersion; // データの意味が違う場合は初期化する。
	if ( bRestore )
	{
		for ( unsigned Index = 0; Index < FLiveModuleAPI::Capacity; ++Index )
		{
			Pending[Index] = Values[Index];
		}
	}
	if ( !Next->Prepare( Pending, bRestore ) )
	{
		Candidate.Unload();
		return false;
	}
	ReleaseActive();
	for ( unsigned Index = 0; Index < FLiveModuleAPI::Capacity; ++Index )
	{
		Values[Index] = Pending[Index];
	}
	API = Next;
	Active = Slot;
	++Generation;
	return true;
}

void CEditorLiveCoding::RequestRun()
{
	bRun = IsLoaded() && !bBuilding;
}

void CEditorLiveCoding::Tick( FWorldEditorState& World, float32 DeltaSeconds )
{
	const int32 Candidate = Active == 0 ? 1 : 0; // 記録中の描画や入力処理の途中では切り替えない。
	bool bBuilt = false; // 子プロセスが成功した場合にだけ DLL を開く。
	if ( bBuilding && Slots[Candidate].PollBuild( bBuilt ) )
	{
		bBuilding = false;
		bFailed = !( bBuilt && Activate( Candidate ) );
		NWorldEditorUI::SetStatus( World, GetStatus(), bFailed );
		LOG( LogLiveCoding, Log, "%s  %s", *GetStatus(), *GetLogPath() );
	}
	if ( !IsLoaded() )
	{
		return;
	}
	auto& Session = World.Session; // ワールドや選択を DLL に所有させない。
	const int32 Id = Session.GetPrimary(); // 編集先は実行したときに選択されている物に限定する。
	const FWorldObject* Selected = Session.Document.Get().FindObject( Id ); // 何も選ばずにビルドしてもよい。
	FLiveModuleFrame Frame; // ポインターを次のフレームへ持ち越さない。
	Frame.DeltaSeconds = DeltaSeconds;
	Frame.bRun = bRun && Selected && !Session.IsMeshEditing() && !World.HiddenInEditor.Contains( Id );
	bRun = false;
	if ( Selected )
	{
		Frame.SelectedId = Id;
		Frame.Position[0] = Selected->Transform.Position.x;
		Frame.Position[1] = Selected->Transform.Position.y;
		Frame.Position[2] = Selected->Transform.Position.z;
	}
	const bool bAllowEdit = Frame.bRun; // DLL からの書き換えでは操作を許可しない。
	API->Update( Values, &Frame );
	Frame.Status[sizeof( Frame.Status ) - 1] = 0;
	if ( Caption != Frame.Status )
	{
		Caption = Frame.Status;
	}
	if ( bAllowEdit && Frame.bApplyPosition && NMath::IsFinite( Frame.Position[0] ) && NMath::IsFinite( Frame.Position[1] ) && NMath::IsFinite( Frame.Position[2] ) )
	{
		NWorldEdit::EditObject( Session.Document, Id )->Transform.Position = FVector3( Frame.Position[0], Frame.Position[1], Frame.Position[2] );
		NWorldEditorUI::SetStatus( World, GetStatus() );
	}
}

void CEditorLiveCoding::Shutdown()
{
	bRun = false;
	bBuilding = false;
	bFailed = false;
	ReleaseActive();
	Caption.Empty();
}
