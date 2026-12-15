// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Math/Vector3.h"
#include "Library/Core/Collection/String.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class CMaterialSceneDepth;
class CWorldReflectionCapture;
struct FMaterialSceneState;
class FDrawContext;

// 視点ごとに、水に使う前方距離と屈折に使う背景色を保持する。
class CSurfaceSceneCapture
{
public:
	// 背景の深度と色のうち指定したものを読み取れるか、画像を作らずに調べる。
	static bool SupportsInputs( bool bNeedsDepth, bool bNeedsColor );
	// ゲームスレッドで必要な画像だけを用意する。形式が未対応の場合や確保失敗時は以前の画像を維持する。
	bool Prepare( CAssetSubsystem& Assets, const CRenderTarget& View, bool bNeedsDepth, bool bNeedsColor, FString* OutMessage = nullptr );
	// 奥の境界より手前の最遠面を記録し始める。二枚を交互に使い、準備できなければ空を返す。
	TSharedPtr<CMaterialSceneDepth> BeginGlassLayer( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FMaterialSceneState& Scene, int32 Slot, const TSharedPtr<CRenderTarget>& Previous );
	// この視点のガラスでだけ共有する反射画像を初回に確保する。
	CWorldReflectionCapture& GetReflections();
	// 不透明面の後に一度だけ深度を変換する。異なる寸法や不正な投影では記録しない。
	bool RecordDepth( FDrawContext& Draw, const CRenderTarget& Owner, float32 NearPlane, float32 FarPlane, bool bOrthographic ) const;
	// 標準表示のときは全層を一つの線形画像で合成する。途中で失敗したら命令を取り消すため false を返す。
	bool RecordLinearLayers( FDrawContext& Draw, const CRenderTarget& View, const TCallable<bool( const CRenderTarget& )>& Record );
	// 屈折する面を描く直前の色を別画像へ移す。失敗した場合、前の面の色を再利用してはならない。
	bool RecordColor( FDrawContext& Draw, const CRenderTarget& View ) const;
	// 前方距離を遠い面で割った単一成分の画像。未準備なら空。
	const TSharedPtr<CRenderTarget>& GetDepth() const { return Depth; }
	// 表面シェーダーが読む RGBA16F の画像。未準備なら空。
	const TSharedPtr<CRenderTarget>& GetColor() const { return Color; }

private:
	TSharedPtr<CRenderTarget> Depth; // 不透明な面だけで決まる深度。
	TSharedPtr<CRenderTarget> Color; // 同じ視点の手前の面を描くたびに上書きする。
	TSharedPtr<CMaterialSceneDepth> GlassDepth[2]; // 水が入る区間の手前と奥。描画中の画像からは読まない。
	TSharedPtr<CShader> GlassLayerPixel; // 奥から次に見えるガラスの距離を選ぶ。
	TSharedPtr<CWorldReflectionCapture> Reflection; // この視点の六方向を描くための作業領域。
	TSharedPtr<CShader> DepthPixel; // 透視投影と正射影で共有する距離の変換。
	TSharedPtr<CShader> ColorPixel; // 表示用の色からガラス用の色への変換。
	TSharedPtr<CRenderTarget> LinearLayers; // 不透明物の深度を共有し、層の間で表示用の色に変換しない。
	TSharedPtr<CShader> CompositeVertex; // 線形の色を元の視点へ写す三角形。
	TSharedPtr<CShader> CompositePixel; // 半透明を描いた画素だけを 3D の色として戻す。
	bool bDecodeSRGB = false; // 3D の標準表示で書き戻された色を線形に戻す。
};
