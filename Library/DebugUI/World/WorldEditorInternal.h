// SPDX-License-Identifier: MIT
#pragma once
#include "Library/DebugUI/World/WorldEditor.h"
#include "Library/DebugUI/Common/EditorCommon.h"

class CAssetSubsystem;
class IDrawExecutor;

//=============================================================================
// ワールドエディタの画面の中で、ファイルをまたいで使うもの（WorldEditor*.cpp 専用）
//=============================================================================
class CMeshSurfacePass;

namespace NWorldEditorUI
{
	// 検証の問題を、画面に出す文にする。日本語では、設定欄と同じ言葉を使う。英語では Message のまま。
	FString GetIssueText( const FWorldIssue& Issue );
	// アセットを視界・アウトライナーへドラッグするときの、ImGui の Payload の種類
	constexpr const char* AssetPayloadType = NDebugUI::WorldAssetPayloadType;      // 中身: アセットのパス（'\0' で終わる文字列）
	constexpr const char* ObjectPayloadType = "WORLD_OBJECTS";   // 中身は使わない（選択中のオブジェクトを動かす）

	CAssetSubsystem* GetAssets();

	// 次のウィンドウの最初の位置と大きさを、アプリの画面に対する割合で決める（FirstUseEver。ユーザーが動かした位置は、ImGui が覚える）
	void SetNextWindowRect( float32 X, float32 Y, float32 Width, float32 Height );
	// パネルのウィンドウを始める（最初の位置と大きさは、アプリの画面に対する割合）。閉じていれば false（End は呼ばなくてよい）
	bool BeginPanel( FWorldEditorState& S, const char* Title, bool* pOpen, float32 X, float32 Y, float32 Width, float32 Height );
	// 一覧やメニューに出す、オブジェクトの名前（名前と Id）
	FString ObjectLabel( const FWorldObject& Object );
	// パネルの中の、節の見出し
	void SectionTitle( const char* Text );
	void SetStatus( FWorldEditorState& S, const FString& Text, bool bError = false );

	// アセットのルートの下のファイルを数え直す（3 秒に 1 回まで。bForce なら必ず）
	void RescanFiles( FWorldEditorState& S, bool bForce );

	// 検証の問題の一覧を、文書が変わっていれば作り直す
	void RefreshIssues( FWorldEditorState& S );

	// ピッキング・図形のための周りの情報（いまのカメラとビューポート）
	FEditorShapeContext MakeShapeContext( FWorldEditorState& S );

	// 公開情報と配置ごとの値から、ゲームを起動せずに C++ の当たり判定を追加する。
	void AppendClassColliders( const FWorldEditorState& S, const FWorldObject& Object, const FTransform& Transform, TArray<FEditorShape>& Shapes );

	// 視界の中央の先にある、置く場所（地面か、すでにあるものの表面）。メニューから作るときの場所
	FVector3 GetViewCenterPlacement( FWorldEditorState& S );

	// ワールド全体が収まるようにカメラを動かす（空なら、既定の位置）
	void FrameAll( FWorldEditorState& S );

	// 区切りと名前つきの色
	constexpr ImU32 ColorAxisX = IM_COL32( 235, 80, 80, 255 );
	constexpr ImU32 ColorAxisY = IM_COL32( 90, 215, 90, 255 );
	constexpr ImU32 ColorAxisZ = IM_COL32( 90, 130, 255, 255 );
	constexpr ImU32 ColorHighlight = IM_COL32( 255, 215, 60, 255 );
	constexpr ImU32 ColorSelected = IM_COL32( 255, 150, 40, 255 );
	constexpr ImU32 ColorPrimary = IM_COL32( 255, 205, 90, 255 );

	// 各ウィンドウ
	void DrawViewport( FWorldEditorState& S );
	void ReleaseViewport( FWorldEditorState& S );
	void DrawOutliner( FWorldEditorState& S );
	// 選択や固定先の変更、部品の削除を詳細とビューポートに反映する。
	void SyncInspectorSelection( FWorldEditorState& S );
	// 空のキーは親行に戻す。Ctrl で同じアクターの描画部品どうし、またはスクリプトどうしを追加選択・解除する。
	void SelectInspectorComponent( FWorldEditorState& S, const FString& Key, bool bToggle );
	void DrawInspector( FWorldEditorState& S );
	// 追加メニューに登録済みの C++ スクリプトを表示する。
	void DrawScriptMenu( FWorldEditorState& S, const FWorldObject& Object );
	// 配置物の親クラスとスクリプトの選択、削除、順序変更を描く。
	void DrawClassSettings( FWorldEditorState& S, const FWorldObject& Object );
	// 固定中は指定したアクターだけ、通常は選択中の全員に適用する。空の親クラスは標準に戻す。
	bool SetActorClass( FWorldEditorState& S, int32 Id, const FString& Name );
	// 選択中の各アクターに足りないスクリプトだけを追加する。無効な型や変更なしでは偽。
	bool AddScript( FWorldEditorState& S, int32 Id, const FString& Name );
	// 指定した部品を持つ選択対象から取り外す。登録を失った型も削除できる。
	bool RemoveScript( FWorldEditorState& S, int32 Id, const FString& Name );
	// ゲームの登録名を完全一致で探す。一致しなければ nullptr。
	const FWorldClassChoice* FindClassChoice( const TArray<FWorldClassChoice>& Choices, const FString& Name );
	// 同じクラスの選択物または共通の宣言を持つ選択部品を一括編集する。軸番号は 0～2、全体なら INDEX_NONE。無効な指定や変更なしは偽。
	bool SetClassProperty( FWorldEditorState& S, int32 Id, const FString& ClassName, const FWorldProp& Value, int32 VectorAxis = INDEX_NONE );
	// 指定項目の上書きを外す。上書きがない場合は偽。
	bool ResetClassProperty( FWorldEditorState& S, int32 Id, const FString& ClassName, const FString& Name );
	// ゲームの登録情報を読み直したときに、公開項目を階層ごとにまとめ直す。
	void BuildClassCategories( FWorldClassChoice& Choice );
	// 詳細の検索語を公開項目の名前、表示名、分類と照合する。未登録なら偽。
	bool MatchesClassProperty( const FWorldClassChoice* Choice, const FString& Filter );
	// 選択したクラスの編集項目と既定値に戻すボタンを並べる。未登録の値は保持する。
	void DrawClassProperties( FWorldEditorState& S, const FWorldObject& Object, const FWorldClassChoice* Choice, bool bShowAll );
	// 選択したすべてのスクリプトが同じ基底クラスから継承した項目を表示する。
	void DrawSelectedScriptProperties( FWorldEditorState& S, const FWorldObject& Object );
	// 継承した球を選んだときは、アクターとスクリプトが公開した球のメンバーだけを表示する。
	void DrawClassColliderProperties( FWorldEditorState& S, const FWorldObject& Object );
	// ほかの詳細欄と同じ矢印を描き、押されたら真を返す。
	bool DrawResetButton();
	// クラス名を渡しても、実際にドロップされるまでは文書を変更しない。
	constexpr const char* PlacementPayloadType = "WORLD_PLACEMENT";
	// 検索と分類を含むアクター配置用の独立したウィンドウを描く。
	void DrawPlacement( FWorldEditorState& S );
	// 登録済みの種類なら表示名を返す。未対応は空文字列。
	const char* GetPlacementLabel( const FString& Key );
	// 指定した地点に一つ置く。未登録や作成失敗なら偽を返す。
	bool PlaceActor( FWorldEditorState& S, const FString& Key, const FVector3& Position );
	void DrawAssetBrowser( FWorldEditorState& S );
	// 太陽・空・全域の画面効果を編集する。変更はワールドの操作履歴に記録する。
	void DrawEnvironmentSettings( FWorldEditorState& S );
	void DrawIssuesPanel( FWorldEditorState& S );

	// メニューから作る・編集するときの、共通の操作
	// 編集視点にカメラを置いて選ぶ。作成できないときは文書を変えない。
	void CreateCameraAtView( FWorldEditorState& S );
	// 指定した位置にカメラを一台置く。作成できなければ WorldNoId を返す。
	int32 CreateCameraAt( FWorldEditorState& S, const FVector3& Position );
	// 指定したカメラを編集中の視点に合わせる。対象がなければ変更しない。
	void AlignCameraToView( FWorldEditorState& S, int32 ObjectId );
	// 指定位置に画面効果の範囲を作り、選択したアクターの番号を返す。失敗時は WorldNoId。
	int32 CreatePostProcessVolumeAt( FWorldEditorState& S, const FVector3& Position );
	void CreateEmptyAtView( FWorldEditorState& S );
	void CreateColliderAtView( FWorldEditorState& S, EWorldColliderShape Shape, bool bTrigger );
	void CreateAssetAtView( FWorldEditorState& S, const FString& AssetPath );

	// ビルド時の配置の取り込み
	// 初期配置を編集中のファイルから独立した新規文書に取り込む。読めないときは元の文書を保つ。
	bool NewWorldFromCode( FWorldEditorState& State );
	// 現在の編集とビルド時の配置を比較する。失敗してもドキュメントは変えない。
	bool PreviewRegeneration( FWorldEditorState& State );
	// 確認した配置を一回の編集として確定する。比較後の再編集があれば失敗する。
	bool ApplyRegeneration( FWorldEditorState& State );
	// 別のワールドを開く（未保存の変更があれば、確認してから）
	void RequestOpenWorld( FWorldEditorState& S, const FString& Path );
	// 選んだオブジェクト（ルートと子孫）を、別の .gxworld（Path）に保存して、その Prefab を置いたオブジェクト 1 つに置き換える。できたら true
	bool MakePrefabFromSelection( FWorldEditorState& S, const FString& Path );

	// エフェクトのプレビュー（WorldEditorEffects.cpp）
	// 部品を持つ有効なオブジェクトの再生を、作る・進める・やり直す・捨てる（bPlayEffects が false なら全部捨てる）
	void UpdateEffectPreviews( FWorldEditorState& S, float32 DeltaTime );
	// 再生中のものを記録する（粒子は深度を書かない 2 回目の描画で出すので、シーンとは別の FDrawContext に）
	void RecordEffectPreviews( FWorldEditorState& S, FDrawContext& Draw );

	// 編集メッシュ（WorldEditorMesh.cpp）
	// 指定した材質を編集メッシュに設定する。Slot が -1 なら全て、Path が空なら解除。対象や材質が無効なら変更せず偽。
	bool SetMeshMaterialAsset( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path );
	// 静的モデルの配置ごとに設定する。指定方法は編集メッシュと同じ。静的な面を取得できないモデルには設定しない。
	bool SetModelMaterialAsset( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path );
	// 適用元の選択数を返す。詳細を固定している間は部品の選択をビューポートに渡さない。
	int32 GetMaterialSelectionSize( const FWorldEditorState& S, int32 ObjectId, bool bViewport );
	// メッシュとモデルの共通のマテリアル欄を描く。番号の多い部品だけにある行も表示する。
	void DrawSelectedComponentMaterials( FWorldEditorState& S, const FWorldObject& Object );
	// ビューポートで指定した面と同じ番号を持つ適用先を数える。選択外ならその一体だけが候補。
	int32 CountViewportMaterialTargets( const FWorldEditorState& S, int32 ObjectId, int32 Slot, bool bModel );
	// 指定面と対応する選択物に材質を一括設定する。対象数を返し、指定面や材質が無効なら全体を変更せず 0 を返す。
	int32 ApplyViewportMaterial( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path, bool bModel );
	// 詳細の材質一覧を描く間だけ使う、同じスロット番号の集計。
	struct FMaterialSlotState
	{
		int32 TargetCount = 0; // この番号が存在する部品数。
		bool bMixed = false; // 一つでも異なる上書きがあれば値を混在表示する。
	};
	// 選択を一度だけ調べて全行の集計を返す。単体編集では空。
	TArray<FMaterialSlotState> GetMaterialSlotStates( const FWorldEditorState& S, int32 ObjectId, int32 Count, bool bModel );
	// 詳細欄で指定したスロットへのドロップと解除を受け取る。bModel が真なら静的モデル、偽なら編集メッシュ。
	void DrawMaterialAssetSlot( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path, bool bModel, const TArray<FMaterialSlotState>& Slots );
	// 形状の表示名を選択中の言語で返す。オブジェクト自体の名前には使わない。
	const char* GetShapeLabel( EEditMeshPrimitive Kind );
	void CreateMeshAtView( FWorldEditorState& S, EEditMeshPrimitive Kind );
	// Mesh 部品を持つ、主な選択のオブジェクトの、編集を始める・終わる
	void ToggleMeshEdit( FWorldEditorState& S );
	// 実行時と同じ形状で描けたら true。外部の配置は版を渡さず、ファイルの変更も確認する。
	bool RecordMeshObject( FWorldEditorState& S, const FWorldObject& Object, const FTransform& Placed, FDrawContext& Draw, int32 CacheKey, CMeshSurfacePass* Scene = nullptr, TOptional<uint32> Revision = {} );
	// 記録前にmesh材質preview時計を一度だけ進める。
	void UpdateMeshMaterialPreviews( FWorldEditorState& S, float32 DeltaTime );
	// このフレームに見えたオブジェクトの Id 以外の、描く形を捨てる
	void PruneMeshViews( FWorldEditorState& S, const TSet<int32>& Seen );
	// 全配置の専用model instanceを更新・準備し、時計を記録前に進める。
	void UpdateModelMaterialPreviews( FWorldEditorState& S, float32 DeltaTime, const IDrawExecutor* Executor );
	// 対応する専用previewを記録し、native fallbackも含めて描画を扱えたか返す。
	bool RecordModelObject( const FWorldEditorState& S, const FWorldEditorModelPreviewKey& Key, const FTransform& Placed, FDrawContext& Draw, CMeshSurfacePass* Scene = nullptr );
	// このフレームに現れなかった個体preview ownerを解放する。
	void PruneModelPreviews( FWorldEditorState& S, const TSet<FWorldEditorModelPreviewKey>& Seen );
	// viewportとself-testが共有する、実sceneのcommand記録入口。
	void RecordWorldScene( FWorldEditorState& S, FDrawContext& Draw );
	// 編集中の頂点・辺・面の重ね描き（ImGui）。Origin はビューポートの左上
	void DrawMeshOverlay( FWorldEditorState& S, ImDrawList* DrawList, const ImVec2& Origin );
	// 編集中のツールバー（要素の種類・選ぶ・押し出し・差す・消す・つなぐ・割る・形を足す）
	void DrawMeshToolbar( FWorldEditorState& S );
	// Inspector の Mesh 部品の中身（大きさ・材質）
	void DrawMeshComponentBody( FWorldEditorState& S, const FWorldObject& Object );
}
