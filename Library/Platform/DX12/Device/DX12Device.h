// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>
#include "Library/Platform/DX12/Resource/Descriptor/DX12DescriptorPool.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureStore.h"
#include "Library/Platform/DX12/Resource/Buffer/DX12BufferStore.h"
#include "Library/Platform/DX12/Pipeline/Graphics/DX12GraphicsPipelineStore.h"
#include "Library/Platform/DX12/Resource/Timestamp/DX12TimestampStore.h"
#include "Library/Platform/DX12/Resource/Timestamp/DX12GpuSegmentTimer.h"
#include "Library/Platform/DX12/Resource/Upload/DX12UploadArena.h"
#include "Library/Platform/DX12/Command/Compute/DX12ComputeQueue.h"
#include "Library/Platform/DX12/Resource/Readback/DX12TextureReadback.h"
#include "DX12QueueCompletion.h"
#include "Library/Core/Interfaces/Platform/FrameCapture.h"

class CDX12CaptureTarget;

// GPU・交換用画面・同期を所有する。UIの文脈や描画実装を必要としない。
class CDX12Device
{
  public:
	// 所有するGPU資源とフレーム状態は複写しない。
	CDX12Device() = default;
	CDX12Device( const CDX12Device & ) = delete;
	CDX12Device &operator=( const CDX12Device & ) = delete;
	// GPU完了またはデバイス喪失まで保持して破棄する。停止しないGPUでは待機を続ける。
	~CDX12Device();
	// Windowへ表示するデバイスを作る。WARP指定はGPUなしの確認用。
	bool Initialize( HWND Window, int32 Width, int32 Height, bool bWarp );
	// 既存のDIRECTキューとそのデバイスを共有してWindowへ表示する。初期化途中の失敗では確保した資源を戻し、再試行できる。
	// 終了中は呼出側も新しい命令を提出しない。無効な窓・寸法・種類・二重初期化ではfalse。
	bool InitializeOnQueue( HWND Window, int32 Width, int32 Height, ID3D12CommandQueue *InQueue );
	// 新しい利用を止め、最大60000msの範囲で終了を試す。タイムアウト・待機失敗では全資源を保持してfalse。
	// falseの後もWaitと終了の再試行は可能。デバイス喪失またはGPU完了後だけ解放してtrue。
	bool TryShutdown( uint32 TimeoutMs = 10000 );
	// 使用中のGPU処理が終わるか、デバイスが失われるまで待って解放する。タイムアウトで早期解放しない。
	void Shutdown();
	// 前フレームを待ち、記録を開始する。失敗時はfalse。
	bool BeginFrame();
	// 呼出側がGPUへ記録した画面を提出して表示する。未開始・終了中・GPU失敗はfalse。
	bool EndFrame( bool bVSync );
	// 窓の所有スレッドで現在の表示先番号だけを読む。未初期化では0。
	uint32 GetCurrentBackBufferIndex() const;
	// 窓側で取得した番号へGPU記録を開始する。範囲外や表示未完了の前フレームがあればfalse。
	bool BeginFrameForBuffer( uint32 Index );
	// 描画を閉じてGPUへ提出する。窓を操作せず、表示は後でPresentFrameを呼ぶ。アップロードチケットがあれば提出直後に完了管理へ渡す。
	bool SubmitFrame( uint64 UploadTicket = 0 );
	// 窓の所有スレッドがGPU接続を排他的に借り、GPU完了後にバックバッファ寸法・RTV・撮影資源を更新する。不正寸法・記録中・表示待ち・終了中はfalse。
	bool Resize( int32 NewWidth, int32 NewHeight );
	// 記録済みの主画面命令だけを提出して同じallocatorで記録を継続する。表示・消去・GPU待機は行わない。
	// 呼出側は描画状態を各命令で再設定し、allocatorと借用資源をフレーム全体のGPU完了まで保持する。
	// フレーム外・終了中・GPU失敗ではfalse。失敗後は通常のフレーム提出も成功しない。
	bool SubmitFrameSegment();
	// 描画記録が途中で失敗した際、先行セグメントの有無に応じてアップロードチケットを確定または破棄する。
	void ResolvePendingUploadTicket( uint64 UploadTicket, bool bExecuted );
	// 同じデバイスとDIRECTキューを共有するアップロードアリーナを貸す。未初期化・終了中はnullptr。
	CDX12UploadArena *GetUploadArena();
	// 提出済みのフレームを窓の所有スレッドで1回だけ表示する。GPU記録側と同時には呼ばない。
	bool PresentFrame( bool bVSync );
	// 提出したが、表示しないフレームを、表示待ちから外す（前の絵が残る）。描画の内容が失敗したフレームを、デバイスの失敗にしないための窓口。
	void DiscardPendingPresent();
	// 要求された段階のコピー先だけを用意する。描画順への挿入は接続層が行う。
	bool PrepareFrameCapture( bool bGame, bool bWithUI );
	// 表示の提出後に完了を待ち、要求した主画面の画素を読む。失敗時はOutを保つ。
	bool ReadFrameCapture( EFrameCaptureStage Stage, TArray<FColor32> &Out );
	// GPU側だけの撮影先を、既存のデバイスとキューへ接続する。
	bool InitializeCaptureTarget( CDX12CaptureTarget &Target );
	// 外側の描画実装へGPUを貸す。終了中・未初期化はnullptr。
	ID3D12Device *GetNativeDevice();
	// このプロセスの、GPU専用メモリの使用量と予算（OSが割り当てる量）。調べられなければfalseでOutを保つ。
	bool QueryVideoMemory( int64 &OutUsedBytes, int64 &OutBudgetBytes ) const;
	// 同じデバイスのDIRECTキューを貸す。終了中・未初期化はnullptr。
	ID3D12CommandQueue *GetNativeQueue();
	// 画像と描画実装で共有する貸出表。終了中・未初期化はnullptr。
	CDX12DescriptorPool *GetDescriptorPool();
	// 記録中のGPU命令列だけを貸す。フレーム外・終了中はnullptr。
	ID3D12GraphicsCommandList *GetFrameCommands();
	// 記録中の色の描画先。フレーム外・終了中は空の値。
	D3D12_CPU_DESCRIPTOR_HANDLE GetFrameColorView() const;
	// 記録中だけ: 今描く画面の色の実体（R8G8B8A8_UNORM、状態は RENDER_TARGET）。それ以外は nullptr
	ID3D12Resource *GetFrameColorResource() const;
	// GPUの固定描画幅。未初期化・終了後は0。
	int32 GetWidth() const;
	// GPUの固定描画高さ。未初期化・終了後は0。
	int32 GetHeight() const;
	// 新規記録を止め、借用先を外せるまで待つ。失敗時は全資源を保持し、再試行できる。
	bool PrepareShutdown( uint32 TimeoutMs = 10000 );
	// API固有の描画実装へ既存の画像heapを貸す。終了中はnullptr。
	ID3D12DescriptorHeap *GetImageDescriptorHeap();
	// GPUが喪失した場合だけtrue。UI等の借用先が安全に終了するために使う。
	bool IsDeviceRemoved() const;
	// 通常フレームへのGPU記録中だけtrue。
	bool IsRecording() const;
	// 初期化が完了し、まだGPU資源の解放を終えていない間だけtrue。
	bool IsInitialized() const;
	// 呼出側の描画が完了した位置で、ゲーム画面をコピーする。
	void RecordGameFrameCopy();
	// 記録中の主画面の矩形 [X0, X1) x [Y0, Y1) を、同じ形式・同じ大きさの画像 Dest（定常のSRV状態）へ写す命令を、現在の記録位置へ積む。記録外・範囲外・形式や大きさの違いはfalse。
	bool RecordFrameColorCopy( int32 X0, int32 Y0, int32 X1, int32 Y1, ID3D12Resource *Dest );
	// 現在のGPU記録位置で色を消す。描画順の管理は呼出側が行う。
	void ClearFrameColor( FColor32 Color );
	// ファイルやUIを介さず、画像資源の所有先を貸す。
	CDX12TextureStore *GetTextureResources();
	// UIと独立したバッファ資源の所有先を貸す。
	CDX12BufferStore *GetBufferResources();
	// computeプログラムの所有先を貸す。
	IComputePipelineResources *GetComputePipelineResources();
	// カスタムグラフィックスパイプラインの所有先を貸す。
	IGraphicsPipelineResources *GetGraphicsPipelineResources();
	// 描画記録器がパイプライン照合に使う具象ストアを貸す。
	CDX12GraphicsPipelineStore *GetGraphicsPipelineStore();
	// 同じ描画キューへcomputeを提出する窓口を貸す。
	IComputeQueue *GetComputeQueue();
	// GPUタイムスタンプ計測資源の公開窓口を貸す。
	IGpuTimestampResources *GetTimestampResources();
	// 描画パスや記録器が共有するGPUタイムスタンプ所有者を貸す。
	CDX12TimestampStore *GetTimestampStore();
	// --dx12-gpu-timings のときだけ計測する、主画面の区間・描画先パスごとのGPU時間の計測器を貸す（付けないときも貸すが、何もしない）。
	CDX12GpuSegmentTimer *GetSegmentTimer();
	// 通常フレームのコマンド列へGPUタイムスタンプの開始点を積む。フレーム外はfalse。
	bool BeginMainTimestamp( FGpuTimestampHandle Query );
	// 通常フレームのコマンド列でGPUタイムスタンプを閉じ、解決を記録する。
	bool EndMainTimestamp( FGpuTimestampHandle Query );
	// 呼出前に提出したGPU処理を最大60000msまで待つ。0は待たず、失敗・喪失・タイムアウトはfalse。
	bool Wait( uint32 TimeoutMs = 10000 );

	// 1 フレームの時間の内訳（ミリ秒。直近の 1 フレーム）。フレームをまたいで GPU を進めてよいかを、実測で決めるための値。
	struct FFrameTimings
	{
		float64 IntervalMs = 0; // 前のフレームの開始から、このフレームの開始まで（フレーム全体の時間）
		float64 GPUWaitMs = 0; // フレームの開始で、前のフレームの GPU の完了を待った時間
		float64 OpenMs = 0; // フレームの開始から提出まで（CPU の記録と、描画スレッドが命令を待つ時間を含む）
		float64 PresentMs = 0; // 表示（Present）の呼び出しにかかった時間（垂直同期の待ちを含む）
	};
	// 直近のフレームの内訳。フレームがまだ無ければ 0。
	FFrameTimings GetLastFrameTimings() const;

  private:
	// 内訳を集計し、--dx12-frame-timings のときだけ、一定フレームごとに、平均と最大をログへ出す。
	void AccumulateFrameTimings( const FFrameTimings &Frame );
	// この所有者のGPU処理が未提出、完了済み、またはデバイス喪失のときに所有資源を解放する。
	void ReleaseOwnedResources();
	static constexpr int32 BufferCount = 2; // 交換用画面の枚数。
	static constexpr int32 DescriptorCount = 2048; // 同時に持てる画像の上限。
	Microsoft::WRL::ComPtr<ID3D12Device> Device; // 描画デバイス。
	Microsoft::WRL::ComPtr<IDXGISwapChain3> SwapChain; // 画面の交換先。
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> Queue; // GPUへ渡す列。
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> Allocator; // 記録領域。
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> Commands; // 今フレームの命令。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> RtvHeap; // 画面の記述子。
	CDX12DescriptorPool Descriptors; // ゲーム画像とUIへ独立した区画を貸す。
	CDX12TextureStore Textures; // poolより先に破棄するゲーム画像の所有者。
	CDX12BufferStore BufferResources; // 同じキューへバイト列を転送する独立した所有者。
	CDX12ComputePipelineStore ComputePipelines; // プログラムとその配置の所有者。
	CDX12GraphicsPipelineStore GraphicsPipelines; // カスタムグラフィックスPSOとルート署名の所有者。
	CDX12TimestampStore Timestamps; // DIRECTキュー上のGPUタイムスタンプQueryHeap・Fenceの所有者。
	CDX12GpuSegmentTimer SegmentTimer; // 上の所有者を借りて、主画面の区間とパスのGPU時間を自動で測る診断用の計測器。
	CDX12UploadArena UploadArena; // フレームと撮影パスで共有する永続マップ済みUPLOADページの所有者。
	CDX12ComputeQueue ComputeQueue; // 上の所有者より先に借用参照を戻す提出先。
	uint64 MainTimestampBatchId = 0; // 通常フレーム記録中コマンド列のタイムスタンプバッチ番号。
	Microsoft::WRL::ComPtr<ID3D12Resource> Buffers[BufferCount]; // 交換用画面。
	CDX12QueueCompletion Completion; // UIと独立したキューの完了待機。
	CDX12TextureReadback GameReadback, UIReadback; // 必要な段階だけ準備する画素のコピー先。
	UINT BufferIndex = 0; // 今描く画面。
	UINT RtvStride = 0; // 画面記述子の幅。
	D3D12_CPU_DESCRIPTOR_HANDLE CurrentRtv = {}; // 今描く画面の記述子。
	int32 Width = 0, Height = 0; // 交換用画面の固定描画寸法。
	bool bGPUStopped = false; // 終了開始後に借用資源を返せる完了確認。
	bool bRecording = false; // 記録中の印。
	bool bSegmentSubmittedThisFrame = false; // 現フレームで中間セグメントをGPUへ提出済みか。
	bool bInitialized = false; // 初期化が最後まで成功した印。
	bool bClosing = false; // 終了開始後は新しい描画と窓口取得を禁止する。
	bool bCaptureGame = false, bCaptureUI = false; // このフレームで要求された撮影段階。
	bool bGameCopied = false, bUICopied = false; // 実際にコピーを記録できた段階。
	bool bPresentPending = false; // GPU提出後、窓側でまだ表示していないフレーム。
	bool bFrameSubmitted = false; // 命令列の失敗で古いコピーを読み出さないための提出印。
	// フレーム時間の計測（開始・提出・表示はどれも、所有権を順に渡して呼ばれるので、同時には触らない）
	static constexpr int32 TimingLogFrames = 120; // 何フレームごとにログへ出すか
	FFrameTimings CurrentTimings; // いま進行中のフレーム（次のフレームの開始で、間隔が決まって集計する）
	FFrameTimings LastTimings; // 最後に集計し終えたフレーム
	FFrameTimings SumTimings, MaxTimings; // ログ 1 回ぶんの合計と最大
	int64 FrameBeginTicks = 0; // 進行中のフレームの開始時刻（0 は、まだ開始していない）
	int32 TimingFrameCount = 0; // 集計中のフレーム数
	bool bLogFrameTimings = false; // --dx12-frame-timings
};
