// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Render/Mesh/ShaderMeshSnapshot.h"
#include "Library/Math/Vector3.h"

class CMaterial;

// 配置ごとに差し替えた一つの材質スロット。形状の更新時だけ頂点と添字をシェーダー用に変換する。
struct FMeshSurface
{
	TSharedPtr<CMaterial> Material; // 画面と時刻に応じた値は描画時に渡す。
	FVector3 LocalExtent = FVector3::Zero; // 画面上で重なるガラスを数えるための箱の半幅。
	FVector3 LocalCenter = FVector3::Zero; // この材質の頂点だけを囲む箱の中心。半透明の並べ替えに使う。
	FShaderMeshSnapshot Geometry; // 元の面の順序を保つ、分割済みの三角形。
};
