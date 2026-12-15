// SPDX-License-Identifier: MIT
#ifndef FRAMEWORK_DEBUGUI_WORLDEDITOR_H
#define FRAMEWORK_DEBUGUI_WORLDEDITOR_H
#include "Library/Core/Collection/Array.h"
#include "Library/DebugUI/World/WorldPlacementHistory.h"
#include "Library/DebugUI/World/WorldClassChoice.h"
#include "Library/DebugUI/World/IWorldPlayViewport.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Collection/Set.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/UniquePtr.h"
#include "Library/Framework/Asset/EditorAssetInfo.h"
#include "Library/Framework/Asset/Texture/RenderTarget.h"
#include "Library/Framework/Effect/EffectBackend.h"
#include "Library/Framework/Render/Mesh/MeshRender.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
#include "Library/DebugUI/World/WorldEditorModelPreview.h"
#include "Library/DebugUI/World/WorldEditorModelPreviewKey.h"
#include "Library/Framework/World/Editor/EditorSession.h"
#include "Library/Framework/World/Definition/WorldValidate.h"
#include "VendorModules/ImGui/imgui.h"

//=============================================================================
// ワールド（.gxworld）のレベルエディタ
//   モデル・画像・音・当たり判定の形・空のオブジェクト（タグでコードの生成物を結び付ける場所）を、3D の視界に置いて、.gxworld に保存する。
//
//   ウィンドウ（ドッキングできる）:
//     World Editor    メニュー・ツールバー・3D の視界（ビューポート）
//     World Outliner  オブジェクトのツリー。ドラッグで親子の付け替え、絞り込み（tag:Enemy / comp:Model / #12 / 名前）
//     World Inspector 選んだオブジェクトの名前・位置・タグ・プロパティ・部品・当たり判定の決定の理由・検証の問題
//     World Assets    アセットの一覧。視界へドラッグして置く（ダブルクリックで視界の中央に）
//     World Issues    検証の問題の一覧（クリックで選ぶ）と、ワールドの設定（当たり判定のタグ規則）
//
//   視界の操作:
//     右ボタンを押しながら: 見回す + W A S D（前後左右）/ Q E（下上）/ Shift で速く    中ボタンのドラッグ: 平行に動かす
//     Alt + 左ドラッグ: 注視点のまわりを回る    ホイール: 近づく / 離れる    F: 選んだものに寄る
//     左クリック: 選ぶ（Ctrl で切り替え、Shift で追加。同じ場所を続けてクリックすると、重なった次のもの）    左ドラッグ（空いた所から）: 矩形で選ぶ
//     ギズモの取っ手をドラッグ: 動かす（Ctrl を押している間、スナップを逆にする。Esc / 右ボタンで取り消し）
//     Tab: 編集メッシュの編集の始め / 終わり（Mesh 部品を持つオブジェクトを選んで）。編集中は、1 / 2 / 3: 頂点 / 辺 / 面、クリック・矩形で要素を選び、
//          ギズモで動かす。ツールバー: 押し出し・差す・消す・裏返し・つなぐ・割る・溶接・形を足す    L: つながった面を選ぶ
//     W / E / R: 移動 / 回転 / 拡大    X: ワールド / ローカル    Delete: 消す    Ctrl+D: 複製    Ctrl+C / V: コピー / 貼り付け
//     Ctrl+G: グループにする（Ctrl+Shift+G で外す）    Ctrl+Z / Ctrl+Y: 元に戻す / やり直す    Ctrl+S: 保存    Ctrl+A: すべて選ぶ    Esc: 選択を外す
//
//   編集の中身は World/Editor（EditorSession.h など、画面なしでテストされる純粋なコード）と NWorldEdit。ここは画面だけ。
//=============================================================================
//-----------------------------------------------------------------------------
// ビューポートへの入力の写し（1 フレーム分）
//   ImGui の入力から作る（CaptureInput）。視界の操作は、この写しだけを見て決める（ProcessWorldEditorInput）ので、
//   ImGui なしで、「どう操作したらどうなるか」を確かめられる。
//-----------------------------------------------------------------------------
struct FWorldEditorInput
{
	float32 MouseX = 0.0f;           // ビューポートの左上からのピクセル
	float32 MouseY = 0.0f;
	float32 MouseDeltaX = 0.0f;      // 前のフレームからの動き
	float32 MouseDeltaY = 0.0f;
	float32 Wheel = 0.0f;
	bool bLeftDown = false;          // ボタンを押している
	bool bMiddleDown = false;
	bool bRightDown = false;
	bool bLeftClicked = false;       // このフレームで押した
	bool bMiddleClicked = false;
	bool bRightClicked = false;
	bool bCtrl = false;
	bool bShift = false;
	bool bAlt = false;
	bool bEscapePressed = false;
	FVector3 Fly = FVector3::Zero;   // 飛ぶ向き（右・上・前。各 -1..1。W A S D Q E）
	float32 DeltaTime = 1.0f / 60.0f;
	bool bHovered = true;            // マウスがビューポートの上にある（ほかのウィンドウに隠れていない）
};

class CMaterial;

struct FWorldEditorState
{
	//-------------------------------------------------------------------------
	// 編集の状態（文書・選択・カメラ・ギズモ）
	//-------------------------------------------------------------------------
	CWorldEditorSession Session;
	TUniquePtr<FAssetEditorInfo> AssetInfo;   // アセットの大きさ・有無・読み込み済みのもの。CAssetSubsystem が使えるとき作る

	//-------------------------------------------------------------------------
	// ウィンドウ
	//-------------------------------------------------------------------------
	bool bShowOutliner = true;
	bool bShowInspector = true;
	IWorldPlayViewport* PlayViewport = nullptr; // パネルを描く間だけ借りるゲームの画面。
	bool bExternalMenu = false; // 専用アプリでは編集メニューを画面上部にまとめる。
	bool bShowPlacement = false; // ビューポートとは独立して開く配置パネル。
	FString PlacementSearch; // 空欄なら選択中のカテゴリーだけを表示する。
	CWorldPlacementHistory PlacementHistory; // 現在のプロジェクトで使った種類とお気に入り。
	bool bShowAssets = true;
	bool bShowIssues = true;

	//-------------------------------------------------------------------------
	// 表示
	//-------------------------------------------------------------------------
	enum class EColliderView : uint8 { Off, Selected, All };
	bool bShowAllColliders = false; // Alt+C とコンソールで共有する全体表示。編集とプレイの切り替え時に退避する。
	bool bShowSelectedColliders = true; // 全体表示を解除したとき、選択中の当たり判定だけ残す。

	// 選択中かどうかと表示設定から、このアクターの輪郭を描くか決める。
	bool ShouldShowColliders( bool bSelected ) const
	{
		return bShowAllColliders || ( bShowSelectedColliders && bSelected );
	}

	// メニューとキーボードで変更する当たり判定の範囲を返す。
	EColliderView GetColliderView() const
	{
		return bShowAllColliders ? EColliderView::All : bShowSelectedColliders ? EColliderView::Selected : EColliderView::Off;
	}

	// 全体表示中は、その直前に選択だけを見ていたかどうかを保持する。
	void SetColliderView( EColliderView ViewMode )
	{
		bShowAllColliders = ViewMode == EColliderView::All;
		if ( !bShowAllColliders )
		{
			bShowSelectedColliders = ViewMode == EColliderView::Selected;
		}
	}

	bool bShowGrid = true;
	bool bShowNames = true;
	bool bShowGizmo = true;
	bool bMeshWireTruncated = false;            // 最後に描いたとき、メッシュの当たり判定の枠線を、三角形が多すぎて一部しか描かなかった

	//-------------------------------------------------------------------------
	// ビューポート（毎フレーム描き直す）
	//-------------------------------------------------------------------------
	// ビューポートを描く描画先（パネルの大きさが変わったら作り直す）
	float32 CameraAspect = 16.0f / 9.0f; // プロジェクトの設定がないときの確認画像の縦横比。
	bool bShowCameraPost = false; // 色補正が成功したフレームだけ補正後の確認画像を使う。
	CSurfaceSceneCapture CameraCapture; // 選択カメラ専用の距離と背景色。
	CSurfaceSceneCapture ViewCapture; // 編集画面専用の距離と背景色。
	TSharedPtr<CRenderTarget> CameraPreview; // 選択したカメラの小さい確認画像。
	TSharedPtr<CRenderTarget> CameraPost; // 確認画像の色補正先。
	TSharedPtr<CMaterial> CameraColor; // 主画面の色補正に使う画像を上書きしない。
	TSharedPtr<CRenderTarget> ViewTarget;
	TSharedPtr<CRenderTarget> PostTarget; // ワールドの色を読みながら別の画像へ書き出す。
	TSharedPtr<CMaterial> PostMaterial; // この画面専用の露出と色の調整。
	bool bShowPostTarget = false; // 最後まで記録できたフレームのみ処理後の画像を使う。
	int32 ViewWidth = 0;
	int32 ViewHeight = 0;
	ImVec2 ViewOrigin = ImVec2( 0.0f, 0.0f );   // 最後に描いたビューポートの位置と大きさ（ImGui の画面座標。確認用の自動操作が使う）
	ImVec2 ViewSize = ImVec2( 0.0f, 0.0f );
	FEditorViewport View;
	EEditorGizmoHandle HoverHandle = EEditorGizmoHandle::None;
	int32 HoverObjectId = WorldNoId;
	enum class EMouseMode : uint8 { None, Orbit, Pan, Look, Gizmo, Pending, Marquee };
	EMouseMode MouseMode = EMouseMode::None;
	ImVec2 PressPosition = ImVec2( 0.0f, 0.0f );
	bool bPressAdd = false;
	bool bPressToggle = false;
	bool bViewHovered = false;
	bool bUseInputOverride = false;             // true なら、ImGui の入力の代わりに InputOverride を使う（確認用の自動操作）
	FWorldEditorInput InputOverride;
	bool bAnyPanelFocused = false;              // 編集用のウィンドウのどれかにフォーカスがある（ショートカットを受ける）
	TArray<FTransform> FrameTransforms;         // 最後に描いたときの、オブジェクトごと（Objects と同じ並び）のワールドでの姿勢と図形
	TArray<TArray<FEditorShape>> FrameShapes;
	bool bHasDropPreview = false;               // アセットを視界の上へドラッグしている間の、置く場所
	FVector3 DropPreviewPosition = FVector3::Zero;
	FString DropPreviewName;

	//-------------------------------------------------------------------------
	// 編集メッシュ
	//-------------------------------------------------------------------------
	// オブジェクトの Id -> 描く形（メッシュの内容が変わったときだけ、作り直す）
	struct FMeshView
	{
		uint64 Hash = 0;
		TOptional<uint32> Revision; // 編集中のワールド直下で、形状を最後に確認した版。外部の配置は版を共有しない。
		TOptional<FEditorShape> SelectionBox; // 同じ版での選択用の箱。カメラに依存する目印は含めない。
		bool bBuilt = false;
		FMeshRenderer Renderer;
	};
	TMap<int32, FMeshView> MeshViews;
	// 完全なPrefab host鎖とleaf Idで識別する、個体ごとのmodel描画owner。
	TMap<FWorldEditorModelPreviewKey, FWorldEditorModelPreview> ModelPreviews;
	FEditMeshHit HoverMeshHit;                  // 編集中、マウスの下の要素（最後に処理した入力から）
	float32 MeshExtrudeDistance = 1.0f;         // ツールバーの入力
	float32 MeshInsetAmount = 0.3f;
	float32 MeshWeldDistance = 0.01f;
	int32 MeshAppendKind = 0;                   // EEditMeshPrimitive

	//-------------------------------------------------------------------------
	// エフェクトのプレビュー（WorldEditorEffects.cpp）
	//-------------------------------------------------------------------------
	// オブジェクトの Id -> 再生中のもの（部品の値が変わる・やり直しを押すと、最初から）
	struct FEffectPreview
	{
		uint64 Hash = 0;
		TSharedPtr<IEffectPlayback> Playback;   // 読み込めなければ空
		float32 FinishedTime = 0.0f;            // 終わってからの秒（繰り返さないエフェクトを、少し待ってやり直す）
	};
	TMap<int32, FEffectPreview> EffectPreviews;
	bool bPlayEffects = true;
	bool bPauseEffects = false; // プレビューを破棄せず経過時間だけを止める。
	uint32 EffectRestartSerial = 0;             // 増やすと、すべてやり直す

	//-------------------------------------------------------------------------
	// アウトライナー
	//-------------------------------------------------------------------------
	TSet<int32> HiddenInEditor; // この編集画面で一時的に非表示にした項目。ワールドには保存しない。
	TSet<int32> Collapsed;
	FString OutlinerFilter;
	bool bUniformScale = false; // X、Y、Z の比率を保って拡縮する。
	int32 PinnedObject = WorldNoId; // 固定中の詳細パネルが参照する項目。
	int32 InspectorObject = WorldNoId; // コンポーネントの選択が属する項目。
	TArray<FWorldClassChoice> ActorClasses; // 配置物の生成に使えるゲームのクラス。
	TArray<FWorldClassChoice> ScriptClasses; // 配置物に追加できるゲームの部品。
	FString ClassFilter; // 開いているクラス選択欄の絞り込み。
	FString InspectorFilter; // 詳細に表示するカテゴリやプロパティの検索語。
	TArray<FString> InspectorComponents; // 詳細で選んだ部品のキー。空ならアクター全体を表示する。
	int32 LastClickedId = WorldNoId;

	//-------------------------------------------------------------------------
	// アセット一覧
	//-------------------------------------------------------------------------
	TArray<FString> ModelFiles;
	TArray<FString> TextureFiles;
	TArray<FString> SoundFiles;
	TArray<FString> AnimationFiles;
	TArray<FString> WorldFiles;
	TArray<FString> EffectFiles;
	TMap<FString, TArray<FString>> ClassAssetFiles; // 標準の欄にない種類は、クラスの詳細で使った分だけ列挙する。
	FString BrowserSelection; // 詳細欄で割り当てられるコンテンツブラウザーの選択。
	FString RequestedBrowserAsset; // 詳細欄からコンテンツブラウザーに表示を依頼した参照先。
	double LastScanTime = -100.0;
	FString AssetFilter;
	int32 AssetKind = 0;                        // 0 すべて / 1 モデル / 2 画像 / 3 音 / 4 ワールド / 5 エフェクト

	//-------------------------------------------------------------------------
	// 検証
	//-------------------------------------------------------------------------
	TArray<FWorldIssue> Issues;
	uint32 IssuesRevision = ~0u;
	bool bIssuesShowWarnings = true;

	//-------------------------------------------------------------------------
	// インスペクターの入力
	//-------------------------------------------------------------------------
	FString NewTag;
	FString NewPropName;
	int32 NewPropType = 0;
	FString NewRuleTag;

	//-------------------------------------------------------------------------
	// ファイル
	//-------------------------------------------------------------------------
	FString StatusMessage;
	bool bStatusIsError = false;
	FString OpenSelection;
	FString MakePrefabPath;                     // 「選んだものを Prefab にする」の保存先
	bool bRequestOpenMakePrefabPopup = false;
	FString SaveAsPath;
	bool bRequestOpenUnsavedPopup = false;
	bool bRequestOpenOpenPopup = false;
	bool bRequestOpenSaveAsPopup = false;
	FString InitialWorldPath; // ゲームのビルドに対応する初期配置。ユーザーの保存先には使わない。
	TSharedPtr<FWorldDefinition> ProposedWorld; // 差分の確認中だけ保持する未確定の配置。
	FString RegenerationSummary; // 追加・更新・削除・手動編集の件数。
	uint32 RegenerationRevision = 0; // 確認中の再編集で古くなった差分は適用しない。
	bool bRequestRegeneration = false; // ツールバーのメニューから編集画面へ確認を依頼する。
	enum class EPending : uint8 { None, New, FromCode, Open, Close };
	EPending Pending = EPending::None;
	FString PendingPath;
	bool bCloseRequested = false;
};

namespace NWorldEditorUI
{
	// ウィンドウ外に共通のメニューを置く場合も、同じ編集と未保存確認を使う。
	void DrawWorldMenus( FWorldEditorState& S );
}

namespace NDebugUI
{
	// 視界への入力 1 フレーム分を処理する（カメラの操作・クリック・矩形・ギズモのドラッグ）。ImGui を使わない。
	// 視界の大きさ（State.View）が決まっている（1 度は描いた）ことが前提
	void ProcessWorldEditorInput( FWorldEditorState& State, const FWorldEditorInput& Input );

	// ウィンドウ（と、そのパネル）を出す。pOpen が null でなければ、× ボタンで false になる
	void DrawWorldEditor( FWorldEditorState& State, bool* pOpen = nullptr );

	bool OpenWorldFile( FWorldEditorState& State, const FString& AssetPath );
	void NewWorld( FWorldEditorState& State );
	// 保存する（Path が空なら、いま開いているファイル）。保存先が無ければ false
	bool SaveWorldFile( FWorldEditorState& State, const FString& AssetPath = FString() );
	// 3D の視界に使った画面を片付ける（アプリの終了前に）
	void ReleaseWorldEditor( FWorldEditorState& State );
}

#endif
