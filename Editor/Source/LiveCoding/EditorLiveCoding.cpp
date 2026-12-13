// SPDX-License-Identifier: MIT
#include "EditorLiveCoding.h"

#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/World/WorldEditor.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/World/Definition/WorldEdit.h"
#include "Library/Math/MathUtils.h"

bool CEditorLiveCoding::Compile( const FString& ProjectRoot )
{
	return Host.Compile( ProjectRoot );
}

FString CEditorLiveCoding::GetStatus() const
{
	using NEditorCulture::Text;
	if ( IsBuilding() )
	{
		return Text( "C++ ビルド中", "Building C++" );
	}
	if ( Host.HasFailed() )
	{
		return IsLoaded() ? Text( "C++ 失敗・旧版を使用中", "C++ failed, previous version active" ) : Text( "C++ ビルド失敗", "C++ build failed" );
	}
	return IsLoaded() ? FString::Printf( "C++  #%d   %s", Host.GetGeneration(), *Caption ) : FString();
}

void CEditorLiveCoding::RequestRun()
{
	bRun = IsLoaded() && !IsBuilding();
}

void CEditorLiveCoding::Tick( FWorldEditorState& World, float32 DeltaSeconds )
{
	if ( !IsLoaded() && !IsBuilding() )
	{
		return;
	}
	const bool bWasBuilding = IsBuilding(); // 完了時だけエディターに結果を通知する。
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
	const bool bUpdated = Host.Tick( Frame ); // 初回ビルドに失敗した場合は更新されない。
	Frame.Status[sizeof( Frame.Status ) - 1] = 0;
	if ( Caption != Frame.Status )
	{
		Caption = Frame.Status;
	}
	if ( bWasBuilding && !IsBuilding() )
	{
		NWorldEditorUI::SetStatus( World, GetStatus(), Host.HasFailed() );
	}
	if ( bUpdated && bAllowEdit && Frame.bApplyPosition && NMath::IsFinite( Frame.Position[0] ) && NMath::IsFinite( Frame.Position[1] ) && NMath::IsFinite( Frame.Position[2] ) )
	{
		NWorldEdit::EditObject( Session.Document, Id )->Transform.Position = FVector3( Frame.Position[0], Frame.Position[1], Frame.Position[2] );
		NWorldEditorUI::SetStatus( World, GetStatus() );
	}
}

void CEditorLiveCoding::Shutdown()
{
	bRun = false;
	Host.Shutdown();
	Caption.Empty();
}
