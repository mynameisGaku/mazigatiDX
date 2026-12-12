// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/Callable.h"

class FDrawContext;
struct FCamera;
struct FCameraViewport;

// 不透明な特殊材質を、照明後の色と同じビューの深度へ描く。記録は再試行できるよう副作用を持たせない。
// 記録できるのはシェーダーの設定、フィルター、カリングとシェーダーメッシュ。描画先・ブレンド・深度の変更は拒否する。
using ModelSceneForwardOpaquePass = TCallable<bool( FDrawContext&, const FCamera&, const FCameraViewport& )>;
