// SPDX-License-Identifier: MIT
#pragma once

#include "ModelSceneForwardOpaquePass.h"
#include "ModelSceneGraphInputs.h"
#include "ModelSceneSurfaceDraw.h"
#include "SceneRenderPath.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"
#include "Library/Framework/Render/Deferred/StaticModelGBufferPass.h"
#include "Library/Framework/Render/Scene/Lighting/ModelSceneLighting.h"

class CModelSceneCommands;
class CModelSceneGpuTimings;
struct FModelSceneDrawRange;
struct FSceneViewContext;

// 一つのビューの固定モデルと光を、ゲームが選んだ方式でオフスクリーン画像へ描く。
class CModelSceneRenderer
{
public:
	// バックエンドの描画先の能力から指定方式を検証し、対応外なら理由を返す。
	static bool CheckSupport( ESceneRenderPath Path, FString* OutMessage = nullptr );

	// このビューで深度の先行描画を準備しているか。
	bool HasDepthPrepass() const { return PrepassSolid.IsValid(); }

	// ゲームスレッドで準備する。Name は同時に使うビューごとに一意にする。失敗時は直前の設定を保つ。
	// bDepthPrepass を指定したときだけ、不透明と切り抜きの深度専用シェーダーを準備する。
	bool Initialize( CAssetSubsystem& Assets, const FString& Name, ESceneRenderPath Path, const FCameraViewport& Viewport, FString* OutMessage = nullptr, bool bDepthPrepass = false );
	// ゲームスレッドで、登録した材質が読む画像を必要な場合だけ準備する。失敗時は確保済みの資源を保持する。
	bool PrepareSurfaceInputs( CAssetSubsystem& Assets, TArrayView<const FModelSceneSurfaceDraw> Surfaces, FString* OutMessage = nullptr, TArrayView<const FModelSceneSurfaceDraw> BoundSurfaces = {} );
	// 初期状態の独立した描画範囲で使う。個体に Surface 材質を割り当てたビューはゲームスレッドで記録する。失敗時は命令を追加せず理由を返す。
	// 記録済みの命令を実行するまで、このビューと入力が所有する資源を保持する。
	// ゲームスレッドでビュー専用の Timings を渡すと、区間ごとの GPU 時間を待たずに取得できる。
	// bCompositeToOutput が true なら、完成画像の貼り付けも同じ記録で行う。
	// ForwardOpaque は既存の不透明パス。Surfaces は色と深度を共有し、半透明は通常モデルと一緒に奥から合成する。
	// SetupGraph で標準パスの前後に記録処理を登録できる。記録処理は再試行しても同じ結果を返すこと。
	// 場面の画像を要求する場合は PrepareSurfaceInputs を先に呼ぶ。記録できなければビュー全体の出力を取り消す。
	bool Record( FDrawContext& Draw, const CModelSceneCommands& Scene, FColor32 Background, FString* OutMessage = nullptr, CModelSceneGpuTimings* Timings = nullptr, bool bCompositeToOutput = false, const ModelSceneForwardOpaquePass& ForwardOpaque = {}, TArrayView<const FModelSceneSurfaceDraw> Surfaces = {}, const ModelSceneGraphSetup& SetupGraph = {}, FSceneViewContext* ViewContext = nullptr ) const;
	// ゲームスレッドから GPU 上の直近のライト一覧を同期して読む。全局所光を評価する区画数を返す。
	// Record した命令を実行してから呼ぶ。未生成・一覧を使わない方式・読み戻し失敗時は Out を保持して false。
	bool ReadLightListStats( FTileLightListStats& Out ) const { return Lighting.ReadLightListStats( Out ); }
	// 最後に記録したパスが書き込む色画像。初期化前は空の参照。
	const TSharedPtr<CRenderTarget>& GetColor() const { return Color; }

private:
	// 不透明面は元の順に深度を書き、半透明面は遠い材質範囲から順に照明済みの色を重ねる。
	bool RecordModels( FDrawContext& Draw, const CModelSceneCommands& Scene, TArrayView<const FModelSceneDrawRange> Ranges, bool bTranslucent, bool bDepthOnly = false ) const;
	// 書き終えた透視深度からカメラ前方距離の画像を作る。失敗時は記録元が巻き戻す。
	bool RecordOpaqueDepth( FDrawContext& Draw, const CRenderTarget& Owner, const FCamera& Camera, const FCameraViewport& Viewport ) const;
	ESceneRenderPath RenderPath = ESceneRenderPath::Forward; // このビューで実行する区間の選択に使う。
	TSharedPtr<CRenderTarget> Color; // このビューの最終色。Deferred では G-buffer の深度を借りる。
	CGBuffer GBuffer; // Deferred でのみ作る四枚の面情報。
	CStaticModelGBufferPass Models; // 頂点変換、詳細度選択と材質の描き分け。
	FString TargetName; // ビューと寸法の版に固有の描画先の名前。
	TSharedPtr<CRenderTarget> OpaqueDepth; // D32 を読み直して求めた前方距離。必要なビューにだけ確保する。
	TSharedPtr<CRenderTarget> BackgroundColor; // 各材質の描画直前の HDR を取り、同じ画像を再利用する。
	TSharedPtr<CShader> PrepassSolid; // 不透明面の深度だけを書く。
	TSharedPtr<CShader> PrepassMasked; // 本描画と同じ被覆判定を通った画素だけを書く。
	TSharedPtr<CShader> DepthPixel; // D32 を前方距離へ変えるピクセルシェーダー。
	CModelSceneLighting Lighting; // このビューの光と区画別の一覧。
};
