// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Framework/Asset/AssetReferences.h"

//=============================================================================
// アセットのブラウザー（Project ウィンドウ）
//   アセットのルートフォルダーの下のファイルを、種類別に一覧する。ダブルクリック（か、右クリック > Open in editor）で、
//   その種類のエディタで開く（開く処理は、呼び出し側が渡す）。エディタ専用の実行ファイル（Editor.exe）の入口。
//
//   - 種類は拡張子で決まる: .gxsprite（スプライトシート）・.gxmodelanim（モデルのアニメーション）・.gxworld（ワールド）・.gxeffect（エフェクト）・.gxmaterial（マテリアル）・
//     .gxblackboard / .gxstate / .gxbt（AI）。.wav / .ogg / .mp3 はサウンドエディターで開く。画像・モデル・.gxparts は、一覧に出すが、エディタは無い
//   - 絞り込み: 名前の一部と、種類の分類
//   - 一覧は、3 秒ごと（と、Rescan を押したとき）に作り直す
//=============================================================================
enum class EAssetBrowserKind : uint8
{
	SpriteSheet,
	ModelAnimation,
	World,
	Effect,
	Blackboard,
	StateMachine,
	BehaviorTree,
	PartsCatalog,
	Texture,
	Model,
	Sound,
	Material, // 表面・画面効果などのマテリアル定義。
	MaterialInstance, // 親マテリアルの一部の値を差し替えた配置用の素材。
};

struct FAssetBrowserEntry
{
	FString Path;
	EAssetBrowserKind Kind = EAssetBrowserKind::Texture;
	int64 Size = 0;
};

struct FAssetBrowserState
{
	FString Filter;
	int32 ViewMode = -1; // -1 は初回、0 は表、1 はタイル。固定する際に現在の表示を引き継ぐ。
	bool bShowEngineContent = true; // 同梱素材は EngineContent ツリーから読み取り専用で参照する。
	bool bFocusSearch = false; // 表示直後の一度だけ検索へ入力を移す。
	bool bActiveView = false; // 現在の一覧での選択を詳細パネルに渡すか。
	bool bFocusWindow = false; // 別のタブの後ろにある一覧を次回の描画時に手前へ出す。
	FString Folder; // Assets からの相対パスまたは Engine:/ から始まる同梱素材のパス。ルートは空、それ以外は末尾に / を含む。
	TArray<FString> Folders; // 空のフォルダーを含め、実際の階層を親から順に保持する。
	TArray<FString> Back; // 戻る操作の移動先。
	TArray<FString> Forward; // 進む操作の移動先。
	bool bRevealFolder = false; // フォルダーの変更直後だけ一覧の先頭を表示する。
	// 分類（0 全部 / 1 エディタがあるもの / 2 スプライトシート / 3 アニメーション / 4 ワールド / 5 エフェクト / 6 AI / 7 画像 / 8 モデル / 9 音 / 10 マテリアル）
	int32 Category = 0;
	TArray<FAssetBrowserEntry> Entries;
	TArray<int32> VisibleEntries; // 走査または絞り込み条件の変更時に更新する一覧の添字。
	FString VisibleFilter; // 最後に適用した検索文字列。
	FString VisibleFolder; // 一覧を作った時点のフォルダー。
	int32 VisibleCategory = -1; // -1 は未計算または再走査直後。
	double LastScanTime = -100.0;
	FString ScannedRoot; // 現在の一覧の Assets。
	FString ScannedEngineRoot; // Engine:/ 表示の走査元。プロジェクト外の EngineContent にも対応する。
	TCallable<bool( const FString&, bool )> OnShowInFileManager; // 組み込み先で絶対パスの表示を引き受ける場合に指定する。第 2 引数が真ならファイルを選択。
	FString SelectedPath;
	FString StatusMessage;
	bool bStatusIsError = false;

	bool bRequestNewFolder = false; // 子の右クリックメニューを閉じてから作成画面を開く。
	FString NewFolderParent; // 選んだ親の相対パス。入力中に一覧が更新されても保持する。
	FString NewFolderName; // 新しく作る一階層の名前。
	FString NewFolderError; // 作成失敗時の理由。

	// 新規作成の入力はブラウザーごとに保持し、ほかの文書と共有しない。
	EAssetBrowserKind NewKind = EAssetBrowserKind::World; // 初期データの種類。
	FString NewPath; // 拡張子を省略できるプロジェクト内の相対パス。
	FString NewError; // 入力を直して再試行できるよう失敗理由を残す。
	bool bOpenCreated = true; // 作成したアセットをすぐに開くか。
	bool bRevealCreated = false; // 作成後に一覧の選択位置までスクロールする。

	// 改名・削除の確認ウィンドウ（右クリックの Rename / Delete。ファイルを指しているアセットの一覧つき）
	enum class EDialog : uint8 { None, Rename, Delete } Dialog = EDialog::None;
	bool bOpenDialogRequested = false;
	FString DialogPath;                   // 対象のファイル
	FString RenameNewPath;
	TArray<FAssetReference> DialogReferences;
};

namespace NDebugUI
{
	// 指定された Assets と、表示を許可した EngineRoot から対応するアセットを集める。リンクや存在しないフォルダーは飛ばす。
	void ScanAssetBrowser( FAssetBrowserState& State, const FString& Root, const FString& EngineRoot = FString() );
	// 画面から指定した素材を一覧で選択する。再走査しても相対名が見つからなければ偽。
	bool RevealAsset( FAssetBrowserState& State, const FString& AssetPath );

	// 拡張子（パスの末尾）から、種類を決める。知らない拡張子なら false
	bool TryGetAssetBrowserKind( const FString& Path, EAssetBrowserKind& OutKind );
	// 一覧の先頭に登録された拡張子を返す。未登録の種類は空文字列。
	const char* GetAssetExtension( EAssetBrowserKind Kind );
	// その種類に、エディタがあるか
	bool HasEditor( EAssetBrowserKind Kind );
	const char* ToString( EAssetBrowserKind Kind );

	// 「このファイルを、その種類のエディタで開いて」という要求（ツール同士の連携）。どのエディタからも呼べる（例: ワールドエディタのエフェクトの欄の Open ボタン）。
	// 要求は 1 つだけ覚え（あとの要求が、前の要求を置き換える）、DrawAssetTools が、次のフレームの頭で OpenAssetInEditor に渡す。ゲームスレッドから呼ぶ
	void RequestOpenAssetInEditor( const FString& AssetPath );
	// 覚えている要求を取り出す（取り出すと空になる）。無ければ false
	bool TakeOpenAssetRequest( FString& OutPath );

	// 固定タブとドロワーで共通の中身を描く。ウィンドウの作成と終了は呼び出し側で行う。
	void DrawAssetBrowserContents( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen, const TCallable<bool( const FString& )>& IsOpenInEditor );

	// ウィンドウを 1 つ出す。OnOpen( パス ) は、エディタで開く処理（開けなければ false。理由は Status に出してよい）。
	// IsOpenInEditor( パス ) は、そのファイルが、どれかのエディタで開かれているか（開かれているファイルは、改名・削除させない）
	void DrawAssetBrowser( FAssetBrowserState& State, const TCallable<bool( const FString& )>& OnOpen, const TCallable<bool( const FString& )>& IsOpenInEditor, bool* pOpen = nullptr );
}
