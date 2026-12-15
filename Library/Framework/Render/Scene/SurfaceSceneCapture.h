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
struct FCamera;
class FDrawContext;

// 視点ごとに、水に使う前方距離と屈折に使う背景色を保持する。
class CSurfaceSceneCapture
{
public:
	// 背景の深度と色のうち指定したものを読み取れるか、画像を作らずに調べる。
	static bool SupportsInputs( bool bNeedsDepth, bool bNeedsColor );
	// ゲームスレッドで必要な画像だけを用意する。形式が未対応の場合や確保失敗時は以前の画像を維持する。
	bool Prepare( CAssetSubsystem& Assets, const CRenderTarget& View, bool bNeedsDepth, bool bNeedsColor, FString* OutMessage = nullptr );
	// 水面をガラスの前後に分ける深度画像。混在する画面でのみ用意し、失敗時は空を返す。
	TSharedPtr<CMaterialSceneDepth> PrepareGlassDepth( CAssetSubsystem& Assets, const CRenderTarget& View );
	// 画面外の反射を補う全周の色。物体の移動や編集がなければ、短い間は前回の画像を使う。
	TSharedPtr<CRenderTarget> RecordReflection( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FVector3& Origin, float32 FarPlane, float32 Time, uint32 Revision, const TCallable<bool( const FCamera&, int32 )>& DrawScene );
	// 不透明面の後に一度だけ深度を変換する。異なる寸法や不正な投影では記録しない。
	bool RecordDepth( FDrawContext& Draw, const CRenderTarget& Owner, float32 NearPlane, float32 FarPlane, bool bOrthographic ) const;
	// 屈折する面を描く直前の色を別画像へ移す。失敗した場合、前の面の色を再利用してはならない。
	bool RecordColor( FDrawContext& Draw, const CRenderTarget& View ) const;
	// 前方距離を遠い面で割った単一成分の画像。未準備なら空。
	const TSharedPtr<CRenderTarget>& GetDepth() const { return Depth; }
	// 表面シェーダーが読む RGBA16F の画像。未準備なら空。
	const TSharedPtr<CRenderTarget>& GetColor() const { return Color; }

private:
	TSharedPtr<CRenderTarget> Depth; // 不透明な面だけで決まる深度。
	TSharedPtr<CRenderTarget> Color; // 同じ視点の手前の面を描くたびに上書きする。
	TSharedPtr<CMaterialSceneDepth> GlassDepth; // 不透明面の距離と独立したガラス最前面の距離。
	TSharedPtr<CWorldReflectionCapture> Reflection; // この視点の六方向を描くための作業領域。
	TSharedPtr<CRenderTarget> ReflectionAtlas; // ガラスの中央から見た、最後に完成した六方向の画像。
	FVector3 ReflectionOrigin = FVector3::Zero; // カメラ移動ではなくガラスの移動に追従する。
	float32 ReflectionTime = 0.0f; // 動く物体も定期的に取り込む。
	uint32 ReflectionRevision = 0; // 配置や材質が変わったらすぐに更新する。
	TSharedPtr<CShader> DepthPixel; // 透視投影と正射影で共有する距離の変換。
	TSharedPtr<CShader> ColorPixel; // 表示用の色からガラス用の色への変換。
	bool bDecodeSRGB = false; // 3D の標準表示で書き戻された色を線形に戻す。
};
