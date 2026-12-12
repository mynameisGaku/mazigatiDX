// SPDX-License-Identifier: MIT
#pragma once

class CRenderGraphBuilder;

// 標準描画の提供側。使う段階だけを実装し、登録や記録に失敗したら false を返す。
class ISceneRenderPasses
{
public:
	// 登録先は所有しない。記録処理がこの実装を参照する場合は記録完了まで保持する。
	virtual ~ISceneRenderPasses() = default;
	// 描画に使う画像と光を準備する。
	virtual bool PrepareView( CRenderGraphBuilder& )
	{
		return true;
	}
	// 深度先行描画を行う。
	virtual bool RenderDepthPrepass( CRenderGraphBuilder& )
	{
		return true;
	}
	// 不透明面の描画または面情報の出力を行う。
	virtual bool RenderBasePass( CRenderGraphBuilder& )
	{
		return true;
	}
	// 影の準備を行う。
	virtual bool RenderShadows( CRenderGraphBuilder& )
	{
		return true;
	}
	// 照明を適用し、特殊な不透明面を描く。
	virtual bool RenderLighting( CRenderGraphBuilder& )
	{
		return true;
	}
	// 空の描画を行う。
	virtual bool RenderSky( CRenderGraphBuilder& )
	{
		return true;
	}
	// 屈折に必要な深度を確定する。
	virtual bool PrepareTranslucency( CRenderGraphBuilder& )
	{
		return true;
	}
	// 半透明の合成を行う。
	virtual bool RenderTranslucency( CRenderGraphBuilder& )
	{
		return true;
	}
	// 画面効果を行う。
	virtual bool RenderPostProcess( CRenderGraphBuilder& )
	{
		return true;
	}
	// 画面に合成する。
	virtual bool RenderFinish( CRenderGraphBuilder& )
	{
		return true;
	}
};
