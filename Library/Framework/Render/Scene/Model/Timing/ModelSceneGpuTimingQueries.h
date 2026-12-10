// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Render/GpuTimestampHandle.h"

// 一つのモデルビューの一回の描画へ挿入する問い合わせ。寿命は作成した CModelSceneGpuTimings が管理する。
struct FModelSceneGpuTimingQueries
{
	uint64 SampleId = 0; // この所有者で一意な記録番号。0 は計測を省く。
	FGpuTimestampHandle LightList; // 区画別のライト一覧を作る描画。+ 方式だけで使う。
	FGpuTimestampHandle Opaque; // 不透明個体の描画。Deferred では G-buffer に書く区間。
	FGpuTimestampHandle DeferredLighting; // G-buffer から照明済みの色を作る全画面描画。
	FGpuTimestampHandle Translucency; // 半透明の個体を照明して奥から重ねる描画。
};
