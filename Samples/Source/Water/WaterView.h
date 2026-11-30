// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Framework/Asset/Font/Font.h"
#include "Library/Framework/Object/GameObject.h"
#include "Library/Framework/UI/Core/UIPanels.h"
#include "Library/Framework/UI/Core/UIScreenStack.h"
#include "Library/Framework/UI/Style/UIDefaultStyle.h"
#include "Library/Framework/UI/Widgets/UIMaterialParameterPanel.h"
#include "Source/Water/WaterDemoState.h"

//=============================================================================
// CWaterView
//   カメラを動かし（マウス・ホイール・数字キー）、場面を 3 段で描く:
//   ① 不透明な形（湖の底と岸・岩）を、カメラから見た深度の画像（State->SceneDepth）へ描く。水の深さを測るため。
//   ② 場面を描画先（State->SceneTarget）へ描く: 不透明な形を、色つきで。続けて、水を、アルファ合成（深度は読むだけ）で。水は、平面の湖と、宙に浮かぶ玉。
//   ③ 描画先の絵を貼って、説明を書く。P で、湖の水のパラメーターを動かす調整パネル（CUIMaterialParameterPanel。どのマテリアルにも使える部品）を出す。
//   Draw( FDrawContext& CommandList ) は、何を描くかを記録するだけ。
//=============================================================================
class CWaterView : public CGameObject
{
public:
	CWaterView( const TSharedPtr<FWaterDemoState>& InState, const TSharedPtr<CFont>& InFont );
	void Tick( float32 DeltaTime ) override;
	void Draw( FDrawContext& CommandList ) override;

private:
	// 軌道の値から、カメラを作る
	void UpdateCamera();
	// 不透明な形を、1 つずつ、Visit( マテリアル, メッシュ, ワールド行列 ) へ渡す（深度の画像と、場面とで、同じものを描くため）
	template<typename TVisit>
	void VisitOpaque( TVisit&& Visit ) const;
	void RecordScene( FDrawContext& CommandList, const FMaterialSceneState& Scene ) const;
	void RecordLegend( FDrawContext& CommandList ) const;
	// 調整パネルを作る（最初に出すとき。アセットが使えるのは、シーンに入ってから）
	void BuildPanel();

	TSharedPtr<FWaterDemoState> State;
	TSharedPtr<CFont> Font;
	float32 Yaw = 0.55f;
	float32 Pitch = 0.5f;
	float32 Distance = 30.0f;
	bool bAutoOrbit = true;

	// 調整パネル（P で出す・隠す。--water-show-panel で、最初から出す）
	bool bPanelBuilt = false;
	bool bPanelVisible = false;
	FUIDefaultStyle Style;
	CUIScreenStack Screens;
	TSharedPtr<CUICanvasPanel> PanelRoot;
	TSharedPtr<CUIMaterialParameterPanel> Panel;
};
