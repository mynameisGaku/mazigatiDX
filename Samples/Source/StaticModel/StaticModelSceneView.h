// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/Camera/Camera.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneCommands.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneRenderer.h"
#include "Library/Framework/Render/Scene/Model/Timing/ModelSceneGpuTimings.h"
#include "Library/Framework/Render/State/Lighting.h"

class CScene;

// StaticModel のカメラと照明を持ち、各オブジェクトの通常描画を一つのビューにまとめる。
class CStaticModelSceneView
{
public:
	// 通常のオブジェクトと ECS の個体を生成し、描画をまとめる処理をシーンに登録する。
	bool Open( CScene& GameScene, ESceneRenderPath InPath, const FString& Transparency, bool bInShowTimings, FString& OutError );
	// オブジェクトまたは ECS の記録先へ、単独でも同じ視点で描けるカメラ・照明・モデルを積む。
	void RecordModel( FDrawContext& Draw, int32 Handle, const FMatrix4x4& World ) const;
	// 指定方式で描けず通常の描画へ戻った直近の理由。回復すると空になる。
	const FString& GetDrawError() const { return DrawError; }
	// 計測を指定した場合の最新の完了結果または待機状態。通常の描画では空を返す。
	const FString& GetTimingText() const { return TimingText; }

private:
	// ゲームオブジェクトと ECS から一つずつ模型を追加する。読み込み失敗時は理由を返す。
	bool AddPyramids( CScene& GameScene, FString& OutError );
	// 指定の前後関係で二色の板を配置する。不明な配置やモデル取得失敗は理由を返す。
	bool AddTransparencyCards( CScene& GameScene, const FString& Layout, FString& OutError );
	// 現在の画面サイズに合わせて必要なときだけ描画先を作り、成功時に完成画像を貼る。
	bool RecordView( TArrayView<const FDrawSpan> Spans, FDrawContext& Output, FString& OutError );

	// 完了した同一ビューの各区間と灯数を画面に反映し、間引いた結果をログに出す。
	void UpdateTimingDisplay();

	ESceneRenderPath Path = ESceneRenderPath::Forward; // このビューで使う描画方式。
	FCamera Camera; // 左右の模型を一緒に映す視点。
	FColor Ambient; // 局所光の当たらない部分の明るさ。
	FLight Warm; // 左の金色の面へ当てる点光源。
	FLight Cool; // 右の青い面を照らすスポットライト。
	CModelSceneCommands Commands; // 前回使った形状を次フレームの取り込みでも共有する。
	CModelSceneRenderer Renderer; // ゲームスレッドが初期化する、このビューの描画先。
	FString DrawError; // 最新の描画で通常の経路に戻った理由。
	CModelSceneGpuTimings Timings; // このビューで使い、サイズ変更時に作り直す GPU 計測。
	uint64 DisplayedSample = 0; // 画面に反映した最新の計測番号。0 は未完了。
	uint64 DisplayedDrops = 0; // 新しい結果がなくても、取りこぼしが増えた場合は表示を直す。
	uint64 LoggedSample = 0; // 同じ結果の再出力を避けるための計測番号。
	FString TimingText; // 画面に表示する、計測対応の状態または完了済みの GPU 時間。
	bool bShowTimings = false; // 起動時にこのビューの GPU 計測を指定したか。
	bool bReportedReady = false; // 最初に出力できた時と失敗から回復した時にだけログへ出す。
};
