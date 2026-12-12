// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/TypeDefinition.h"

class CMaterial;
class CModelInstance;

// モデルビューで、固定モデル一体の指定材質だけを Surface 材質に置き換える。
struct FModelSceneMaterialBinding
{
	TWeakPtr<CModelInstance> Model; // この個体の生存中だけ適用する。
	int32 MaterialIndex = -1; // 対象の形状が持つ材質番号。
	TSharedPtr<CMaterial> Surface; // 不透明度の扱いを明示した Surface 材質。
	int32 Level = 0; // 対象の LOD。0 は元の形状、1 からは登録順の下位段。
};
