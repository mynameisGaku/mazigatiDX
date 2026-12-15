// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Math/Vector3.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class FDrawContext;
struct FCamera;

// 一つの視点に対し、画面の外も含む六方向の反射像を保持する。
class CWorldReflectionCapture
{
public:
	// ゲームスレッドで同じ原点から六面を記録する。各面のカメラと一辺の画素数を描画側へ渡す。
	// 形式が未対応の場合や一面でも記録できなかった場合は、今回の命令を残さず空を返す。
	TSharedPtr<CRenderTarget> Record( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, const FVector3& Origin, float32 FarPlane, const TCallable<bool( const FCamera&, int32 )>& DrawScene );

private:
	// 撮影用の深度付き画像と反射用の画像を一度だけ用意する。確保やシェーダー作成に失敗すると false。
	bool Prepare( CAssetSubsystem& Assets, const CRenderTarget& View );

	TSharedPtr<CRenderTarget> Face; // 六方向の撮影で使い回す色と深度。
	TSharedPtr<CRenderTarget> Atlas; // 上段に +X、-X、+Y、下段に -Y、+Z、-Z を並べた線形色の画像。
	TSharedPtr<CShader> CopyPixel; // 一面の色を変換して対応する位置へ写す。
};
