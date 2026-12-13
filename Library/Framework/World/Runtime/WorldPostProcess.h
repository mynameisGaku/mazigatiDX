// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SmartPointer.h"
#include "Library/Framework/World/Definition/WorldPostProcessVolume.h"
#include "Library/Framework/World/Definition/WorldEnvironment.h"
#include "Library/Math/Transform.h"

struct FWorldDefinition;
class CGameObject;
class FWorldInstance;

// 配置された領域を追跡する。ワールドの読み直し時だけ順序を決め、描画時は現在の姿勢を使う。
class CWorldPostProcess
{
public:
	// 追跡対象を置き換える。無効な親の子や配置されなかった物体は飛ばす。
	void Bind( const FWorldInstance& World, const FWorldDefinition& Definition );

	// 元の全域設定を下地にして、指定の視点に届く画面効果を合成する。
	FWorldEnvironment Resolve( const FWorldEnvironment& Environment, const FVector3& Eye ) const;

	// 表示を切り替えたときに、以前の追跡だけを解除する。
	void Reset() { Volumes.Reset(); }

	// 描画先の確保を省けるよう、追跡対象が一つもないか返す。
	bool IsEmpty() const { return Volumes.IsEmpty(); }

private:
	// 設置時の設定値と、現在の姿勢を取得するための弱い参照を対にする。
	struct FVolume
	{
		TWeakPtr<CGameObject> Owner; // 破棄された領域は無視する。
		FWorldPostProcessVolume Settings; // 設置時に決めた優先度と上書き項目。
	};

	TArray<FVolume> Volumes; // 優先度の昇順に並べた領域。
};

namespace NWorld
{
	// 新規ワールドに太陽光と全域に効く画面効果を一つ用意する。読み込み時には呼ばない。
	void AddDefaultEnvironment( FWorldDefinition& World );

	// 指定の視点で一つの領域を合成する。無効な値や範囲外の領域は無視する。
	void BlendPostProcess( FWorldEnvironment& InOut, const FWorldPostProcessVolume& Volume, const FTransform& Pose, const FVector3& Eye );

	// 領域を合成した後で、そのカメラが指定した効果だけをブレンドする。
	void BlendCameraPostProcess( FWorldEnvironment& InOut, const FWorldPostProcessSettings& Settings );

	// 配置定義と同じ順序の姿勢を使い、カメラ位置に応じた画面効果を返す。姿勢がない物体は除く。
	FWorldEnvironment ResolvePostProcess( const FWorldDefinition& World, const TArray<FTransform>& Transforms, const FVector3& Eye );

	// 全画面処理で表示が変わる場合だけ真。見た目が変わらない描画先を作らずに済む。
	bool HasPostProcess( const FWorldEnvironment& Environment );
}
