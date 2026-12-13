// SPDX-License-Identifier: MIT
#pragma once

class CScene;
class FWorldInstance;
struct FWorldDefinition;
struct FCamera;
struct FWorldEnvironment;

namespace NWorld
{
	// Spawn の後にゲームスレッドで呼び、入れ子を含む配置物の自動描画を一つのカメラにまとめる。
	// 再度呼ぶと配置物と設定を取り直す。カメラが不正なら現在の表示を維持する。
	void AttachView( CScene& Scene, const FCamera& Camera, const FWorldEnvironment& Environment );

	// 配置済みの画面効果と自動起動カメラを追跡する。カメラが消えたら開始時の視点に戻す。AttachView で追跡を解除できる。
	void AttachPlayView( CScene& Scene, const FWorldInstance& World, const FWorldDefinition& Definition, const FCamera& Fallback );

	// 表示中のカメラ位置で合成した画面効果を返す。自由カメラを除外できる。表示が無ければ出力を変えず偽。
	bool GetViewEnvironment( CScene& Scene, FWorldEnvironment& Out, bool bIncludeObserver = true );

	// ゲームスレッドで現在の視点を取得する。自由カメラを除くとゲーム本来の視点になる。表示が無ければ出力を変えず偽。
	bool GetViewCamera( CScene& Scene, FCamera& Out, bool bIncludeObserver = true );
}
