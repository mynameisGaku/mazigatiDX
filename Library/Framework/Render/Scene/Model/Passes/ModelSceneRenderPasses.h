// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/Render/Scene/Model/ModelSceneGraphInputs.h"
#include "Library/Framework/Render/Graph/RenderGraphBuilder.h"

class CModelScenePassSubsystem;
struct FSceneViewContext;

// ビューの標準パスで実行する描画処理。無効な任意パスは空にする。
struct FModelSceneRenderPasses
{
	CRenderGraphBuilder::DrawCallback Lights; // 光と区画別の一覧を準備する。
	CRenderGraphBuilder::DrawCallback DepthPrepass; // 不透明面の深度を先に描く。
	CRenderGraphBuilder::DrawCallback Geometry; // 面情報を四枚に書き出す。
	CRenderGraphBuilder::DrawCallback Opaque; // 通常の不透明面を描くか、面情報に光を当てる。
	CRenderGraphBuilder::DrawCallback SpecialOpaque; // 特殊な材質を同じ深度へ描く。
	CRenderGraphBuilder::DrawCallback OpaqueDepth; // 不透明面の深度を読み取れる画像にする。
	CRenderGraphBuilder::DrawCallback Translucency; // 半透明面を合成する。
	CRenderGraphBuilder::DrawCallback Composite; // 呼び出し元に色を貼る。
};

// 標準パスと各段階の利用者パスを実行順に登録する。失敗時は記録に進まず、失敗した段階を返す。
bool BuildModelSceneRenderGraph( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images, FModelSceneRenderPasses& Passes, CModelScenePassSubsystem* Extensions, FString* OutMessage, FSceneViewContext* View = nullptr );
