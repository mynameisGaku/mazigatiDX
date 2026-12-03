// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class FDrawContext;

namespace NFxaaPass
{
	// シーンの輪郭を補正するシェーダーを作る。利用できなければ空の参照を返す。
	TSharedPtr<CShader> LoadShader( CAssetSubsystem& Assets );

	// 表示用の RGBA8 を、元と同じ寸法で現在の描画先へ記録する。記録できなければ false。
	// 呼び出し側が、深度比較のない専用パスを開き、入力とは別の画像を描画先にする。
	bool Record( FDrawContext& Draw, const TSharedPtr<CShader>& Shader, const TSharedPtr<CRenderTarget>& Source, float32 X, float32 Y );
}
