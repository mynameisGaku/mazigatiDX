// SPDX-License-Identifier: MIT
#pragma once
#include "Source/Catalog/SampleScene.h"
#include "Source/StaticModel/StaticModelSceneView.h"

// 同じモデルから作った個体の見た目と描画方式を試す場面。
class CStaticModelSample : public CSampleScene
{
protected:
	// 起動引数で指定した比較を用意する。省略時は従来の二個体を描く。
	void OnEnter() override;
	// シーンを離れる前に、アプリに登録した描画処理を外す。
	void OnExit() override;
	// 起動時または描画時に指定方式を使えなかった理由を表示する。
	void OnSampleDraw( FImmediateDraw& Screen ) override;

private:
	CStaticModelSceneView ModelView; // このシーンが所有するカメラ・光・描画先。
	uint64 TranslucencyHandle = 0; // 比較用に半透明の描画を置換する登録番号。
	FString PathError; // 起動時の引数またはモデル読み込みに失敗した理由。
};
