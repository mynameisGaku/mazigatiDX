// SPDX-License-Identifier: MIT
#pragma once

#include "ModelSceneForwardOpaquePass.h"
#include "SceneRenderPath.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"
#include "Library/Framework/Render/Deferred/StaticModelGBufferPass.h"
#include "Library/Framework/Render/Scene/Lighting/ModelSceneLighting.h"

class CModelSceneCommands;
class CModelSceneGpuTimings;

// 一つのビューの固定モデルと光を、ゲームが選んだ方式でオフスクリーン画像へ描く。
class CModelSceneRenderer
{
public:
	// バックエンドの描画先の能力から指定方式を検証し、対応外なら理由を返す。
	static bool CheckSupport( ESceneRenderPath Path, FString* OutMessage = nullptr );

	// ゲームスレッドで準備する。Name は同時に使うビューごとに一意にする。失敗時は直前の設定を保つ。
	bool Initialize( CAssetSubsystem& Assets, const FString& Name, ESceneRenderPath Path, const FCameraViewport& Viewport, FString* OutMessage = nullptr );
	// 初期状態の独立した描画範囲で使う。記録はワーカーでも可。失敗時は命令を追加せず理由を返す。
	// 記録済みの命令を実行するまで、このビューと入力が所有する資源を保持する。
	// ゲームスレッドでビュー専用の Timings を渡すと、区間ごとの GPU 時間を待たずに取得できる。
	// bCompositeToOutput が true なら、完成画像の貼り付けも同じ記録で行う。
	// ForwardOpaque は照明後に同じ深度へ描く不透明な特殊材質。記録できなければビュー全体の出力を取り消す。
	bool Record( FDrawContext& Draw, const CModelSceneCommands& Scene, FColor32 Background, FString* OutMessage = nullptr, CModelSceneGpuTimings* Timings = nullptr, bool bCompositeToOutput = false, const ModelSceneForwardOpaquePass& ForwardOpaque = {} ) const;
	// ゲームスレッドから GPU 上の直近のライト一覧を同期して読む。全局所光を評価する区画数を返す。
	// Record した命令を実行してから呼ぶ。未生成・一覧を使わない方式・読み戻し失敗時は Out を保持して false。
	bool ReadLightListStats( FTileLightListStats& Out ) const { return Lighting.ReadLightListStats( Out ); }
	// 最後に記録したパスが書き込む色画像。初期化前は空の参照。
	const TSharedPtr<CRenderTarget>& GetColor() const { return Color; }

private:
	// 不透明面は元の順に深度を書き、半透明面は遠い材質範囲から順に照明済みの色を重ねる。
	bool RecordModels( FDrawContext& Draw, const CModelSceneCommands& Scene, bool bTranslucent ) const;
	ESceneRenderPath RenderPath = ESceneRenderPath::Forward; // このビューで実行する区間の選択に使う。
	TSharedPtr<CRenderTarget> Color; // このビューの最終色。Deferred では G-buffer の深度を借りる。
	CGBuffer GBuffer; // Deferred でのみ作る四枚の面情報。
	CStaticModelGBufferPass Models; // 頂点変換、詳細度選択と材質の描き分け。
	CModelSceneLighting Lighting; // このビューの光と区画別の一覧。
};
