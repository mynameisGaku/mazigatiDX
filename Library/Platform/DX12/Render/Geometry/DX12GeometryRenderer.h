// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IRenderGeometry3D.h"
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Render/RenderTargetPassDesc.h"
#include "Library/Platform/DX12/Pipeline/Geometry/DX12GeometryPipelineStore.h"
#include "DX12FramePins.h"
#include "Library/Platform/DX12/Render/Geometry/Occlusion/DX12MainHierarchicalDepth.h"
#include "DX12GraphicsPipelineDrawer.h"
#include "DX12SceneColor.h"
#include "Library/Platform/DX12/Pipeline/Graphics/DX12GraphicsPipelineBinding.h"
#include "Library/Platform/System/WindowsInclude.h"
#include "Library/Core/Render/RenderClipRect.h"
#include "Library/Platform/DX12/Resource/Buffer/DX12BufferBinding.h"
#include "Library/Platform/DX12/Resource/Texture/DX12TextureBinding.h"
class CDX12BufferStore;
class CDX12TextureStore;
class CDX12GraphicsPipelineStore;
class CDX12UploadArena;
#include <d3d12.h>
#include <wrl/client.h>

// 基本3Dと2Dの頂点をGPUへ直接記録する。UIの型や記録順に依存しない。
class CDX12GeometryRenderer : public IRenderGeometry3D
{
  public:
	// 所有するGPU資源とフレーム状態は複写しない。
	CDX12GeometryRenderer() = default;
	CDX12GeometryRenderer( const CDX12GeometryRenderer & ) = delete;
	CDX12GeometryRenderer &operator=( const CDX12GeometryRenderer & ) = delete;
	// 提出されずに残ったアップロード予約を安全に破棄する。
	~CDX12GeometryRenderer();
	// GPUと寸法を固定する。撮影時は指定した深度を共有し、通常時は専用の深度を作る。
	// BuffersとQueueは同時に指定し、同じGPU・キューを使用する。Buffersは本描画器より長く生存させる。不一致はfalse。
	bool Initialize( ID3D12Device *InDevice, int32 InWidth, int32 InHeight, ID3D12Resource *InDepth = nullptr, ID3D12DescriptorHeap *InDepthHeap = nullptr, CDX12BufferStore *InBuffers = nullptr, ID3D12CommandQueue *InQueue = nullptr, CDX12TextureStore *InTextureStore = nullptr, CDX12GraphicsPipelineStore *InGraphicsPipelines = nullptr, CDX12UploadArena *InUploadArena = nullptr, bool bEnableMainHierarchicalDepth = false );
	// フレーム外で描画先の寸法と深度を差し替える。PSOとsamplerは再利用する。
	bool BindTarget( int32 InWidth, int32 InHeight, ID3D12Resource *InDepth, ID3D12DescriptorHeap *InDepthHeap );
	// GPUアイドル後のフレーム外で内部深度の寸法を更新する。外部深度使用時はfalse。
	bool Resize( int32 InWidth, int32 InHeight );
	// GPU待ち後だけ呼ぶ。前フレームの頂点を解放し、指定時は深度を消す。
	bool BeginFrame( ID3D12GraphicsCommandList *InCommands, D3D12_CPU_DESCRIPTOR_HANDLE InRtv, ID3D12DescriptorHeap *InSrvHeap = nullptr, const FRenderClipRect *InClip = nullptr, bool bInClearDepth = true, float32 InClearDepth = 1.0f, uint64 InForbiddenTextureBinding = 0 );
	// GPU待ち後だけ呼ぶ。1〜8枚の色描画先と書き込み中画像への自己参照禁止を同時に設定する。
	bool BeginFrame( ID3D12GraphicsCommandList *InCommands, TArrayView<const D3D12_CPU_DESCRIPTOR_HANDLE> InColorViews, ID3D12DescriptorHeap *InSrvHeap = nullptr, const FRenderClipRect *InClip = nullptr, bool bInClearDepth = true, float32 InClearDepth = 1.0f, TArrayView<const uint64> InForbiddenTextureBindings = {}, TArrayView<const ERenderTargetColorFormat> InColorFormats = {} );
	// 記録先を外す。GPU上で使用中の頂点は保持する。
	void EndFrame();
	// 主画面の途中提出後、前の命令列の深度を遮蔽判定から外す。
	void OnMainCommandListSubmitted() { MainHierarchicalDepth.OnMainCommandListSubmitted(); }
	// このパスの深度を借り、消去・深度の増加・パス終了時に手放す。
	void SetHierarchicalDepth( const FDX12HierarchicalDepthSnapshot *Snapshot ) { ActiveHierarchicalDepth = Snapshot; }
	// 今回の記録中に深度の全画素を消去したか。次の BeginFrame まで結果を保持する。
	bool DidClearDepth() const { return bClearedDepth; }
	// 書き込み先を入力へ束縛する競合が起きなかったか。
	bool DidFrameSucceed() const;
	// フレーム外で、記録した頂点とGPUバッファ参照を提出レコードへ移動する。
	void MoveFrameResources( TArray<FDX12BufferBinding> &OutBuffers, TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> &OutUploads );
	// フレーム外で、記録した頂点・GPUバッファ・画像・パイプライン参照を提出レコードへ移動する。
	void MoveFrameResources( TArray<FDX12BufferBinding> &OutBuffers, TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> &OutUploads, TArray<FDX12TextureBinding> &OutTextures, TArray<FDX12GraphicsPipelineBinding> &OutPipelines );
	// 現在フレームで開いているアップロードアリーナのチケットを取得し、提出側へ受け渡す。
	uint64 TakeUploadTicket();
	// 提出前に記録を中断した場合に、開いているアップロード予約を取り消す。
	void AbortUploadTicket();
	// 論理幅。
	int32 GetWidth() const override;
	// 論理高さ。
	int32 GetHeight() const override;
	// 頂点を所有コピーし、その呼出位置でGPUへ描画を記録する。
	bool DrawGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State ) override;
	// 既存の画像記述子を借りてUV付きの頂点を描く。
	bool DrawTexturedGeometry( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView &Texture ) override;
	// GPU頂点・indexの範囲を検査して直接描く。実体は登録解除後もフレーム完了まで保持する。
	bool DrawBufferGeometry( const FGeometryBufferDraw &Draw, const FGeometryDrawState &State, const FTextureDrawView *Texture = nullptr ) override;
	// 登録済みカスタムパイプラインとバッファ・画像スロットでMRT／深度を含むGPU描画を記録する。
	ERenderTargetColorFormat GetColorFormat() const override { return ColorViewCount > 0 ? ColorFormats[0] : ERenderTargetColorFormat::RGBA8; }
	bool DrawGraphicsPipeline( const FGraphicsPipelineDraw &Draw ) override;
	// 記録した命令が参照する画像を、フレームの提出が完了するまで保持する（既に保持していれば何もしない）。256枚を超えるとfalse。
	bool PinTexture( const FDX12TextureBinding &Texture );
	// 頂点・添字・定数を、フレームの転送領域へ載せて、登録済みカスタムパイプラインで描く（バッファを登録しない）。
	bool DrawGraphicsPipelineTransient( const FGraphicsPipelineTransientDraw &Draw ) override;
	// 現在の命令位置で描画先全体の深度を消す。
	void ClearDepth() override;
	// 標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）。次の BeginFrame から EndFrame まで、Color（そのフレームの描画先。RGBA8、状態は RENDER_TARGET）を使い、
	// 3D の描画を、線形の光の HDR の画像へ描く。nullptr（既定）なら使わない。描画先が 1 枚の RGBA8 でなければ、使わない。EndFrame で外れる
	void SetSceneLinearTarget( ID3D12Resource *Color ) { SceneLinearTarget = Color; }
	// 3D の区間を書き戻すときの露出（既定は 0 段 = 1 倍）。DeltaSeconds は、自動露出が近づける時間（次の書き戻しで使い、使ったら 0）
	// 描画先と視点の組で履歴を選ぶ。フレーム番号 0 では呼び出し側で時間の重複を防ぐ。
	void SetSceneExposure( const FSceneExposure &Exposure, float32 DeltaSeconds, uint64 TargetId = 0, uint32 ViewId = 0, uint64 FrameId = 0 );
	// 3D の区間を書き戻すときの bloom（既定はにじませない）。次の書き戻しから効く
	void SetSceneBloom( const FSceneBloom &Bloom ) { SceneBloom = Bloom; }
	// このフレームの 3D 区間で使う FXAA の値を受け取る。
	void SetSceneFxaaEnabled( bool bEnabled ) { bSceneFxaaEnabled = bEnabled; }
	// 3D の書き戻しで使う GPU 計測先を渡す。
	void SetGpuSegmentTimer( CDX12GpuSegmentTimer *Timer ) { SceneColor.SetGpuSegmentTimer( Timer ); }
	// 3D の描画の前に呼ぶ: 区間でなければ始める（描画先を HDR の画像へ持ち上げる）。区間を使わないフレームでは、何もしない
	bool BeginSceneSegment();
	// 2D・色の消去・区間用の版を持たないシェーダーの前と、フレームの終わりに呼ぶ: 区間なら閉じる（HDR の画像を、トーンマップして書き戻す）
	bool EndSceneSegment();
	// 現在の命令位置で描画先全体の深度を指定値（0.0〜1.0）へ消す。
	bool ClearDepthValue( float32 DepthValue );
	// クリップと深度を変えず、全画素の色だけを置き換える。不正な状態・資源不足はfalse。
	bool ClearColor( FColor32 Color );

  private:
	// 画像の有無だけを分岐し、同じ検査とアップロードを使う。
	bool DrawInternal( const FGeometryVertex *Vertices, int32 NumVertices, const FGeometryDrawState &State, const FTextureDrawView *Texture );
	// 共通の描画状態・画像heap・記録中の条件を検査する。
	bool ValidateDrawState( const FGeometryDrawState &State, const FTextureDrawView *Texture ) const;
	// 現在の描画先で書き込み禁止中のSRV番号と重ならないか調べる。
	bool IsForbiddenTextureBinding( UINT64 Binding ) const;
	// SrvHeapに属する有効な記述子番号か調べる。
	bool IsValidSrvHandle( UINT64 Binding ) const;
	// 論理解像度とクリップ範囲からViewportとScissorを求める。空範囲ならfalse。
	bool ResolveViewportAndScissor( D3D12_VIEWPORT &OutViewport, D3D12_RECT &OutScissor ) const;
	// カスタムパイプラインの描画へ貸す、記録先の今の状態と数えを作る。
	void MakeGraphicsDrawContext( FDX12GraphicsDrawTarget &OutTarget, FDX12GraphicsDrawLedger &OutLedger );
	// GPUへ即時に記録する描画。頂点資源はGPU完了まで保持する。
	struct FPendingDraw
	{
		ID3D12PipelineState *Pipeline = nullptr; // 所有者のキャッシュにある状態。
		D3D12_VERTEX_BUFFER_VIEW Vertices = {}; // 所有者が保持する頂点領域。
		D3D_PRIMITIVE_TOPOLOGY Topology = D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST; // 頂点のつなぎ方。
		UINT64 TextureBinding = 0; // 借用画像のGPU記述子。0なら頂点色だけ。
		UINT SamplerIndex = 0; // 補間と外側の参照設定。
		UINT64 MaskBinding = 0; // マスクの画像のGPU記述子。0ならマスクなし。
		UINT MaskChannel = 0, MaskInvert = 0; // マスクの値にする成分と、反転。
		D3D12_INDEX_BUFFER_VIEW Indices = {}; // 省略可能なGPU上の頂点番号列。
		UINT NumIndices = 0; // 0なら番号を使わない。
		UINT NumVertices = 0; // 描く数。
	};
	// GPUアイドル確認済みの寸法で専用のD32深度資源とDSVを構築する。
	bool CreateOwnedDepth( int32 InWidth, int32 InHeight, Microsoft::WRL::ComPtr<ID3D12Resource> &OutDepth, Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> &OutHeap ) const;
	// 検査と所有コピーを終えた描画を、現在のクリップでGPUへ記録する。
	void DrawPrepared( const FPendingDraw &Pending, const FGeometryDrawState &State );
	const FDX12HierarchicalDepthSnapshot *ActiveHierarchicalDepth = nullptr; // 現在の深度判定に使える、提出側が所有する階層。
	bool bClearedDepth = false; // パス内の明示消去で深度全体が初期化されたか。
	// 頂点バッファの所有参照。コンテナ自体はCOMの取得窓口を扱わない。
	struct FUploadRecord
	{
		Microsoft::WRL::ComPtr<ID3D12Resource> Resource; // GPU完了まで保持する頂点。
	};
	Microsoft::WRL::ComPtr<ID3D12Device> Device; // 所有GPUへの参照。
	Microsoft::WRL::ComPtr<ID3D12Resource> Depth; // D32の深度画像。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> DsvHeap; // 深度画像の記述子。
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> SamplerHeap; // 補間2種類×参照方法4×4。
	UINT SamplerStride = 0; // sampler記述子の幅。
	ID3D12DescriptorHeap *SrvHeap = nullptr; // 今フレームの画像記述子を借用する。
	CDX12GeometryPipelineStore Pipelines; // シェーダー・配置・PSOの専用所有者。描画記録や深度を所有しない。
	CDX12BufferStore *Buffers = nullptr; // GPUバイト列の所有先。GPUと描画キューを共有する借用先。
	CDX12TextureStore *TextureStore = nullptr; // カスタム描画が画像・深度SRVを借りる所有先。
	CDX12GraphicsPipelineStore *GraphicsPipelines = nullptr; // カスタムグラフィックスPSOの所有先。
	CDX12UploadArena *UploadArena = nullptr; // 頂点一時転送領域を貸し出す共有アリーナ（任意）。
	uint64 UploadTicket = 0; // 現在フレームで開いているアップロードアリーナの予約番号。
	CDX12MainHierarchicalDepth MainHierarchicalDepth; // 所有する主画面の深度を同じフレームで一度だけ縮小する。
	bool bRequestMainHierarchicalDepth = false; // 主画面生成時だけ読み取れる D32 を要求する。
	bool bOwnsDepth = false; // 自身で作成したD32深度だけをResizeで再生成する。
	Microsoft::WRL::ComPtr<ID3D12CommandQueue> BufferQueue; // 別キューへ再初期化された所有先を混在させない。
	CDX12GraphicsPipelineDrawer GraphicsDrawer; // カスタムパイプラインの描画の検査と記録。記録先の状態は持たず、描画のたびに借りる。
	CDX12FramePins Pins; // 記録が参照するGPUバッファ・画像・カスタムPSOを、提出の完了まで、重複なく・上限内で保持する。
	CDX12SceneColor SceneColor; // 標準見た目の 3D の区間の HDR の画像と、持ち上げ・書き戻し。
	FSceneExposure SceneExposure = MakeNeutralSceneExposure(); // 書き戻すときの露出。
	float32 SceneExposureSeconds = 0.0f;                       // 自動露出が、次の書き戻しで近づける時間（秒）。
	bool bSceneFxaaEnabled = false; // 書き戻すときの 3D の輪郭補正。
	FSceneBloom SceneBloom = MakeNeutralSceneBloom();          // 書き戻すときの bloom。
	bool bSceneColorReady = false; // SceneColor を初期化できたか（できなければ、区間を使わない）。
	ID3D12Resource *SceneLinearTarget = nullptr; // このフレームの描画先（区間を使うときだけ）。
	bool bSceneLinearFrame = false; // このフレームで区間を使うか。
	bool bSceneSegment = false; // いま 3D の区間の中か。
	D3D12_CPU_DESCRIPTOR_HANDLE SceneRtv = {}; // 区間用の版のパイプラインが描く先（HDR の画像の RTV。描くたびに入れる）。
	static constexpr ERenderTargetColorFormat SceneFormat = ERenderTargetColorFormat::RGBA16F; // その形式。
	// 区間用の版のパイプラインの描画の文脈（描画先が HDR の画像 1 枚）を作る。
	void MakeSceneGraphicsDrawContext( FDX12GraphicsDrawTarget &OutTarget, FDX12GraphicsDrawLedger &OutLedger );
	int32 BufferDrawCount = 0; // 一フレームの固定GPUバッファ描画は1024回まで。
	int32 GraphicsDrawCount = 0; // 一フレームのカスタムグラフィックス描画は1024回まで。
	TArray<FUploadRecord> Uploads; // GPU完了まで保持する頂点。
	ID3D12GraphicsCommandList *Commands = nullptr; // 今フレームだけ借用する記録先。
	const FRenderClipRect *Clip = nullptr; // 呼出位置の切り取り範囲。フレーム中だけ借用する。
	D3D12_CPU_DESCRIPTOR_HANDLE Rtvs[FRenderTargetPassDesc::MaxColorTargets] = {}; // 今フレームだけ借用する1〜8枚の色描画先。
	ERenderTargetColorFormat ColorFormats[FRenderTargetPassDesc::MaxColorTargets] = {}; // 各色描画先の画素形式（既定RGBA8）。
	uint32 ColorViewCount = 0; // 現在束縛中の色描画先数。
	uint64 ForbiddenTextureBindings[FRenderTargetPassDesc::MaxColorTargets + 1] = {}; // 書き込み先のSRVを同時に入力へ束縛させない番号。
	uint32 ForbiddenBindingCount = 0; // 書き込み禁止中のSRV番号数。
	mutable bool bHazardRejected = false; // 書き込み先と入力の競合を検出した印。
	uint64 UploadBytes = 0; // 今フレームに保持した頂点のバイト数。
	int32 Width = 0, Height = 0; // 固定の論理解像度。
};
