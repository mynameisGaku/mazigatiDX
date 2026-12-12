// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

#include "Library/Framework/Render/Types/ImageTypes.h"

class CScene;
class CGBuffer;
struct FCamera;

// 通常表示の一つのシーンと、画面への出力範囲。描画中だけ参照できる。
struct FSceneRenderInputs
{
	const CScene* Scene = nullptr; // シーンを重ねる場合に処理の対象を選ぶ。
	int32 Width = 0; // 画面の幅。寸法を取得できない場合は 0。
	int32 Height = 0; // 画面の高さ。寸法を取得できない場合は 0。
	const FCamera* Camera = nullptr; // ビュー構築中だけ借りるカメラ。直接描画では未指定。
	FImageHandle Color; // 合成前の HDR 色。直接描画では無効。
	FImageHandle DepthOwner; // 深度を共有する描画先。深度画像そのものではない。
	const CGBuffer* GBuffer = nullptr; // 面情報を出力する方式だけが使う。
	FImageHandle LightList; // 区画ごとの光の一覧。全灯評価では無効。
	FImageHandle OpaqueDepth; // 半透明が屈折を必要とする場合の線形深度。
};
