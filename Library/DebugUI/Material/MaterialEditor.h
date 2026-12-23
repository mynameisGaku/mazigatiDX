// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/DebugUI/AI/NodeGraph.h"
#include "Library/DebugUI/Material/MaterialPreviewSurface.h"
#include "Library/Framework/Material/Material.h"
#include "Library/Framework/Material/MaterialDefinition.h"

//=============================================================================
// マテリアルエディタ（.gxmaterial。Docs/MATERIAL.md）
//   ノードのグラフを、直角の線とノードの箱（AI エディタと同じ FNodeGraphCanvas）で編集する。UE のマテリアルエディタに近い作り。
//     中央   グラフ: ノードをドラッグで動かす・出力のピン（右）から入力のピン（左）へドラッグでつなぐ・つないだ入力のピンを押して、はずす／つなぎ直す・
//            線を空いた所で放すか、右クリックでノードを足す（検索つき）・Delete で消す・右端の「Result」が、ドメインごとの出力ピン。背景のドラッグでパン、ホイールでズーム、
//            A で全体、F で選んだノードを表示。Ctrl か Shift を押しながらのクリックと、Shift を押しながらの背景のドラッグで、いくつも選ぶ。
//            Ctrl+Z / Ctrl+Y で元に戻す・やり直す。Ctrl+C / X / V / D でコピー・切り取り・貼り付け・複製。Ctrl+S で保存。
//     左     ノードの一覧（検索つき。分類ごと。使えないドメインのものは出さない）・診断（押すと、そのノードへ）
//     右     上から、プレビュー（球・立方体・板。UI・Particle は矩形、PostProcess は決まった場面）・選んだノードの設定（名前・値・つないでいないピンの数）・パラメーター（プレビューの値を変える）
//   変更するたびに、コンパイルし直して（CMaterial::Reload）、診断とプレビューを更新する。保存は JSON（.gxmaterial）。"Engine:/" のマテリアルは、読み取り専用（別名で保存する）。
//=============================================================================
struct FMaterialEditorState
{
	// 編集中の定義と、そのコンパイル結果
	FMaterialDefinition Definition;
	TSharedPtr<CMaterial> Material;
	TArray<FMaterialDiagnostic> Diagnostics;
	// 保存していない変更があるか
	bool bDirty = false;
	// 編集中のファイル（空なら、保存先が未定）と、「名前を付けて保存」の入力・開くファイルの選択
	FString FilePath;
	FString SaveAsPath;
	FString OpenSelection;
	TArray<FString> Files;
	TArray<FString> TextureFiles;
	double LastScanTime = -100.0;
	// 操作結果の文章
	FString StatusMessage;
	bool bStatusIsError = false;
	bool bInitialized = false;
	bool bFocusRequested = false; // ブラウザーから開いたときだけ、このタブを手前に出す。

	// グラフ
	FNodeGraphView View;
	int32 SelectedNode = -1;       // 最後に選んだノード（SelectedNodes に含まれる。選んでいなければ -1）
	TArray<int32> SelectedNodes;   // 選んでいるすべてのノード
	bool bSelectOnRelease = false; // いくつも選んだ中の 1 つを押した。動かさずに放したら、それだけを選ぶ
	int32 MovingNode = -1;
	int32 DragFromNode = -1;       // つなぎ線を、出力のピンから引いている最中のノード
	bool bDragFromOutput = false;  // その線は、出力のピンから新しく引いたものか（つないであった線を外したものでなく）
	int32 PopupLinkSource = -1;    // 線を空いた所で放してメニューを開いた。足したノードへ、このノードからつなぐ
	bool bMarquee = false;         // 矩形で選んでいる最中か
	ImVec2 MarqueeStart = ImVec2( 0.0f, 0.0f );
	ImVec2 PasteWorld = ImVec2( 0.0f, 0.0f ); // 貼り付ける位置（マウスの下。グラフの外なら、画面の中央）
	bool bPanBlocked = false;
	ImVec2 PopupWorld = ImVec2( 0.0f, 0.0f );
	ImVec2 CanvasCenterWorld = ImVec2( 0.0f, 0.0f );
	// 画面に見えている範囲（ワールド座標）。足したノードが見えるかを調べる
	ImVec2 CanvasVisibleMin = ImVec2( 0.0f, 0.0f );
	ImVec2 CanvasVisibleMax = ImVec2( 0.0f, 0.0f );
	char SearchBuffer[64] = {};
	// 右クリックのメニューの検索。開くたびに空にするので、左の一覧の検索とは分ける
	char PopupSearchBuffer[64] = {};

	// 元に戻す・やり直す。1 回のドラッグや文字の入力は、終わったときに 1 つの編集としてまとめて残す
	TArray<FMaterialDefinition> UndoHistory;
	TArray<FMaterialDefinition> RedoHistory;
	FMaterialDefinition HistoryBaseline; // 最後に編集を残したときの定義
	FString SavedJson;                   // 保存した（開いた）ときの内容。同じ内容へ戻せば、未保存としない
	bool bEditPending = false;           // まだ履歴に残していない変更があるか

	// プレビューに読み込んだ既定の画像。Path・MipMode が変わったら読み直す
	struct FPreviewTexture
	{
		FString Name;
		FString Path;
		ETextureMipMode MipMode = ETextureMipMode::Color;
		bool bLoaded = false;
	};
	TArray<FPreviewTexture> PreviewTextures;

	// プレビュー
	FMaterialPreviewSurface Preview;
	int32 PreviewShape = 0;
	float32 PreviewYaw = 0.6f;
	float32 PreviewPitch = 0.35f;
	bool bPreviewSpin = true;
	FMaterialFrameState PreviewFrame;
};

namespace NMaterialEditorUI
{
	// ブラウザーとエディターが同じ初期値を使えるよう、プレビューを作らずに定義だけを返す。
	FMaterialDefinition MakeInitialDefinition( EMaterialDomain Domain = EMaterialDomain::Surface, EMaterialShading Shading = EMaterialShading::DefaultLit );
	// 空のマテリアルから始める
	void NewMaterial( FMaterialEditorState& State, EMaterialDomain Domain, EMaterialShading Shading );
	// ファイル（アセットのパス。"Engine:/..." も読める）を開く。失敗したら false（StatusMessage に理由）
	bool OpenMaterial( FMaterialEditorState& State, const FString& Path );
	// 保存する（Path が空なら、FilePath へ）。読み取り専用の場所・書けない場所は false
	bool SaveMaterial( FMaterialEditorState& State, const FString& Path );
	// 定義を、コンパイルし直して、診断を更新する（変更のたびに呼ぶ）
	void Recompile( FMaterialEditorState& State );
	// ノードを、つながり方に合わせて、左から右へ並べ直す
	void ArrangeNodes( FMaterialEditorState& State );
	// ノードを足す（既定の名前・値つき）。番号を返す
	int32 AddNodeWithDefaults( FMaterialEditorState& State, EMaterialNodeKind Kind, const ImVec2& WorldPosition );

	// 選択（MaterialEditorEditing.cpp）
	bool IsNodeSelected( const FMaterialEditorState& State, int32 NodeId );
	// そのノードだけを選ぶ（-1 で、選択を外す）
	void SelectNode( FMaterialEditorState& State, int32 NodeId );
	void ToggleNodeSelection( FMaterialEditorState& State, int32 NodeId );
	void SelectAllNodes( FMaterialEditorState& State );

	// 履歴を消して、いまの定義を保存済みとして扱う（新規・開いたとき）
	void ResetHistory( FMaterialEditorState& State );
	// 前に残したときからの変更を、1 つの編集として履歴に残す（内容が同じなら残さない）
	void CommitEdit( FMaterialEditorState& State );
	// 元に戻す・やり直す。できなければ false
	bool Undo( FMaterialEditorState& State );
	bool Redo( FMaterialEditorState& State );

	// 選んだノードを、クリップボードへ JSON で置く。選んだノードどうしの線だけを保つ。選んでいなければ false
	bool CopySelectedNodes( FMaterialEditorState& State );
	// クリップボードのノードを足して選ぶ（別のマテリアルからでもよい）。定義が変わったら true
	bool PasteNodes( FMaterialEditorState& State, const ImVec2& WorldPosition );
	bool DuplicateSelectedNodes( FMaterialEditorState& State );
	bool DeleteSelectedNodes( FMaterialEditorState& State );
}

void DrawMaterialEditor( FMaterialEditorState& State, bool* bOpen );
