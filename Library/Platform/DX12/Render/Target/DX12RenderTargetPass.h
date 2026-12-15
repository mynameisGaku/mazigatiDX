// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderSurface.h"
#include "Library/Core/Collection/Set.h"
#include "Library/Core/Render/RenderLook.h"
#include "Library/Platform/DX12/Device/DX12QueueCompletion.h"
#include "Library/Platform/DX12/Render/Game/DX12GameRenderer.h"
#include "Library/Platform/DX12/Render/Geometry/Occlusion/DX12HierarchicalDepth.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureStore.h"
class CDX12TimestampStore;
class CDX12GpuSegmentTimer;
class CDX12UploadArena;

// オフスクリーン色描画先と読み取れる深度への2D/3D描画を記録し、同じDIRECTキューへ提出する。
class CDX12RenderTargetPass : public IRenderSurface
{
  public:
	// GPUと提出中の参照を複写しない。
	CDX12RenderTargetPass() = default;
	CDX12RenderTargetPass( const CDX12RenderTargetPass & ) = delete;
	CDX12RenderTargetPass &operator=( const CDX12RenderTargetPass & ) = delete;
	// 提出済みのGPU処理が完了するかデバイスが喪失するまで待って破棄する。
	~CDX12RenderTargetPass() override;
	// 同じGPUとDIRECTキューを共有する画像・バッファ所有先へ接続する。UIや窓を必要としない。
	bool Initialize( ID3D12Device *InDevice, ID3D12CommandQueue *InQueue, CDX12TextureStore &InTextures, IRenderTextRasterizer &InText, ID3D12DescriptorHeap *InImageHeap = nullptr, CDX12BufferStore *InBuffers = nullptr, CDX12GraphicsPipelineStore *InGraphicsPipelines = nullptr, CDX12TimestampStore *InTimestamps = nullptr, CDX12UploadArena *InUploadArena = nullptr, CDX12GpuSegmentTimer *InSegmentTimer = nullptr );
	// 同じキューのGPU完了後に、完了済みの提出参照を回収する。
	void CollectAfterGPUIdle();
	// 新しいフレームまたはリサイズの直前に、完了した提出を回収し、前の深度の初期化記録を破棄する。
	void BeginFrameAfterGPUIdle();
	// GPU完了または喪失後に全資源を解放する。
	void ResetAfterGPUIdle();
	// 最大60000msの範囲で完了を待って終了を試す。
	bool TryShutdown( uint32 TimeoutMs = 10000 );
	// 描画先パスを開始する。不正な番号・寸法不一致・二重開始・提出枠の待機失敗はfalse。
	bool Begin( const FRenderTargetPassDesc &Desc );
	// 描画先パスの命令を閉じて同じDIRECTキューへ提出する。自己参照競合・記録失敗時は提出せずfalse。
	bool End();
	// 描画先パスの記録中だけtrue。
	bool IsActive() const;
	// 主画面と同じ見た目で描く（標準見た目なら、RGBA8 の描画先 1 枚のパスでも、3D を線形の光の HDR で描く。Docs/R7_COLOR_SPACE.md）。パスの外で決める
	void SetRenderLook( ERenderLook InLook ) { Look = InLook; }
	// 主画面と同じ露出で描く（既定は 1 倍）。DeltaSeconds は、自動露出が近づける時間（次のパスで使い、使ったら 0）。パスの外で決める
	void SetSceneExposure( const FSceneExposure &InExposure, float32 DeltaSeconds );
	// 主画面と同じ bloom で描く（既定はにじませない）。外で決める
	void SetSceneBloom( const FSceneBloom &InBloom ) { Bloom = InBloom; }
	// フレーム開始時に受け取った FXAA 設定を保存する。
	void SetSceneFxaaEnabled( bool bEnabled ) { bSceneFxaaEnabled = bEnabled; }
	// 記録中の2Dキャンバスを貸す。
	IRenderCanvas2D *GetCanvas2D() override;
	// 記録中の3D描画器を貸す。
	IRenderGeometry3D *GetGeometry3D() override;
	// 記録位置で全画素の色だけを置き換える。
	void RecordClear( FColor32 Color ) override;
	// 接続したDIRECTキューのGPU完了を待つ。
	bool WaitForGPU() override;
	// 記録中の最初の色の描画先の矩形を、同じ形式・同じ大きさの画像 Dest へ写す。記録外・範囲外・形式や大きさの違いはfalse。
	bool CopyColorRegion( int32 X0, int32 Y0, int32 X1, int32 Y1, const FDX12TextureBinding &Dest );
	// IRenderSurface経由で描画先パスを開始する。
	bool BeginRenderTargetPass( const FRenderTargetPassDesc &Desc ) override;
	// IRenderSurface経由で描画先パスを終了・提出する。
	bool EndRenderTargetPass() override;
	// パス内のコマンド列へGPUタイムスタンプの開始点を積む。
	bool BeginGpuTimestamp( FGpuTimestampHandle Query ) override;
	// パス内で開始したGPUタイムスタンプを閉じ、同じパス内で解決を記録する。
	bool EndGpuTimestamp( FGpuTimestampHandle Query ) override;

  private:
	// 1回のオフスクリーン描画パス提出が完了するまで保持するGPU参照。
	struct FSubmissionRecord
	{
		Microsoft::WRL::ComPtr<ID3D12CommandAllocator> Allocator; // GPU完了まで再利用しない命令領域。
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> Commands; // 提出済みの描画命令列。
		TArray<FDX12TextureBinding> Colors; // 登録解除後も完了まで保持する1〜8枚の色描画先。
		FDX12TextureBinding Depth; // 登録解除後も完了まで保持する深度描画先。
		FDX12HierarchicalDepthSnapshot HierarchicalDepth; // 最遠深度の画像参照とバッファをフェンス完了まで保つ。
		TArray<FDX12BufferBinding> Buffers; // パス内で描画したGPU頂点・indexバッファ参照。
		TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> Uploads; // パス内で作成した一時頂点アップロード領域。
		TArray<FDX12TextureBinding> Textures; // カスタム描画が参照した画像・読み取り深度。
		TArray<FDX12GraphicsPipelineBinding> Pipelines; // カスタム描画で解放済みでも完了まで保つPSO。
		uint64 Value = 0; // フェンス完了番号。
	};
	// 完了後に、作り直さずにResetして再利用するパス用の記録領域と命令列の組。
	struct FRecordingSet
	{
		Microsoft::WRL::ComPtr<ID3D12CommandAllocator> Allocator; // GPU完了後はResetできる命令領域。
		Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> Commands; // 閉じた状態の命令列。
	};
	// 寸法ごとに覚えておく内部D32深度（寸法の違うパスが続いても、作り直さない）。
	struct FFallbackDepthEntry
	{
		int32 Width = 0; // 深度の幅。
		int32 Height = 0; // 深度の高さ。
		float32 ClearDepth = 1.0f; // 作成時の最適化消去値。
		Microsoft::WRL::ComPtr<ID3D12Resource> Depth; // 内部D32深度。
		Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> Heap; // 内部深度用のCPU DSVヒープ。
	};
	// 完了済みの提出レコードを回収する。
	bool CollectCompleted();
	// 提出枠を一つ確保する。満杯なら最古の完了番号を待ち、通知失敗・期限超過・GPU喪失でfalse。
	bool EnsureSubmissionCapacity();
	// フェンス番号がCompleted以下の提出レコードから、記録領域と命令列を、再利用の置き場へ移す（GPUが完了した分だけを渡す）。
	void RecycleRecordings( uint64 Completed );
	// パスの記録領域と命令列を、再利用の置き場から取る（なければ作る）。記録できる状態で返す。
	bool AcquireRecording( Microsoft::WRL::ComPtr<ID3D12CommandAllocator> &OutAllocator, Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> &OutCommands );
	// 深度未指定時の内部D32深度を用意する。同じ寸法の続きなら現在内容と最適化消去値を保ち、寸法が変わったら、覚えた別の深度へ切り替える（なければ作る。切り替えた直後は、一度初期化する）。
	bool PrepareFallbackDepth( int32 Width, int32 Height, float32 ClearDepth );
	// 最適化深度と異なる値でも警告を出さずに深度だけを初期化するパイプラインを用意する。
	bool PrepareDepthClearPipeline();
	// 現在の描画先の深度だけを指定値で塗りつぶす。
	bool ClearDepthWithShader( int32 Width, int32 Height, D3D12_CPU_DESCRIPTOR_HANDLE Dsv, float32 ClearDepth );
	// 作成時と異なる消去色でも警告を出さずに単一RTVを塗りつぶす指定形式のパイプラインを用意する。
	bool PrepareColorClearPipeline( ERenderTargetColorFormat Format );
	// 任意の色で1枚の色RTVを塗りつぶす（MRT時の個別クリア／RecordClear用）。
	bool ClearColorWithShader( int32 Width, int32 Height, D3D12_CPU_DESCRIPTOR_HANDLE Rtv, FColor32 Color, ERenderTargetColorFormat Format );
	// 作成時消去色と一致すればClearRenderTargetViewを、不一致なら警告なしの全画面クリアを選ぶ。
	bool ClearColorAttachment( const FDX12TextureBinding &Target, FColor32 Color );
	Microsoft::WRL::ComPtr<ID3D12Device> Device; // 所有GPUへの参照。
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> Queue; // 通常描画・computeと共有するDIRECTキュー。
	Microsoft::WRL::ComPtr<ID3D12Fence> Fence; // パス提出の完了追跡フェンス。
	Microsoft::WRL::ComPtr<ID3D12CommandAllocator> CurrentAllocator; // 現在記録中のパス領域。
	Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> CurrentCommands; // 現在記録中のパス命令列。
	Microsoft::WRL::ComPtr<ID3D12Resource> FallbackDepth; // 深度指定省略時に使う内部D32深度。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> FallbackDepthHeap; // 内部深度用のCPU DSVヒープ。
	Microsoft::WRL::ComPtr<ID3D12RootSignature> DepthClearRoot; // 任意深度消去用のルート署名。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> DepthClearPipeline; // 任意深度消去用のPSO。
	Microsoft::WRL::ComPtr<ID3D12RootSignature> ColorClearRoot; // 任意色消去用のルート署名。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ColorClearPipeline; // RGBA8任意色消去用のPSO。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ColorClearPipeline16F; // RGBA16F任意色消去用のPSO。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ColorClearPipelineR32F; // R32Float任意色消去用のPSO。
	CDX12QueueCompletion Completion; // 終了・明示待機用の完了確認。
	CDX12TextureStore *Textures = nullptr; // 色描画先と深度を所有するストア。
	IRenderTextRasterizer *Text = nullptr; // 2D文字描画用のラスタライザー。
	ID3D12DescriptorHeap *ImageHeap = nullptr; // 描画用SRVヒープ。
	CDX12BufferStore *Buffers = nullptr; // 3D GPUバッファ描画の借用先。
	CDX12GraphicsPipelineStore *GraphicsPipelines = nullptr; // カスタムグラフィックスパイプラインの借用先。
	CDX12GameRenderer *Renderer = nullptr; // 2D/3D共通の描画記録器。
	TArray<FDX12TextureBinding> ActiveColors; // 現在記録中の1〜8枚の色描画先。
	FDX12TextureBinding ActiveDepth; // 現在記録中の深度描画先。
	CDX12HierarchicalDepth HierarchicalDepthBuilder; // このデバイスの深度縮小パイプライン。
	FDX12HierarchicalDepthSnapshot ActiveHierarchicalDepth; // 記録中のパスに貸した深度階層。
	FDX12HierarchicalDepthSnapshot ReusableHierarchicalDepth; // GPU 完了後に次の生成へ回せる一組。
	TSet<uint64> InitializedDepths; // このフレーム中に全面を消去した外部深度。解放後に番号が再利用されることはない。
	FTextureResourceHandle ActiveDepthHandle; // このパスが使う外部深度。内部深度のときは無効。
	bool bClearDepthOnBegin = false; // 高速消去とシェーダー消去を含め、開始時に全深度を消去したか。
	TArray<FSubmissionRecord> Pending; // GPU未完了の提出レコード列。
	TArray<FRecordingSet> FreeRecordings; // GPU完了後に再利用できる記録領域と命令列。
	TArray<FFallbackDepthEntry> FallbackDepths; // 寸法ごとに覚えた内部D32深度（古い順）。
	CDX12TimestampStore *Timestamps = nullptr; // 任意のGPUタイムスタンプ所有者。
	CDX12UploadArena *UploadArena = nullptr; // 一時頂点転送を借りる任意の共有アリーナ。
	CDX12GpuSegmentTimer *SegmentTimer = nullptr; // パスごとのGPU時間を測る任意の診断用計測器（--dx12-gpu-timings）。
	uint64 ActiveTimestampBatchId = 0; // パス中のタイムスタンプ計測に使うバッチ番号。
	uint64 NextFenceValue = 0; // 次に発行するフェンス番号。
	float32 FallbackClearDepth = 1.0f; // 内部深度の作成時クリア値。
	int32 FallbackWidth = 0, FallbackHeight = 0; // 内部深度の寸法。
	bool bFallbackInitialized = false; // 内部深度を初期化する命令がGPUへ提出済みか。
	bool bUsingExternalDepth = false; // 呼び出し側の深度資源を束縛しているか。
	bool bRecordClearFailed = false; // RecordClearの任意色クリアが失敗した印。
	bool bActive = false; // 描画先パスの記録中か。
	bool bHealthy = false; // GPU異常後の再利用を防ぐ印。
	ERenderLook Look = ERenderLook::Compat; // 標準見た目なら、RGBA8 の描画先 1 枚のパスでも、3D を線形の光の HDR で描く（Docs/R7_COLOR_SPACE.md）。
	FSceneExposure Exposure = MakeNeutralSceneExposure(); // 主画面と同じ露出。
	float32 ExposureSeconds = 0.0f; // 今のフレームで各視点の露出を進める時間（秒）。
	uint64 ExposureFrame = 0; // 同じ視点を複数のパスで描いても時間を二重に加えない。
	bool bSceneFxaaEnabled = false; // 主画面と同じ 3D の輪郭補正設定。
	FSceneBloom Bloom = MakeNeutralSceneBloom(); // 主画面と同じ bloom。
	bool bClosing = false; // 終了処理中の印。
	static constexpr int32 MaxPending = 16; // 同時保持する未完了パス提出の上限。
	static constexpr int32 MaxTrackedDepths = 1024; // フレーム中に追跡する異なる深度番号の上限。超えた分も通常どおり描く。
	static constexpr uint64 MaxHierarchicalDepthBytes = 64ull * 1024 * 1024; // 未完了分を含む深度階層バッファの割当上限。
	static constexpr int32 MaxFreeRecordings = 16; // 再利用のために持っておく記録領域と命令列の組の上限。
	static constexpr int32 MaxFallbackDepths = 32; // 覚えておく内部深度の数の上限。
	static constexpr int64 MaxFallbackDepthBytes = 128ll * 1024 * 1024; // 覚えておく内部深度の合計の大きさの上限。
};
