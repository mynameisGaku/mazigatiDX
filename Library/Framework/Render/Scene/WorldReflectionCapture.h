// SPDX-License-Identifier: MIT
#pragma once

#include "SurfaceSceneCapture.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Types/Callable.h"
#include "Library/Math/Vector3.h"

class CAssetSubsystem;
class CRenderTarget;
class CShader;
class FDrawContext;
struct FCamera;

// 一つの視点で、近くにあるガラス同士が共有する六方向の反射像を保持する。
class CWorldReflectionCapture
{
public:
	static constexpr int32 MaxProbes = 4; // 一つの視点で保持する撮影位置の上限。

	static constexpr int32 FaceCount = 6; // 六方向の撮影を終えてから、必要な面だけにガラスを重ねる。

	// 一方向の記録にだけ有効な描画先。背景の六面が揃ったら同じ番号で合成を呼び出す。
	struct FFace
	{
		int32 Index; // +X、-X、+Y、-Y、+Z、-Z の順。
		const FCamera& Camera; // ガラスの中心からこの方向を見るカメラ。
		const CRenderTarget& Target; // この方向の不透明面を保存する色と深度。
		CSurfaceSceneCapture& Capture; // 主画面の色や深度を使わずに半透明を合成する作業領域。
		TSharedPtr<CRenderTarget> Background; // 合成時だけ渡す、ガラスを含まない六方向の画像。
		const CRenderTarget* ReflectionLayer = nullptr; // 合成時だけ使う、手前のガラスで反射した色の書き先。
		const CRenderTarget* LinearColor = nullptr; // 露出を適用する前の合成色。線形で合成した方向だけ有効。
		bool bNeedsGlass = false; // 初回の記録で別のガラスが見えるときに立てる。
	};

	// ゲームスレッドで今回の撮影位置を割り当て、更新が必要な最古の一か所だけ六面を記録する。
	// 撮影位置の重複は呼び出し元で除く。記録できなかった場合は前回完成した画像を維持する。
	void Update( FDrawContext& Draw, CAssetSubsystem& Assets, const CRenderTarget& View, TArrayView<const FVector3> Origins, float32 FarPlane, float32 Time, uint32 Revision, const TCallable<bool( FFace& )>& DrawScene );

	// 今回使う枠のうち、指定位置に最も近い完成画像と実際の撮影位置を返す。完成画像がなければ空。
	TSharedPtr<CRenderTarget> FindNearest( const FVector3& Origin, FVector3& OutOrigin ) const;

private:
	// 次回撮影したい位置と、画像に対応する撮影済みの位置を区別する。
	struct FProbe
	{
		TSharedPtr<CRenderTarget> Atlas; // 上段は +X、-X、+Y、下段は -Y、+Z、-Z。透明度成分は撮影位置からの距離。
		TSharedPtr<CRenderTarget> LayeredAtlas; // 他のガラスが見えるときだけ、透過光、反射光、背景からの変化量を縦に並べる。
		bool bLayered = false; // 直近の撮影で全段を書き終えた場合だけ使う。
		FVector3 Requested = FVector3::Zero; // 今回のガラスの中心。
		FVector3 Origin = FVector3::Zero; // 六面を最後に記録した位置。
		float32 FarPlane = 0.0f; // 記録時に使った遠い面。
		float32 Time = 0.0f; // 動く物を取り込んだ時刻。
		uint32 Revision = 0; // 記録時のワールドの編集番号。
		uint64 LastAttempt = 0; // 失敗した場所の再試行で他の更新を止めないためのフレーム番号。
		bool bActive = false; // 今回の撮影位置が割り当てられているか。
		bool bReady = false; // 六面とも記録済みか。
	};

	// 前回の位置に近い組から対応させる。一覧の並びが変わっても同じ位置の画像を残す。
	void AssignOrigins( TArrayView<const FVector3> Origins );
	// 共有する撮影用画像とシェーダー、指定した枠の画像を用意する。確保に失敗すると false。
	bool Prepare( CAssetSubsystem& Assets, int32 Slot );
	// 同じ時点・同じ位置から六面を撮る。一面でも失敗したら今回の命令をまとめて取り消す。
	bool Record( FDrawContext& Draw, CAssetSubsystem& Assets, FProbe& Probe, float32 FarPlane, const TCallable<bool( FFace& )>& DrawScene );
	// 不透明な六面を上段に写し、残りの反射と変化量を消す。必要な画像を作れなければ false。
	bool BeginLayers( FDrawContext& Draw, CAssetSubsystem& Assets, FProbe& Probe );
	// 指定した面の色と距離だけを六面画像へ書く。転送できなければ false。
	bool CopyFace( FDrawContext& Draw, const FFace& Source, const TSharedPtr<CRenderTarget>& Atlas ) const;

	FProbe Probes[MaxProbes]; // 画像は初めて撮影するときにだけ確保する。
	FString ViewPath; // ゲーム、編集画面、カメラの小窓で画像を混ぜないための名前。
	TSharedPtr<CRenderTarget> Faces[FaceCount]; // 合成待ちの面だけを保持し、次の空き画像を使い回す。
	TSharedPtr<CRenderTarget> ReflectionLayer; // 一面分の反射光。すべての撮影位置で共有する。
	TSharedPtr<CShader> InitializeLayers; // ガラスが映らない方向にも同じ時刻の背景を敷く。
	TSharedPtr<CShader> SplitLayers; // 二つの距離と光量に加え、板の縁で背景を復元するための差を記録する。
	CSurfaceSceneCapture FaceCapture; // 六方向と全撮影位置で使い回す色・深度の写し。
	TSharedPtr<CShader> CopyPixel; // 色と、読み取り可能な場合は距離を一度で転送する。
	uint64 LastUpdateFrame = 0; // 同じフレームの重複した撮影を防ぐ。未撮影ならゼロ。
	bool bReadDepth = false; // 専用深度を取得できない場合は色だけを写す。
};
