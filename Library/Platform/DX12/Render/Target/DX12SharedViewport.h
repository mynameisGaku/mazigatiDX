// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Render/IViewportExchange.h"
#include "Library/Platform/DX12/Resource/Descriptor/DX12DescriptorPool.h"

class CDX12Device;

// 同じ GPU の二つのプロセス間で、一方の主画面をもう一方の読み取り専用画像として渡す。
class CDX12SharedViewport final
{
public:
	// 送信側か受信側のどちらか一つだけを開始できる。
	CDX12SharedViewport() = default;
	// 共有ハンドルや記述子の返却先を複製しない。
	CDX12SharedViewport( const CDX12SharedViewport& ) = delete;
	CDX12SharedViewport& operator=( const CDX12SharedViewport& ) = delete;
	// GPU の完了を確認してから、または初期化の失敗時に破棄する。
	~CDX12SharedViewport();

	// 主画面と同じ形式・寸法の共有画像をまとめて公開する。失敗時はこのオブジェクトを破棄する。
	bool StartSending( CDX12Device& Device, IViewportExchange& Exchange );
	// 複製されたハンドルをすべて閉じる。未到着か失敗なら偽を返し、このオブジェクトを破棄する。
	bool OpenImages( CDX12Device& Device, IViewportExchange& Exchange );
	// 直前の書き込みの完了を通知し、新しいフレームで画像を選べるようにする。
	void BeginFrameAfterGPUIdle();
	// 空きがあれば今の画面を転送する。空かなければ待たずに次のフレームへ進む。
	void RecordFrame( CDX12Device& Device );
	// このフレームで初めて要求されたときだけ画像を切り替える。未着なら 0。
	uint64 ReceiveImage( IViewportExchange& Exchange, int32& OutWidth, int32& OutHeight );
	// 送信側の接続を借りている間だけ真。
	bool IsSending() const { return Sender != nullptr; }
	// 接続の借用をすぐに終了し、画像の解放は GPU 完了まで遅らせる。
	void Detach();
	// 次の GPU 完了時に破棄できるかを返す。
	bool IsDetached() const { return bDetached; }

private:
	IViewportExchange* Sender = nullptr; // 送信を開始してから停止するまでの通知先。
	CDX12DescriptorPool* Pool = nullptr; // 受信側だけが借りる記述子の返却先。
	Microsoft::WRL::ComPtr<ID3D12Resource> Images[IViewportExchange::SlotCount]; // 同じ GPU の上で共有する画像。
	HANDLE Handles[IViewportExchange::SlotCount] = {}; // 送信側が接続中に保持する無名のハンドル。
	CDX12DescriptorPool::FAllocation Views[IViewportExchange::SlotCount]; // 受信側が画像の読み取りに使う記述子。
	int32 Width = 0; // 共有する画像の幅。
	int32 Height = 0; // 共有する画像の高さ。
	int32 Slot = -1; // 送信側は書き込み完了待ち、受信側は現在表示している画像の番号。
	bool bAcquired = false; // 同じフレームの描画命令が参照する画像を途中で返さないための印。
	bool bDetached = false; // 接続は解除済みで画像の解放だけが残っている。
};
