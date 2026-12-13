// SPDX-License-Identifier: MIT
#include "Library/Framework/LiveCoding/LiveGameClass.h"

// 関数表、基底クラス、ビルド構成の異なる本体には登録リストを渡さない。
extern "C" __declspec( dllexport ) const FLiveGameClass* GetLiveGameClasses( unsigned Version, unsigned EntrySize, unsigned BaseSize, unsigned BuildMode ) noexcept
{
#if defined( _DEBUG )
	constexpr unsigned Mode = 1; // デバッグ用の実行時ライブラリ。
#else
	constexpr unsigned Mode = 0; // 配布用の実行時ライブラリ。
#endif
	return Version == FLiveGameClass::Version && EntrySize == sizeof( FLiveGameClass ) && BaseSize == sizeof( CGameObject ) && BuildMode == Mode ? FLiveGameClass::Head() : nullptr;
}
