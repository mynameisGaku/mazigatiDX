// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/SceneExposure.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class FDrawContext;
class FString;

// 明示的な HDR 画像の表示変換を記録する。表示先、にじみ、露出履歴の画像は、この表示パスが持つ。
class CMaterialsHdrDisplay
{
public:
	// 指定した寸法で表示先を作る。トーンマップや表示先を用意できなければ false。
	bool Initialize( CAssetSubsystem& Assets, int32 Width, int32 Height );

	// HDR 画像の露出・彩度・にじみを記録する。固定へ切り替えた後に再度自動を使うときは履歴をリセットする。
	bool Record( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, const FSceneExposure& Exposure, float32 DeltaSeconds, bool bResetExposure, float32 Saturation, const FSceneBloom& Bloom ) const;

	// 表示変換の後で FXAA を記録する。有効でなければ元の表示画像を返す。
	const TSharedPtr<CRenderTarget>& RecordAntialiasing( FDrawContext& Draw, bool bEnabled ) const;

	// シェーダーと FXAA の描画先が使えるかを返す。
	bool CanAntialias() const { return AntialiasTarget.IsValid(); }

	// にじみ用の画像をすべて用意できたかを返す。
	bool CanBloom() const { return BloomTargets[0].IsValid(); }

	// GPU で測るための画像とシェーダーが揃っているかを返す。
	bool CanAdaptExposure() const { return ExposureHistory.IsValid(); }

private:
	// 輝度を集計する格子の一辺。シェーダーの 16 x 16 の集計と揃える。
	static constexpr int32 ExposureGridSize = 16;

	// 露出の画像とシェーダーを作る。失敗時は固定露出だけを使用できる。
	void InitializeExposure( CAssetSubsystem& Assets, const FString& Path );

	// 輝度を測って今フレームの倍率を作り、次のフレーム用に保存する。記録に失敗したら false。
	bool RecordExposure( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, const FSceneExposure& Exposure, float32 DeltaSeconds, bool bResetExposure ) const;
	// 横と縦を半分にしていく段数。縮小した画像で広いにじみを計算する。
	static constexpr int32 NumBloomLevels = 5;

	// しきい値を超えた色を縮小し、小さい画像から順に足し戻す。記録に失敗したら false。
	bool RecordBloom( FDrawContext& Draw, const TSharedPtr<CRenderTarget>& Scene, float32 Exposure, float32 Threshold, const TSharedPtr<CRenderTarget>& AutoExposure ) const;

	// 表示向けの 8 ビット画像。線形 HDR をこの画像に書いてから画面へ貼る。
	TSharedPtr<CRenderTarget> Output;
	// FXAA は表示用の画像を読み、別の画像に結果を描く。
	TSharedPtr<CRenderTarget> AntialiasTarget;
	// 画面上の輪郭を滑らかにするシェーダー。
	TSharedPtr<CShader> AntialiasShader;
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
	// 各領域の対数輝度の和とサンプル数を持つ。
	TSharedPtr<CRenderTarget> ExposureMeasurements;
	// 現フレームで計算した 1 画素の倍率。表示とにじみの抽出が使う。
	TSharedPtr<CRenderTarget> CurrentExposure;
	// 前回の倍率。更新は倍率の計算が終わった後の GPU コマンドで行う。
	TSharedPtr<CRenderTarget> ExposureHistory;
	// 測定、露出の計算、履歴への保存を行うシェーダー。
	TSharedPtr<CShader> MeasureExposure;
	TSharedPtr<CShader> AdaptExposure;
	TSharedPtr<CShader> StoreExposure;
};
