// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/SceneBloom.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class FDrawContext;

// 明示的な HDR 画像の表示変換を記録する。表示先とにじみ用の画像は、この表示パスが持つ。
class CMaterialsHdrDisplay
{
public:
	// 指定した寸法で表示先を作る。トーンマップや表示先を用意できなければ false。
	bool Initialize( CAssetSubsystem& Assets, int32 Width, int32 Height );

	// 保存済みの HDR 画像を、露出倍率と彩度を適用して表示先へ記録する。命令の記録に失敗したら false。
	bool Record( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Saturation, const FSceneBloom& Bloom ) const;

	// 表示変換の出力。Initialize の成功後に取得する。
	const TSharedPtr<CRenderTarget>& GetOutput() const { return Output; }

	// にじみ用の画像をすべて用意できたかを返す。
	bool CanBloom() const { return BloomTargets[0].IsValid(); }

private:
	// 横と縦を半分にしていく段数。縮小した画像で広いにじみを計算する。
	static constexpr int32 NumBloomLevels = 5;

	// しきい値を超えた色を縮小し、小さい画像から順に足し戻す。記録に失敗したら false。
	bool RecordBloom( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Threshold ) const;

	// 表示向けの 8 ビット画像。線形 HDR をこの画像に書いてから画面へ貼る。
	TSharedPtr<CRenderTarget> Output;
	// HDR の縮小画像。小さい段の色を一つ上の段に加算する。
	TSharedPtr<CRenderTarget> BloomTargets[NumBloomLevels];
	// にじみを使わない場合の表示変換。
	TSharedPtr<CShader> Display;
	// にじみを合成してから色を変換する。
	TSharedPtr<CShader> DisplayBloom;
	// しきい値を超えた色の取り出し。
	TSharedPtr<CShader> ExtractBloom;
	// にじみ画像の縮小。
	TSharedPtr<CShader> DownsampleBloom;
	// にじみ画像の拡大と加算。
	TSharedPtr<CShader> UpsampleBloom;
};
