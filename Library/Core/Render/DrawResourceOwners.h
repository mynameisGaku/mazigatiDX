// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SharedPtr.h"

class FShaderMeshSnapshot;

// 命令の複写先でも、画像と番号付きの不変形状を実行終了まで保持する。
struct FDrawResourceOwners
{
	TArray<TSharedPtr<const uint8>> References; // 末尾から取り消せるように記録順に追加する。
	TArray<TSharedPtr<const FShaderMeshSnapshot>> ShaderMeshes; // 番号はこの命令列の中だけで有効。

	// 複写先でも所有を維持すべき資源がないかを返す。
	bool IsEmpty() const { return References.IsEmpty() && ShaderMeshes.IsEmpty(); }
};
