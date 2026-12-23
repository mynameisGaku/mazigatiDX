#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Effect/EffectIssueText.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Asset/AssetBrowser.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/World/WorldEditorModelMaterialPanel.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/World/Editor/EditorOutliner.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"

//=============================================================================
// ワールドエディタのパネル（アセット・問題と設定）と、パネルの共通の始め方（アウトライナーは WorldEditorOutliner.cpp、インスペクターは WorldEditorInspector.cpp）
//   編集は NWorldEdit / CWorldEditorSession を呼ぶだけ。連続した変更（ドラッグ・文字入力）は、項目ごとに別のキーを渡して、1 回の編集にまとめる。
//=============================================================================
bool NWorldEditorUI::BeginPanel( FWorldEditorState& S, const char* Title, bool* pOpen, float32 X, float32 Y, float32 Width, float32 Height )
{
	NWorldEditorUI::SetNextWindowRect( X, Y, Width, Height );
	if ( !ImGui::Begin( Title, pOpen ) )
	{
		ImGui::End();
		return false;
	}
	if ( ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) )
	{
		S.bAnyPanelFocused = true;
	}
	return true;
}

FString NWorldEditorUI::ObjectLabel( const FWorldObject& Object )
{
	return Object.Name.IsEmpty() ? FString::Printf( NEditorCulture::Text( "無名 #%d", "Unnamed #%d" ), Object.Id ) : FString::Printf( "%s  #%d", *Object.Name, Object.Id );
}

void NWorldEditorUI::SectionTitle( const char* Text )
{
	ImGui::Spacing();
	ImGui::TextColored( ImVec4( 0.65f, 0.78f, 1.0f, 1.0f ), "%s", Text );
	ImGui::Separator();
}

//=============================================================================
// アセット
//=============================================================================
namespace
{
	struct FAssetRow
	{
		int32 Kind = 0;   // 1 モデル / 2 画像 / 3 音
		const FString* Path = nullptr;
	};
}

void NWorldEditorUI::DrawAssetBrowser( FWorldEditorState& S )
{
	if ( !BeginPanel( S, NEditorCulture::Text( "ワールドの素材###World Assets", "World Assets###World Assets" ), &S.bShowAssets, 0.01f, 0.67f, 0.29f, 0.31f ) )
	{
		return;
	}

	ImGui::SetNextItemWidth( 200.0f );
	NDebugUI::InputStringWithHint( "##AssetFilter", NEditorCulture::Text( "検索", "Search" ), S.AssetFilter );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "すべて", "All" ), &S.AssetKind, 0 );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "モデル", "Models" ), &S.AssetKind, 1 );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "画像", "Images" ), &S.AssetKind, 2 );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "サウンド", "Sounds" ), &S.AssetKind, 3 );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "ワールド", "Worlds" ), &S.AssetKind, 4 );
	ImGui::SameLine();
	ImGui::RadioButton( NEditorCulture::Text( "エフェクト", "Effects" ), &S.AssetKind, 5 );
	ImGui::SameLine();
	if ( ImGui::Button( NEditorCulture::Text( "更新", "Refresh" ) ) )
	{
		RescanFiles( S, true );
		S.ModelPreviews.Empty(); // asset cacheを消す前に専用model instanceを解放する
		if ( S.AssetInfo.IsValid() )
		{
			S.AssetInfo->Clear();
		}
		S.IssuesRevision = ~0u;
	}

	TArray<FAssetRow> Rows;
	const auto AddAll = [&]( const TArray<FString>& Files, int32 Kind )
	{
		if ( S.AssetKind != 0 && S.AssetKind != Kind )
		{
			return;
		}
		for ( const FString& File : Files )
		{
			if ( !S.AssetFilter.IsEmpty() && !File.Contains( S.AssetFilter, ESearchCase::IgnoreCase ) )
			{
				continue;
			}
			if ( Kind == 4 && NWorld::NormalizeAssetPath( File ) == NWorld::NormalizeAssetPath( S.Session.FilePath ) )
			{
				continue;   // 開いているワールド自身は、置けない（循環）
			}
			FAssetRow Row;
			Row.Kind = Kind;
			Row.Path = &File;
			Rows.Add( Row );
		}
	};
	AddAll( S.ModelFiles, 1 );
	AddAll( S.TextureFiles, 2 );
	AddAll( S.SoundFiles, 3 );
	AddAll( S.WorldFiles, 4 );
	AddAll( S.EffectFiles, 5 );

	ImGui::BeginChild( "##AssetList", ImVec2( 0.0f, 0.0f ), ImGuiChildFlags_Borders );
	if ( Rows.IsEmpty() )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "ファイルなし", "No files" ) );
	}
	ImGuiListClipper Clipper;
	Clipper.Begin( Rows.Num(), 22.0f );
	while ( Clipper.Step() )
	{
		for ( int32 i = Clipper.DisplayStart; i < Clipper.DisplayEnd; ++i )
		{
			const FAssetRow& Row = Rows[i];
			ImGui::PushID( i );
			static const char* const KindLetters[] = { "[?]", "[M]", "[I]", "[S]", "[W]", "[E]" };
			ImGui::TextDisabled( "%s", KindLetters[NMath::Clamp( Row.Kind, 0, 5 )] );
			ImGui::SameLine();
			if ( Row.Kind == 2 && S.AssetInfo.IsValid() )
			{
				if ( const TSharedPtr<CTexture> Texture = S.AssetInfo->GetTexture( *Row.Path ); Texture.IsValid() && Texture->GetHandle() >= 0 )
				{
					ImGui::Image( NDebugUI::GetImGuiTexture( Texture->GetHandle() ), ImVec2( 18.0f, 18.0f ) );
					ImGui::SameLine();
				}
			}
			ImGui::Selectable( UI_TEXT( *Row.Path ), false, ImGuiSelectableFlags_AllowDoubleClick );
			if ( ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
			{
				CreateAssetAtView( S, *Row.Path );
			}
			if ( ImGui::BeginDragDropSource( ImGuiDragDropFlags_SourceNoPreviewTooltip ) )
			{
				ImGui::SetDragDropPayload( NWorldEditorUI::AssetPayloadType, **Row.Path, static_cast<size_t>( Row.Path->Len() ) + 1 );
				ImGui::EndDragDropSource();
			}
			ImGui::PopID();
		}
	}
	ImGui::EndChild();
	ImGui::End();
}

//=============================================================================
// 問題と設定
//=============================================================================
FString NWorldEditorUI::GetIssueText( const FWorldIssue& Issue )
{
	const FString& Text = FString( NEditorCulture::Get() ) == "ja" && !Issue.JapaneseMessage.IsEmpty() ? Issue.JapaneseMessage : Issue.Message;
	// モデルとメッシュの問題は、材質効果の検証の文（保存形式の項目名を含む）を引用する
	const bool bQuotesEffect = Issue.Code == EWorldIssueCode::BadModel || Issue.Code == EWorldIssueCode::BadMesh;
	return bQuotesEffect ? NDebugUI::GetEffectIssueText( Text ) : Text;
}

namespace
{
	using FState = FWorldEditorState;
	using NWorldEditorUI::SectionTitle;

	void DrawIssuesTab( FState& S )
	{
		CWorldEditorSession& Session = S.Session;
		int32 NumErrors = 0, NumWarnings = 0;
		for ( const FWorldIssue& Issue : S.Issues )
		{
			( Issue.Severity == EWorldIssueSeverity::Error ? NumErrors : NumWarnings )++;
		}
		ImGui::TextColored( NumErrors > 0 ? ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ) : ImVec4( 0.6f, 0.9f, 0.6f, 1.0f ), NEditorCulture::Text( "エラー %d", "%d errors" ), NumErrors );
		ImGui::SameLine();
		ImGui::TextColored( NumWarnings > 0 ? ImVec4( 1.0f, 0.85f, 0.4f, 1.0f ) : ImVec4( 0.6f, 0.9f, 0.6f, 1.0f ), NEditorCulture::Text( "警告 %d", "%d warnings" ), NumWarnings );
		ImGui::SameLine();
		ImGui::Checkbox( NEditorCulture::Text( "警告を表示", "Show warnings" ), &S.bIssuesShowWarnings );

		ImGui::BeginChild( "##Issues", ImVec2( 0.0f, 0.0f ), ImGuiChildFlags_Borders );
		if ( S.Issues.IsEmpty() )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "問題なし", "No issues" ) );
		}
		for ( int32 i = 0; i < S.Issues.Num(); ++i )
		{
			const FWorldIssue& Issue = S.Issues[i];
			if ( Issue.Severity == EWorldIssueSeverity::Warning && !S.bIssuesShowWarnings )
			{
				continue;
			}
			ImGui::PushID( i );
			ImGui::PushStyleColor( ImGuiCol_Text, Issue.Severity == EWorldIssueSeverity::Error ? ImVec4( 1.0f, 0.55f, 0.45f, 1.0f ) : ImVec4( 1.0f, 0.85f, 0.4f, 1.0f ) );
			const char* Severity = Issue.Severity == EWorldIssueSeverity::Error ? NEditorCulture::Text( "エラー", "Error" ) : NEditorCulture::Text( "警告", "Warning" );
			const FString Where = Issue.ObjectId != WorldNoId ? FString::Printf( " #%d", Issue.ObjectId ) : FString();
			const FString Line = FString::Printf( "[%s]%s: %s", Severity, *Where, *NWorldEditorUI::GetIssueText( Issue ) );
			if ( ImGui::Selectable( *Line ) && Issue.ObjectId != WorldNoId )
			{
				Session.Select( Issue.ObjectId );
				Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
			}
			ImGui::PopStyleColor();
			ImGui::PopID();
		}
		ImGui::EndChild();
	}

	void DrawSettingsTab( FState& S )
	{
		CWorldEditorSession& Session = S.Session;
		const FWorldDefinition& World = Session.Document.Get();

		FString Name = World.Name;
		ImGui::SetNextItemWidth( 220.0f );
		if ( NDebugUI::InputStringWithHint( "##WorldName", NEditorCulture::Text( "ワールド名", "World name" ), Name ) )
		{
			Session.Document.BeginEdit( "World.Name" ).Name = Name;
		}
		ImGui::SameLine();
		ImGui::TextDisabled( NEditorCulture::Text( "形式 v%d  次の ID %d", "Format v%d  Next ID %d" ), World.Version, World.NextId );

		NWorldEditorUI::DrawEnvironmentSettings( S );

		// 集計: 何が剛体になるか、なぜか
		SectionTitle( NEditorCulture::Text( "当たり判定", "Collision summary" ) );
		const FWorldCollisionSummary Summary = NWorld::SummarizeCollision( World );
		ImGui::Text( NEditorCulture::Text( "配置 %d   コライダー %d", "Objects %d   Colliders %d" ), Summary.NumPlaced, Summary.NumWithCollider );
		ImGui::Text( NEditorCulture::Text( "有効 %d（トリガー %d、メッシュ %d）  無効 %d", "On %d  (triggers %d, meshes %d)  Off %d" ), Summary.NumEnabled, Summary.NumTriggers, Summary.NumMeshes, Summary.NumDisabled );
		ImGui::TextDisabled( NEditorCulture::Text( "個別 %d   タグ %d   既定 %d", "Object %d   Tag %d   Default %d" ), Summary.NumByOverride, Summary.NumByRule, Summary.NumByDefault );

		SectionTitle( NEditorCulture::Text( "タグ別の判定", "Tag rules" ) );
		const TArray<FWorldCollisionRule> Rules = World.Settings.CollisionRules;
		for ( int32 i = 0; i < Rules.Num(); ++i )
		{
			ImGui::PushID( i );
			int32 NumTagged = 0;
			for ( const FWorldObject& Object : World.Objects )
			{
				NumTagged += Object.HasTag( Rules[i].Tag ) ? 1 : 0;
			}

			ImGui::BeginDisabled( i == 0 );
			if ( ImGui::ArrowButton( "##Up", ImGuiDir_Up ) )
			{
				NWorldEdit::MoveCollisionRule( Session.Document, i, i - 1 );
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			ImGui::BeginDisabled( i == Rules.Num() - 1 );
			if ( ImGui::ArrowButton( "##Down", ImGuiDir_Down ) )
			{
				NWorldEdit::MoveCollisionRule( Session.Document, i, i + 1 );
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			FString Tag = Rules[i].Tag;
			ImGui::SetNextItemWidth( 130.0f );
			if ( NDebugUI::InputString( "##Tag", Tag ) )
			{
				Session.Document.BeginEdit( *FString::Printf( "Rule.Tag.%d", i ) ).Settings.CollisionRules[i].Tag = Tag;
			}
			ImGui::SameLine();
			int32 Collide = Rules[i].bCollide ? 1 : 0;
			ImGui::SetNextItemWidth( 120.0f );
			if ( ImGui::Combo( "##Collide", &Collide, NEditorCulture::Text( "無効\0有効\0", "Off\0On\0" ) ) )
			{
				Session.Document.BeginEdit().Settings.CollisionRules[i].bCollide = Collide != 0;
			}
			ImGui::SameLine();
			if ( ImGui::SmallButton( "x" ) )
			{
				NWorldEdit::RemoveCollisionRule( Session.Document, i );
				ImGui::PopID();
				break;
			}
			ImGui::SameLine();
			ImGui::TextDisabled( NEditorCulture::Text( "対象 %d   適用 %d", "%d tagged, %d applied" ), NumTagged, Summary.NumDecidedByRule.IsValidIndex( i ) ? Summary.NumDecidedByRule[i] : 0 );
			ImGui::SameLine();
			ImGui::BeginDisabled( NumTagged == 0 );
			if ( ImGui::SmallButton( NEditorCulture::Text( "選択", "Select" ) ) )
			{
				Session.SelectByTag( Rules[i].Tag );
			}
			ImGui::EndDisabled();
			ImGui::PopID();
		}
		if ( Rules.IsEmpty() )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "なし", "None" ) );
		}

		ImGui::SetNextItemWidth( 130.0f );
		const bool bEnter = NDebugUI::InputStringWithHint( "##NewRule", NEditorCulture::Text( "タグ", "Tag" ), S.NewRuleTag, ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::SameLine();
		if ( ( ImGui::Button( NEditorCulture::Text( "ルールを追加", "Add rule" ) ) || bEnter ) && !S.NewRuleTag.TrimStartAndEnd().IsEmpty() )
		{
			NWorldEdit::SetCollisionRule( Session.Document, S.NewRuleTag, false );
			S.NewRuleTag = FString();
		}
	}
}

void NWorldEditorUI::DrawIssuesPanel( FWorldEditorState& S )
{
	if ( !BeginPanel( S, NEditorCulture::Text( "問題###World Issues", "Issues###World Issues" ), &S.bShowIssues, 0.31f, 0.67f, 0.28f, 0.31f ) )
	{
		return;
	}
	if ( ImGui::BeginTabBar( "##IssuesTabs" ) )
	{
		if ( ImGui::BeginTabItem( NEditorCulture::Text( "問題", "Issues" ) ) )
		{
			DrawIssuesTab( S );
			ImGui::EndTabItem();
		}
		if ( ImGui::BeginTabItem( NEditorCulture::Text( "ワールド設定", "World settings" ) ) )
		{
			DrawSettingsTab( S );
			ImGui::EndTabItem();
		}
		ImGui::EndTabBar();
	}
	ImGui::End();
}

void NWorldEditorUI::DrawEnvironmentSettings( FWorldEditorState& S )
{
	using NEditorCulture::Text;
	auto& Document = S.Session.Document; // 操作中は同じ項目の変更を一つの履歴にまとめる。
	FWorldEnvironment Value = Document.Get().Settings.Environment; // 確定前の値。
	if ( ImGui::Checkbox( Text( "ワールドの環境設定", "World environment" ), &Value.bEnabled ) )
	{
		Document.BeginEdit().Settings.Environment = Value;
	}
	ImGui::BeginDisabled( !Value.bEnabled );
	const auto Adjust = [&]( const char* Key, const char* Label, float32& Field, float32 Minimum, float32 Maximum, const char* Format )
	{
		ImGui::SetNextItemWidth( 144.0f );
		if ( ImGui::SliderFloat( Label, &Field, Minimum, Maximum, Format, ImGuiSliderFlags_AlwaysClamp ) )
		{
			Document.BeginEdit( Key ).Settings.Environment = Value;
		}
	};
	ImGui::SeparatorText( Text( "太陽光", "Directional light" ) );
	Adjust( "Sun.Yaw", Text( "方位", "Azimuth" ), Value.SunYaw, -180.0f, 180.0f, "%.1f deg" );
	Adjust( "Sun.Elevation", Text( "高度", "Elevation" ), Value.SunElevation, 0.0f, 90.0f, "%.1f deg" );
	Adjust( "Sun.Lux", Text( "照度", "Illuminance" ), Value.SunLux, 0.0f, 200000.0f, "%.0f lx" );
	Adjust( "Sky.Light", Text( "天空光", "Sky light" ), Value.SkyLight, 0.0f, 1.0f, "%.2f" );
	ImGui::Separator();
	if ( ImGui::Checkbox( Text( "ポストプロセス（全域）", "Post process (unbound)" ), &Value.bPostProcess ) )
	{
		Document.BeginEdit().Settings.Environment = Value;
	}
	ImGui::BeginDisabled( !Value.bPostProcess );
	Adjust( "Post.Exposure", Text( "露出補正", "Exposure" ), Value.ExposureEV, -4.0f, 4.0f, "%+.2f EV" );
	Adjust( "Post.Vignette", Text( "周辺減光", "Vignette" ), Value.Vignette, 0.0f, 1.0f, "%.2f" );
	Adjust( "Post.Desaturation", Text( "彩度低下", "Desaturation" ), Value.Desaturation, 0.0f, 1.0f, "%.2f" );
	ImGui::EndDisabled();
	ImGui::EndDisabled();
}
