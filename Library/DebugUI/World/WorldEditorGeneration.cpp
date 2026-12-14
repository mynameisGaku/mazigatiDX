// SPDX-License-Identifier: MIT
#include "WorldEditorInternal.h"

#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/World/Editor/WorldRegeneration.h"
#include "Library/Json/JsonObject.h"

namespace
{
	// 更新直後にもキャッシュを参照せず、ゲームのビルドが発行した最新の定義を読む。
	bool ReadInitial( const FWorldEditorState& State, FWorldDefinition& Initial )
	{
		NJson::CJsonObject File; // 手直ししたアセットとビルド結果を混同しない。
		TArray<FString> Warnings; // 修復による番号変更をそのまま差分に使わない。
		return !State.InitialWorldPath.IsEmpty() && File.LoadFromFile( State.InitialWorldPath ) && FWorldDefinition::FromJson( File.GetRoot(), Initial, &Warnings ) && Warnings.IsEmpty();
	}
}

bool NWorldEditorUI::NewWorldFromCode( FWorldEditorState& State )
{
	FWorldDefinition Initial; // ディスク上の生成結果。
	FWorldDefinition Editable; // 変更点を照合できるようにした編集用の複製。
	if ( State.Session.IsGizmoDragging() || !ReadInitial( State, Initial ) || !NWorldEdit::StartGenerated( Initial, Editable ) )
	{
		SetStatus( State, NEditorCulture::Text( "初期配置を読めません。ゲームをビルドしてください", "Build the game to publish its initial world" ), true );
		return false;
	}
	NDebugUI::NewWorld( State );
	State.Session.Document.BeginEdit() = MoveTemp( Editable );
	State.SaveAsPath.Empty();
	FrameAll( State );
	SetStatus( State, NEditorCulture::Text( "C++ から新規作成", "Created from C++" ) );
	return true;
}

bool NWorldEditorUI::PreviewRegeneration( FWorldEditorState& State )
{
	State.ProposedWorld.Reset();
	FWorldDefinition Initial; // 変更後のゲームが指定する新しい初期配置。
	if ( State.Session.IsGizmoDragging() || !ReadInitial( State, Initial ) )
	{
		SetStatus( State, NEditorCulture::Text( "初期配置を読めません", "Cannot read initial world" ), true );
		return false;
	}
	FWorldRegenerationReport Report; // 確定前にユーザーへ提示する差分。
	FString Error; // 固定番号や参照の衝突時は文書を維持する。
	auto Preview = MakeShared<FWorldDefinition>(); // 確認している間は編集履歴やファイルに触れない。
	const auto& Document = State.Session.Document; // 比較元の版も一緒に保持する。
	if ( !NWorldEdit::Regenerate( Document.Get(), Initial, *Preview, Report, Error ) )
	{
		SetStatus( State, Error, true );
		return false;
	}
	State.RegenerationSummary = FString::Printf( NEditorCulture::Text( "追加 %d　更新 %d　削除 %d　手編集を維持 %d", "Add %d   Update %d   Remove %d   Keep edits %d" ), Report.Added, Report.Updated, Report.Removed, Report.Preserved );
	State.RegenerationRevision = Document.GetRevision();
	State.ProposedWorld = MoveTemp( Preview );
	return true;
}

bool NWorldEditorUI::ApplyRegeneration( FWorldEditorState& State )
{
	auto& Session = State.Session; // 差分を一度の操作で取り消せるようにする。
	if ( !State.ProposedWorld || Session.IsGizmoDragging() || Session.Document.GetRevision() != State.RegenerationRevision )
	{
		State.ProposedWorld.Reset();
		SetStatus( State, NEditorCulture::Text( "配置が変更されました。再度比較してください", "World changed. Compare again." ), true );
		return false;
	}
	if ( State.ProposedWorld->ToJson() != Session.Document.Get().ToJson() )
	{
		Session.Document.BeginEdit() = MoveTemp( *State.ProposedWorld );
		Session.SyncSelection();
		State.MeshViews.Empty();
		State.ModelPreviews.Empty();
		State.EffectPreviews.Empty();
	}
	State.ProposedWorld.Reset();
	SetStatus( State, State.RegenerationSummary );
	return true;
}
