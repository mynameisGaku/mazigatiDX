// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/Optional.h"
#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneView.h"
#include "Library/Framework/Render/Scene/Model/Timing/ModelSceneGpuTimings.h"
#include "Library/Framework/Render/State/Lighting.h"

class CScene;
class CMaterial;

// StaticModel のカメラと照明を持ち、各オブジェクトの通常描画を一つのビューにまとめる。
class CStaticModelSceneView
{
public:
	// 通常のオブジェクトと ECS の個体を生成し、描画をまとめる処理をシーンに登録する。
	bool Open( CScene& GameScene, ESceneRenderPath InPath, const FString& Transparency, TOptional<int32> LightCount, bool bInShowTimings, const FString& ForwardPosition, const FString& RefractionPosition, const FString& SurfaceKind, const FString& GraphMode, FString& OutError );
	// オブジェクトまたは ECS の記録先へ、単独でも同じ視点で描けるカメラ・照明・モデルを積む。
	void RecordModel( FDrawContext& Draw, int32 Handle, const FMatrix4x4& World ) const;
	// 指定方式で描けず通常の描画へ戻った直近の理由。回復すると空になる。
	const FString& GetDrawError() const { return DrawError; }
	// 計測を指定した場合の最新の完了結果または待機状態。通常の描画では空を返す。
	const FString& GetTimingText() const { return TimingText; }
	// 見本の不透明な Substrate 材質が Forward パスに登録されているかを返す。
	bool HasForwardMaterial() const { return ForwardOpaqueMaterial.IsValid(); }
	// 灯数指定時の、GPU が作った一覧の集計または全灯評価の表示。
	const FString& GetLightListText() const { return LightListText; }

private:
	// ゲームオブジェクトと ECS から一つずつ模型を追加する。読み込み失敗時は理由を返す。
	bool AddPyramids( CScene& GameScene, FString& OutError );
	// 指定の前後関係で二色の板を配置する。不明な配置やモデル取得失敗は理由を返す。
	bool AddTransparencyCards( CScene& GameScene, const FString& Layout, FString& OutError );
	// 格子・壁・ガラスまたはその比較用配置を作る。材質や個体の準備に失敗したら理由を返す。
	bool AddCutoutCards( CScene& GameScene, const FString& Layout, FString& OutError );
	// 一つのモデルの二枚のガラスの間に別の半透明モデルを置く。資源の準備に失敗したら理由を返す。
	bool AddMaterialGlass( CScene& GameScene, const FString& Layout, FString& OutError );
	// ガラスの板を指定の深度に配置し、Substrate 材質から分類と必要な背景画像を設定する。
	bool PrepareRefraction( CScene& GameScene, const FString& Position, FString& OutError );
	// 固定モデルの標準材質と切り抜きの比較用にグラフを作成する。
	bool AddStandardSurface( CScene& GameScene, const FString& Kind, FString& OutError );
	// 一体の Gold だけを置き換え、別個体と同じモデルの Blue は通常の経路で描く。
	bool AddBoundCard( CScene& GameScene, const FString& Position, const TSharedPtr<CMaterial>& Material, FString& OutError );
	// ビューのカメラで、通常のモデルに重なる板へ Substrate の材質を記録する。
	bool RecordForwardMaterial( FDrawContext& Draw, const FCamera& InCamera, const FCameraViewport& Viewport ) const;
	// 現在の画面サイズに合わせて必要なときだけ描画先を作り、成功時に完成画像を貼る。
	bool RecordView( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FString& OutError, FSceneViewContext* ViewContext );

	// 完了した同一ビューの各区間と灯数を画面に反映し、間引いた結果をログに出す。
	void UpdateTimingDisplay();
	// 同じ区画に届く光を固定の順番で配置し、25 灯目を不透明面と半透明面の両方へ当てる。
	void PrepareComparisonLights( int32 Count );
	// 静止した前回のビューの一覧を一度だけ読み戻し、全灯に戻す区画数を表示する。
	void ReadLightList();

	ESceneRenderPath Path = ESceneRenderPath::Forward; // このビューで使う描画方式。
	FCamera Camera; // 左右の模型を一緒に映す視点。
	FColor Ambient; // 局所光の当たらない部分の明るさ。
	TArray<FLight> Lights; // 通常の二灯、または比較用の全個体で共有する点光源。
	CModelSceneView View; // 描画命令の取り込みと、画面サイズに対応した描画先。
	TSharedPtr<CMaterial> ForwardOpaqueMaterial; // Forward パスで使う Substrate 材質。
	TArray<FModelSceneMaterialBinding> MaterialBindings; // モデルの指定範囲にだけ使う材質。
	TArray<FModelSceneSurfaceDraw> Surfaces; // 現在の見本がモデルと一緒に描く、分類済みの特殊材質の板。
	TSharedPtr<CMaterial> GlassMaterial; // 背景の色と深度を読む Substrate 材質の個体。
	bool bDepthPrepass = false; // 通常の固定モデルで深度を先に確定するか。
	ModelSceneGraphSetup PostView; // 画面への合成後に表示を重ねる見本。
	ModelSceneGraphSetup SetupGraph; // 標準パスの構築後に呼ばれる見本の拡張。
	ModelSceneForwardOpaquePass ForwardOpaque; // 見本の材質と板を既存のモデルビューに追加する記録処理。
	float32 ForwardMaterialDepth = 0.0f; // 見本が板を置くワールド座標の Z。
	FString DrawError; // 最新の描画で通常の経路に戻った理由。
	CModelSceneGpuTimings Timings; // このビューで使い、サイズ変更時に作り直す GPU 計測。
	uint64 DisplayedSample = 0; // 画面に反映した最新の計測番号。0 は未完了。
	uint64 DisplayedDrops = 0; // 新しい結果がなくても、取りこぼしが増えた場合は表示を直す。
	uint64 LoggedSample = 0; // 同じ結果の再出力を避けるための計測番号。
	FString TimingText; // 画面に表示する、計測対応の状態または完了済みの GPU 時間。
	FString LightListText; // 灯数指定時の GPU 一覧の読み戻し結果。
	bool bCompareLights = false; // 指定灯数で全灯評価と区画別評価を比較する。
	bool bShowTimings = false; // 起動時にこのビューの GPU 計測を指定したか。
	bool bReportedReady = false; // 最初に出力できた時と失敗から回復した時にだけログへ出す。
};
