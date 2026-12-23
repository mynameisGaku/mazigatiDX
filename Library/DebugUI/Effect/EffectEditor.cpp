#include "EffectEditor.h"
#include "Library/DebugUI/Common/EditorLog.h"


#include "Library/Core/Log/Log.h"
#include "Library/Core/Time/PlatformTime.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Common/TextureField.h"
#include "Library/DebugUI/Effect/EffectEditorInternal.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Loading/AssetPathResolver.h"
#include "Library/Framework/Effect/Particle/ParticleEffectBackend.h"
#include "Library/Framework/Effect/Geometry/EffectFlipbookFrames.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	// 操作結果を表示し、失敗の場合はログにも残す。
	void SetStatus( FEffectEditorState& State, const FString& Message, bool bError = false )
	{
		State.StatusMessage = Message;
		State.bStatusIsError = bError;
		if ( bError )
		{
			LOG( LogEditorUI, Warning, "%s", *Message );
		}
	}

	// 文書を切り替えたとき、保存されない終点操作を既定値へ戻す。
	void ResetPreviewTargetState( FEffectEditorState& State )
	{
		State.bPreviewTargetEnabled = false;
		State.PreviewTargetPosition = FVector3( 0.0f, 1.0f, 0.0f );
		State.bShowPreviewTargetGuides = true;
		State.bPreviewTargetCameraFocusPending = false;
		State.PreviewTargetDrag.End();
		State.PreviewTargetDragStart = FVector3::Zero;
	}

	// 開く・保存する両方のパスを同じ区切りと余白の扱いにする。
	FString NormalizePath( const FString& Path )
	{
		return Path.TrimStartAndEnd().Replace( "\\", "/" );
	}

	// 既存のファイル列挙を使い、編集中のファイルと画像の候補を更新する。
	void RescanFiles( FEffectEditorState& State )
	{
		// アセットのルートを所有する、既存の管理機構。
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( Assets == nullptr )
		{
			return;
		}
		// 一覧を毎フレーム走査しないための現在時刻。
		const double Now = ImGui::GetTime();
		if ( Now - State.LastScanTime < 3.0 )
		{
			return;
		}
		State.LastScanTime = Now;
		State.EffectFiles = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), { ".gxeffect" } );
		State.TextureFiles = NDebugUI::ListTextureFiles( *Assets );
		State.MaterialFiles = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), { ".gxmaterial" } );
		for ( const FString& File : NFileSystem::ListFilesRecursive( Assets->GetEngineContentDirectory() / "Materials/Particle", { ".gxmaterial" } ) )
		{
			State.MaterialFiles.Add( "Engine:/Materials/Particle/" + File );
		}
		State.SheetFiles = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), { ".gxsprite" } );
	}

	// 確認を済ませた操作だけを実行する。読み込みの失敗では現在の文書を保つ。
	bool ExecuteAction( FEffectEditorState& State, FEffectEditorState::EPending Action, const FString& Path, bool* pOpen )
	{
		if ( Action == FEffectEditorState::EPending::Open )
		{
			return NDebugUI::OpenEffectFile( State, Path );
		}
		if ( Action == FEffectEditorState::EPending::New )
		{
			NDebugUI::NewEffect( State );
		}
		if ( Action == FEffectEditorState::EPending::Preset )
		{
			return NDebugUI::NewEffectFromPreset( State, Path );
		}
		if ( Action == FEffectEditorState::EPending::Close )
		{
			State.Document.MarkSaved(); // 破棄した変更を未保存に数えない。次に開くと文書を作り直す。
			NDebugUI::ReleaseEffectEditor( State );
			State.bInitialized = false;
			if ( pOpen != nullptr )
			{
				*pOpen = false;
			}
		}
		return true;
	}

	// 新規・開く・閉じるを同じ未保存確認へ通す。
	void DrawUnsavedDialog( FEffectEditorState& State, bool* pOpen )
	{
		if ( State.bRequestUnsavedPopup )
		{
			State.bRequestUnsavedPopup = false;
			ImGui::OpenPopup( NEditorCulture::Text( "未保存の変更###UnsavedEffect", "Unsaved effect###UnsavedEffect" ) );
		}
		if ( !ImGui::BeginPopupModal( NEditorCulture::Text( "未保存の変更###UnsavedEffect", "Unsaved effect###UnsavedEffect" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			return;
		}
		ImGui::TextUnformatted( NEditorCulture::Text( "続ける前に、変更を保存しますか？", "Save changes before continuing?" ) );
		if ( State.FilePath.IsEmpty() )
		{
			NDebugUI::InputString( NEditorCulture::Text( "保存先", "Save path" ), State.SaveAsPath );
		}
		const FString Target = State.FilePath.IsEmpty() ? State.SaveAsPath : State.FilePath; // 新規の文書だけ、別のファイルへの上書きを確かめる。
		if ( NDebugUI::SaveAsButton( NEditorCulture::Text( "保存して続ける", "Save and continue" ), Target, ".gxeffect", State.FilePath ) && NEffectEditorUI::CompletePendingAction( State, true, pOpen ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( NEditorCulture::Text( "変更を破棄", "Discard changes" ) ) && NEffectEditorUI::CompletePendingAction( State, false, pOpen ) )
		{
			ImGui::CloseCurrentPopup();
		}
		ImGui::SameLine();
		if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
		{
			State.Pending = FEffectEditorState::EPending::None;
			State.PendingPath.Empty();
			ImGui::CloseCurrentPopup();
		}
		ImGui::EndPopup();
	}

	// メニューとファイル選択を描く。ウィンドウの閉じる操作と同じ確認経路を使う。
	void DrawMenu( FEffectEditorState& State, bool* pOpen )
	{
		// メニューを閉じてから開く、ファイル選択の要求。
		bool bOpenDialog = false;
		// メニューを閉じてから開く、保存先入力の要求。
		bool bSaveDialog = false;
		if ( ImGui::BeginMenuBar() )
		{
			if ( ImGui::BeginMenu( NEditorCulture::Text( "ファイル", "File" ) ) )
			{
				if ( ImGui::MenuItem( NEditorCulture::Text( "新規", "New" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::New, FString(), pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "開く...", "Open..." ) ) )
				{
					bOpenDialog = true;
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "保存", "Save" ), "Ctrl+S" ) )
				{
					if ( State.FilePath.IsEmpty() )
					{
						bSaveDialog = true;
					}
					else
					{
						NDebugUI::SaveEffectFile( State );
					}
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "名前を付けて保存...", "Save as..." ) ) )
				{
					bSaveDialog = true;
				}
				ImGui::Separator();
				if ( ImGui::MenuItem( NEditorCulture::Text( "閉じる", "Close" ), nullptr, false, pOpen != nullptr ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Close, FString(), pOpen );
				}
				ImGui::EndMenu();
			}
			if ( ImGui::BeginMenu( NEditorCulture::Text( "プリセット", "Preset" ) ) )
			{
				if ( ImGui::MenuItem( NEditorCulture::Text( "たき火", "Campfire" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/campfire.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "火花", "Sparks" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/sparks.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "オーラ", "Aura" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/aura.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "リボンの軌跡", "Ribbon trail" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/ribbon_trail.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "枝分かれする雷", "Branch lightning" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/branch_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "目標へ届く雷", "Target lightning" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/target_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "写実的な樹状の雷", "Realistic lightning tree" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/tree_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "伸びていく樹状の雷", "Growing lightning tree" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/growing_tree_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "消えていく紋章", "Dissolve sigil" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/material_dissolve.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "材質効果のリボンの軌跡", "Material ribbon trail" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/material_ribbon_trail.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "材質効果の枝分かれする雷", "Material branch lightning" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/material_branch_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "色が移り変わるリボン", "Chromatic ribbon" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/appearance_ribbon_spectrum.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "脈打つ雷", "Pulse lightning" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/appearance_pulse_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "フリップブックの紋章の破裂", "Flipbook sigil burst" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/flipbook_sigil_burst.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "流れるエネルギーの幕", "Flowing energy veil" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/uv_distortion_energy_veil.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "ゆがむリボンの軌跡", "Distorted ribbon trail" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/uv_distortion_ribbon.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "流れる樹状の雷", "Flowing lightning tree" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/uv_distortion_tree_lightning.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "メッシュのエネルギーの輪", "Mesh energy ring" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/mesh_energy_ring.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "メッシュの傾いた幕", "Mesh tilted veil" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/mesh_tilted_veil.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "力場の風", "Force field wind" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/force_field_wind.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "重力の井戸", "Gravity well" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/force_field_gravity_well.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "つむじ風", "Whirlwind" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/force_field_whirlwind.gxeffect", pOpen );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "突風", "Gust" ) ) )
				{
					NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Preset, "Engine:/Effects/force_field_gust.gxeffect", pOpen );
				}
				ImGui::EndMenu();
			}
			if ( ImGui::BeginMenu( NEditorCulture::Text( "編集", "Edit" ) ) )
			{
				if ( ImGui::MenuItem( NEditorCulture::Text( "元に戻す", "Undo" ), "Ctrl+Z", false, State.Document.CanUndo() ) )
				{
					NEffectEditorUI::StepHistory( State, false );
				}
				if ( ImGui::MenuItem( NEditorCulture::Text( "やり直す", "Redo" ), "Ctrl+Y", false, State.Document.CanRedo() ) )
				{
					NEffectEditorUI::StepHistory( State, true );
				}
				ImGui::EndMenu();
			}
			ImGui::EndMenuBar();
		}
		if ( ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) && !ImGui::GetIO().WantTextInput )
		{
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_Z ) )
			{
				NEffectEditorUI::StepHistory( State, false );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_Y ) )
			{
				NEffectEditorUI::StepHistory( State, true );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_S ) )
			{
				if ( State.FilePath.IsEmpty() )
				{
					bSaveDialog = true;
				}
				else
				{
					NDebugUI::SaveEffectFile( State );
				}
			}
		}
		if ( bOpenDialog )
		{
			ImGui::OpenPopup( NEditorCulture::Text( "エフェクトを開く###OpenEffect", "Open effect###OpenEffect" ) );
		}
		if ( bSaveDialog )
		{
			if ( State.SaveAsPath.IsEmpty() )
			{
				State.SaveAsPath = State.FilePath.IsEmpty() ? FString( "Effects/NewEffect.gxeffect" ) : State.FilePath;
			}
			ImGui::OpenPopup( NEditorCulture::Text( "名前を付けて保存###SaveEffectAs", "Save effect as###SaveEffectAs" ) );
		}
		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "エフェクトを開く###OpenEffect", "Open effect###OpenEffect" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			NDebugUI::FileCombo( NEditorCulture::Text( "エフェクト", "Effect file" ), State.OpenSelection, State.EffectFiles, NEditorCulture::Text( "（なし）", "(none)" ) );
			NDebugUI::InputString( NEditorCulture::Text( "パス", "Path" ), State.OpenSelection );
			ImGui::BeginDisabled( State.OpenSelection.IsEmpty() );
			if ( ImGui::Button( NEditorCulture::Text( "開く", "Open" ) ) )
			{
				NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Open, State.OpenSelection, pOpen );
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "名前を付けて保存###SaveEffectAs", "Save effect as###SaveEffectAs" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			NDebugUI::InputString( NEditorCulture::Text( "パス", "Path" ), State.SaveAsPath );
			if ( NDebugUI::SaveAsButton( NEditorCulture::Text( "保存", "Save" ), State.SaveAsPath, ".gxeffect", State.FilePath ) && NDebugUI::SaveEffectFile( State, State.SaveAsPath ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}
}

bool NDebugUI::OpenEffectFile( FEffectEditorState& State, const FString& AssetPath )
{
	// アセットのルートから、明示的に開いたファイルの場所を解決する。
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	// 読み込みと、その後に保存する際の共通のパス。
	const FString Path = NormalizePath( AssetPath );
	if ( Assets == nullptr || Path.IsEmpty() )
	{
		return false;
	}
	// 別の利用者が古い資産を保持していても、開く操作ではディスク上の内容を読む。
	const TOptional<FString> FullPath = Assets->ResolvePath( Path );
	// 読み込みの成否が分かるまで、現在の文書へ触らないための一時領域。
	NJson::CJsonObject Json;
	// 読み取った新しい文書。
	FParticleEffectDefinition Definition;
	// 修復された値や、読み取れなかった項目の一覧。
	TArray<FString> Warnings;
	if ( !FullPath.IsSet() || !Json.LoadFromFile( FullPath.GetValue() ) || !FParticleEffectDefinition::FromJson( Json.GetRoot(), Definition, &Warnings ) )
	{
		SetStatus( State, FString( NEditorCulture::Text( "エフェクトを開けません: ", "Cannot open the effect: " ) ) + Path, true );
		return false;
	}
	State.Document.Reset( Definition );
	State.FilePath = Path;
	State.SaveAsPath = Path;
	State.SelectedEmitter = State.Document.Get().Emitters.IsEmpty() ? INDEX_NONE : 0;
	State.SelectedForceField = 0;
	State.SectionEmitter = INDEX_NONE;
	State.HiddenEmitters.Empty();
	State.bInitialized = true;
	State.bPreviewMotion = false;
	ResetPreviewTargetState( State );
	// Tree・mesh・力場を含む文書だけ、実viewport確定後に一度全体をcameraへ収める。
	NEffectEditorUI::SetPendingEffectCameraFocus( State, Definition );
	State.Camera.Distance = 6.0f;
	// 動的終点つきの雷があれば、試し再生の終点を有効にして、終点を含む範囲へ一度だけcameraを合わせる。
	NEffectEditorUI::ApplyInitialPreviewTarget( State );
	RestartEffectPreview( State );
	SetStatus( State, FString( NEditorCulture::Text( "エフェクトを開きました: ", "Opened the effect: " ) ) + Path );
	if ( !Warnings.IsEmpty() )
	{
		SetStatus( State, FString::Printf( NEditorCulture::Text( "エフェクトを開きました: %s（読み込み時の警告 %d 件: %s）", "Opened the effect: %s (%d load warning(s): %s)" ), *Path, Warnings.Num(), *Warnings[0] ) );
	}
	return true;
}

void NDebugUI::NewEffect( FEffectEditorState& State )
{
	State.Document.Reset( FParticleEffectDefinition() );
	NParticleEdit::SetProperties( State.Document, "NewEffect", 0.0f, true, 1u );
	State.SelectedEmitter = NParticleEdit::AddEmitter( State.Document );
	// 作った直後の状態を基準にする。何も変えていない文書を未保存として扱わず、元に戻す操作で最初のエミッターも消さない。
	const FParticleEffectDefinition Initial = State.Document.Get();
	State.Document.Reset( Initial );
	State.SelectedForceField = 0;
	State.SectionEmitter = INDEX_NONE;
	State.HiddenEmitters.Empty();
	State.FilePath.Empty();
	State.SaveAsPath = "Effects/NewEffect.gxeffect";
	State.bInitialized = true;
	State.bPreviewMotion = false;
	ResetPreviewTargetState( State );
	State.bTreeCameraFocusPending = false;
	State.bEffectGeometryCameraFocusPending = false;
	State.Camera = FEditorCamera();
	State.Camera.Distance = 6.0f;
	RestartEffectPreview( State );
	SetStatus( State, NEditorCulture::Text( "新しいエフェクトを作成しました", "Created a new effect" ) );
}

bool NDebugUI::NewEffectFromPreset( FEffectEditorState& State, const FString& PresetPath )
{
	// ファイルを読み取れた場合だけ、現在の文書を独立したコピーへ置き換える。
	const FString Path = NormalizePath( PresetPath );
	if ( !OpenEffectFile( State, Path ) )
	{
		return false;
	}
	// プリセットの内容は保持し、元のファイルを保存先に使わない。
	const FParticleEffectDefinition Copy = State.Document.Get();
	State.Document.Reset( FParticleEffectDefinition() );
	State.Document.BeginEdit() = Copy;
	State.Document.EndEditSession();
	State.FilePath.Empty();
	// 定義ファイルの拡張子がある場合だけ外し、コピー専用の保存先を提案する。エンジン組み込みの素材は読み取り専用なので、保存先は、ユーザーのアセットの下（接頭辞 Engine:/ を外す）。
	FString Base = Path.EndsWith( ".gxeffect", ESearchCase::IgnoreCase ) ? Path.Left( Path.Len() - FString( ".gxeffect" ).Len() ) : Path;
	FString EngineRelative;
	if ( CAssetPathResolver::IsEnginePath( Base, &EngineRelative ) )
	{
		Base = EngineRelative;
	}
	State.SaveAsPath = Base + "_copy.gxeffect";
	State.bPreviewMotion = false;
	ResetPreviewTargetState( State );
	NEffectEditorUI::ApplyInitialPreviewTarget( State );
	// 力場がないRibbonだけ、生成位置の円運動で従来の軌跡previewを見せる。
	for ( const FParticleEmitterDefinition& Emitter : Copy.Emitters )
	{
		if ( Emitter.Path.Kind != FEffectPathDefinition::EKind::Ribbon || !Emitter.ForceFields.IsEmpty() )
		{
			continue;
		}
		State.bPreviewMotion = true;
		break;
	}
	RestartEffectPreview( State );
	SetStatus( State, FString( NEditorCulture::Text( "プリセットを新しいエフェクトへコピーしました: ", "Copied the preset to a new effect: " ) ) + Path );
	return true;
}

bool NDebugUI::SaveEffectFile( FEffectEditorState& State, const FString& AssetPath )
{
	// 保存の成否を確かめるまで、文書の保存済み状態は更新しない。
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	// 指定を省略したときは、現在開いているファイルへ保存する。
	FString Path = NormalizePath( AssetPath.IsEmpty() ? State.FilePath : AssetPath );
	State.Issues = State.Document.Get().Validate();
	if ( Assets == nullptr || Path.IsEmpty() || FParticleEffectDefinition::HasErrors( State.Issues ) )
	{
		SetStatus( State, NEditorCulture::Text( "保存先、アセット管理、定義のエラーを確認してください", "Check the save path, the asset manager and the definition errors" ), true );
		return false;
	}
	for ( int32 Index = 0; Index < State.Document.Get().Emitters.Num(); ++Index )
	{
		// 四角形で実際に使うシートだけ保存直前に同期検証する。
		const FParticleEmitterDefinition& Emitter = State.Document.Get().Emitters[Index];
		if ( !Emitter.Flipbook.bEnabled || Emitter.Path.Kind != FEffectPathDefinition::EKind::None )
		{
			continue;
		}
		const TArray<FString> AssetIssues = NEffectFlipbook::ValidateAssets( Emitter.Flipbook, *Assets );
		if ( !AssetIssues.IsEmpty() )
		{
			SetStatus( State, FString::Printf( NEditorCulture::Text( "エミッター %d: %s", "Emitter %d: %s" ), Index + 1, *AssetIssues[0] ), true );
			return false;
		}
	}
	// 保存対象のemitterを順に確認する。
	for ( int32 Index = 0; Index < State.Document.Get().Emitters.Num(); ++Index )
	{
		// 材質が有効で歪みを使う対応経路のnoiseを保存時に同期確認する。
		const FParticleEmitterDefinition& Emitter = State.Document.Get().Emitters[Index];
		// このemitterの歪みnoise定義。
		const FEffectUVDistortionDefinition& Distortion = Emitter.Material.Distortion;
		// 現在のpath kindでnoise検証が必要か。
		const bool bDistortionPath = Emitter.Path.Kind == FEffectPathDefinition::EKind::None || Emitter.Path.Kind == FEffectPathDefinition::EKind::Ribbon || Emitter.Path.Kind == FEffectPathDefinition::EKind::Lightning || Emitter.Path.Kind == FEffectPathDefinition::EKind::TreeLightning;
		if ( !Distortion.bEnabled || !Emitter.Material.bEnabled || !bDistortionPath )
		{
			continue;
		}
		// 既存AssetManagerから同期で取得し、保存後すぐ使える画像か確認する。
		const TSharedPtr<CTexture> NoiseTexture = Assets->LoadTexture( Distortion.Texture, false );
		if ( !NoiseTexture.IsValid() || !NoiseTexture->IsReady() )
		{
			SetStatus( State, FString::Printf( NEditorCulture::Text( "エミッター %d: UV のゆがみに使うノイズ画像を読み込めないか、まだ使えません: %s", "Emitter %d: the UV distortion noise texture is missing or not ready: %s" ), Index + 1, *Distortion.Texture ), true );
			return false;
		}
	}
	if ( !Path.EndsWith( ".gxeffect", ESearchCase::IgnoreCase ) )
	{
		Path += ".gxeffect";
	}
	if ( !Assets->SaveEffect( Path, State.Document.Get() ) )
	{
		SetStatus( State, FString( NEditorCulture::Text( "エフェクトを保存できません: ", "Cannot save the effect: " ) ) + Path, true );
		return false;
	}
	State.FilePath = Path;
	State.SaveAsPath = Path;
	State.Document.MarkSaved();
	State.LastScanTime = -100.0;
	++State.SaveSerial;
	SetStatus( State, FString( NEditorCulture::Text( "エフェクトを保存しました: ", "Saved the effect: " ) ) + Path );
	return true;
}

FTransform NEffectEditorUI::GetPreviewEmitterTransform( const FEffectEditorState& State )
{
	if ( !State.bPreviewMotion )
	{
		return FTransform::Identity;
	}
	return FTransform( FVector3( NMath::Cos( State.PreviewMotionTime ) * 1.2f, 1.0f, NMath::Sin( State.PreviewMotionTime ) * 1.2f ) );
}

void NDebugUI::RestartEffectPreview( FEffectEditorState& State )
{
	State.Playback.Reset();
	State.PlaybackRevision = ~0u;
	State.FinishedTime = 0.0f;
	State.PreviewElapsed = 0.0f;
	State.PreviewMotionTime = 0.0f;
}

namespace
{
	// 試し再生をStep秒進める。生成位置の円運動も同じ時間だけ進める。
	void AdvancePreview( FEffectEditorState& State, float32 Step )
	{
		if ( State.bPreviewMotion )
		{
			// 一周で折り返し、長時間開いたままでも位置の計算精度を保つ。
			constexpr float32 CirclePeriod = 6.283185307f;
			State.PreviewMotionTime = NMath::Fmod( State.PreviewMotionTime + Step, CirclePeriod );
			State.Playback->SetTransform( NEffectEditorUI::GetPreviewEmitterTransform( State ) );
		}
		else
		{
			State.Playback->SetTransform( FTransform::Identity );
		}
		State.Playback->Update( Step );
		State.PreviewElapsed += Step;
	}

	// 作り直した再生を、作り直す前の時刻まで早送りする。値を動かしている間も、出そろった粒子を見ながら調整できる。
	void FastForwardPreview( FEffectEditorState& State )
	{
		constexpr float32 MaxSeconds = 12.0f; // 1回の変更で細かくやり直す時間の上限。
		constexpr float32 FineStep = 1.0f / 30.0f; // 短い早送りで使う刻み。
		constexpr float32 MaxSteps = 120.0f; // これを超える長さは刻みを粗くする。
		constexpr int64 BudgetMilliseconds = 30; // 粒子が多い文書で、入力を止めないための処理時間の上限。
		const FParticleEffectDefinition& Definition = State.Document.Get();
		float32 Goal = State.PreviewElapsed;
		if ( Goal > MaxSeconds && Definition.bLoop && Definition.Duration > 0.0f )
		{
			// 繰り返しの中の時刻を保ったまま、過ぎた周を省く。前の周に出た粒子も残るよう、上限までの周は進める。
			const float32 Phase = NMath::Fmod( Goal, Definition.Duration );
			const float32 Laps = Phase < MaxSeconds ? NMath::Floor( ( MaxSeconds - Phase ) / Definition.Duration ) : 0.0f;
			Goal = Phase + Laps * Definition.Duration;
		}
		// 終わりのないエフェクトは似た姿が続くので、上限より先は省く。長さが決まっていれば、見ている時刻を守る。
		Goal = NMath::Min( Goal, NMath::Max( MaxSeconds, NEffectEditorUI::GetPreviewLength( Definition ) ) );
		State.PreviewElapsed = 0.0f;
		State.PreviewMotionTime = 0.0f;
		const float32 Skipped = NMath::Max( Goal - MaxSeconds, 0.0f ); // 粗く進める、先頭の時間。
		for ( int32 Index = 0; Index < 8 && Skipped > 0.0f; ++Index )
		{
			AdvancePreview( State, Skipped / 8.0f );
		}
		const float32 Step = NMath::Max( FineStep, ( Goal - State.PreviewElapsed ) / MaxSteps );
		const int64 EndTicks = NPlatformTime::GetTicks() + NPlatformTime::GetTicksPerSecond() * BudgetMilliseconds / 1000;
		while ( Goal - State.PreviewElapsed > 1.0e-4f && NPlatformTime::GetTicks() < EndTicks )
		{
			AdvancePreview( State, NMath::Min( Step, Goal - State.PreviewElapsed ) );
		}
		// 途中で打ち切っても、続く変更で目標の時刻が縮み続けないようにする。
		State.PreviewElapsed = Goal;
	}
}

void NDebugUI::UpdateEffectEditor( FEffectEditorState& State, float32 DeltaTime )
{
	// 文書の変更で再生を作り直したか。最初からの再生では早送りしない。
	bool bResumePreview = false;
	if ( State.PlaybackRevision != State.Document.GetRevision() || State.bPreviewRebuildPending )
	{
		// 一度だけの再生が終わった後の変更は、最初から見せる。
		if ( State.PlaybackRevision == ~0u || ( State.Playback.IsValid() && State.Playback->IsFinished() ) )
		{
			RestartEffectPreview( State );
		}
		bResumePreview = State.PreviewElapsed > 0.0f;
		State.bPreviewRebuildPending = false;
		State.Playback.Reset();
		State.FinishedTime = 0.0f;
		State.PlaybackRevision = State.Document.GetRevision();
		State.Issues = State.Document.Get().Validate();
		// 選択が削除・取り消しで範囲外になった場合だけ補正する。
		const int32 NumEmitters = State.Document.Get().Emitters.Num();
		State.SelectedEmitter = NumEmitters > 0 ? NMath::Clamp( State.SelectedEmitter, 0, NumEmitters - 1 ) : INDEX_NONE;
		// 未保存の変更を、共有アセットや既に作った再生へ書き込まない。
		const TSharedPtr<FParticleEffectDefinition> Snapshot = MakeShared<FParticleEffectDefinition>( State.Document.Get() );
		for ( int32 Index = 0; Index < Snapshot->Emitters.Num(); ++Index )
		{
			// 乱数はエミッターの番号で決まるので、取り除かずに発生だけを止め、ほかのエミッターの姿を変えない。
			if ( !NEffectEditorUI::IsEmitterVisible( State, Index ) )
			{
				Snapshot->Emitters[Index].Rate = 0.0f;
				Snapshot->Emitters[Index].Bursts.Empty();
			}
		}
		if ( !FParticleEffectDefinition::HasErrors( State.Issues ) )
		{
			State.Playback = NEffect::CreateParticlePlayback( Snapshot, GetAppSubsystem<CAssetSubsystem>(), FEffectPlayParams(), FTransform::Identity, "editor" );
		}
	}
	if ( State.Playback.IsValid() )
	{
		// 選択中のエミッターに関係なく、文書内のどれかの雷が終点を使うか。
		const bool bPathUsesTarget = NEffectEditorUI::FindTargetPathEmitter( State.Document.Get() ) != nullptr;
		const FVector3& Target = State.PreviewTargetPosition;
		if ( bPathUsesTarget && State.bPreviewTargetEnabled && NMath::IsFinite( Target.x ) && NMath::IsFinite( Target.y ) && NMath::IsFinite( Target.z ) )
		{
			State.Playback->SetTargetPosition( Target );
		}
		else
		{
			State.Playback->ClearTargetPosition();
		}
		if ( bResumePreview )
		{
			FastForwardPreview( State );
		}
	}
	if ( !State.bPlaying || !State.Playback.IsValid() || !NMath::IsFinite( DeltaTime ) || DeltaTime <= 0.0f )
	{
		return;
	}
	// 長く止まっていた直後も、編集画面の粒子が一度に遠くへ飛ばないようにする。
	const float32 Step = NMath::Clamp( DeltaTime, 0.0f, 0.1f ) * ( NMath::IsFinite( State.PreviewSpeed ) ? NMath::Clamp( State.PreviewSpeed, 0.0f, 4.0f ) : 1.0f );
	AdvancePreview( State, Step );
	if ( State.bRepeatPreview && State.Playback->IsFinished() )
	{
		State.FinishedTime += Step;
		if ( State.FinishedTime >= 0.75f )
		{
			RestartEffectPreview( State );
		}
	}
}

void NDebugUI::ReleaseEffectEditor( FEffectEditorState& State )
{
	RestartEffectPreview( State );
	ResetPreviewTargetState( State );
	State.Surface.Release();
	State.FlipbookSheetCache.Reset();
	State.FlipbookSheetCachePath.Empty();
	State.bFlipbookSheetLoadAttempted = false;
	State.FlipbookValidationCacheKey = ~0ull;
	State.FlipbookValidationIssues.Empty();
	State.UVDistortionTextureCache.Reset();
	State.UVDistortionTextureCachePath.Empty();
	State.bUVDistortionTextureLoadAttempted = false;
}

bool NEffectEditorUI::RequestAction( FEffectEditorState& State, FEffectEditorState::EPending Action, const FString& Path, bool* pOpen )
{
	if ( State.Document.IsDirty() )
	{
		State.Pending = Action;
		State.PendingPath = Path;
		State.bRequestUnsavedPopup = true;
		return false;
	}
	return ExecuteAction( State, Action, Path, pOpen );
}

bool NEffectEditorUI::CompletePendingAction( FEffectEditorState& State, bool bSave, bool* pOpen )
{
	if ( State.Pending == FEffectEditorState::EPending::None )
	{
		return false;
	}
	if ( bSave && !NDebugUI::SaveEffectFile( State, State.FilePath.IsEmpty() ? State.SaveAsPath : State.FilePath ) )
	{
		return false;
	}
	if ( !ExecuteAction( State, State.Pending, State.PendingPath, pOpen ) )
	{
		return false;
	}
	State.Pending = FEffectEditorState::EPending::None;
	State.PendingPath.Empty();
	State.bRequestUnsavedPopup = false;
	return true;
}

void NDebugUI::DrawEffectEditor( FEffectEditorState& State, bool* pOpen )
{
	if ( !State.bInitialized )
	{
		NewEffect( State );
	}
	RescanFiles( State );
	ImGui::SetNextWindowSize( ImVec2( 1120.0f, 660.0f ), ImGuiCond_FirstUseEver );
	// ×を押しても、未保存確認が済むまで実際の表示フラグは下げない。
	bool bWindowOpen = true;
	// 折り畳み時にも、閉じる要求の確認だけは処理する。
	const bool bExpanded = ImGui::Begin( NEditorCulture::Text( "エフェクト###EffectEditor", "Effect editor###EffectEditor" ), pOpen != nullptr ? &bWindowOpen : nullptr, ImGuiWindowFlags_MenuBar );
	if ( !bWindowOpen )
	{
		NEffectEditorUI::RequestAction( State, FEffectEditorState::EPending::Close, FString(), pOpen );
	}
	if ( bExpanded && ( pOpen == nullptr || *pOpen ) )
	{
		DrawMenu( State, pOpen );
		if ( pOpen == nullptr || *pOpen )
		{
			ImGui::Text( "%s%s", State.FilePath.IsEmpty() ? NEditorCulture::Text( "（新しいエフェクト）", "(new effect)" ) : UI_TEXT( State.FilePath ), State.Document.IsDirty() ? " *" : "" );
			// 設定を十分な幅で読みつつ、小さい画面ではプレビュー領域も残す。
			const float LeftWidth = NMath::Min( 460.0f, ImGui::GetContentRegionAvail().x * 0.46f );
			ImGui::BeginChild( "EffectDefinition", ImVec2( LeftWidth, -28.0f ), ImGuiChildFlags_Borders );
			NEffectEditorUI::DrawDefinitionPanel( State );
			ImGui::EndChild();
			ImGui::SameLine();
			UpdateEffectEditor( State, ImGui::GetIO().DeltaTime );
			ImGui::BeginChild( "EffectPreview", ImVec2( 0.0f, -28.0f ), ImGuiChildFlags_Borders );
			NEffectEditorUI::DrawPreview( State );
			NEffectEditorUI::DrawTimeline( State );
			ImGui::EndChild();
			if ( State.bStatusIsError )
			{
				NDebugUI::PushWarningColor();
			}
			ImGui::TextUnformatted( UI_TEXT( State.StatusMessage ) );
			if ( State.bStatusIsError )
			{
				NDebugUI::PopWarningColor();
			}
		}
	}
	DrawUnsavedDialog( State, pOpen );
	if ( !ImGui::IsAnyItemActive() )
	{
		State.Document.EndEditSession();
	}
	ImGui::End();
}
