// SPDX-License-Identifier: MIT
#pragma once
#include "DX12ExposureHistogram.h"
#include "Library/Core/Render/SceneExposure.h"
#include "Library/Core/Render/SceneBloom.h"
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

class CDX12GpuSegmentTimer;

//=============================================================================
// CDX12SceneColor
//   標準見た目の 3D の区間（Docs/R7_COLOR_SPACE.md）の描画先。線形の光の HDR の画像（R16G16B16A16_FLOAT）と、区間を始めたときの描画先の写しを持ち、
//   次の 2 つを記録する。
//     持ち上げ（Promote）: 描画先（RGBA8）を写し、sRGB の値を線形の光へ直して、HDR の画像へ書く。アルファは 0（3D がまだ触れていない）
//     書き戻し（Resolve）: HDR の画像を、触れた割合（アルファ）の分だけ、露出を掛けてトーンマップして、sRGB へ戻し、描画先へ上書きする。触れていない画素は、元に戻る
//   画像と記述子は、描画先の大きさごとの組（最大 MaxSizes 組）で持つ。一度作った組の記述子は書き直さない（前のパスの命令が GPU で実行される前に、
//   同じ記述子を書き換えないため）。組が埋まっていて、別の大きさが来たら、Select が false を返し、その描画先は区間を使わない。
//   組を外す（ReleaseSizedResources）のは、GPU が止まっているときだけ
//=============================================================================
class CDX12SceneColor
{
  public:
	static constexpr int32 MaxSizes = 4; // 1 つの描画器が持つ、大きさの組の数

	CDX12SceneColor() = default;
	CDX12SceneColor( const CDX12SceneColor & ) = delete;
	CDX12SceneColor &operator=( const CDX12SceneColor & ) = delete;
	~CDX12SceneColor() = default;

	// HDR 描画に必要な資源を作る。二重の初期化や HDR の初期化失敗は false。
	bool Initialize( ID3D12Device *InDevice );
	// この大きさの組を選ぶ（無ければ作る）。組が埋まっている・作れないときは false
	bool Select( int32 InWidth, int32 InHeight );
	// 選んだ組で、描画先（Color。RGBA8、状態は RENDER_TARGET）を写して、HDR の画像へ持ち上げる。終わると、HDR の画像は描画先の状態（GetRtv へ描ける）
	bool Promote( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Color );
	// 選んだ組の HDR の画像を、描画先（ColorRtv。RGBA8）へ書き戻す。トーンマップの前に、3D の光に露出を掛ける。自動露出なら、先に測って、DeltaSeconds（秒）の分だけ近づける。
	// Bloom が有効なら、露出を掛けた光のしきい値を超える分を、にじませて足す（初めて使うときに、にじませる画像を作る。作れなければ、にじませない）。終わると、HDR の画像は読む状態
	bool Resolve( ID3D12GraphicsCommandList *Commands, D3D12_CPU_DESCRIPTOR_HANDLE ColorRtv, const FSceneExposure &Exposure, float32 DeltaSeconds, const FSceneBloom &Bloom, bool bEnableFxaa );
	// 描画先と視点を指定する。3D を書き戻すまで履歴も時間も消費しない。
	void SetExposureView( uint64 TargetId, uint32 ViewId, uint64 FrameId );
	// bloom の段の数（半分の大きさから、2 x 2 の平均で縮める）
	static constexpr int32 BloomLevels = 5;
	// 3D の区間で描く先（選んだ組の HDR の画像の RTV）
	D3D12_CPU_DESCRIPTOR_HANDLE GetRtv() const;
	// GPU が止まっているときだけ: 組をすべて外す（次の Select で作り直す）。外した画像は、TakeRetired で受け取る
	void ReleaseSizedResources();
	// 主画面または描画先パスの計測を借りる。nullptr なら計測しない。
	void SetGpuSegmentTimer( CDX12GpuSegmentTimer *Timer ) { SegmentTimer = Timer; }
	// 外した画像を受け取る（提出物へ入れて、GPU の完了まで持つため）
	void TakeRetired( TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> &Out );
	// GPU が止まっているときだけ: すべてを外す（以後は Initialize から）
	void ResetAfterGPUIdle();

  private:
	// 大きさ 1 つ分の画像（記述子は、組の番号で決まる置き場）
	struct FSized
	{
		int32 Width = 0;
		int32 Height = 0;
		Microsoft::WRL::ComPtr<ID3D12Resource> Hdr;    // 線形の光の HDR の画像
		Microsoft::WRL::ComPtr<ID3D12Resource> Before; // 区間を始めたときの描画先の写し（R8G8B8A8_TYPELESS）
		D3D12_RESOURCE_STATES HdrState = D3D12_RESOURCE_STATE_RENDER_TARGET;
		D3D12_RESOURCE_STATES BeforeState = D3D12_RESOURCE_STATE_COPY_DEST;
		// bloom（初めて使うときに作る）: 段ごとの画像（段 0 が半分の大きさ）と、その大きさ
		Microsoft::WRL::ComPtr<ID3D12Resource> Bloom[BloomLevels];
		D3D12_RESOURCE_STATES BloomState[BloomLevels] = {};
		int32 BloomWidth[BloomLevels] = {};
		int32 BloomHeight[BloomLevels] = {};
		bool bBloomReady = false;
		bool bBloomFailed = false; // 作れなかった（毎フレーム作り直さない）
		Microsoft::WRL::ComPtr<ID3D12Resource> FxaaInput; // トーンマップ後の色を保存する RGBA8 の画像。
		D3D12_RESOURCE_STATES FxaaInputState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE; // FXAA 用画像の現在の状態。
		bool bFxaaInputFailed = false; // 確保に失敗した組では、次の描画区間も通常の書き戻しを使う。
	};
	// 組 Index に、この大きさの画像と記述子を作る
	bool CreateSized( int32 Index, int32 InWidth, int32 InHeight );
	void Transition( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Resource, D3D12_RESOURCE_STATES &State, D3D12_RESOURCE_STATES Next );
	// 全画面の三角形を描く（Table = t0・t1 の表の始まりの番号。t2 は、いまの露出。Values = b0 の値）
	// （t3 は、選んだ組の bloom の段 0。b0 の最後の 2 つは、この描画先の大きさを入れる）
	void DrawPass( ID3D12GraphicsCommandList *Commands, ID3D12PipelineState *Pipeline, D3D12_CPU_DESCRIPTOR_HANDLE Target, int32 Width, int32 Height, int32 Table, const float32 ( &Values )[12] );
	// 組 Index の bloom の画像と記述子を作る（作ってあれば true）。作れなければ false
	bool EnsureBloom( int32 Index );
	// 選んだ組の HDR の画像から、bloom を作る（取り出す → 縮める → 足し戻して広げる）。終わると、段 0 は読む状態
	void RunBloom( ID3D12GraphicsCommandList *Commands, const float32 ( &Values )[12] );
	// 共通の全画面描画用パイプラインを作る。作成失敗で false。
	bool CreatePipeline( ID3D12Device *PipelineDevice, ID3DBlob *Vertex, ID3DBlob *Pixel, DXGI_FORMAT Format, Microsoft::WRL::ComPtr<ID3D12PipelineState> &Out, bool bAdditive = false ) const;
	// 初めて有効になった 3D 区間で輪郭補正を準備する。準備できなければ false。
	bool EnsureFxaaPipeline();
	// 組の FXAA 用画像と記述子を初回だけ作る。確保できない場合は false。
	bool EnsureFxaaInput( int32 Index );
	// FXAA の t0（表示色）と t1（3D の範囲）が並ぶ記述子表の位置を返す。
	static int32 GetFxaaSrvIndex( int32 Index );
	// 指定した組の FXAA 用画像を描画先として渡す。
	D3D12_CPU_DESCRIPTOR_HANDLE GetFxaaRtv( int32 Index ) const;
	// 記述子の番号（SRV・RTV とも、組と段で決まる置き場）
	static int32 GetBloomSrvIndex( int32 Set, int32 Level );
	D3D12_CPU_DESCRIPTOR_HANDLE GetBloomRtv( int32 Set, int32 Level ) const;
	// 自動露出の画像と記述子（SRV は 3 * MaxSizes から、RTV は MaxSizes から）を作る
	bool CreateExposureTextures( int32 First = 0, int32 End = 4 );
	// 視点に対応する履歴を探し、必要なら最も長く使っていない組を再利用する。
	bool SelectExposureHistory( bool bAuto, float32& InOutSeconds );
	D3D12_CPU_DESCRIPTOR_HANDLE GetExposureRtv( int32 Index ) const;
	// ヒストグラムの結果を書き込む記述子。直後の 2 枠は読み出し用の表。
	int32 GetHistogramUavIndex() const;
	// 必要な資源が作れなければ false を返し、基本測光へ戻す。
	bool MeasureHistogram( ID3D12GraphicsCommandList* Commands, const FSceneExposure& Exposure );
	// 自動露出: 選んだ組の HDR の画像を測り、いまの露出を目標へ近づける
	void Adapt( ID3D12GraphicsCommandList *Commands, const FSceneExposure &Exposure, float32 DeltaSeconds );

	CDX12GpuSegmentTimer *SegmentTimer = nullptr; // 描画器より長く生きる所有者から借りる。
	Microsoft::WRL::ComPtr<ID3D12Device> Device;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> RootSignature;   // 画素シェーダーの t0・t1（表 1 つ。補間なし: Load で読む）と、b0 の値 4 つ（露出）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> PromotePipeline; // HDR（R16G16B16A16_FLOAT）へ書く
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ResolvePipeline; // 描画先（R8G8B8A8_UNORM）へ書く
	Microsoft::WRL::ComPtr<ID3DBlob> PendingFxaaVertex; // 初回の準備まで保持する全画面頂点シェーダー。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> FxaaPipeline; // 3D が触れた画素の表示色を補正する。
	Microsoft::WRL::ComPtr<ID3D12PipelineState> MeasurePipeline; // 自動露出: 16 x 16 のブロックへ測る（R32G32_FLOAT）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ReducePipeline;  // 自動露出: 1 画素へ足す（R32G32_FLOAT）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> AdaptPipeline;   // 自動露出: いまの露出を近づける（R32_FLOAT）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> BloomBrightPipeline; // bloom: しきい値を超える光を、半分の大きさへ（HDR）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> BloomDownPipeline;   // bloom: 2 x 2 の平均で縮める（HDR）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> BloomUpPipeline;     // bloom: 下の段を足し戻す（HDR。加算の合成）
	// 画面の大きさに関係なく、同じ画像へ描く同じ視点だけが前回の明るさを引き継ぐ。
	struct FExposureHistory
	{
		uint64 TargetId = 0; // 描画先の資源番号。主画面では 0。
		uint32 ViewId = 0; // 同じ描画先に映すカメラの番号。
		float32 MinEv = 0.0f; // 直前に適用した下限。
		uint64 LastUse = 0; // 0 は空き。それ以外では使用順を記録する。
		uint64 Frame = 0; // 最後に時間を進めたフレーム。
		int32 Texture = 0; // 交互に書く 2 枚のうち前回の結果が入っている方。
		float32 MaxEv = 0.0f; // 直前に適用した上限。
	};
	static constexpr int32 MaxExposureViews = 8; // 視点数が増えても履歴は上限内で再利用する。
	static constexpr int32 NumExposureTextures = 2 + 2 * MaxExposureViews; // 共通の測光用 2 枚と視点ごとの履歴。
	CDX12ExposureHistogram Histogram; // 利用する視点で共用する測光用の作業領域。
	FExposureHistory Histories[MaxExposureViews]; // 各視点の直近の明るさ。
	uint64 ExposureUse = 0; // 使用順の通し番号。
	uint64 ExposureTargetId = 0; // 今回の描画先。
	uint32 ExposureViewId = 0; // 今回の視点。
	uint64 ExposureFrameId = 0; // パスをまたぐフレーム番号。
	int32 ExposureSlot = 0; // 今回選んだ組の番号。
	Microsoft::WRL::ComPtr<ID3D12Resource> ExposureTextures[NumExposureTextures];
	D3D12_RESOURCE_STATES ExposureStates[NumExposureTextures] = {};
	int32 CurrentExposure = 2;                                   // 今の露出を持つ画像の番号。
	bool bExposureHistory = false;                               // いまの露出があるか（無ければ、最初の測りで目標へ直接）
	FSized Sets[MaxSizes];                                       // 大きさごとの組
	int32 Selected = -1;                                         // いま使う組
	TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> Retired;     // 外した画像（GPU の完了まで、提出物に持たせる）
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> RtvHeap;        // 組ごとに 1 つ: HDR の画像の RTV
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> SrvHeap;        // 組ごとに 3 つ（シェーダーから見える）: [0] 写し（sRGB として読む）・[1] HDR・[2] 写し（アルファを読む）
	uint32 RtvStride = 0;
	uint32 SrvStride = 0;
};
