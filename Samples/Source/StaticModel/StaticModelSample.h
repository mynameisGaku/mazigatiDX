// SPDX-License-Identifier: MIT
#pragma once
#include "Source/Catalog/SampleScene.h"

// 同じモデルから作った個体の見た目と描画方式を試す場面。
class CStaticModelSample : public CSampleScene
{
protected:
	// 起動引数で指定した比較を用意する。省略時は従来の二個体を描く。
	void OnEnter() override;
	// 起動引数で描画方式を選べなかった場合だけ、指定方法を画面に出す。
	void OnSampleDraw( FImmediateDraw& Screen ) override;

private:
	FString PathError; // 描画方式を選べなかった理由。
};
