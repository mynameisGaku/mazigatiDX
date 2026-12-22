#include "Library/DebugUI/Common/EditorCulture.h"
#include "WorldEditor.h"
#include "Library/DebugUI/Common/EditorLog.h"


#include "Library/Core/Log/Log.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/Framework/Asset/EditorAssetInfo.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Loading/AssetPathResolver.h"
#include "Library/Framework/Asset/Model/StaticModelSurface.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/World/Editor/EditorPicking.h"
#include "Library/Framework/World/Editor/EditorPlacement.h"
#include "Library/Framework/World/Editor/WorldRegeneration.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"
#include "Library/Framework/World/Runtime/WorldExport.h"
#include "Library/Framework/World/Runtime/WorldPostProcess.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"
#include "Library/Platform/System/FileSystem.h"
#include "VendorModules/ImGui/imgui_internal.h"   // NavMoveRequestCancel（Tab で、ImGui が入力欄へ移るのを止める）

//=============================================================================
// 共通の補助
//=============================================================================
CAssetSubsystem* NWorldEditorUI::GetAssets()
{
	return GetAppSubsystem<CAssetSubsystem>();
}

void NWorldEditorUI::SetNextWindowRect( float32 X, float32 Y, float32 Width, float32 Height )
{
	const ImGuiViewport* Main = ImGui::GetMainViewport();
	ImGui::SetNextWindowPos( ImVec2( Main->WorkPos.x + Main->WorkSize.x * X, Main->WorkPos.y + Main->WorkSize.y * Y ), ImGuiCond_FirstUseEver );
	ImGui::SetNextWindowSize( ImVec2( Main->WorkSize.x * Width, Main->WorkSize.y * Height ), ImGuiCond_FirstUseEver );
}

void NWorldEditorUI::SetStatus( FWorldEditorState& S, const FString& Text, bool bError )
{
	S.StatusMessage = Text;
	S.bStatusIsError = bError;
	if ( bError )
	{
		LOG( LogEditorUI, Warning, "%s", *Text );
	}
}

void NWorldEditorUI::RescanFiles( FWorldEditorState& S, bool bForce )
{
	CAssetSubsystem* Assets = GetAssets();
	if ( Assets == nullptr )
	{
		return;
	}
	const double Now = ImGui::GetTime();
	if ( !bForce && Now - S.LastScanTime < 3.0 )
	{
		return;
	}
	S.LastScanTime = Now;

	const FString Root = Assets->GetRootDirectory();
	S.ModelFiles = NFileSystem::ListFilesRecursive( Root, NWorldProperty::GetAssetExtensions( "Model" ) );
	S.TextureFiles = NFileSystem::ListFilesRecursive( Root, { ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".dds" } );
	S.SoundFiles = NFileSystem::ListFilesRecursive( Root, Assets->GetReadableSoundExtensions() );
	S.AnimationFiles = NFileSystem::ListFilesRecursive( Root, { ".gxmodelanim" } );
	S.WorldFiles = NFileSystem::ListFilesRecursive( Root, { ".gxworld" } );
	S.EffectFiles = NFileSystem::ListFilesRecursive( Root, { ".gxeffect" } );
	S.ClassAssetFiles.Reset();
}

void NWorldEditorUI::RefreshIssues( FWorldEditorState& S )
{
	const uint32 Revision = S.Session.Document.GetRevision();
	if ( S.IssuesRevision == Revision )
	{
		return;
	}
	S.IssuesRevision = Revision;
	S.Issues = NWorld::ValidateWorld( S.Session.Document.Get(), S.AssetInfo.Get(), S.Session.FilePath );
}

FEditorShapeContext NWorldEditorUI::MakeShapeContext( FWorldEditorState& S )
{
	FEditorShapeContext Context;
	Context.Assets = S.AssetInfo.Get();
	Context.Camera = &S.Session.Camera;
	Context.Viewport = S.View;
	Context.HiddenObjects = &S.HiddenInEditor;
	Context.AppendClassColliders = [&S]( const FWorldObject& Object, const FTransform& Transform, TArray<FEditorShape>& Shapes ) { AppendClassColliders( S, Object, Transform, Shapes ); };
	return Context;
}

FVector3 NWorldEditorUI::GetViewCenterPlacement( FWorldEditorState& S )
{
	const FEditorRay Ray = S.Session.Camera.ScreenToRay( S.View, static_cast<float32>( S.View.Width ) * 0.5f, static_cast<float32>( S.View.Height ) * 0.5f );
	FEditorPlacementOptions Options;
	if ( S.Session.bSnap )
	{
		Options.SnapStep = S.Session.MoveSnap;
	}
	return NWorldEditor::ComputePlacement( Ray, &S.Session.Document.Get(), MakeShapeContext( S ), Options ).Position;
}

void NWorldEditorUI::FrameAll( FWorldEditorState& S )
{
	CWorldEditorSession& Session = S.Session;
	TArray<int32> All;
	for ( const FWorldObject& Object : Session.Document.Get().Objects )
	{
		All.Add( Object.Id );
	}
	auto Context = MakeShapeContext( S ); // 通常の選択と同じ当たり判定も含める。
	Context.Camera = nullptr; // 目印の大きさをカメラの距離に依存させない。
	FVector3 Center;
	float32 Radius = 0.0f;
	if ( NWorldEditor::ComputeBoundingSphere( Session.Document.Get(), All, Context, Center, Radius ) )
	{
		Session.Camera.Focus( Center, NMath::Max( Radius, 2.0f ), S.View );
	}
	else
	{
		Session.Camera = FEditorCamera();
	}
}

// 選んだカメラの姿勢だけを編集視点に合わせる。親の変換と元の拡大率は保つ。
void NWorldEditorUI::AlignCameraToView( FWorldEditorState& S, int32 ObjectId )
{
	const auto* Object = S.Session.Document.Get().FindObject( ObjectId ); // カメラが削除された直後の入力は捨てる。
	if ( !Object || !Object->Camera.IsSet() )
	{
		return;
	}
	const auto& Eye = S.Session.Camera; // 距離ではなく正規化した前方と上方向から回転を作る。
	NWorldEdit::FWorldTransformMask Mask; // 親の大きさを考慮して位置と回転だけを更新する。
	Mask.bScale = false;
	NWorldEdit::SetWorldTransform( S.Session.Document, ObjectId, FTransform( Eye.GetEye(), FQuaternion::LookRotation( Eye.GetForward(), Eye.GetUp() ) ), Mask );
}

// カメラの配置と部品の追加をまとめ、元に戻すと一回で両方が消えるようにする。
int32 NWorldEditorUI::CreateCameraAt( FWorldEditorState& S, const FVector3& Position )
{
	auto& Document = S.Session.Document; // 通常のアクターと同じ選択と履歴を使う。
	FWorldCamera Lens; // 自動有効化するのは最初の一台だけ。
	Lens.bAutoActivate = true;
	for ( const auto& Other : Document.Get().Objects )
	{
		if ( Other.Camera.IsSet() )
		{
			Lens.bAutoActivate = false;
			break;
		}
	}
	const auto& Eye = S.Session.Camera; // クリックでもドラッグでも現在の向きを引き継ぐ。
	Lens.FovY = S.View.FovY;
	const TWorldDocument::FBatch Batch( Document ); // 位置、レンズ、向きを同じ編集にする。
	const int32 Id = S.Session.CreateEmpty( Position, "CameraActor" ); // 配置パネルからは最上位に作成する。
	if ( FWorldObject* Object = NWorldEdit::EditObject( Document, Id ) )
	{
		Object->Camera = Lens;
		Object->Transform = FWorldTransform::FromTransform( FTransform( Position, FQuaternion::LookRotation( Eye.GetForward(), Eye.GetUp() ) ) );
	}
	return Id;
}

// 一覧から追加したときは画面に映っていた位置から再生できるようにする。
void NWorldEditorUI::CreateCameraAtView( FWorldEditorState& S )
{
	if ( CreateCameraAt( S, S.Session.Camera.GetEye() ) != WorldNoId )
	{
		S.PlacementHistory.Record( "Camera" );
	}
}

// 範囲と画面効果の設定をアクターと同じ履歴にまとめ、初期状態では既存の見た目を保つ。
int32 NWorldEditorUI::CreatePostProcessVolumeAt( FWorldEditorState& S, const FVector3& Position )
{
	auto& Document = S.Session.Document; // 通常の配置と同じ選択と履歴を使う。
	const TWorldDocument::FBatch Batch( Document ); // 取り消すと部品とアクターが一緒に消える。
	const int32 Id = S.Session.CreateEmpty( Position, "PostProcessVolume" ); // ドロップ位置を範囲の中心とする。
	if ( FWorldObject* Object = NWorldEdit::EditObject( Document, Id ) )
	{
		Object->PostProcessVolume = FWorldPostProcessVolume();
	}
	return Id;
}

void NWorldEditorUI::CreateEmptyAtView( FWorldEditorState& S )
{
	S.Session.CreateEmpty( GetViewCenterPlacement( S ) );
}

void NWorldEditorUI::CreateColliderAtView( FWorldEditorState& S, EWorldColliderShape Shape, bool bTrigger )
{
	S.Session.CreateCollider( Shape, bTrigger, GetViewCenterPlacement( S ) );
}

void NWorldEditorUI::CreateAssetAtView( FWorldEditorState& S, const FString& AssetPath )
{
	if ( S.Session.CreateAsset( AssetPath, GetViewCenterPlacement( S ), S.AssetInfo.Get() ) == WorldNoId )
	{
		SetStatus( S, NEditorCulture::Text( "配置できません：", "Cannot place " ) + AssetPath + NEditorCulture::Text( "（未対応の形式）", " (unsupported format)" ), true );
	}
}

//=============================================================================
// ファイル
//=============================================================================
namespace
{
	FString NormalizePath( const FString& Path ) { return Path.Replace( "\\", "/" ); }

	FString EnsureWorldExtension( const FString& Path )
	{
		FString Result = NormalizePath( Path.TrimStartAndEnd() );
		if ( !Result.IsEmpty() && !Result.EndsWith( ".gxworld", ESearchCase::IgnoreCase ) )
		{
			Result += ".gxworld";
		}
		return Result;
	}
}

bool NDebugUI::OpenWorldFile( FWorldEditorState& S, const FString& AssetPath )
{
	CAssetSubsystem* Assets = NWorldEditorUI::GetAssets();
	const FString Path = NormalizePath( AssetPath );
	if ( Assets == nullptr )
	{
		NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "アセット管理が停止中", "Asset manager unavailable" ), true );
		return false;
	}
	const TSharedPtr<CWorldAsset> Asset = Assets->LoadWorld( Path );
	if ( !Asset.IsValid() )
	{
		NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "開けません：", "Cannot open " ) + Path + NEditorCulture::Text( "（ログ参照）", " (see log)" ), true );
		return false;
	}
	S.Session.Reset( Asset->GetDefinition(), Path );
	S.SaveAsPath.Empty();
	S.MeshViews.Empty();   // 別worldで同じIdと形状が再生時計を引き継がないようにする
	S.ModelPreviews.Empty(); // 前のworldの専用model instanceと効果資源を解放する
	S.EffectPreviews.Empty();   // 同じ Id と部品でも、前のワールドで生まれた粒子は引き継がない
	S.Collapsed.Empty();
	S.HiddenInEditor.Empty();
	S.PinnedObject = WorldNoId;
	S.InspectorObject = WorldNoId;
	S.InspectorComponents.Reset();
	S.InspectorFilter.Empty();
	S.LastClickedId = WorldNoId;
	if ( S.AssetInfo.IsValid() )
	{
		S.AssetInfo->Clear();
	}
	NWorldEditorUI::FrameAll( S );
	for ( const FString& Warning : Asset->GetLoadWarnings() )
	{
		LOG( LogEditorUI, Warning, "%s: %s", *Path, *Warning );
	}
	// 新規作成直後も次の定期走査を待たず、プロジェクトの一覧で選べるようにする。
	if ( S.WorldFiles.Find( Path ) == INDEX_NONE && !CAssetPathResolver::IsEnginePath( Path ) )
	{
		S.WorldFiles.Add( Path );
	}
	// ファイル名と個数はステータス欄にあるので、読み込み時の修復だけを知らせる。
	NWorldEditorUI::SetStatus( S, Asset->GetLoadWarnings().IsEmpty() ? "" : NEditorCulture::Text( "読み込み時に修復", "Repaired on load" ) );
	return true;
}

void NDebugUI::NewWorld( FWorldEditorState& S )
{
	FWorldDefinition World; // 新規のワールドには太陽と全域に効く画面効果を用意する。
	NWorld::AddDefaultEnvironment( World );
	S.Session.Reset( World, FString() );
	S.SaveAsPath.Empty();
	S.MeshViews.Empty();   // 新しいworldへ前のpreview clockとbufferを持ち込まない
	S.ModelPreviews.Empty(); // 新しいworldへ前のmodel instanceと効果資源を持ち込まない
	S.EffectPreviews.Empty();   // 新しい文書では、前の再生と終了後の待ち時間を捨てる
	S.Collapsed.Empty();
	S.HiddenInEditor.Empty();
	S.PinnedObject = WorldNoId;
	S.InspectorObject = WorldNoId;
	S.InspectorComponents.Reset();
	S.InspectorFilter.Empty();
	S.LastClickedId = WorldNoId;
	S.Session.Camera = FEditorCamera();
	NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "新規ワールド", "New world" ) );
}

bool NDebugUI::SaveWorldFile( FWorldEditorState& S, const FString& AssetPath )
{
	CAssetSubsystem* Assets = NWorldEditorUI::GetAssets();
	const FString Path = EnsureWorldExtension( AssetPath.IsEmpty() ? S.Session.FilePath : AssetPath );
	if ( Path.IsEmpty() || Assets == nullptr )
	{
		return false;
	}
	if ( S.Session.IsGizmoDragging() )
	{
		S.Session.EndGizmoDrag();
	}
	const auto& World = S.Session.Document.Get(); // 開いているファイルへ保存するときだけ、その内容を更新する。
	if ( Path != S.Session.FilePath && NWorldEdit::IsGenerated( World ) )
	{
		// 同名の手編集済みアセットを置き換えない。ダイアログ表示後の競合も新規作成時に判定する。
		FString Error; // 初回保存に失敗した場合は未保存の文書とその履歴を維持する。
		if ( !NWorld::ExportWorld( Assets->GetRootDirectory(), Path, World, Error ) )
		{
			NWorldEditorUI::SetStatus( S, Error, true );
			return false;
		}
	}
	else if ( !Assets->SaveWorld( Path, World ) )
	{
		NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "保存できません：", "Cannot save " ) + Path + NEditorCulture::Text( "（ログ参照）", " (see log)" ), true );
		return false;
	}
	S.Session.FilePath = Path;
	S.Session.Document.MarkSaved();
	NWorldEditorUI::RescanFiles( S, true );
	const bool bHasErrors = NWorld::HasErrors( NWorld::ValidateWorld( S.Session.Document.Get(), S.AssetInfo.Get(), S.Session.FilePath ) );
	NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "保存済み：", "Saved " ) + Path + ( bHasErrors ? NEditorCulture::Text( "（エラーあり）", " (errors)" ) : "" ), false );
	return true;
}

bool NWorldEditorUI::MakePrefabFromSelection( FWorldEditorState& S, const FString& Path )
{
	CWorldEditorSession& Session = S.Session;
	CAssetSubsystem* Assets = GetAssets();
	const FString File = EnsureWorldExtension( Path );
	if ( File.IsEmpty() || Assets == nullptr || S.Session.GetSelection().IsEmpty() )
	{
		return false;
	}
	if ( NWorld::NormalizeAssetPath( File ) == NWorld::NormalizeAssetPath( Session.FilePath ) )
	{
		SetStatus( S, NEditorCulture::Text( "同一ワールドは配置できません", "Cannot place the current world" ), true );
		return false;
	}
	const int32 Primary = Session.GetPrimary() != WorldNoId ? Session.GetPrimary() : Session.GetSelection()[0];
	const FVector3 Origin = NWorld::ComputeWorldTransform( Session.Document.Get(), Primary ).Position;
	const FString Name = NWorldEditor::GetAssetDisplayName( File );
	const FWorldDefinition Contents = NWorldEdit::ExtractSubWorld( Session.Document.Get(), Session.GetSelection(), Origin, Name );
	if ( Contents.Objects.IsEmpty() )
	{
		SetStatus( S, NEditorCulture::Text( "対象なし", "Empty selection" ), true );
		return false;
	}
	if ( !Assets->SaveWorld( File, Contents ) )
	{
		SetStatus( S, NEditorCulture::Text( "保存できません：", "Cannot save " ) + File + NEditorCulture::Text( "（ログ参照）", " (see log)" ), true );
		return false;
	}
	S.ModelPreviews.Empty(); // 古いworld cacheを消す前に専用instanceとsource参照を解放する
	if ( S.AssetInfo.IsValid() )
	{
		S.AssetInfo->Clear();   // 同じファイルの古い中身を、捨てる
	}
	const int32 Id = Session.ReplaceSelectionWithPrefab( File, Origin, Name );
	RescanFiles( S, true );
	if ( Id == WorldNoId )
	{
		SetStatus( S, NEditorCulture::Text( "保存済み：", "Saved " ) + File + NEditorCulture::Text( "（置換失敗）", " (replacement failed)" ), true );
		return false;
	}
	SetStatus( S, FString::Printf( NEditorCulture::Text( "%d 個をプレハブ化：%s", "Saved %d objects as %s" ), Contents.Objects.Num(), *File ) );
	return true;
}

void NDebugUI::ReleaseWorldEditor( FWorldEditorState& S )
{
	NWorldEditorUI::ReleaseViewport( S );
	S.MeshViews.Empty();   // 頂点バッファを、画像と同じく、アセットの片付けの前に手放す
	S.ModelPreviews.Empty(); // model geometryとsource参照をasset cache解放前に手放す
	S.EffectPreviews.Empty();   // 粒子の画像も同じ
	S.AssetInfo.Reset();
}

//=============================================================================
// 操作の予約（未保存の変更があれば、確認してから）
//=============================================================================
namespace
{
	void ExecutePending( FWorldEditorState& S )
	{
		const FWorldEditorState::EPending Action = S.Pending;
		const FString Path = S.PendingPath;
		S.Pending = FWorldEditorState::EPending::None;
		switch ( Action )
		{
		case FWorldEditorState::EPending::New: NDebugUI::NewWorld( S ); break;
		case FWorldEditorState::EPending::FromCode: NWorldEditorUI::NewWorldFromCode( S ); break;
		case FWorldEditorState::EPending::Open: NDebugUI::OpenWorldFile( S, Path ); break;
		case FWorldEditorState::EPending::Close: S.bCloseRequested = true; break;
		case FWorldEditorState::EPending::None: break;
		}
	}

	void RequestAction( FWorldEditorState& S, FWorldEditorState::EPending Action, const FString& Path = FString() )
	{
		S.Pending = Action;
		S.PendingPath = Path;
		if ( S.Session.Document.IsDirty() )
		{
			S.bRequestOpenUnsavedPopup = true;
		}
		else
		{
			ExecutePending( S );
		}
	}

	void RequestSave( FWorldEditorState& S )
	{
		if ( S.Session.FilePath.IsEmpty() )
		{
			S.bRequestOpenSaveAsPopup = true;
			return;
		}
		NDebugUI::SaveWorldFile( S );
	}

	// 選択した階層の表示を切り替える。全て非表示のとき、または表示指定なら再表示する。
	void SetSelectionVisibility( FWorldEditorState& S, bool bForceShow )
	{
		const TArray<int32>& Selected = S.Session.GetSelection(); // 子も選択されている場合を含む。
		if ( Selected.IsEmpty() || S.Session.IsGizmoDragging() )
		{
			return;
		}
		const FWorldDefinition& World = S.Session.Document.Get(); // ワールドの保存内容は変えない。
		TSet<int32> Targets( Selected ); // 親を先に調べ、選択された階層だけを広げる。
		const bool bShow = bForceShow || S.HiddenInEditor.Includes( Targets ); // 一つでも表示中なら全体を隠す。
		const NWorld::FWorldSpawnOrder Hierarchy = NWorld::ComputeSpawnOrder( World, false ); // ゲームで無効でも表示を戻せる。
		for ( const int32 Index : Hierarchy.Order )
		{
			const FWorldObject& Object = World.Objects[Index]; // 対象の親から表示状態を引き継ぐ。
			if ( Targets.Contains( Object.Parent ) )
			{
				Targets.Add( Object.Id );
			}
		}
		for ( const int32 Id : Targets )
		{
			if ( bShow )
			{
				S.HiddenInEditor.Remove( Id );
			}
			else
			{
				S.HiddenInEditor.Add( Id );
			}
		}
	}

	// メインメニューとビューポートで、編集中のエフェクトだけを操作する。
	void DrawEffectPreviewMenu( FWorldEditorState& S )
	{
		using NEditorCulture::Text;
		if ( ImGui::MenuItem( Text( "エフェクト再生", "Play effects" ), nullptr, &S.bPlayEffects ) )
		{
			S.bPauseEffects = false;
		}
		ImGui::MenuItem( Text( "エフェクトを一時停止", "Pause effects" ), nullptr, &S.bPauseEffects, S.bPlayEffects );
		if ( ImGui::MenuItem( Text( "エフェクトを最初から再生", "Restart effects" ), nullptr, false, S.bPlayEffects ) )
		{
			S.bPauseEffects = false;
			++S.EffectRestartSerial;
		}
	}

	// ツールバーとキー操作のどちらからも選択専用モードを解除する。
	void SetTransformMode( FWorldEditorState& S, EEditorGizmoMode Mode )
	{
		S.bShowGizmo = true;
		S.Session.GizmoMode = Mode;
	}
}

// 独立エディターではメインメニュー、ゲーム内ではワールドのメニューとして共有する。
void NWorldEditorUI::DrawWorldMenus( FWorldEditorState& S )
{
	CWorldEditorSession& Session = S.Session; // 表示先にかかわらず同じ編集状態を操作する。
	if ( ImGui::BeginMenu( NEditorCulture::Text( "ファイル", "File" ) ) )
	{
		if ( ImGui::MenuItem( NEditorCulture::Text( "新規", "New" ), "Ctrl+N" ) )
		{
			RequestAction( S, FWorldEditorState::EPending::New );
		}
		if ( !S.InitialWorldPath.IsEmpty() && NFileSystem::FileExists( S.InitialWorldPath ) )
		{
			if ( ImGui::MenuItem( NEditorCulture::Text( "C++ から新規作成", "New from C++" ), nullptr, false, !Session.IsGizmoDragging() ) )
			{
				RequestAction( S, FWorldEditorState::EPending::FromCode );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "C++ の変更を反映...", "Update from C++..." ), nullptr, false, !Session.IsGizmoDragging() && NWorldEdit::IsGenerated( Session.Document.Get() ) ) )
			{
				S.bRequestRegeneration = NWorldEditorUI::PreviewRegeneration( S );
			}
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "開く...", "Open..." ), "Ctrl+O" ) )
		{
			S.bRequestOpenOpenPopup = true;
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "保存", "Save" ), "Ctrl+S", false, NWorldEditorUI::GetAssets() != nullptr ) )
		{
			RequestSave( S );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "名前を付けて保存...", "Save As..." ), nullptr, false, NWorldEditorUI::GetAssets() != nullptr ) )
		{
			S.bRequestOpenSaveAsPopup = true;
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "閉じる", "Close" ) ) )
		{
			RequestAction( S, FWorldEditorState::EPending::Close );
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( NEditorCulture::Text( "編集", "Edit" ) ) )
	{
		if ( ImGui::MenuItem( NEditorCulture::Text( "元に戻す", "Undo" ), "Ctrl+Z", false, Session.Document.CanUndo() && !Session.IsGizmoDragging() ) )
		{
			Session.Undo();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "やり直す", "Redo" ), "Ctrl+Y", false, Session.Document.CanRedo() && !Session.IsGizmoDragging() ) )
		{
			Session.Redo();
		}
		ImGui::Separator();
		const bool bHasSelection = !Session.GetSelection().IsEmpty();
		if ( ImGui::MenuItem( NEditorCulture::Text( "複製", "Duplicate" ), "Ctrl+D", false, bHasSelection ) )
		{
			Session.DuplicateSelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "コピー", "Copy" ), "Ctrl+C", false, bHasSelection ) )
		{
			Session.CopySelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "貼り付け", "Paste" ), "Ctrl+V", false, Session.CanPaste() ) )
		{
			Session.Paste();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "削除", "Delete" ), "Del", false, bHasSelection ) )
		{
			Session.DeleteSelection();
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "すべて選択", "Select All" ), "Ctrl+A" ) )
		{
			Session.SelectAll();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "グループ化", "Group" ), "Ctrl+G", false, bHasSelection ) )
		{
			Session.GroupSelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "グループ解除", "Ungroup" ), "Ctrl+Shift+G", false, bHasSelection ) )
		{
			Session.UngroupSelection();
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "選択を注視", "Focus Selection" ), "F", false, bHasSelection ) )
		{
			Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "プレハブを作成...", "Create Prefab..." ), nullptr, false, bHasSelection && !Session.IsMeshEditing() ) )
		{
			S.bRequestOpenMakePrefabPopup = true;
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "プレハブを展開", "Unpack Prefab" ), nullptr, false, bHasSelection && S.AssetInfo.IsValid() && !Session.IsMeshEditing() ) )
		{
			const int32 NumUnpacked = Session.UnpackPrefabs( Session.GetSelection(), *S.AssetInfo );
			NWorldEditorUI::SetStatus( S, NumUnpacked > 0 ? FString::Printf( NEditorCulture::Text( "%d 個を展開", "Unpacked %d prefabs" ), NumUnpacked ) : FString( NEditorCulture::Text( "展開できるプレハブなし", "No prefab to unpack" ) ), NumUnpacked == 0 );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( Session.IsMeshEditing() ? NEditorCulture::Text( "メッシュ編集を終了", "Finish Editing Mesh" ) : NEditorCulture::Text( "メッシュを編集", "Edit Mesh" ), "Tab", false, bHasSelection || Session.IsMeshEditing() ) )
		{
			NWorldEditorUI::ToggleMeshEdit( S );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "メッシュに変換", "Convert Models to Meshes" ), nullptr, false, bHasSelection && S.AssetInfo.IsValid() && !Session.IsMeshEditing() ) )
		{
			const int32 NumConverted = Session.ConvertSelectionToMeshes( *S.AssetInfo );
			NWorldEditorUI::SetStatus( S, NumConverted > 0 ? FString::Printf( NEditorCulture::Text( "%d 個を変換（画像と色を除く）", "Converted %d models without textures and colors" ), NumConverted ) : FString( NEditorCulture::Text( "変換できるモデルなし", "No convertible model" ) ), NumConverted == 0 );
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( NEditorCulture::Text( "追加", "Add" ) ) )
	{
		if ( ImGui::MenuItem( NEditorCulture::Text( "空のオブジェクト", "Empty Object" ) ) )
		{
			NWorldEditorUI::CreateEmptyAtView( S );
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "箱型コライダー", "Box Collider" ) ) )
		{
			NWorldEditorUI::CreateColliderAtView( S, EWorldColliderShape::Box, false );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "球型コライダー", "Sphere Collider" ) ) )
		{
			NWorldEditorUI::CreateColliderAtView( S, EWorldColliderShape::Sphere, false );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "カプセル型コライダー", "Capsule Collider" ) ) )
		{
			NWorldEditorUI::CreateColliderAtView( S, EWorldColliderShape::Capsule, false );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "トリガーボックス", "Trigger Box" ) ) )
		{
			NWorldEditorUI::CreateColliderAtView( S, EWorldColliderShape::Box, true );
		}
		ImGui::Separator();
		if ( ImGui::BeginMenu( NEditorCulture::Text( "メッシュ", "Mesh" ) ) )
		{
			for ( int32 i = 0; i < NEditMesh::NumPrimitives; ++i )
			{
				if ( ImGui::MenuItem( NWorldEditorUI::GetShapeLabel( static_cast<EEditMeshPrimitive>( i ) ) ) )
				{
					NWorldEditorUI::CreateMeshAtView( S, static_cast<EEditMeshPrimitive>( i ) );
				}
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenu();
	}
	if ( ImGui::BeginMenu( NEditorCulture::Text( "表示", "View" ) ) )
	{
		ImGui::MenuItem( NEditorCulture::Text( "アウトライナー", "Outliner" ), nullptr, &S.bShowOutliner );
		ImGui::MenuItem( NEditorCulture::Text( "詳細", "Details" ), nullptr, &S.bShowInspector );
		ImGui::MenuItem( NEditorCulture::Text( "アクターを配置", "Place Actors" ), nullptr, &S.bShowPlacement );
		ImGui::MenuItem( NEditorCulture::Text( "ワールドの素材", "World Assets" ), nullptr, &S.bShowAssets );
		ImGui::MenuItem( NEditorCulture::Text( "問題", "Issues" ), nullptr, &S.bShowIssues );
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "選択した階層の表示切替", "Toggle selected hierarchy" ), "H", false, !Session.GetSelection().IsEmpty() ) )
		{
			SetSelectionVisibility( S, false );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "すべて再表示", "Show all" ), "Ctrl+H", false, !S.HiddenInEditor.IsEmpty() ) )
		{
			S.HiddenInEditor.Empty();
		}
		ImGui::MenuItem( NEditorCulture::Text( "グリッド", "Grid" ), nullptr, &S.bShowGrid );
		ImGui::MenuItem( NEditorCulture::Text( "名前", "Names" ), nullptr, &S.bShowNames );
		ImGui::MenuItem( NEditorCulture::Text( "ギズモ", "Gizmo" ), nullptr, &S.bShowGizmo );
		DrawEffectPreviewMenu( S );
		if ( ImGui::BeginMenu( NEditorCulture::Text( "当たり判定", "Colliders" ) ) )
		{
			using EView = FWorldEditorState::EColliderView; // ビューポートと同じ表示範囲。
			if ( ImGui::MenuItem( NEditorCulture::Text( "なし", "Off" ), nullptr, S.GetColliderView() == EView::Off ) )
			{
				S.SetColliderView( EView::Off );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "選択のみ", "Selected only" ), nullptr, S.GetColliderView() == EView::Selected ) )
			{
				S.SetColliderView( EView::Selected );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "すべて", "All" ), "Alt+C", S.bShowAllColliders ) )
			{
				S.SetColliderView( EView::All );
			}
			ImGui::EndMenu();
		}
		ImGui::Separator();
		if ( ImGui::MenuItem( NEditorCulture::Text( "全体を表示", "Frame All" ) ) )
		{
			NWorldEditorUI::FrameAll( S );
		}
		if ( ImGui::MenuItem( NEditorCulture::Text( "アセット再読み込み", "Reload Assets" ) ) )
		{
			S.ModelPreviews.Empty(); // reloadでsourceや効果画像を入れ替える前にpreviewを解放する
			if ( S.AssetInfo.IsValid() )
			{
				S.AssetInfo->Clear();
			}
			NWorldEditorUI::RescanFiles( S, true );
			S.IssuesRevision = ~0u;
		}
		ImGui::EndMenu();
	}
}

namespace
{
	// 変形と表示の操作に使う図柄。文字フォントの収録範囲に依存しない。
	enum class EWorldTool
	{
		Move,      // 移動。
		Rotate,    // 回転。
		Scale,     // 拡大縮小。
		World,     // ワールド軸。
		Local,     // ローカル軸。
		Gizmo,     // 操作用の軸を表示する。
		Hidden,    // 操作用の軸を隠す。
		Snap,      // 値を指定した刻みにそろえる。
		Undo,      // 戻す。
		Redo,      // やり直す。
		Focus,     // 選択対象を画面中央に収める。
		Colliders, // 衝突形状の表示。
	};

	// 一辺 16 の座標で描き、フォントに合わせて大きさを変える。原点は図柄の中央。
	void DrawWorldToolIcon( EWorldTool Tool, ImVec2 Center, float32 Unit, ImU32 Color )
	{
		ImDrawList* Draw = ImGui::GetWindowDrawList(); // ツールバーと同じ描画先。
		const float32 Stroke = 1.5f * Unit; // 線の太さ。
		const auto P = [&]( float32 X, float32 Y ) { return ImVec2( Center.x + X * Unit, Center.y + Y * Unit ); }; // 画面上の位置。
		const auto Line = [&]( float32 X, float32 Y, float32 U, float32 V ) { Draw->AddLine( P( X, Y ), P( U, V ), Color, Stroke ); }; // 線分。
		switch ( Tool )
		{
		case EWorldTool::Move:
			Line( -6, 0, 6, 0 );
			Line( 0, -6, 0, 6 );
			for ( float32 Sign : { -1.0f, 1.0f } )
			{
				Line( 7 * Sign, 0, 4.5f * Sign, -2.5f );
				Line( 7 * Sign, 0, 4.5f * Sign, 2.5f );
				Line( 0, 7 * Sign, -2.5f, 4.5f * Sign );
				Line( 0, 7 * Sign, 2.5f, 4.5f * Sign );
			}
			break;
		case EWorldTool::Rotate:
			Draw->PathArcTo( Center, 6.0f * Unit, 0.28f, 5.85f, 22 );
			Draw->PathStroke( Color, Stroke );
			Draw->AddTriangleFilled( P( 7, -1 ), P( 2, -2 ), P( 7, -6 ), Color );
			break;
		case EWorldTool::Scale:
			Draw->AddRect( P( -6, 1 ), P( -1, 6 ), Color, Unit, Stroke );
			Line( -1, 1, 6, -6 );
			Line( 1, -6, 6, -6 );
			Line( 6, -6, 6, -1 );
			Line( -6, -2, -6, -6 );
			Line( -6, -6, -3, -6 );
			Line( 2, 6, 6, 6 );
			Line( 6, 6, 6, 3 );
			break;
		case EWorldTool::World:
			Draw->AddCircle( Center, 7 * Unit, Color, 24, 1.3f * Unit );
			Draw->AddEllipse( Center, ImVec2( 3 * Unit, 7 * Unit ), Color, 0, 18, 1.2f * Unit );
			Line( -6, 0, 6, 0 );
			break;
		case EWorldTool::Local:
		case EWorldTool::Colliders:
			Draw->PathLineTo( P( 0, -7 ) );
			Draw->PathLineTo( P( 6, -4 ) );
			Draw->PathLineTo( P( 6, 3.5f ) );
			Draw->PathLineTo( P( 0, 7 ) );
			Draw->PathLineTo( P( -6, 3.5f ) );
			Draw->PathLineTo( P( -6, -4 ) );
			Draw->PathStroke( Color, Stroke, ImDrawFlags_Closed );
			Line( -6, -4, 0, -1 );
			Line( 0, -1, 6, -4 );
			Line( 0, -1, 0, 7 );
			break;
		case EWorldTool::Gizmo:
		case EWorldTool::Hidden:
			for ( float32 Sign : { -1.0f, 1.0f } )
			{
				Draw->AddBezierCubic( P( -7, 0 ), P( -3, Sign * 7 ), P( 3, Sign * 7 ), P( 7, 0 ), Color, Stroke, 10 );
			}
			Draw->AddCircleFilled( Center, Unit * 2.3f, Color, 12 );
			if ( Tool == EWorldTool::Hidden )
			{
				Line( -6, -6, 6, 6 );
			}
			break;
		case EWorldTool::Snap:
			Draw->AddRect( P( -6, -6 ), P( 7, 7 ), Color, Unit, Stroke );
			for ( float32 Axis : { -2.0f, 2.0f } )
			{
				Line( -6, Axis, 6, Axis );
				Line( Axis, -6, Axis, 6 );
			}
			break;
		case EWorldTool::Undo:
		case EWorldTool::Redo:
		{
			const float32 Sign = Tool == EWorldTool::Undo ? 1.0f : -1.0f; // やり直しだけ左右を反転する。
			Line( -7 * Sign, -2, -3 * Sign, -6 );
			Line( -7 * Sign, -2, -3 * Sign, 2 );
			Draw->AddBezierCubic( P( -7 * Sign, -2 ), P( 1 * Sign, -3 ), P( 6 * Sign, -3 ), P( 7 * Sign, 6 ), Color, Stroke, 12 );
			break;
		}
		case EWorldTool::Focus:
			for ( float32 X : { -1.0f, 1.0f } )
			{
				for ( float32 Y : { -1.0f, 1.0f } )
				{
					Line( 3 * X, 6 * Y, 6 * X, 6 * Y );
					Line( 6 * X, 6 * Y, 6 * X, 3 * Y );
				}
			}
			Draw->AddCircle( Center, 2.6f * Unit, Color, 12, Stroke );
			break;
		}
	}

	// カメラと表示を左へ、変形と編集を右へ置く。狭い場合も展開すると全ての操作が使える。
	void DrawToolbar( FWorldEditorState& S )
	{
		CWorldEditorSession& Session = S.Session; // キーボード操作と同じ編集状態。
		const float32 Unit = ImGui::GetFontSize() / 14.0f; // アイコンの倍率。
		const float32 Width = ImGui::GetContentRegionAvail().x; // 左右の余白を除いた表示幅。
		const float32 Gap = 4 * Unit; // グループを分ける余白。
		const float32 ButtonWidth = 23 * Unit; // クリック領域を図柄より広く取る。
		const float32 Height = 21 * Unit; // 数値欄にも合わせる高さ。
		const float32 SnapWidth = 64 * Unit; // 角度または距離の欄。
		const float32 RightWidth = ButtonWidth * 9 + SnapWidth + 3 * Gap; // 右側は文字の長さで移動させない。
		const bool bCompact = Width < RightWidth + 4 * ButtonWidth + 6 * Gap; // 小さなパネルでは右側をまとめる。
		const char* CameraTitle = NEditorCulture::Text( "パースペクティブ", "Perspective" ); // 透視投影の視点操作。
		const char* ShowTitle = NEditorCulture::Text( "表示", "Show" ); // 重ねて表示する項目。
		const bool bLabels = Width > RightWidth + 4 * ButtonWidth + 9 * Gap + ImGui::CalcTextSize( CameraTitle ).x + ImGui::CalcTextSize( ShowTitle ).x; // 狭い場合は説明をツールチップへ移す。
		ImGui::PushStyleVar( ImGuiStyleVar_FramePadding, ImVec2( 4 * Unit, 3.5f * Unit ) );
		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, Height * 0.5f );
		ImGui::PushStyleVar( ImGuiStyleVar_ItemSpacing, ImVec2( Gap, Gap ) );
		ImGui::PushStyleColor( ImGuiCol_Button, IM_COL32( 30, 31, 33, 212 ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonHovered, IM_COL32( 80, 85, 94, 250 ) );
		ImGui::PushStyleColor( ImGuiCol_ButtonActive, IM_COL32( 33, 108, 184, 255 ) );
		ImGui::PushStyleColor( ImGuiCol_FrameBg, IM_COL32( 30, 31, 33, 216 ) );
		const auto Tip = []( const char* Description ) // 操作できない場合もショートカットを確認できる。
		{
			if ( ImGui::IsItemHovered( ImGuiHoveredFlags_ForTooltip | ImGuiHoveredFlags_AllowWhenDisabled ) )
			{
				ImGui::SetTooltip( "%s", Description );
			}
		};
		const auto Button = [&]( const char* ID, EWorldTool Tool, const char* Name, const char* Description, bool bSelected = false ) // 名前を省略しても識別子と操作は保つ。
		{
			if ( bSelected )
			{
				ImGui::PushStyleColor( ImGuiCol_Button, IM_COL32( 18, 111, 207, 255 ) );
				ImGui::PushStyleColor( ImGuiCol_ButtonHovered, IM_COL32( 46, 123, 206, 255 ) );
				ImGui::PushStyleColor( ImGuiCol_ButtonActive, IM_COL32( 22, 80, 145, 255 ) );
			}
			const float32 Extra = !Name ? 0.0f : ImGui::CalcTextSize( Name ).x + 7 * Unit; // 操作名を置く幅。
			const bool bPressed = ImGui::Button( ID, ImVec2( ButtonWidth + Extra, Height ) ); // 標準ボタンのキー操作とフォーカスを使う。
			if ( bSelected )
			{
				ImGui::PopStyleColor( 3 );
			}
			const ImVec2 Min = ImGui::GetItemRectMin(); // ボタンの左上。
			const ImU32 Ink = ImGui::GetColorU32( bSelected || ImGui::IsItemHovered() ? IM_COL32( 255, 255, 255, 255 ) : IM_COL32( 209, 217, 228, 255 ) ); // 無効時の透明度も適用。
			DrawWorldToolIcon( Tool, ImVec2( Min.x + ButtonWidth * 0.5f, Min.y + Height * 0.5f ), Unit * 0.85f, Ink );
			if ( Name )
			{
				ImGui::GetWindowDrawList()->AddText( ImVec2( Min.x + ButtonWidth - 2 * Unit, Min.y + ImGui::GetStyle().FramePadding.y ), Ink, Name );
			}
			Tip( Description );
			return bPressed;
		};
		if ( Button( "##Perspective", EWorldTool::Colliders, bLabels ? CameraTitle : nullptr, CameraTitle ) )
		{
			ImGui::OpenPopup( "##CameraOptions" );
		}
		if ( ImGui::BeginPopup( "##CameraOptions" ) )
		{
			FEditorCamera& Camera = Session.Camera; // 切り替えても注視点と距離を変えない。
			if ( ImGui::MenuItem( NEditorCulture::Text( "標準の視点", "Default angle" ) ) )
			{
				Camera.Yaw = FEditorCamera().Yaw;
				Camera.Pitch = FEditorCamera().Pitch;
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "正面から", "From front" ) ) )
			{
				Camera.Yaw = 0;
				Camera.Pitch = 0;
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "上から", "From above" ) ) )
			{
				Camera.Yaw = 0;
				Camera.Pitch = FEditorCamera::MaxPitch;
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "全体を表示", "Frame all" ) ) )
			{
				NWorldEditorUI::FrameAll( S );
			}
			ImGui::Separator();
			ImGui::TextDisabled( NEditorCulture::Text( "距離 %.1f   グリッド %.3g", "Distance %.1f   Grid %.3g" ), Camera.Distance, NMath::Pow( 10.0f, NMath::Floor( NMath::Log10( NMath::Max( Camera.Distance * 0.25f, 0.01f ) ) ) ) );
			ImGui::EndPopup();
		}
		ImGui::SameLine();
		if ( Button( "##Show", EWorldTool::Gizmo, bLabels ? ShowTitle : nullptr, ShowTitle ) )
		{
			ImGui::OpenPopup( "##ShowOptions" );
		}
		if ( ImGui::BeginPopup( "##ShowOptions" ) )
		{
			if ( ImGui::BeginMenu( NEditorCulture::Text( "ライティング", "Lighting" ) ) )
			{
				NWorldEditorUI::DrawEnvironmentSettings( S );
				ImGui::EndMenu();
			}
			ImGui::MenuItem( NEditorCulture::Text( "グリッド", "Grid" ), nullptr, &S.bShowGrid );
			ImGui::MenuItem( NEditorCulture::Text( "名前", "Names" ), nullptr, &S.bShowNames );
			DrawEffectPreviewMenu( S );
			ImGui::SeparatorText( NEditorCulture::Text( "当たり判定", "Colliders" ) );
			using EView = FWorldEditorState::EColliderView; // 「表示」メニューと同じ判定範囲を変更する。
			const char* Choices[] = { NEditorCulture::Text( "なし", "Off" ), NEditorCulture::Text( "選択のみ", "Selected only" ), NEditorCulture::Text( "すべて", "All" ) }; // 衝突表示の選択肢。
			for ( int32 Index = 0; Index < 3; ++Index )
			{
				const auto View = static_cast<EView>( Index ); // 現在の表示にチェックを付ける。
				if ( ImGui::MenuItem( Choices[Index], View == EView::All ? "Alt+C" : nullptr, S.GetColliderView() == View ) )
				{
					S.SetColliderView( View );
				}
			}
			ImGui::EndPopup();
		}

		const float32 Margin = ImGui::GetContentRegionAvail().x; // 直前の項目に続く行の幅。
		const float32 Remaining = Margin + ImGui::GetCursorScreenPos().x - ImGui::GetItemRectMax().x; // 直前の項目から右端まで。
		ImGui::SameLine( 0, NMath::Max( Gap, Remaining - ( bCompact ? ButtonWidth : RightWidth ) ) );
		if ( bCompact )
		{
			if ( Button( "##Transform", EWorldTool::Move, nullptr, NEditorCulture::Text( "変形と編集", "Transform and edit" ) ) )
			{
				ImGui::OpenPopup( "##TransformTools" );
			}
		}
		if ( !bCompact || ImGui::BeginPopup( "##TransformTools" ) )
		{
			// 一連の操作を同じ地色でつなぎ、現在のモードだけを青く強調する。
			const auto Group = [&]( float32 GroupWidth )
			{
				const ImVec2 Pos = ImGui::GetCursorScreenPos(); // グループの左端。
				ImGui::GetWindowDrawList()->AddRectFilled( Pos, ImVec2( Pos.x + GroupWidth, Pos.y + Height ), IM_COL32( 30, 31, 33, 210 ), Height * 0.5f );
			};
			ImGui::PushStyleColor( ImGuiCol_Button, IM_COL32( 0, 0, 0, 0 ) );
			Group( 3 * ButtonWidth );
			if ( Button( "##Move", EWorldTool::Move, nullptr, NEditorCulture::Text( "移動  [W]", "Move  [W]" ), S.bShowGizmo && Session.GizmoMode == EEditorGizmoMode::Translate ) )
			{
				SetTransformMode( S, EEditorGizmoMode::Translate );
			}
			ImGui::SameLine( 0, 0 );
			if ( Button( "##Rotate", EWorldTool::Rotate, nullptr, NEditorCulture::Text( "回転  [E]", "Rotate  [E]" ), S.bShowGizmo && Session.GizmoMode == EEditorGizmoMode::Rotate ) )
			{
				SetTransformMode( S, EEditorGizmoMode::Rotate );
			}
			ImGui::SameLine( 0, 0 );
			if ( Button( "##Scale", EWorldTool::Scale, nullptr, NEditorCulture::Text( "拡縮  [R]", "Scale  [R]" ), S.bShowGizmo && Session.GizmoMode == EEditorGizmoMode::Scale ) )
			{
				SetTransformMode( S, EEditorGizmoMode::Scale );
			}

			ImGui::SameLine();
			Group( 2 * ButtonWidth );
			const bool bLocal = Session.GizmoSpace == EEditorGizmoSpace::Local; // 現在の操作軸。
			if ( Button( "##Axes", bLocal ? EWorldTool::Local : EWorldTool::World, nullptr, bLocal ? NEditorCulture::Text( "ワールド軸へ  [X]", "World axes  [X]" ) : NEditorCulture::Text( "ローカル軸へ  [X]", "Local axes  [X]" ), bLocal ) )
			{
				Session.GizmoSpace = bLocal ? EEditorGizmoSpace::World : EEditorGizmoSpace::Local;
			}
			ImGui::SameLine( 0, 0 );
			ImGui::BeginDisabled( Session.IsGizmoDragging() );
			if ( Button( "##Gizmo", S.bShowGizmo ? EWorldTool::Gizmo : EWorldTool::Hidden, nullptr, S.bShowGizmo ? NEditorCulture::Text( "選択のみ  [Q]", "Select only  [Q]" ) : NEditorCulture::Text( "ギズモを表示", "Show gizmo" ) ) )
			{
				S.bShowGizmo = !S.bShowGizmo;
			}
			ImGui::EndDisabled();

			ImGui::SameLine();
			Group( ButtonWidth + SnapWidth );
			if ( Button( "##Snap", EWorldTool::Snap, nullptr, NEditorCulture::Text( "スナップ切替", "Toggle snapping" ), Session.bSnap ) )
			{
				Session.bSnap = !Session.bSnap;
			}
			ImGui::SameLine( 0, 0 );
			ImGui::SetNextItemWidth( SnapWidth );
			switch ( Session.GizmoMode )
			{
			case EEditorGizmoMode::Translate:
				ImGui::DragFloat( "##MoveSnap", &Session.MoveSnap, 0.05f, 0.01f, 100.0f, "%.2g m" );
				break;
			case EEditorGizmoMode::Rotate:
				ImGui::DragFloat( "##RotateSnap", &Session.RotateSnapDegrees, 0.5f, 0.5f, 180.0f, "%.1f°" );
				break;
			case EEditorGizmoMode::Scale:
				ImGui::DragFloat( "##ScaleSnap", &Session.ScaleSnap, 0.01f, 0.01f, 10.0f, "%.2f" );
				break;
			}
			Tip( NEditorCulture::Text( "スナップ間隔", "Snap increment" ) );

			ImGui::SameLine();
			Group( 3 * ButtonWidth );
			ImGui::BeginDisabled( !Session.Document.CanUndo() || Session.IsGizmoDragging() );
			if ( Button( "##Undo", EWorldTool::Undo, nullptr, NEditorCulture::Text( "元に戻す  [Ctrl+Z]", "Undo  [Ctrl+Z]" ) ) )
			{
				Session.Undo();
			}
			ImGui::EndDisabled();
			ImGui::SameLine( 0, 0 );
			ImGui::BeginDisabled( !Session.Document.CanRedo() || Session.IsGizmoDragging() );
			if ( Button( "##Redo", EWorldTool::Redo, nullptr, NEditorCulture::Text( "やり直す  [Ctrl+Y]", "Redo  [Ctrl+Y]" ) ) )
			{
				Session.Redo();
			}
			ImGui::EndDisabled();
			ImGui::SameLine( 0, 0 );
			ImGui::BeginDisabled( Session.GetSelection().IsEmpty() );
			if ( Button( "##Focus", EWorldTool::Focus, nullptr, NEditorCulture::Text( "選択を注視  [F]", "Focus  [F]" ) ) )
			{
				Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
			}
			ImGui::EndDisabled();
			ImGui::PopStyleColor();
			if ( bCompact )
			{
				ImGui::EndPopup();
			}
		}
		ImGui::PopStyleColor( 4 );
		ImGui::PopStyleVar( 3 );
	}

	void DrawStatusBar( FWorldEditorState& S )
	{
		const CWorldEditorSession& Session = S.Session;
		ImGui::Separator();
		const FString File = Session.FilePath.IsEmpty() ? FString( NEditorCulture::Text( "名称未設定", "Untitled" ) ) : Session.FilePath;
		ImGui::Text( "%s%s", UI_TEXT( File ), Session.Document.IsDirty() ? " *" : "" );
		ImGui::SameLine();
		ImGui::TextDisabled( NEditorCulture::Text( "| %d 個   選択 %d", "| %d objects   %d selected" ), Session.Document.Get().Objects.Num(), Session.GetSelection().Num() );
		if ( !S.StatusMessage.IsEmpty() )
		{
			ImGui::SameLine();
			ImGui::TextColored( S.bStatusIsError ? ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ) : ImVec4( 0.6f, 0.9f, 0.6f, 1.0f ), "| %s", UI_TEXT( S.StatusMessage ) );
		}
	}

	//=========================================================================
	// ダイアログ
	//=========================================================================
	void DrawPopups( FWorldEditorState& S )
	{
		const char* Regenerate = NEditorCulture::Text( "C++ の変更を反映###WorldRegenerate", "Update from C++###WorldRegenerate" ); // 差分を確認してから履歴へ積む。
		if ( S.bRequestRegeneration )
		{
			S.bRequestRegeneration = false;
			ImGui::OpenPopup( Regenerate );
		}
		if ( ImGui::BeginPopupModal( Regenerate, nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			ImGui::TextUnformatted( *S.RegenerationSummary );
			if ( ImGui::Button( NEditorCulture::Text( "反映", "Apply" ) ) )
			{
				NWorldEditorUI::ApplyRegeneration( S );
				ImGui::CloseCurrentPopup();
			}
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				S.ProposedWorld.Reset();
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		if ( S.bRequestOpenUnsavedPopup )
		{
			S.bRequestOpenUnsavedPopup = false;
			ImGui::OpenPopup( NEditorCulture::Text( "未保存の変更###WorldUnsaved", "Unsaved changes###WorldUnsaved" ) );
		}
		if ( S.bRequestOpenOpenPopup )
		{
			S.bRequestOpenOpenPopup = false;
			S.OpenSelection = FString();
			NWorldEditorUI::RescanFiles( S, true );
			ImGui::OpenPopup( NEditorCulture::Text( "ワールドを開く###WorldOpen", "Open world###WorldOpen" ) );
		}
		if ( S.bRequestOpenSaveAsPopup )
		{
			S.bRequestOpenSaveAsPopup = false;
			if ( S.SaveAsPath.IsEmpty() )
			{
				S.SaveAsPath = S.Session.FilePath.IsEmpty() ? FString( "Levels/NewWorld.gxworld" ) : S.Session.FilePath;
				if ( auto* Assets = NWorldEditorUI::GetAssets(); Assets && S.Session.FilePath.IsEmpty() )
				{
					const FString Root = Assets->GetRootDirectory(); // 新規作成を繰り返しても既存の名前を提案しない。
					for ( int32 Number = 2; NFileSystem::FileExists( Root / S.SaveAsPath ) || NFileSystem::DirectoryExists( Root / S.SaveAsPath ); ++Number )
					{
						S.SaveAsPath = FString::Printf( "Levels/NewWorld%d.gxworld", Number );
					}
				}
			}
			ImGui::OpenPopup( NEditorCulture::Text( "名前を付けて保存###WorldSaveAs", "Save world as###WorldSaveAs" ) );
		}

		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "未保存の変更###WorldUnsaved", "Unsaved changes###WorldUnsaved" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			ImGui::TextUnformatted( NEditorCulture::Text( "変更を保存しますか？", "Save changes?" ) );
			if ( ImGui::Button( NEditorCulture::Text( "保存", "Save" ) ) )
			{
				if ( S.Session.FilePath.IsEmpty() )
				{
					// 保存先を決めてから（保存したら、予約した操作を続ける）
					ImGui::CloseCurrentPopup();
					S.bRequestOpenSaveAsPopup = true;
				}
				else if ( NDebugUI::SaveWorldFile( S ) )
				{
					ImGui::CloseCurrentPopup();
					ExecutePending( S );
				}
			}
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "破棄", "Discard" ) ) )
			{
				ImGui::CloseCurrentPopup();
				S.Session.Document.MarkSaved();
				ExecutePending( S );
			}
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				S.Pending = FWorldEditorState::EPending::None;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		ImGui::SetNextWindowSize( ImVec2( 460.0f, 360.0f ), ImGuiCond_Appearing );
		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "ワールドを開く###WorldOpen", "Open world###WorldOpen" ), nullptr, 0 ) )
		{
			ImGui::BeginChild( "##Files", ImVec2( 0.0f, -ImGui::GetFrameHeightWithSpacing() * 2.0f ), ImGuiChildFlags_Borders );
			if ( S.WorldFiles.IsEmpty() )
			{
				ImGui::TextDisabled( NEditorCulture::Text( "なし", "None" ) );
			}
			for ( const FString& File : S.WorldFiles )
			{
				if ( ImGui::Selectable( UI_TEXT( File ), File == S.OpenSelection, ImGuiSelectableFlags_AllowDoubleClick ) )
				{
					S.OpenSelection = File;
					if ( ImGui::IsMouseDoubleClicked( ImGuiMouseButton_Left ) )
					{
						ImGui::CloseCurrentPopup();
						RequestAction( S, FWorldEditorState::EPending::Open, File );
					}
				}
			}
			ImGui::EndChild();
			NDebugUI::InputStringWithHint( "##OpenPath", NEditorCulture::Text( "パス", "Path" ), S.OpenSelection );
			ImGui::BeginDisabled( S.OpenSelection.IsEmpty() );
			if ( ImGui::Button( NEditorCulture::Text( "開く", "Open" ) ) )
			{
				ImGui::CloseCurrentPopup();
				RequestAction( S, FWorldEditorState::EPending::Open, S.OpenSelection );
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}

		if ( S.bRequestOpenMakePrefabPopup )
		{
			S.bRequestOpenMakePrefabPopup = false;
			if ( S.MakePrefabPath.IsEmpty() )
			{
				S.MakePrefabPath = "Prefabs/NewPrefab.gxworld";
				if ( const CAssetSubsystem* Assets = NWorldEditorUI::GetAssets() )
				{
					const FString Root = Assets->GetRootDirectory();
					for ( int32 Number = 2; NFileSystem::FileExists( Root / S.MakePrefabPath ) || NFileSystem::DirectoryExists( Root / S.MakePrefabPath ); ++Number )
					{
						S.MakePrefabPath = FString::Printf( "Prefabs/NewPrefab%d.gxworld", Number );
					}
				}
			}
			ImGui::OpenPopup( NEditorCulture::Text( "プレハブを作成###WorldPrefab", "Create prefab###WorldPrefab" ) );
		}
		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "プレハブを作成###WorldPrefab", "Create prefab###WorldPrefab" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			ImGui::TextUnformatted( NEditorCulture::Text( "選択範囲をプレハブに置換", "Replace selection with prefab" ) );
			ImGui::SetNextItemWidth( 360.0f );
			NDebugUI::InputString( "##MakePrefabPath", S.MakePrefabPath );
			ImGui::BeginDisabled( S.MakePrefabPath.TrimStartAndEnd().IsEmpty() );
			if ( NDebugUI::SaveAsButton( NEditorCulture::Text( "作成", "Create" ), S.MakePrefabPath, ".gxworld", S.Session.FilePath ) && NWorldEditorUI::MakePrefabFromSelection( S, S.MakePrefabPath ) )
			{
				S.MakePrefabPath = FString();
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

		if ( ImGui::BeginPopupModal( NEditorCulture::Text( "名前を付けて保存###WorldSaveAs", "Save world as###WorldSaveAs" ), nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			ImGui::TextUnformatted( NEditorCulture::Text( "保存先", "Save to" ) );
			ImGui::SetNextItemWidth( 360.0f );
			NDebugUI::InputString( "##SaveAsPath", S.SaveAsPath );
			if ( S.bStatusIsError )
			{
				ImGui::TextWrapped( "%s", *S.StatusMessage );
			}
			ImGui::BeginDisabled( S.SaveAsPath.TrimStartAndEnd().IsEmpty() );
			const char* SaveLabel = NEditorCulture::Text( "保存", "Save" );
			const bool bSave = NWorldEdit::IsGenerated( S.Session.Document.Get() ) ? ImGui::Button( SaveLabel ) : NDebugUI::SaveAsButton( SaveLabel, S.SaveAsPath, ".gxworld", S.Session.FilePath ); // 生成したワールドは同名のファイルを置き換えない。
			if ( bSave && NDebugUI::SaveWorldFile( S, S.SaveAsPath ) )
			{
				S.SaveAsPath = FString();
				ImGui::CloseCurrentPopup();
				if ( S.Pending != FWorldEditorState::EPending::None )
				{
					ExecutePending( S );
				}
			}
			ImGui::EndDisabled();
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "キャンセル", "Cancel" ) ) )
			{
				S.SaveAsPath.Empty();
				S.Pending = FWorldEditorState::EPending::None;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
	}

	//=========================================================================
	// ショートカット
	//=========================================================================
	void HandleShortcuts( FWorldEditorState& S )
	{
		ImGuiIO& IO = ImGui::GetIO();
		if ( !S.bAnyPanelFocused || IO.WantTextInput || ImGui::GetInputTextState( ImGui::GetActiveID() ) != nullptr || ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) )
		{
			return;
		}
		CWorldEditorSession& Session = S.Session;
		const bool bCtrl = IO.KeyCtrl;
		const bool bShift = IO.KeyShift;
		// 右ドラッグ中の移動をファイル操作やモード変更に渡さない。
		if ( S.MouseMode == FWorldEditorState::EMouseMode::Look || ImGui::IsMouseDown( ImGuiMouseButton_Right ) )
		{
			return;
		}
		const auto Pressed = [&]( ImGuiKey Key ) { return ImGui::IsKeyPressed( Key, false ); };
		if ( IO.KeyAlt && !bCtrl && !bShift && Pressed( ImGuiKey_C ) )
		{
			S.bShowAllColliders = !S.bShowAllColliders;
			return;
		}
		if ( S.PlayViewport )
		{
			return; // ゲームの操作を編集コマンドに渡さない。
		}

		if ( bCtrl )
		{
			if ( Pressed( ImGuiKey_Z ) )
			{
				if ( bShift )
				{
					Session.Redo();
				}
				else
				{
					Session.Undo();
				}
			}
			else if ( Pressed( ImGuiKey_Y ) )
			{
				Session.Redo();
			}
			else if ( Pressed( ImGuiKey_S ) )
			{
				RequestSave( S );
			}
			else if ( Pressed( ImGuiKey_N ) )
			{
				RequestAction( S, FWorldEditorState::EPending::New );
			}
			else if ( Pressed( ImGuiKey_O ) )
			{
				S.bRequestOpenOpenPopup = true;
			}
			else if ( Pressed( ImGuiKey_D ) )
			{
				Session.DuplicateSelection();
			}
			else if ( Pressed( ImGuiKey_C ) )
			{
				Session.CopySelection();
			}
			else if ( Pressed( ImGuiKey_V ) )
			{
				Session.Paste();
			}
			else if ( Pressed( ImGuiKey_A ) )
			{
				if ( Session.IsMeshEditing() )
				{
					Session.MeshSelectAll();
				}
				else
				{
					Session.SelectAll();
				}
			}
			else if ( Pressed( ImGuiKey_I ) && Session.IsMeshEditing() )
			{
				Session.MeshInvertSelection();
			}
			else if ( Pressed( ImGuiKey_H ) && !bShift && !IO.KeyAlt && !Session.IsGizmoDragging() )
			{
				S.HiddenInEditor.Empty();
			}
			else if ( Pressed( ImGuiKey_G ) )
			{
				if ( bShift )
				{
					Session.UngroupSelection();
				}
				else
				{
					Session.GroupSelection();
				}
			}
			return;
		}

		if ( Pressed( ImGuiKey_Delete ) )
		{
			if ( Session.IsMeshEditing() )
			{
				Session.MeshDeleteSelection();
			}
			else
			{
				Session.DeleteSelection();
			}
		}
		if ( Pressed( ImGuiKey_Escape ) )
		{
			if ( Session.IsGizmoDragging() )
			{
				Session.CancelGizmoDrag();
			}
			else if ( Session.IsMeshEditing() )
			{
				// 選んだ要素があれば外し、無ければ編集を終える
				if ( !Session.GetMeshSelection().IsEmpty() )
				{
					Session.MeshSelectNone();
				}
				else
				{
					Session.EndMeshEdit();
				}
			}
			else
			{
				Session.ClearSelection();
			}
		}
		if ( Session.IsGizmoDragging() || IO.KeyAlt )
		{
			return;
		}
		if ( Pressed( ImGuiKey_H ) )
		{
			SetSelectionVisibility( S, bShift );
		}
		if ( Pressed( ImGuiKey_Tab ) )
		{
			NWorldEditorUI::ToggleMeshEdit( S );
			// ImGui は、Tab を「次の入力欄へ」と受け取り、最初の入力欄（Snap など）を選んでしまう。次のフレームの頭で反映される前に、その依頼を取り消す
			ImGui::NavMoveRequestCancel();
		}
		if ( Session.IsMeshEditing() )
		{
			if ( Pressed( ImGuiKey_1 ) )
			{
				Session.SetMeshElement( NEditMesh::EEditMeshElement::Vertex );
			}
			if ( Pressed( ImGuiKey_2 ) )
			{
				Session.SetMeshElement( NEditMesh::EEditMeshElement::Edge );
			}
			if ( Pressed( ImGuiKey_3 ) )
			{
				Session.SetMeshElement( NEditMesh::EEditMeshElement::Face );
			}
			if ( Pressed( ImGuiKey_L ) )
			{
				Session.MeshSelectLinked();
			}
		}
		if ( Pressed( ImGuiKey_Q ) )
		{
			S.bShowGizmo = false;
		}
		if ( Pressed( ImGuiKey_Space ) && !bShift && !ImGui::IsAnyItemActive() )
		{
			// 選択専用からは移動で始め、移動、回転、拡縮の順に進む。
			const EEditorGizmoMode Mode = Session.GizmoMode; // 切り替え前の操作。
			SetTransformMode( S, !S.bShowGizmo || Mode == EEditorGizmoMode::Scale ? EEditorGizmoMode::Translate : ( Mode == EEditorGizmoMode::Translate ? EEditorGizmoMode::Rotate : EEditorGizmoMode::Scale ) );
		}
		if ( Pressed( ImGuiKey_W ) )
		{
			SetTransformMode( S, EEditorGizmoMode::Translate );
		}
		if ( Pressed( ImGuiKey_E ) )
		{
			SetTransformMode( S, EEditorGizmoMode::Rotate );
		}
		if ( Pressed( ImGuiKey_R ) )
		{
			SetTransformMode( S, EEditorGizmoMode::Scale );
		}
		if ( Pressed( ImGuiKey_X ) )
		{
			Session.GizmoSpace = Session.GizmoSpace == EEditorGizmoSpace::World ? EEditorGizmoSpace::Local : EEditorGizmoSpace::World;
		}
		if ( Pressed( ImGuiKey_F ) )
		{
			Session.FocusSelection( NWorldEditorUI::MakeShapeContext( S ) );
		}
	}
}

//=============================================================================
// ウィンドウ
//=============================================================================
void NWorldEditorUI::RequestOpenWorld( FWorldEditorState& S, const FString& Path )
{
	if ( Path.IsEmpty() )
	{
		return;
	}
	RequestAction( S, FWorldEditorState::EPending::Open, Path );
}

void NDebugUI::DrawWorldEditor( FWorldEditorState& S, bool* pOpen )
{
	CAssetSubsystem* Assets = NWorldEditorUI::GetAssets();
	if ( Assets != nullptr && !S.AssetInfo.IsValid() )
	{
		S.AssetInfo = MakeUnique<FAssetEditorInfo>( *Assets );
	}
	S.Session.SyncSelection();
	NWorldEditorUI::SyncInspectorSelection( S );
	NWorldEditorUI::RescanFiles( S, false );
	NWorldEditorUI::RefreshIssues( S );
	S.bAnyPanelFocused = false;
	S.bHasDropPreview = false; // ビューポートを閉じたフレームでも前回の対象を引き継がない。
	if ( !S.bExternalMenu )
	{
		S.bCloseRequested = false;
	}
	if ( S.bShowInspector && S.AssetInfo.IsValid() )
	{
		// 再読み込み後も詳細欄の固定先と同じモデルの描画面を準備する。
		const FWorldObject* SelectedModel = S.Session.Document.Get().FindObject( S.PinnedObject != WorldNoId ? S.PinnedObject : S.Session.GetPrimary() );
		if ( SelectedModel != nullptr && SelectedModel->Model.IsSet() )
		{
			S.AssetInfo->PrepareModelSurface( SelectedModel->Model.GetValue().Path );
		}
	}

	// × ボタンで閉じようとしたとき、未保存の変更があれば確認する
	const bool bWasOpen = pOpen == nullptr || *pOpen;

	NWorldEditorUI::SetNextWindowRect( 0.01f, 0.04f, 0.58f, 0.62f );
	if ( ImGui::Begin( NEditorCulture::Text( "ワールド###World Editor", "World###World Editor" ), pOpen, ( S.bExternalMenu ? 0 : ImGuiWindowFlags_MenuBar ) | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse ) )
	{
		if ( ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) )
		{
			S.bAnyPanelFocused = true;
		}
		if ( !S.bExternalMenu && ImGui::BeginMenuBar() )
		{
			NWorldEditorUI::DrawWorldMenus( S );
			ImGui::EndMenuBar();
		}
		if ( S.PlayViewport )
		{
			S.PlayViewport->DrawPlayViewport();
		}
		else
		{
			NWorldEditorUI::DrawMeshToolbar( S );
			const ImVec2 Origin = ImGui::GetCursorScreenPos(); // 描画と入力は同じ左上を基準にする。
			ImDrawList* Draw = ImGui::GetWindowDrawList(); // 操作用の図柄を画面の手前に重ねる。
			ImDrawListSplitter Layers; // 入力はボタンを先に調べ、描画順だけを入れ替える。
			Layers.Split( Draw, 2 );
			Layers.SetCurrentChannel( Draw, 1 );
			ImGui::SetCursorScreenPos( ImVec2( Origin.x + 4, Origin.y + 4 ) );
			DrawToolbar( S );
			ImGui::SetCursorScreenPos( Origin );
			Layers.SetCurrentChannel( Draw, 0 );
			NWorldEditorUI::DrawViewport( S );
			Layers.Merge( Draw );
			DrawStatusBar( S );
		}
	}
	ImGui::End();

	if ( S.bShowOutliner )
	{
		NWorldEditorUI::DrawOutliner( S );
	}
	if ( S.bShowInspector )
	{
		NWorldEditorUI::DrawInspector( S );
	}
	if ( S.bShowPlacement )
	{
		NWorldEditorUI::DrawPlacement( S );
	}
	if ( S.bShowAssets )
	{
		NWorldEditorUI::DrawAssetBrowser( S );
	}
	if ( S.bShowIssues )
	{
		NWorldEditorUI::DrawIssuesPanel( S );
	}

	// 一時ドロワーを閉じた後も、ドロップ先の表示がない場所では掴んでいる素材の名前を見せる。
	const auto* Drag = ImGui::GetDragDropPayload(); // ワールドの素材一覧とコンテンツブラウザで共通のパス。
	if ( !S.bHasDropPreview && Drag && !Drag->IsDelivery() && Drag->IsDataType( NWorldEditorUI::AssetPayloadType ) && Drag->Data && Drag->DataSize > 1 )
	{
		const char* Data = static_cast<const char*>( Drag->Data ); // 終端を確認してから表示名に変換する。
		if ( Data[Drag->DataSize - 1] == 0 )
		{
			ImGui::SetTooltip( "%s", *NWorldEditor::GetAssetDisplayName( FString( Data, Drag->DataSize - 1 ) ) );
		}
	}

	if ( bWasOpen && pOpen != nullptr && !*pOpen && S.Session.Document.IsDirty() )
	{
		*pOpen = true;
		RequestAction( S, FWorldEditorState::EPending::Close );
	}
	DrawPopups( S );
	HandleShortcuts( S );
	// アウトライナーでは選択を保ち、見えない頂点や面だけが操作対象に残るのを防ぐ。
	if ( S.Session.IsMeshEditing() && S.HiddenInEditor.Contains( S.Session.GetMeshObjectId() ) )
	{
		S.Session.EndMeshEdit();
	}
	if ( S.bCloseRequested && pOpen != nullptr )
	{
		*pOpen = false;
	}

	// どの項目も操作されていないフレームで、連続した変更のまとまりを区切る
	if ( !ImGui::IsAnyItemActive() && !S.Session.IsGizmoDragging() )
	{
		S.Session.Document.EndEditSession();
	}
}
