// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Platform/System/WindowsInclude.h"
#include <d3d12.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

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

	// シェーダー・資源の配置・PSO・記述子の置き場を作る。二重の初期化・失敗は false
	bool Initialize( ID3D12Device *InDevice );
	// この大きさの組を選ぶ（無ければ作る）。組が埋まっている・作れないときは false
	bool Select( int32 InWidth, int32 InHeight );
	// 選んだ組で、描画先（Color。RGBA8、状態は RENDER_TARGET）を写して、HDR の画像へ持ち上げる。終わると、HDR の画像は描画先の状態（GetRtv へ描ける）
	bool Promote( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Color );
	// 選んだ組の HDR の画像を、描画先（ColorRtv。RGBA8）へ書き戻す。Exposure は、トーンマップの前に 3D の光に掛ける倍率（正でない・有限でないなら 1）。終わると、HDR の画像は読む状態
	bool Resolve( ID3D12GraphicsCommandList *Commands, D3D12_CPU_DESCRIPTOR_HANDLE ColorRtv, float32 Exposure );
	// 3D の区間で描く先（選んだ組の HDR の画像の RTV）
	D3D12_CPU_DESCRIPTOR_HANDLE GetRtv() const;
	// GPU が止まっているときだけ: 組をすべて外す（次の Select で作り直す）。外した画像は、TakeRetired で受け取る
	void ReleaseSizedResources();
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
	};
	// 組 Index に、この大きさの画像と記述子を作る
	bool CreateSized( int32 Index, int32 InWidth, int32 InHeight );
	void Transition( ID3D12GraphicsCommandList *Commands, ID3D12Resource *Resource, D3D12_RESOURCE_STATES &State, D3D12_RESOURCE_STATES Next );
	void DrawFullScreen( ID3D12GraphicsCommandList *Commands, ID3D12PipelineState *Pipeline, D3D12_CPU_DESCRIPTOR_HANDLE Target, int32 FirstDescriptor, float32 Exposure );

	Microsoft::WRL::ComPtr<ID3D12Device> Device;
	Microsoft::WRL::ComPtr<ID3D12RootSignature> RootSignature;   // 画素シェーダーの t0・t1（表 1 つ。補間なし: Load で読む）と、b0 の値 4 つ（露出）
	Microsoft::WRL::ComPtr<ID3D12PipelineState> PromotePipeline; // HDR（R16G16B16A16_FLOAT）へ書く
	Microsoft::WRL::ComPtr<ID3D12PipelineState> ResolvePipeline; // 描画先（R8G8B8A8_UNORM）へ書く
	FSized Sets[MaxSizes];                                       // 大きさごとの組
	int32 Selected = -1;                                         // いま使う組
	TArray<Microsoft::WRL::ComPtr<ID3D12Resource>> Retired;     // 外した画像（GPU の完了まで、提出物に持たせる）
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> RtvHeap;        // 組ごとに 1 つ: HDR の画像の RTV
	Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> SrvHeap;        // 組ごとに 3 つ（シェーダーから見える）: [0] 写し（sRGB として読む）・[1] HDR・[2] 写し（アルファを読む）
	uint32 RtvStride = 0;
	uint32 SrvStride = 0;
};
