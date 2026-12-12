// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Memory/AlignedAllocation.h"
#include <cstring>
#include <new>

#include "Library/Core/Types/TypeDefinition.h"
#include "Library/Core/Types/TypeTraits.h"

//=============================================================================
// FMemory
//   メモリ確保・コピーの低レベル関数。コンテナやスマートポインタの土台。
//=============================================================================
struct FMemory
{
	// 最低限保証するアライメント
	static constexpr usize MinAlignment = alignof( std::max_align_t );

	// 正の 2 の累乗で境界を指定する。容量不足では空を返す。長さ 0 も 1 バイト確保する。
	FORCEINLINE static void* Malloc( usize Size, usize Alignment = MinAlignment )
	{
		return NAlignedAllocation::Malloc( Size > 0 ? Size : 1, Alignment < MinAlignment ? MinAlignment : Alignment );
	}

	// 確保時と同じ境界で長さを変更する。失敗しても元の領域は失われない。
	FORCEINLINE static void* Realloc( void* Ptr, usize Size, usize Alignment = MinAlignment )
	{
		return NAlignedAllocation::Realloc( Ptr, Size > 0 ? Size : 1, Alignment < MinAlignment ? MinAlignment : Alignment );
	}

	// 同じ実装で確保した領域を返す。空なら何もしない。
	FORCEINLINE static void Free( void* Ptr )
	{
		NAlignedAllocation::Free( Ptr );
	}

	FORCEINLINE static void Memcpy( void* Dest, const void* Src, usize Size )
	{
		if ( Size > 0 )
		{
			std::memcpy( Dest, Src, Size );
		}
	}
	FORCEINLINE static void Memmove( void* Dest, const void* Src, usize Size )
	{
		if ( Size > 0 )
		{
			std::memmove( Dest, Src, Size );
		}
	}
	FORCEINLINE static void Memzero( void* Dest, usize Size )
	{
		if ( Size > 0 )
		{
			std::memset( Dest, 0, Size );
		}
	}
	FORCEINLINE static void Memset( void* Dest, int32 Value, usize Size )
	{
		if ( Size > 0 )
		{
			std::memset( Dest, Value, Size );
		}
	}
	FORCEINLINE static int32 Memcmp( const void* A, const void* B, usize Size ) { return Size > 0 ? std::memcmp( A, B, Size ) : 0; }

	// T 型 Count 個分の未初期化メモリ
	template<typename T>
	FORCEINLINE static T* AllocateArray( int32 Count )
	{
		return static_cast<T*>( Malloc( sizeof( T ) * static_cast<usize>( Count ), alignof( T ) ) );
	}
};

//=============================================================================
// 要素の構築・破棄・移動（未初期化メモリ上で使う）
//=============================================================================
namespace NMemoryOps
{
	template<typename T>
	inline constexpr bool bIsBitwiseRelocatable = bIsTriviallyCopyable<T>;

	// 値初期化で Count 個構築（POD はゼロ）
	template<typename T>
	FORCEINLINE void DefaultConstructItems( T* Dest, int32 Count )
	{
		for ( int32 i = 0; i < Count; ++i )
		{
			new ( Dest + i ) T();
		}
	}

	template<typename T>
	FORCEINLINE void CopyConstructItems( T* Dest, const T* Src, int32 Count )
	{
		if constexpr ( bIsTriviallyCopyable<T> )
		{
			FMemory::Memcpy( Dest, Src, sizeof( T ) * static_cast<usize>( Count ) );
		}
		else
		{
			for ( int32 i = 0; i < Count; ++i )
			{
				new ( Dest + i ) T( Src[i] );
			}
		}
	}

	template<typename T>
	FORCEINLINE void DestructItems( T* Items, int32 Count )
	{
		if constexpr ( !bIsTriviallyDestructible<T> )
		{
			for ( int32 i = 0; i < Count; ++i )
			{
				Items[i].~T();
			}
		}
	}

	template<typename T>
	FORCEINLINE void DestructItem( T* Item )
	{
		if constexpr ( !bIsTriviallyDestructible<T> )
		{
			Item->~T();
		}
	}

	// Src から Dest（未初期化・重ならない）へ移動し、Src を破棄する
	template<typename T>
	void RelocateItems( T* Dest, T* Src, int32 Count );
}

#include "Memory.inl"
