// SPDX-License-Identifier: MIT
#include "EditorExitConfirmation.h"

#include "Library/Core/Interfaces/Platform/IPlatform.h"
#include "Library/DebugUI/Asset/AssetTools.h"
#include "Library/DebugUI/Asset/UnsavedDocuments.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "VendorModules/ImGui/imgui.h"

namespace
{
	// 確認の一覧に出す画面の名前。
	const char* GetDocumentName( EEditorDocument Kind )
	{
		using NEditorCulture::Text;
		switch ( Kind )
		{
		case EEditorDocument::World: return Text( "ワールド", "World" );
		case EEditorDocument::SpriteSheet: return Text( "スプライトシート", "Sprite sheet" );
		case EEditorDocument::ModelAnimation: return Text( "モデルアニメーション", "Model animation" );
		case EEditorDocument::Effect: return Text( "エフェクト", "Effect" );
		case EEditorDocument::Material: return Text( "マテリアル", "Material" );
		case EEditorDocument::Sound: return Text( "サウンド", "Sound" );
		case EEditorDocument::Blackboard: return Text( "ブラックボード", "Blackboard" );
		case EEditorDocument::StateMachine: return Text( "ステートマシン", "State machine" );
		case EEditorDocument::BehaviorTree: return Text( "ビヘイビアツリー", "Behavior tree" );
		}
		return "";
	}
}

void CEditorExitConfirmation::Draw( IPlatform& Platform, FAssetToolsState& Tools )
{
	// 画面を描けない起動では呼ばれないので、閉じる操作が保留のまま残ることはない。
	Platform.SetCloseConfirmationEnabled( true );
	const char* Title = NEditorCulture::Text( "終了の確認###ExitConfirmation", "Quit editor###ExitConfirmation" ); // 言語を変えても同じ画面。
	if ( Platform.TakeCloseRequest() && Phase == EPhase::Idle )
	{
		ImGui::SetWindowFocus( nullptr ); // 入力中の値を確定させ、次のフレームで未保存を調べる。
		Phase = EPhase::Requested;
		return;
	}
	if ( Phase == EPhase::Requested )
	{
		if ( NDebugUI::CollectUnsavedDocuments( Tools ).IsEmpty() )
		{
			Phase = EPhase::Idle;
			Platform.RequestExit();
			return;
		}
		bSaveFailed = false;
		Phase = EPhase::Confirming;
		ImGui::OpenPopup( Title );
	}
	if ( Phase == EPhase::Confirming )
	{
		DrawDialog( Platform, Tools, Title );
	}
}

void CEditorExitConfirmation::DrawDialog( IPlatform& Platform, FAssetToolsState& Tools, const char* Title )
{
	using NEditorCulture::Text;
	ImGui::SetNextWindowPos( ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, ImVec2( 0.5f, 0.5f ) );
	if ( !ImGui::BeginPopupModal( Title, nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
	{
		Phase = EPhase::Idle; // ほかの確認画面に置き換わったときは、終了を取りやめる。
		return;
	}

	const TArray<FUnsavedDocument> Documents = NDebugUI::CollectUnsavedDocuments( Tools ); // 保存できた文書は一覧から消える。
	bool bNeedsPath = false; // ここからは保存できない文書があるか。
	ImGui::TextUnformatted( Text( "保存していない変更があります。", "You have unsaved changes." ) );
	ImGui::Separator();
	for ( const FUnsavedDocument& Document : Documents )
	{
		bNeedsPath |= Document.SavePath.IsEmpty();
		ImGui::BulletText( "%s    %s", GetDocumentName( Document.Kind ), Document.SavePath.IsEmpty() ? Text( "（保存先が未指定）", "(no file name)" ) : UI_TEXT( Document.SavePath ) );
		const FString& Status = NDebugUI::GetDocumentStatus( Tools, Document.Kind ); // 保存を試した後だけ理由を見せる。
		if ( bSaveFailed && !Document.SavePath.IsEmpty() && !Status.IsEmpty() )
		{
			ImGui::Indent();
			ImGui::TextDisabled( "%s", UI_TEXT( Status ) );
			ImGui::Unindent();
		}
	}
	if ( bNeedsPath )
	{
		ImGui::Separator();
		ImGui::TextUnformatted( Text( "保存先が未指定の変更は、キャンセルして各画面で名前を付けて保存してください。", "Cancel and use Save As for documents without a file name." ) );
	}
	ImGui::Separator();

	const bool bSave = ImGui::Button( Text( "保存して終了", "Save and quit" ) );
	ImGui::SameLine();
	const bool bDiscard = ImGui::Button( Text( "保存せずに終了", "Quit without saving" ) );
	ImGui::SameLine();
	const bool bCancel = ImGui::Button( Text( "キャンセル", "Cancel" ) ) || ImGui::IsKeyPressed( ImGuiKey_Escape, false );

	bool bExit = bDiscard; // すべて保存できた場合も終了する。
	if ( bSave )
	{
		for ( const FUnsavedDocument& Document : Documents )
		{
			if ( !Document.SavePath.IsEmpty() )
			{
				NDebugUI::SaveUnsavedDocument( Tools, Document.Kind );
			}
		}
		bExit = NDebugUI::CollectUnsavedDocuments( Tools ).IsEmpty();
		bSaveFailed = !bExit;
	}
	if ( bCancel )
	{
		// 保存を済ませられるように、ここで保存できなかった文書の画面を開く。
		for ( const FUnsavedDocument& Document : Documents )
		{
			if ( bSaveFailed || Document.SavePath.IsEmpty() )
			{
				NDebugUI::ShowDocumentWindow( Tools, Document.Kind );
			}
		}
	}
	if ( bExit || bCancel )
	{
		Phase = EPhase::Idle;
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
	if ( bExit )
	{
		Platform.RequestExit();
	}
}
