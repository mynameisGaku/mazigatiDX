// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Memory/SharedPtr.h"
#include "Library/Core/Render/GraphicsPipelineDraw.h"
#include "Library/Core/Render/RenderTargetFormat.h"
#include "Library/Platform/DX12/Pipeline/Graphics/DX12GraphicsPipelineBinding.h"
#include "Library/Platform/DX12/Render/Geometry/DX12FramePins.h"
#include "Library/Platform/DX12/Render/Geometry/Meshlet/DX12MeshletDraw.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureBinding.h"
#include "Library/Platform/System/WindowsInclude.h"
class CDX12BufferStore;
class CDX12TextureStore;
class CDX12GraphicsPipelineStore;
class CDX12MainHierarchicalDepth;
class CDX12UploadArena;
struct FDX12HierarchicalDepthSnapshot;
#include <d3d12.h>
#include <wrl/client.h>

// カスタムパイプラインの描画が、記録先の今の状態を読むための値。CDX12GeometryRenderer がフレームの間だけ持ち、描画のたびに貸す。
struct FDX12GraphicsDrawTarget
{
	ID3D12GraphicsCommandList *Commands = nullptr; // 記録先。
	ID3D12DescriptorHeap *SrvHeap = nullptr; // 画像の記述子の heap（なければ画像スロットは使えない）。
	uint32 NumColorViews = 0; // 束縛中の色描画先の数。
	const D3D12_CPU_DESCRIPTOR_HANDLE *ColorViews = nullptr; // 色描画先の記述子。
	const ERenderTargetColorFormat *ColorFormats = nullptr; // 色描画先ごとの画素形式。
	const uint64 *ForbiddenBindings = nullptr; // 書き込み中で、入力に束縛してはならない画像の記述子。
	uint32 NumForbiddenBindings = 0; // ForbiddenBindings の数。
	bool bHasDepth = false; // 深度を使えるか。
	D3D12_CPU_DESCRIPTOR_HANDLE DepthView = {}; // 深度の記述子。
	bool bHasArea = false; // 描く範囲（クリップ）が空でないか。空なら、何も描かずに成功として戻る。
	D3D12_VIEWPORT Viewport = {}; // 描く範囲の viewport。
	const FDX12HierarchicalDepthSnapshot *HierarchicalDepth = nullptr; // 現在の深度に有効な、同一フレームの最遠深度の表。
	D3D12_RECT Scissor = {}; // 描く範囲の scissor。
};

// カスタムパイプラインの描画が、1 フレームの間に増やしていく数え。CDX12GeometryRenderer が持ち、描画のたびに貸す。
struct FDX12GraphicsDrawLedger
{
	CDX12FramePins *Pins = nullptr; // 記録が参照する資源の保持。
	int32 *NumGraphicsDraws = nullptr; // 今フレームのカスタム描画の数。
	uint64 *UploadBytes = nullptr; // 今フレームに転送領域へ載せた量。
	uint64 UploadTicket = 0; // 転送領域の今フレームの予約番号。
	const FDX12HierarchicalDepthSnapshot **ActiveHierarchicalDepth = nullptr; // 深度が遠くなりうる命令を記録したら、次の描画に貸す表を外す。
	CDX12MainHierarchicalDepth *MainHierarchicalDepth = nullptr; // 主画面の深度書き込みを記録し、必要な間接描画に階層を貸す所有者。
	bool *bHazardRejected = nullptr; // 書き込み先と入力の競合を検出した印。
};

// 描画 1 回の記録で使う、配列と COM 参照の入れ物。
// 描画のたびに作り直すと、パイプラインの宣言の複写と、画像・定数の配列で、描画ごとに確保と解放が数回要る（5000 回の描画で、描画スレッドの 1 割ほど）。
// なので、1 つを使い回し、描画が終わるたびに、COM 参照を手放して、配列を空にする（配列の領域は残す）。
// 記録は、描画スレッドの 1 つの流れの中でしか動かず、入れ子にもならないので、描画器が 1 つ持てばよい。
struct FDX12GraphicsDrawScratch
{
	FDX12GraphicsPipelineBinding Pipeline; // 取得したパイプラインとスロット宣言の複写。
	TArray<FDX12TextureBinding> SlotTextures; // DescriptorTable へ渡す画像・読み取り深度。
	TArray<uint64> ConstantAddresses; // 転送領域へ載せた定数の GPU アドレス。

	// COM 参照を手放し、配列を空にする（領域は残す）。パイプラインや画像の寿命を、次の描画まで延ばさない。
	void Clear();
};

// 登録済みカスタムパイプラインの描画を、検査して、記録先へ記録する。頂点・添字・定数を、登録したバッファから使う描画と、フレームの転送領域へ載せて使う描画の 2 種類。
// 記録先を描画ごとに借り、同じ転送チケットの間だけ不変定数の場所を覚える。
class CDX12GraphicsPipelineDrawer
{
  public:
	// 使う所有先を借りる（どれも、この描画器より長く生存させる）。Buffers と Queue は同じ GPU・キューを使うこと。
	void Initialize( ID3D12Device *InDevice, ID3D12CommandQueue *InBufferQueue, CDX12GraphicsPipelineStore *InGraphicsPipelines, CDX12BufferStore *InBuffers, CDX12TextureStore *InTextureStore, CDX12UploadArena *InUploadArena );
	// この記録区間だけで共有できる定数を覚える。チケット 0 のときは共有しない。
	void BeginUploadTicket( uint64 Ticket );
	// 記録区間が終わったら定数の所有と GPU アドレスを手放す。中断時は統計を出さない。
	void EndUploadTicket( bool bReportStats );
	// 登録したバッファを頂点・添字・スロットに使って描く。条件に合わなければ false で、何も記録しない。
	bool Record( const FGraphicsPipelineDraw &Draw, const FDX12GraphicsDrawTarget &Target, FDX12GraphicsDrawLedger &Ledger ) const;
	// 頂点・添字・定数を、フレームの転送領域へ載せて描く（バッファを登録しない）。
	bool RecordTransient( const FGraphicsPipelineTransientDraw &Draw, const FDX12GraphicsDrawTarget &Target, FDX12GraphicsDrawLedger &Ledger ) const;

  private:
	// パイプラインを取得し、束縛中の描画先（数・画素形式・深度）と合うか調べる。
	bool AcquirePipeline( FGraphicsPipelineHandle Handle, const FDX12GraphicsDrawTarget &Target, FDX12GraphicsPipelineBinding &OutPipeline ) const;
	// 画像スロットに渡す画像を取得する。書き込み中の描画先を入力にする競合は、拒否して印を立てる。
	bool AcquireSlotTextures( TArrayView<const FTextureResourceHandle> Textures, const FDX12GraphicsPipelineBinding &Pipeline, const FDX12GraphicsDrawTarget &Target, FDX12GraphicsDrawLedger &Ledger, TArray<FDX12TextureBinding> &OutTextures ) const;
	// 同じ不変のバイト列でも読み出す範囲や定数バッファの大きさが異なれば別の転送になる。
	struct FSharedConstantKey
	{
		const uint8 *Data = nullptr; // 所有されるバイト列の先頭。
		uint32 SourceSize = 0; // 読み出すバイト数。
		uint32 Size = 0; // 定数バッファに必要なバイト数。

		// 両方の大きさと先頭アドレスが一致した場合だけ再利用する。
		bool operator==( const FSharedConstantKey &Other ) const
		{
			return Data == Other.Data && SourceSize == Other.SourceSize && Size == Other.Size;
		}

		// 先頭アドレスと二つの大きさを混ぜて、キャッシュ内の候補を探す。
		friend uint32 GetTypeHash( const FSharedConstantKey &Key )
		{
			return HashCombine( ::GetTypeHash( Key.Data ), HashCombine( ::GetTypeHash( Key.SourceSize ), ::GetTypeHash( Key.Size ) ) );
		}
	};

	// 同じ記録区間で使い回せるアドレスと、識別に使った不変データの所有。
	struct FSharedConstant
	{
		TSharedPtr<const uint8> Owner; // 区間が終わるまで CPU 側のアドレスを使い回させない。
		uint64 GpuAddress = 0; // チケットの有効期間中に使える、転送先の GPU アドレス。
	};

	// 計測指定時だけ増やす、記録区間内の定数転送の統計。
	struct FConstantStats
	{
		uint64 Uploads = 0; // 定数を区間へ書いた回数。
		uint64 UploadedBytes = 0; // 256 バイト境界まで含む実際の確保量。
		uint64 SharedUploads = 0; // 再利用できる形で書いた回数。
		uint64 Reuses = 0; // すでに書いた定数を使った回数。
		uint64 SavedBytes = 0; // 再利用で省けた、256 バイト境界込みの確保量。
	};

	// 所有者のある定数を同じ転送として扱える条件をまとめる。
	static FSharedConstantKey MakeSharedConstantKey( const FGraphicsConstantBytes &Bytes );
	// 新規に確保する定数の量を見積もる。同じ描画内での重複も 1 回だけ数える。
	uint64 GetConstantUploadBytes( TArrayView<const FGraphicsConstantBytes> Constants, bool bReuse ) const;
	// 新規の定数を 256 バイトの境界へそろえて転送し、共有できる定数は同じ場所を指す。
	// 確保に成功した分は、後続の確保が失敗しても区間の使用量へ数える。
	bool UploadConstants( TArrayView<const FGraphicsConstantBytes> Constants, const FDX12GraphicsDrawLedger &Ledger, bool bReuse, TArray<uint64> &OutGpuAddresses ) const;
	// 現在の描画先で書き込み禁止中の記述子か。
	static bool IsForbiddenBinding( const FDX12GraphicsDrawTarget &Target, UINT64 Binding );
	// 画像 heap に属する有効な記述子か。
	bool IsValidSrvHandle( const FDX12GraphicsDrawTarget &Target, UINT64 Binding ) const;

	ID3D12Device *Device = nullptr; // 記述子の幅を調べる GPU。
	ID3D12CommandQueue *BufferQueue = nullptr; // バッファの所有先と同じキューか確かめるための参照。
	CDX12GraphicsPipelineStore *GraphicsPipelines = nullptr; // パイプラインの所有先。
	CDX12BufferStore *Buffers = nullptr; // バッファの所有先（なければ、登録したバッファの描画はできない）。
	CDX12TextureStore *TextureStore = nullptr; // 画像の所有先。
	CDX12UploadArena *UploadArena = nullptr; // フレームの転送領域。
	uint64 SharedUploadTicket = 0; // 現在の定数キャッシュを使える転送の予約番号。
	bool bTrackConstantStats = false; // 定数の転送量をログへ出すか。
	mutable TMap<FSharedConstantKey, FSharedConstant> SharedConstants; // 今の予約の中に置いた不変定数。
	mutable FConstantStats ConstantStats; // 今の予約の定数転送の計測値。
	mutable FDX12GraphicsDrawScratch Scratch; // 描画 1 回の記録で使う入れ物（記録の const を保ったまま使い回す）。
	CDX12MeshletDraw MeshletDrawer; // 小さな範囲に分けた固定形状の間接描画を記録する。
};
