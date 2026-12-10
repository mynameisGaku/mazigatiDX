// SPDX-License-Identifier: MIT
#pragma once

#include "SceneRenderPath.h"
#include "Library/Framework/Render/Deferred/GBuffer.h"
#include "Library/Framework/Render/Deferred/StaticModelGBufferPass.h"
#include "Library/Framework/Render/Scene/Lighting/ModelSceneLighting.h"

class CModelSceneCommands;

// 一つのビューの固定モデルと光を、ゲームが選んだ方式でオフスクリーン画像へ描く。
class CModelSceneRenderer
{
public:
	// ゲームスレッドで準備する。Name は同時に使うビューごとに一意にする。失敗時は直前の設定を保つ。
	bool Initialize( CAssetSubsystem& Assets, const FString& Name, ESceneRenderPath Path, const FCameraViewport& Viewport, FString* OutMessage = nullptr );
	// 初期状態の独立した描画範囲で使う。記録はワーカーでも可。失敗時は命令を追加せず理由を返す。
	// 記録済みの命令を実行するまで、このビューと入力が所有する資源を保持する。
	bool Record( FDrawContext& Draw, const CModelSceneCommands& Scene, FColor32 Background, FString* OutMessage = nullptr ) const;
	// 最後に記録したパスが書き込む色画像。初期化前は空の参照。
	const TSharedPtr<CRenderTarget>& GetColor() const { return Color; }

private:
	// 面情報または照明済みの色を、選択した描画先へ記録する。
	bool RecordModels( FDrawContext& Draw, const CModelSceneCommands& Scene ) const;
	TSharedPtr<CRenderTarget> Color; // このビューの最終色。Forward では深度も持つ。
	CGBuffer GBuffer; // Deferred でのみ作る四枚の面情報。
	CStaticModelGBufferPass Models; // 頂点変換、詳細度選択と材質の描き分け。
	CModelSceneLighting Lighting; // このビューの光と区画別の一覧。
};
