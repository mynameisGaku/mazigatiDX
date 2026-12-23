// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"

#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"

//=============================================================================
// エミッターの一覧（選択・追加・複製・削除・並べ替え）と、プレビューでの表示・単独表示。
//   表示の切り替えは文書に保存しない。一覧の操作では、同じエミッターが隠れたままになるように番号を合わせる。
//=============================================================================
namespace
{
	// 隠しているかの配列を、文書のエミッターの数に合わせる。数が食い違ったら、すべて表示へ戻す
	void MatchHiddenEmitters( FEffectEditorState& S )
	{
		const int32 Count = S.Document.Get().Emitters.Num();
		if ( S.HiddenEmitters.Num() != Count )
		{
			S.HiddenEmitters.Init( 0, Count );
		}
	}

	int32 CountHiddenEmitters( const FEffectEditorState& S )
	{
		int32 Count = 0;
		for ( const uint8 bHidden : S.HiddenEmitters )
		{
			Count += bHidden != 0 ? 1 : 0;
		}
		return Count;
	}

	// 1 つだけを表示する。既にそれだけを表示していれば、すべて表示へ戻す
	void ToggleSolo( FEffectEditorState& S, int32 Index )
	{
		const bool bAlreadySolo = NEffectEditorUI::IsEmitterVisible( S, Index ) && CountHiddenEmitters( S ) == S.HiddenEmitters.Num() - 1;
		for ( int32 Other = 0; Other < S.HiddenEmitters.Num(); ++Other )
		{
			S.HiddenEmitters[Other] = !bAlreadySolo && Other != Index ? 1 : 0;
		}
		S.bPreviewRebuildPending = true;
	}

	void MoveSelectedEmitter( FEffectEditorState& S, int32 Offset )
	{
		const int32 To = S.SelectedEmitter + Offset;
		if ( NParticleEdit::MoveEmitter( S.Document, S.SelectedEmitter, To ) )
		{
			const uint8 bHidden = S.HiddenEmitters[S.SelectedEmitter];
			S.HiddenEmitters.RemoveAt( S.SelectedEmitter );
			S.HiddenEmitters.Insert( bHidden, To );
			S.SelectedEmitter = To;
		}
	}

	// 上限で粒子が出なくなる設定か。初めから上限と同じ数だけ出す設定（雷の 1 本など）は含めない
	bool IsShortOfParticles( const FParticleEmitterDefinition& Emitter )
	{
		if ( Emitter.Rate * Emitter.Lifetime.Min > static_cast<float32>( Emitter.MaxParticles ) )
		{
			return true;
		}
		for ( const FParticleBurst& Burst : Emitter.Bursts )
		{
			if ( Burst.Count > Emitter.MaxParticles )
			{
				return true;
			}
		}
		return false;
	}

	// プレビューに出ている粒子の数を、幅 Width の右端にそろえて書く
	void DrawParticleCount( const FEffectEditorState& S, int32 Index, float32 Width )
	{
		const FParticleEmitterDefinition& Emitter = S.Document.Get().Emitters[Index];
		const int32 Count = S.Playback.IsValid() ? S.Playback->GetNumEmitterParticles( Index ) : 0;
		const bool bShort = Count >= Emitter.MaxParticles && IsShortOfParticles( Emitter );
		const FString Text = FString::Printf( "%d", Count );
		const ImVec2 Origin = ImGui::GetCursorScreenPos();
		ImGui::Dummy( ImVec2( Width, ImGui::GetTextLineHeight() ) ); // 桁数が少なくても、欄のどこでも説明が出るようにする。
		const ImVec2 TextOrigin( Origin.x + NMath::Max( Width - ImGui::CalcTextSize( *Text ).x, 0.0f ), Origin.y );
		ImGui::GetWindowDrawList()->AddText( TextOrigin, bShort ? IM_COL32( 255, 204, 90, 255 ) : ImGui::GetColorU32( ImGuiCol_TextDisabled ), *Text );
		if ( ImGui::BeginItemTooltip() )
		{
			ImGui::Text( NEditorCulture::Text( "出ている粒子 %d 個（上限 %d 個）", "%d particles alive (limit %d)" ), Count, Emitter.MaxParticles );
			if ( bShort )
			{
				ImGui::TextUnformatted( NEditorCulture::Text( "上限に達したので、これ以上は出ません。", "The limit is reached, so no more are emitted." ) );
			}
			ImGui::EndTooltip();
		}
	}

	// 1 行ぶんの、目の印・名前・粒子の数・単独表示のボタン
	void DrawEmitterRow( FEffectEditorState& S, int32 Index )
	{
		const float32 RowHeight = ImGui::GetTextLineHeight();
		const bool bCanSolo = S.HiddenEmitters.Num() > 1;
		const bool bVisible = NEffectEditorUI::IsEmitterVisible( S, Index );
		const ImVec2 EyeOrigin = ImGui::GetCursorScreenPos();
		if ( ImGui::InvisibleButton( "##Visible", ImVec2( 20.0f, RowHeight ) ) )
		{
			S.HiddenEmitters[Index] = bVisible ? 1 : 0;
			S.bPreviewRebuildPending = true;
		}
		NDebugUI::DrawVisibilityIcon( *ImGui::GetWindowDrawList(), ImVec2( EyeOrigin.x + 9.0f, EyeOrigin.y + RowHeight * 0.5f ), bVisible, ImGui::IsItemHovered() ? IM_COL32_WHITE : IM_COL32( 160, 164, 174, 255 ) );
		ImGui::SetItemTooltip( "%s", bVisible ? NEditorCulture::Text( "プレビューで隠す", "Hide in preview" ) : NEditorCulture::Text( "プレビューに表示", "Show in preview" ) );
		ImGui::SameLine();

		// 同名のエミッターも、配列上の番号で区別する。
		const FString Label = FString::Printf( "%d  %s###Name", Index + 1, *S.Document.Get().Emitters[Index].Name );
		const float32 SoloWidth = bCanSolo ? 26.0f : 0.0f;
		const float32 Spacing = ImGui::GetStyle().ItemSpacing.x;
		const float32 CountWidth = ImGui::CalcTextSize( "20000" ).x;
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( bVisible ? ImGuiCol_Text : ImGuiCol_TextDisabled ) );
		if ( ImGui::Selectable( UI_TEXT( Label ), S.SelectedEmitter == Index, ImGuiSelectableFlags_None, ImVec2( ImGui::GetContentRegionAvail().x - SoloWidth - CountWidth - Spacing, 0.0f ) ) )
		{
			S.Document.EndEditSession();
			S.SelectedEmitter = Index;
		}
		ImGui::PopStyleColor();
		ImGui::SameLine();
		const float32 CountStart = ImGui::GetCursorPosX();
		DrawParticleCount( S, Index, CountWidth );
		if ( bCanSolo )
		{
			const bool bSolo = bVisible && CountHiddenEmitters( S ) == S.HiddenEmitters.Num() - 1;
			ImGui::SameLine( CountStart + CountWidth + Spacing );
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( bSolo ? ImGuiCol_ButtonActive : ImGuiCol_Button ) );
			if ( ImGui::SmallButton( "S" ) )
			{
				ToggleSolo( S, Index );
			}
			ImGui::PopStyleColor();
			ImGui::SetItemTooltip( "%s", bSolo ? NEditorCulture::Text( "すべて表示に戻す", "Show all again" ) : NEditorCulture::Text( "これだけを表示", "Show only this one" ) );
		}
	}
}

bool NEffectEditorUI::IsEmitterVisible( const FEffectEditorState& S, int32 Index )
{
	return !S.HiddenEmitters.IsValidIndex( Index ) || S.HiddenEmitters[Index] == 0;
}

void NEffectEditorUI::StepHistory( FEffectEditorState& S, bool bRedo )
{
	TArray<FString> Names;
	for ( const FParticleEmitterDefinition& Emitter : S.Document.Get().Emitters )
	{
		Names.Add( Emitter.Name );
	}
	if ( bRedo )
	{
		S.Document.Redo();
	}
	else
	{
		S.Document.Undo();
	}
	// 追加・削除・並べ替えが戻ったときは番号の対応が分からないので、違うエミッターを隠さないよう、すべて表示へ戻す
	const TArray<FParticleEmitterDefinition>& Emitters = S.Document.Get().Emitters;
	int32 NumChanged = Emitters.Num() != Names.Num() ? 2 : 0;
	for ( int32 Index = 0; Index < NMath::Min( Emitters.Num(), Names.Num() ); ++Index )
	{
		NumChanged += Emitters[Index].Name != Names[Index] ? 1 : 0;
	}
	if ( NumChanged > 1 ) // 1 つだけなら、名前の変更が戻っただけ。
	{
		S.HiddenEmitters.Init( 0, Emitters.Num() );
	}
}

void NEffectEditorUI::DrawEmitterList( FEffectEditorState& S )
{
	MatchHiddenEmitters( S );
	if ( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) )
	{
		S.SelectedEmitter = S.Document.Get().Emitters.IsEmpty() ? INDEX_NONE : 0;
	}
	if ( ImGui::BeginListBox( "##Emitters", ImVec2( -1.0f, 112.0f ) ) )
	{
		// 一覧の表示中は配列のサイズを変えず、選択と表示だけを更新する。
		for ( int32 Index = 0; Index < S.Document.Get().Emitters.Num(); ++Index )
		{
			ImGui::PushID( Index );
			DrawEmitterRow( S, Index );
			ImGui::PopID();
		}
		ImGui::EndListBox();
	}
	if ( const int32 NumHidden = CountHiddenEmitters( S ); NumHidden > 0 )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "プレビューで %d 個を隠しています", "%d hidden in preview" ), NumHidden );
		ImGui::SameLine();
		if ( ImGui::SmallButton( NEditorCulture::Text( "すべて表示", "Show all" ) ) )
		{
			S.HiddenEmitters.Init( 0, S.HiddenEmitters.Num() );
			S.bPreviewRebuildPending = true;
		}
	}
	ImGui::BeginDisabled( S.Document.Get().Emitters.Num() >= FParticleEffectDefinition::MaxEmitters );
	if ( ImGui::Button( NEditorCulture::Text( "エミッターを追加", "Add emitter" ) ) )
	{
		S.SelectedEmitter = NParticleEdit::AddEmitter( S.Document );
		S.HiddenEmitters.Add( 0 );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) );
	if ( ImGui::Button( NEditorCulture::Text( "複製", "Duplicate" ) ) )
	{
		S.SelectedEmitter = NParticleEdit::DuplicateEmitter( S.Document, S.SelectedEmitter );
		S.HiddenEmitters.Insert( 0, S.SelectedEmitter );
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
	ImGui::BeginDisabled( !S.Document.Get().Emitters.IsValidIndex( S.SelectedEmitter ) );
	if ( ImGui::Button( NEditorCulture::Text( "エミッターを削除", "Delete emitter" ) ) && NParticleEdit::RemoveEmitter( S.Document, S.SelectedEmitter ) )
	{
		S.HiddenEmitters.RemoveAt( S.SelectedEmitter );
		S.SelectedEmitter = NMath::Min( S.SelectedEmitter, S.Document.Get().Emitters.Num() - 1 );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( S.SelectedEmitter <= 0 );
	if ( ImGui::Button( NEditorCulture::Text( "上へ", "Up" ) ) )
	{
		MoveSelectedEmitter( S, -1 );
	}
	ImGui::EndDisabled();
	ImGui::SameLine();
	ImGui::BeginDisabled( S.SelectedEmitter < 0 || S.SelectedEmitter + 1 >= S.Document.Get().Emitters.Num() );
	if ( ImGui::Button( NEditorCulture::Text( "下へ", "Down" ) ) )
	{
		MoveSelectedEmitter( S, 1 );
	}
	ImGui::EndDisabled();
	ImGui::EndDisabled();
}
