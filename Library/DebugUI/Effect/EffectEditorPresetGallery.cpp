// SPDX-License-Identifier: MIT
#include "EffectEditorInternal.h"

#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Framework/Engine/Engine.h"

//=============================================================================
// プリセットの一覧。1 つずつ実際に再生した絵を並べて、見た目で選ぶ。
//   絵は、見栄えのする時刻で止めておき、マウスを重ねたものだけを動かす。
//   再生は、エフェクトエディタと同じ文書と試し再生をそのまま使う。小さな絵で見えるように、床の格子は描かず、カメラを寄せる。
//=============================================================================
namespace
{
	struct FPreset
	{
		const char* JapaneseGroup;
		const char* EnglishGroup;
		const char* JapaneseName;
		const char* EnglishName;
		const char* File; // Engine:/Effects の中の、拡張子を除いたファイル名。
		float32 Time;     // 絵として止めておく時刻（秒）。
		float32 Height;   // 絵の中心にする高さ（m）。
		float32 Distance; // 絵のカメラの距離（m）。0 なら、開いたときに全体が入るように合わせたカメラを使う。
	};

	constexpr FPreset Presets[] =
	{
		{ "基本", "Basics", "たき火", "Campfire", "campfire", 2.5f, 0.45f, 2.2f },
		{ "基本", "Basics", "火花", "Sparks", "sparks", 0.2f, 0.5f, 3.0f },
		{ "基本", "Basics", "オーラ", "Aura", "aura", 1.5f, 0.5f, 2.4f },
		{ "基本", "Basics", "消えていく紋章", "Dissolve sigil", "material_dissolve", 0.9f, 0.0f, 3.2f },
		{ "基本", "Basics", "フリップブックの紋章の破裂", "Flipbook sigil burst", "flipbook_sigil_burst", 0.6f, 0.0f, 2.6f },
		{ "リボン", "Ribbons", "リボンの軌跡", "Ribbon trail", "ribbon_trail", 2.4f, 1.0f, 2.8f },
		{ "リボン", "Ribbons", "材質効果のリボンの軌跡", "Material ribbon trail", "material_ribbon_trail", 2.4f, 1.0f, 3.2f },
		{ "リボン", "Ribbons", "色が移り変わるリボン", "Chromatic ribbon", "appearance_ribbon_spectrum", 2.4f, 1.0f, 3.2f },
		{ "リボン", "Ribbons", "ゆがむリボンの軌跡", "Distorted ribbon trail", "uv_distortion_ribbon", 2.4f, 1.0f, 3.2f },
		{ "雷", "Lightning", "枝分かれする雷", "Branch lightning", "branch_lightning", 0.2f, 1.5f, 4.0f },
		{ "雷", "Lightning", "目標へ届く雷", "Target lightning", "target_lightning", 0.2f, 0.0f, 0.0f },
		{ "雷", "Lightning", "写実的な樹状の雷", "Realistic lightning tree", "tree_lightning", 0.1f, 1.65f, 4.0f },
		{ "雷", "Lightning", "伸びていく樹状の雷", "Growing lightning tree", "growing_tree_lightning", 0.745f, 1.8f, 4.4f },
		{ "雷", "Lightning", "材質効果の枝分かれする雷", "Material branch lightning", "material_branch_lightning", 0.4f, 1.4f, 3.8f },
		{ "雷", "Lightning", "脈打つ雷", "Pulse lightning", "appearance_pulse_lightning", 0.4f, 1.4f, 3.8f },
		{ "雷", "Lightning", "流れる樹状の雷", "Flowing lightning tree", "uv_distortion_tree_lightning", 0.4f, 1.65f, 4.0f },
		{ "メッシュ", "Mesh", "メッシュのエネルギーの輪", "Mesh energy ring", "mesh_energy_ring", 1.2f, 0.0f, 0.0f },
		{ "メッシュ", "Mesh", "メッシュの傾いた幕", "Mesh tilted veil", "mesh_tilted_veil", 1.2f, 0.0f, 0.0f },
		{ "メッシュ", "Mesh", "流れるエネルギーの幕", "Flowing energy veil", "uv_distortion_energy_veil", 1.2f, 0.0f, 0.0f },
		{ "力場", "Force fields", "力場の風", "Force field wind", "force_field_wind", 1.8f, 0.9f, 2.6f },
		{ "力場", "Force fields", "重力の井戸", "Gravity well", "force_field_gravity_well", 1.8f, 0.9f, 2.6f },
		{ "力場", "Force fields", "つむじ風", "Whirlwind", "force_field_whirlwind", 1.8f, 0.9f, 2.6f },
		{ "力場", "Force fields", "突風", "Gust", "force_field_gust", 1.8f, 0.9f, 2.6f },
	};
	constexpr int32 NumPresets = static_cast<int32>( sizeof( Presets ) / sizeof( Presets[0] ) );

	FString GetPresetPath( const FPreset& Preset )
	{
		return FString( "Engine:/Effects/" ) + Preset.File + ".gxeffect";
	}
}

// 開いている間だけ持つ、プリセットごとの試し再生
struct FEffectPresetGallery
{
	TArray<TSharedPtr<FEffectEditorState>> Previews; // Presets と同じ順。まだ読んでいないものは nullptr。
	int32 Animated = INDEX_NONE;                     // マウスを重ねて動かしているもの。
	int32 NextRefresh = 0;                           // 次に描き直す、止めた絵。
};

namespace
{
	// 絵として止めておく時刻へ移す
	void SeekToThumbnail( FEffectEditorState& Preview, float32 Time )
	{
		NDebugUI::RestartEffectPreview( Preview );
		NDebugUI::UpdateEffectEditor( Preview, 0.0f );
		Preview.PreviewElapsed = Time;
		Preview.bPreviewRebuildPending = true;
		NDebugUI::UpdateEffectEditor( Preview, 0.0f );
	}

	void RenderPreview( FEffectEditorState& Preview, const ImVec2& Size )
	{
		IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
		if ( Executor == nullptr )
		{
			return;
		}
		Preview.View.Width = NMath::Max( static_cast<int32>( Size.x ), 2 );
		Preview.View.Height = NMath::Max( static_cast<int32>( Size.y ), 2 );
		NEffectEditorUI::ApplyPendingEffectCameraFocus( Preview, Preview.View );
		if ( Preview.bPreviewTargetCameraFocusPending )
		{
			Preview.bPreviewTargetCameraFocusPending = false;
			NEffectEditorUI::FocusCameraOnPreviewTarget( Preview, Preview.View );
		}
		Preview.Surface.Render( Preview.Camera, Preview.View, Preview.Playback.Get(), *Executor );
	}

	// 1 フレームに 1 つだけ読むか描き直して、開いた瞬間に画面を止めない。読み込みの遅れた画像も、次の順番で絵に出る
	void RefreshThumbnails( FEffectPresetGallery& Gallery, const ImVec2& Size )
	{
		if ( Gallery.Previews.IsEmpty() )
		{
			Gallery.Previews.SetNum( NumPresets );
		}
		const int32 Index = Gallery.NextRefresh;
		Gallery.NextRefresh = ( Index + 1 ) % NumPresets;
		if ( Index == Gallery.Animated )
		{
			return;
		}
		TSharedPtr<FEffectEditorState>& Preview = Gallery.Previews[Index];
		if ( !Preview.IsValid() )
		{
			Preview = MakeShared<FEffectEditorState>();
			Preview->Surface.SetName( FString( "Preset/" ) + Presets[Index].File );
			NDebugUI::NewEffectFromPreset( *Preview, GetPresetPath( Presets[Index] ) );
			Preview->Surface.SetGridVisible( false );
			SeekToThumbnail( *Preview, Presets[Index].Time );
			if ( Presets[Index].Distance > 0.0f )
			{
				Preview->bEffectGeometryCameraFocusPending = false;
				Preview->Camera.Target = FVector3( 0.0f, Presets[Index].Height, 0.0f );
				Preview->Camera.Distance = Presets[Index].Distance;
			}
		}
		RenderPreview( *Preview, Size );
	}

	// 1 つぶんの絵と名前を描く。押したら true
	bool DrawPresetTile( FEffectPresetGallery& Gallery, int32 Index, const ImVec2& ImageSize )
	{
		const FPreset& Preset = Presets[Index];
		const ImVec2 Origin = ImGui::GetCursorScreenPos();
		const ImVec2 End( Origin.x + ImageSize.x, Origin.y + ImageSize.y );
		const bool bClicked = ImGui::InvisibleButton( Preset.File, ImVec2( ImageSize.x, ImageSize.y + ImGui::GetTextLineHeightWithSpacing() ) );
		const bool bHovered = ImGui::IsItemHovered() || ImGui::IsItemFocused();
		FEffectEditorState* Preview = Gallery.Previews[Index].Get();
		if ( Preview != nullptr )
		{
			if ( ImGui::IsItemHovered() )
			{
				Gallery.Animated = Index;
				NDebugUI::UpdateEffectEditor( *Preview, ImGui::GetIO().DeltaTime );
				RenderPreview( *Preview, ImageSize );
			}
			else if ( Gallery.Animated == Index )
			{
				Gallery.Animated = INDEX_NONE;
				SeekToThumbnail( *Preview, Preset.Time );
				RenderPreview( *Preview, ImageSize );
			}
		}
		ImDrawList& Draw = *ImGui::GetWindowDrawList();
		if ( Preview != nullptr && Preview->Surface.GetHandle() >= 0 )
		{
			Draw.AddImage( NDebugUI::GetImGuiTexture( Preview->Surface.GetHandle() ), Origin, End );
		}
		else
		{
			Draw.AddRectFilled( Origin, End, ImGui::GetColorU32( ImGuiCol_FrameBg ) );
		}
		Draw.AddRect( Origin, End, ImGui::GetColorU32( bHovered ? ImGuiCol_ButtonActive : ImGuiCol_Border ), 0.0f, 0, bHovered ? 2.0f : 1.0f );
		Draw.PushClipRect( ImVec2( Origin.x, End.y ), ImVec2( End.x, End.y + ImGui::GetTextLineHeightWithSpacing() ), true );
		Draw.AddText( ImVec2( Origin.x + 2.0f, End.y + 2.0f ), ImGui::GetColorU32( ImGuiCol_Text ), NEditorCulture::Text( Preset.JapaneseName, Preset.EnglishName ) );
		Draw.PopClipRect();
		return bClicked;
	}
}

void NEffectEditorUI::DrawPresetGallery( FEffectEditorState& S, bool bRequestOpen, bool* pOpen )
{
	const char* Title = NEditorCulture::Text( "プリセットから作る###PresetGallery", "Create from preset###PresetGallery" );
	if ( bRequestOpen )
	{
		ImGui::OpenPopup( Title );
	}
	ImGui::SetNextWindowSize( ImVec2( 900.0f, 620.0f ), ImGuiCond_Appearing );
	bool bWindowOpen = true;
	if ( !ImGui::BeginPopupModal( Title, &bWindowOpen ) )
	{
		// 閉じたフレームの絵はまだ画面に出るので、次のフレームで手放す
		S.PresetGallery.Reset();
		return;
	}
	if ( !S.PresetGallery.IsValid() )
	{
		S.PresetGallery = MakeShared<FEffectPresetGallery>();
	}
	ImGui::TextDisabled( "%s", NEditorCulture::Text( "選ぶと、内容をコピーした新しいエフェクトを作ります。マウスを重ねると動きます。", "Choosing one creates a new effect from a copy. Hover to play it." ) );
	if ( ImGui::BeginChild( "Tiles", ImVec2( 0.0f, 0.0f ) ) )
	{
		const ImVec2 ImageSize( 200.0f, 130.0f );
		const float32 Spacing = ImGui::GetStyle().ItemSpacing.x;
		const int32 NumColumns = NMath::Max( 1, static_cast<int32>( ( ImGui::GetContentRegionAvail().x + Spacing ) / ( ImageSize.x + Spacing ) ) );
		RefreshThumbnails( *S.PresetGallery, ImageSize );
		int32 Column = 0;
		for ( int32 Index = 0; Index < NumPresets; ++Index )
		{
			if ( Index == 0 || FString( Presets[Index].EnglishGroup ) != Presets[Index - 1].EnglishGroup )
			{
				ImGui::SeparatorText( NEditorCulture::Text( Presets[Index].JapaneseGroup, Presets[Index].EnglishGroup ) );
				Column = 0;
			}
			if ( Column > 0 )
			{
				ImGui::SameLine();
			}
			Column = ( Column + 1 ) % NumColumns;
			if ( DrawPresetTile( *S.PresetGallery, Index, ImageSize ) )
			{
				NEffectEditorUI::RequestAction( S, FEffectEditorState::EPending::Preset, GetPresetPath( Presets[Index] ), pOpen );
				ImGui::CloseCurrentPopup();
			}
		}
	}
	ImGui::EndChild();
	if ( ImGui::IsKeyPressed( ImGuiKey_Escape ) )
	{
		ImGui::CloseCurrentPopup();
	}
	ImGui::EndPopup();
}
