// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/BufferResourceHandle.h"
#include "Library/Core/Render/GeometryIndexFormat.h"
#include "Library/Core/Render/GraphicsPipelineHandle.h"
#include "Library/Core/Render/StaticModelMeshlet.h"
#include "Library/Core/Render/TextureResourceHandle.h"

// 定数バッファ 1 つの中身。所有者を添えると、不変の値を複数の描画で共有できる。
struct FGraphicsConstantBytes
{
	const uint8* Data = nullptr; // 元のバイト列。Owner が無ければ、呼び出しの間だけ借りる。
	uint32 Size = 0; // シェーダーへ渡す定数の長さ（バイト）。
	uint32 SourceSize = 0; // 元のバイト数。0 なら Size と同じ。渡す長さまでの余りは 0 にする。
	TSharedPtr<const uint8> Owner; // Data から元の長さまでが不変である間、その実体を保持する。

	// 呼び出し元の配列から読み取れる長さを返す。
	uint32 GetSourceSize() const { return SourceSize == 0 ? Size : SourceSize; }

	// 定数の長さと、値を持ち越すための所有権が正しいか調べる。
	bool IsValid() const
	{
		return Data && Size > 0 && Size <= 65536 && GetSourceSize() <= Size && ( !Owner || ( Owner.Get() == Data && Owner.GetSharedReferenceCount() > 0 ) );
	}
};

// 1 回の描画の、頂点・添字の数の上限。実行先の各層（命令を積む門・実行側・Forward の描画部品）が、ここの値で検査する（層ごとに値を持たない）。
namespace NGraphicsPipelineLimits
{
	// 登録しない描画（頂点・添字を、呼び出しごとに、フレームの転送領域へ複写する）。複写する量を抑えるため、小さい。
	constexpr uint32 MaxTransientVertices = 65536;
	constexpr uint32 MaxTransientIndices = 196608;
	// 登録したバッファの描画（頂点・添字は、GPU のバッファのまま使い回す）。バッファ 1 つの上限（64 MiB）に収まる大きさ: 頂点 48 バイトで 1M 個（48 MiB）、添字 4 バイトで 6M 個（24 MiB）。
	constexpr uint32 MaxRegisteredVertices = 1u << 20;
	constexpr uint32 MaxRegisteredIndices = 6u << 20;
	// 共有バッファの描画で一度に指定できる個体数。
	constexpr uint32 MaxInstances = 65536;
	// 1 フレームに記録できる、カスタムグラフィックスパイプラインの描画の回数（メッシュ・材質の範囲ごとに 1 回）。以前は 1024 で、これを超えるシーン（Faputa なら 146 体）は、GPU の経路から、遅い CPU の経路へ落ちた。
	// 描画 1 回は、画像の常駐の記述子と、GPU の仮想アドレスだけを使い、描画ごとの領域は取らない。実際の制約は、1 フレームの転送領域の予算（門は 40 MiB・DX12 は 64 MiB）と、保持する資源の数・大きさ。
	constexpr int32 MaxDrawsPerFrame = 16384;
}

// カスタムグラフィックスパイプラインを使った1回のGPUバッファ描画命令。
// 配列はDrawGraphicsPipelineの呼び出し中だけ借り、実体の寿命は実行先がGPU完了まで保持する。
struct FGraphicsPipelineDraw
{
	// 実行する登録済みグラフィックスパイプライン。
	FGraphicsPipelineHandle Pipeline;
	// 任意。標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）で使う、同じ描画の版（FGraphicsPipelineDesc::bSceneLinear で作り、線形の光を RGBA16F の描画先へ書く）。
	// 描く側が区間を使えるときだけ、Pipeline の代わりに使う（使えなければ Pipeline で描く）。バッファ・画像・定数の並びは、Pipeline と同じにする。
	FGraphicsPipelineHandle SceneLinearPipeline;
	// 頂点配列を含むGPUバッファ（範囲内のOffset + Count * VertexStride）。
	FBufferResourceHandle VertexBuffer;
	// VertexBuffer先頭からのバイトオフセット（VertexStrideに整合するか4の倍数）。
	uint64 VertexOffset = 0;
	// 描画またはindex参照がアクセス可能な頂点数（1〜NGraphicsPipelineLimits::MaxRegisteredVertices）。
	uint32 VertexCount = 0;
	// 任意。有効な場合はindex付き描画（DrawIndexedInstanced）を行う。
	FBufferResourceHandle IndexBuffer;
	// IndexBuffer先頭からのバイトオフセット（形式サイズの倍数）。
	uint64 IndexOffset = 0;
	// IndexBuffer有効時に描画するindex数（1〜NGraphicsPipelineLimits::MaxRegisteredIndices）。
	uint32 IndexCount = 0;
	// index値のビット幅。
	EGeometryIndexFormat IndexFormat = EGeometryIndexFormat::UInt16;
	// パイプラインのBufferSlots順に並べるバッファ。先頭のConstants.Num()個の枠は、下のConstantsが受け持つので、ここには、その続きの枠だけを並べる。
	TArrayView<const FBufferResourceHandle> Buffers;
	// パイプラインのTextureSlots順に並べる画像（パス書き込み中のターゲットは禁止）。
	TArrayView<const FTextureResourceHandle> Textures;
	// 任意。BufferSlotsの先頭から順に、定数バッファの中身を、登録せずに渡す（描くたびに変わる値。頂点・添字は、登録したバッファのまま使える）。
	// 受け持つ枠は、すべてConstantで、大きさはシェーダーの宣言以上（256の倍数へ切り上げて転送する）。
	TArrayView<const FGraphicsConstantBytes> Constants;
	// 任意。この描画が参照する共有バッファ（頂点・添字・Buffers）の大きさの合計（バイト）。
	// 結果を待たずに描画を積む実行先（QueueGraphicsPipeline）が、保持できる量の上限を超えないかを見積もるために使う。0 のときは、待たずには積まず、同期で実行する。
	uint64 PinnedBytes = 0;
	// 頂点または添字の範囲を描く個体数。シェーダーからは SV_InstanceID で区別できる。
	uint32 InstanceCount = 1;
	// 任意。添字の範囲をすべて元の順番で小分けにする。各まとまりの先頭は添字バッファ全体を基準にする。呼び出し中だけ借りる。
	// 間接描画の準備ができないときは、元の添字範囲をそのまま描く。
	TArrayView<const FStaticModelMeshlet> Meshlets;
	// 任意。ローカルからクリップへ変換する 4×4 行列（行を順に並べた値）。空なら可視判定をせず全範囲を描く。
	const float32* MeshletClipMatrix = nullptr;
	// 任意。上の行列と実際のパイプラインの表裏設定を使い、全三角形が除去されるまとまりを省く。
	// 頂点シェーダーは元の座標へこの行列を掛けるものに限る。両面描画や法線の範囲が不明なまとまりは保持する。
	bool bCullMeshletNormalCones = false;
	// 同じ描画先に残った深度で完全に隠れるまとまりを省く。範囲を証明できなければ描く。
	bool bCullMeshletsWithDepth = false;
};

// カスタムグラフィックスパイプラインを使った、1 回限りの描画。頂点・添字・定数を、GPU のバッファとして登録せず、フレームごとの転送領域へ載せて渡す
// （毎フレーム、何度も描く用途向け。バッファの登録・完了待ちをしない）。配列は、呼び出しの間だけ借りる。
struct FGraphicsPipelineTransientDraw
{
	// 実行する登録済みグラフィックスパイプライン。
	FGraphicsPipelineHandle Pipeline;
	// 任意。標準見た目の 3D の区間で使う、同じ描画の版（FGraphicsPipelineDraw::SceneLinearPipeline と同じ）。
	FGraphicsPipelineHandle SceneLinearPipeline;
	// 頂点（パイプラインの VertexStride バイトずつ）。
	const void* Vertices = nullptr;
	// 頂点の数（1〜NGraphicsPipelineLimits::MaxTransientVertices = 65536）。
	uint32 VertexCount = 0;
	// 任意。頂点 1 つのバイト数（パイプラインの VertexStride と同じ）。結果を待たずに描画を積む実行先（QueueGraphicsPipelineTransient）が、頂点を複写するために使う。0 のときは、待たずには積まず、同期で実行する。
	uint32 VertexStride = 0;
	// 添字（32 ビット）。nullptr なら、頂点を順に使う。
	const uint32* Indices = nullptr;
	// 添字の数（Indices があるとき、1〜NGraphicsPipelineLimits::MaxTransientIndices = 196608）。
	uint32 IndexCount = 0;
	// パイプラインの BufferSlots の順の、定数バッファの中身（すべて Constant。大きさは、シェーダーの宣言以上。256 の倍数へ切り上げて渡す）。
	TArrayView<const FGraphicsConstantBytes> Constants;
	// パイプラインの TextureSlots の順に並べる画像（パス書き込み中のターゲットは禁止）。
	TArrayView<const FTextureResourceHandle> Textures;
};
