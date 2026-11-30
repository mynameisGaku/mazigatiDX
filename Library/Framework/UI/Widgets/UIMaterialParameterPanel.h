// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Collection/Array.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/UI/Core/UIPanels.h"
#include "Library/Framework/UI/Widgets/UIControlWidgets.h"
#include "Library/Framework/UI/Widgets/UIDisplayWidgets.h"

class CFont;
class CMaterial;

//=============================================================================
// CUIMaterialParameterPanel
//   マテリアル（インスタンスでよい）の数のパラメーターのうち、範囲（パラメーターのノードの Range）を持つものを、見出し（Group）ごとに、
//   「名前と値」の行とスライダーで並べる部品。スライダーを動かすと、そのマテリアルの値を変える（SetScalar）。説明（Description）は、行のツールチップ。
//   どのマテリアルにも使える（水の波の高さ・錆の量・光の強さ…）。並べるパラメーターと範囲は、マテリアルの側（.gxmaterial）で決める。
//
//   TSharedPtr<CUIMaterialParameterPanel> Panel = MakeShared<CUIMaterialParameterPanel>();
//   Panel->Build( WaterInstance, Style.Slider, Font );   // 作り直すときも、Build を呼ぶ
//   Window->AddChild( Panel );
//=============================================================================
class CUIMaterialParameterPanel : public CUIStackPanel
{
public:
	CUIMaterialParameterPanel();

	// 行を作り直す（範囲の無い数・ベクトル・コレクションのパラメーターは、出さない）。作った行の数を返す（マテリアルが無効なら 0）。
	// 見出しは、GroupOrder に書いた順が先、そのあと、マテリアルで最初に現れた順（見出しの無いものは最後）
	int32 Build( const TSharedPtr<CMaterial>& InMaterial, const FUISliderStyle& SliderStyle, const TSharedPtr<CFont>& Font, float32 Width = 320.0f, const TArray<FString>& GroupOrder = TArray<FString>() );

	const TSharedPtr<CMaterial>& GetMaterial() const { return Material; }
	int32 GetNumRows() const { return Rows.Num(); }

	// 名前のパラメーターのスライダー（確かめ・独自の見せ方に）。無ければ nullptr
	CUISlider* FindSlider( const FString& Name ) const;

	// スライダーと値の文字を、マテリアルの今の値に合わせ直す（外から値を変えたとき）
	void Refresh();

private:
	struct FRow
	{
		FString Name;
		TSharedPtr<CUILabel> Label;
		TSharedPtr<CUISlider> Slider;
	};
	static FString MakeLabelText( const FString& Name, float32 Value );

	TSharedPtr<CMaterial> Material;
	TArray<FRow> Rows;
};
