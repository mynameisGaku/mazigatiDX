// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Render/TextureResourceHandle.h"
#include "Library/Framework/Asset/Texture/Texture.h"

//=============================================================================
// CComputeTexture
//   計算シェーダーが書ける画像（RGBA8）。FDrawContext::Dispatch で書いたあと、ふつうの画像と同じに、描画やシェーダーが読める。
//   CAssetSubsystem::CreateComputeTexture で作る。最後の参照が消えると、自動で解放される（CTexture と同じ）。
//   計算を持たない実装（DxLib など）では作れない（nullptr）。
//   GPU 資源の番号（Dispatch の Textures に渡す）は、GetTextureResource で取る。
//=============================================================================
class CComputeTexture : public CTexture
{
public:
	CComputeTexture( const FString& InName, int32 InHandle, int32 InWidth, int32 InHeight );

	// 作ったときの大きさ
	FORCEINLINE int32 GetComputeWidth() const { return Width; }
	FORCEINLINE int32 GetComputeHeight() const { return Height; }

	// Dispatch に渡す GPU 資源の番号。解決できなければ false（出力を保つ）。ゲームスレッドから呼ぶ
	bool GetTextureResource( FTextureResourceHandle& Out ) const;

private:
	int32 Width = 0;
	int32 Height = 0;
};
