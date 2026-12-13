// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 描画先の受け渡し。書き手と読み手はそれぞれ一つで、互いの完了を待たない。
class IViewportExchange
{
public:
	// 書き込み中、表示待ち、表示中の画像を別々に持つ。
	static constexpr int32 SlotCount = 3;
	// 実装側が保持する接続を解放する。
	virtual ~IViewportExchange() = default;
	// 書き手が共有画像の識別子と実寸を一度だけ公開する。元の識別子は書き手が保持する。
	virtual bool PublishImages( const uint64* Handles, int32 Width, int32 Height ) = 0;
	// 読み手のために識別子を複製する。未準備や失敗なら出力を変えない。成功時は呼び出し元が閉じる。
	virtual bool OpenImages( uint64* OutHandles, int32& Width, int32& Height ) = 0;
	// 空いている書き込み先を一つ確保する。空きがなければ負数を返す。
	virtual int32 BeginWrite() = 0;
	// GPU が書き終えた番号を公開する。読み取られなかった旧画像は再利用できる。
	virtual void FinishWrite( int32 Slot ) = 0;
	// 前の画像の使用完了後に最新の画像を取得する。更新がなければ前の番号を返す。初回は負数を渡す。
	virtual int32 AcquireLatest( int32 Previous ) = 0;
	// 画像の共有を続けられないことを両側へ通知する。
	virtual void ReportImageError() = 0;
};
