// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Object/GameObject.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneCommands.h"
#include "Library/Framework/Render/Scene/Model/ModelSceneRenderer.h"

// 二つの固定モデルと局所光を通常の描画命令で記録し、指定された方式で描く。
class CStaticModelSceneView : public CGameObject
{
public:
	// この場面の全フレームで使う描画方式を受け取る。
	explicit CStaticModelSceneView( ESceneRenderPath InPath ) : Path( InPath ) {}
	// ゲームスレッドで固定場面と描画先を用意する。失敗理由はログと画面に残す。
	void OnSpawn() override;
	// 準備済みの場面を記録し、色の描画先を画面へ貼る。
	void Draw( FDrawContext& CommandList ) override;

private:
	// 表示中の画面の大きさで、同じモデルと光を四方式に共通の場面へ変換する。
	bool PrepareScene();

	ESceneRenderPath Path; // 起動時に指定された描画方式。
	CModelSceneCommands Scene; // 捕捉したモデル・配置・光の所有者。
	CModelSceneRenderer Renderer; // この場面が使う描画先と標準シェーダー。
	FString Error; // 指定した方式で描画できないときの表示理由。
};
