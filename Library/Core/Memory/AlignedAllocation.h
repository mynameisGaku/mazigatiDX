// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Core/Types/TypeDefinition.h"
#include <cstdlib>
#include <cstring>
#if defined( _MSC_VER )
	#include <malloc.h>
#endif

// 整列付きの再確保を持たない環境向け。元の確保位置と長さを利用領域の直前に保存する。
namespace NPortableAlignedAllocation
{
	// 元の確保位置を解放し、再確保時に有効な範囲だけをコピーするための情報。
	struct FAllocation
	{
		void* Base; // 標準の確保関数から受け取った位置。
		usize Size; // 利用者が書き込めるバイト数。
	};

	// 正の 2 の累乗に境界をそろえる。長さ 0 は 1 バイト扱い。無効な境界や容量不足では空を返す。
	inline void* Malloc( usize Size, usize Alignment )
	{
		if ( !Alignment || ( Alignment & ( Alignment - 1 ) ) != 0 )
		{
			return nullptr;
		}
		const usize Bytes = Size ? Size : 1; // ゼロ長も解放可能な位置を返す。
		const usize Extra = sizeof( FAllocation ) + Alignment - 1; // 管理情報と、境界までの最大の余白。
		if ( Bytes > static_cast<usize>( -1 ) - Extra )
		{
			return nullptr;
		}
		auto* Base = static_cast<byte*>( std::malloc( Bytes + Extra ) ); // 管理情報を含む元の領域。
		if ( !Base )
		{
			return nullptr;
		}
		byte* First = Base + sizeof( FAllocation ); // 境界をそろえる前の先頭。
		const usize Padding = ( uintptr{ 0 } - reinterpret_cast<uintptr>( First ) ) & ( Alignment - 1 ); // 次の境界までの距離。
		byte* Result = First + Padding; // 利用者が受け取る先頭。
		const FAllocation Info{ Base, Bytes }; // 管理情報自体の境界には依存しない。
		std::memcpy( Result - sizeof( Info ), &Info, sizeof( Info ) );
		return Result;
	}

	// この実装で確保した有効な位置から、直前に保存した情報を取り出す。
	inline FAllocation ReadAllocation( const void* Ptr )
	{
		FAllocation Info; // 利用者の領域に触れずに復元する。
		std::memcpy( &Info, static_cast<const byte*>( Ptr ) - sizeof( Info ), sizeof( Info ) );
		return Info;
	}

	// 長さを変更し、短い方の長さまで内容を保つ。失敗時は元の領域を残す。
	inline void* Realloc( void* Ptr, usize Size, usize Alignment )
	{
		const usize Bytes = Size ? Size : 1; // ゼロ長は Malloc と同じ扱い。
		void* Result = Malloc( Bytes, Alignment ); // 元の領域を手放す前に次の領域を確保する。
		if ( Result && Ptr )
		{
			const FAllocation Old = ReadAllocation( Ptr ); // コピー元の上限と返却先。
			std::memcpy( Result, Ptr, Bytes < Old.Size ? Bytes : Old.Size );
			std::free( Old.Base );
		}
		return Result;
	}

	// この実装で確保した位置を解放する。空なら何もしない。
	inline void Free( void* Ptr )
	{
		if ( Ptr )
		{
			std::free( ReadAllocation( Ptr ).Base );
		}
	}
}

#if defined( MAZIGATI_HOST_ALLOCATOR )
// 実行中の本体と配列や文字列を共有する DLL では、三つの操作をすべて本体に戻す。
namespace NAlignedAllocation
{
	// 本体で確保する。容量不足や不正な境界では空を返す。
	extern "C" MAZIGATI_HOST_ALLOCATOR void* MazigatiHostMalloc( usize Size, usize Alignment );
	// 本体で確保した領域を伸縮する。失敗しても元の領域を残す。
	extern "C" MAZIGATI_HOST_ALLOCATOR void* MazigatiHostRealloc( void* Ptr, usize Size, usize Alignment );
	// 世代をまたいで使用した領域も、確保した本体で解放する。
	extern "C" MAZIGATI_HOST_ALLOCATOR void MazigatiHostFree( void* Ptr );

	// 通常のコンテナと同じ確保・再確保・解放の入口を使う。
	FORCEINLINE void* Malloc( usize Size, usize Alignment ) { return MazigatiHostMalloc( Size, Alignment ); }
	// 本体と同じ境界を指定して長さを変える。
	FORCEINLINE void* Realloc( void* Ptr, usize Size, usize Alignment ) { return MazigatiHostRealloc( Ptr, Size, Alignment ); }
	// 空の場合も本体の解放規則に従う。
	FORCEINLINE void Free( void* Ptr ) { MazigatiHostFree( Ptr ); }
}
#elif defined( _MSC_VER )
// Microsoft のランタイムでは同じ領域のまま伸縮できる既存の処理を使う。
namespace NAlignedAllocation
{
	// 正の長さと 2 の累乗の境界を受け取り、確保できなければ空を返す。
	FORCEINLINE void* Malloc( usize Size, usize Alignment ) { return _aligned_malloc( Size, Alignment ); }
	// 確保時と同じ境界を指定する。失敗したときも元の位置は有効。
	FORCEINLINE void* Realloc( void* Ptr, usize Size, usize Alignment ) { return _aligned_realloc( Ptr, Size, Alignment ); }
	// Microsoft のランタイムで確保した領域を解放する。空なら何もしない。
	FORCEINLINE void Free( void* Ptr ) { _aligned_free( Ptr ); }
}
#else
namespace NAlignedAllocation = NPortableAlignedAllocation;
#endif
