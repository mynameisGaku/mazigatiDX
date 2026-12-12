// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/LightCulling/TileLightBuilder.h"

class CGBuffer;
struct FLight;

// 一つのビューで固定モデルの拡散・環境光を計算する。準備後は記録先ごとの一時値だけを使う。
class CModelSceneLighting
{
public:
	// クラスタ一覧の番号と照明定数が表せる、方向・点・スポットライトの合計。
	static constexpr int32 MaxLights = CTileLightGrid::MaxLights;

	// 通常モデルと生成材質が共有する照明のソース。区画を使う場合だけ一覧の画像段を指定する。
	static FString GetLightingSource( bool bClustered, int32 ListSlot );
	// 生成材質が自分の画像の後に置く区画別のライト一覧。全灯評価では空。
	const TSharedPtr<CRenderTarget>& GetLightList() const { return Builder.GetTexture(); }

	// ゲームスレッドで指定方式のシェーダーと必要な描画先を作る。失敗時は直前の準備を保持する。
	bool Initialize( CAssetSubsystem& Assets, const FString& Name, const FCameraViewport& InViewport, bool bClustered, bool bDeferred, FString* OutMessage = nullptr );

	// 透視カメラに対するライトとシーン環境色を記録する。上限超過、不正な入力または未初期化なら失敗する。
	// 既に一覧を作った後で別の材質が束縛を変えた場合は、bBuildLightList を false にして束縛だけを戻す。
	bool RecordLights( FDrawContext& Draw, const FCamera& Camera, const FLight* Lights, int32 NumLights, const FColor& Ambient, FGpuTimestampHandle LightListQuery = {}, bool bBuildLightList = true ) const;

	// 材質の拡散画像（t0）の有無に対応する照明シェーダー。Deferred の不透明面は無効を返し、標準の G-buffer 出力を選ぶ。
	// 半透明面の遮蔽には描画先に束縛した深度を使う。bMasked のときは b12 の設定で切り抜き、それ以外は材質・画像・個体の不透明度を掛け合わせる。
	FShaderHandle GetForwardPixel( bool bTextured, bool bTranslucent = false, bool bMasked = false ) const;

	// 材質の画像が上書きしたライト一覧を再計算せずに元の段へ置く。
	bool BindLightList( FDrawContext& Draw ) const;

	// GPU が作った一覧の上限超過を数える。区画を使わない方式や読み戻せない場合は false。
	bool ReadLightListStats( FTileLightListStats& Out ) const { return Builder.ReadStats( Out ); }

	// 同じカメラで先に RecordLights を記録したあと、現在の描画先で G-buffer の面だけを照らす。
	bool RecordDeferred( FDrawContext& Draw, const CGBuffer& GBuffer, const FCamera& Camera ) const;

private:
	FCameraViewport Viewport; // 準備した画像と全画面照明の大きさ。
	FTileLightGridDesc Grid; // カリングと画素の両方で用いる区画の寸法。
	CTileLightBuilder Builder; // + 方式で GPU が書くライト一覧。
	TSharedPtr<CShader> ForwardSolid; // 頂点の地色を持つモデル用。
	TSharedPtr<CShader> ForwardTextured; // 画像と頂点色の積を使うモデル用。
	TSharedPtr<CShader> ForwardMasked; // 材質で切り抜いた画素に個体の不透明度を適用する。
	TSharedPtr<CShader> DeferredPixel; // 面の位置を復元して照らす全画面シェーダー。
};
