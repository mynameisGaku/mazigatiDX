// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Render/Draw/DrawContextCore.h"
#include "Source/Materials/MaterialsHdrDisplay.h"

class CMaterial;
class CMaterialEnvironmentMap;
class CMaterialSceneDepth;
class CRenderTarget;
class IDrawExecutor;

// 不透明シーンとガラスを同じカメラで描き、三種類の透過を比較するスタジオ。
class CMaterialGlassScene
{
public:
	// 画像と材質を作り、指定した表示の命令を用意する。用意できなければ false。
	bool Initialize( const FString& Mode, bool bCloseUp, bool bFrostFocus, float32 YawDegrees, float32 FrostRoughness );
	// 所有する画像とシェーダーで画面へ描く。
	void Draw( IDrawExecutor& Executor ) const;

private:
	TSharedPtr<CMaterial> Glass[3]; // 透明な板、着色した球、すりガラスの球。
	TSharedPtr<CMaterial> Backdrop; // 背景と台に使う不透明材質。
	TSharedPtr<CMaterialEnvironmentMap> Studio; // 正面と側面の大きな照明の映り込み。
	TSharedPtr<CMaterialSceneDepth> Depth; // ガラスを除いた線形深度。
	TSharedPtr<CRenderTarget> Scene; // 合成結果を表示変換前のHDRで保持する。
	TSharedPtr<CRenderTarget> OpaqueCopy; // ガラスを描き始める直前の色を読むための独立した画像。
	CMaterialsHdrDisplay Display; // 露出と表示色を処理するパス。
	FDrawBuffer Frame; // 同じ条件で比較できるように用意した一フレームの命令。
};
