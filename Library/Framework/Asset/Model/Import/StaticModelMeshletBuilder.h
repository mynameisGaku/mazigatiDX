// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Render/StaticModelMeshletData.h"
#include "Library/Framework/Asset/Model/StaticModelSurfaceData.h"

namespace NStaticModelMeshletBuilder
{
	// 材質範囲ごとに、同じ三角形順で境界付きのまとまりを作る。不正な入力、有限の球を作れない形状、保存量の上限超過では false を返し、Out を保つ。
	bool Build( const FStaticModelSurfaceData& Surface, const FStaticModelMeshletBuildSettings& Settings, FStaticModelMeshletData& Out );
}
