// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Object/GameObject.h"
#include <typeinfo>

// 本体と DLL の両方に登録する型。実体、コンポーネント、描画命令の所有者は本体のまま。
struct FLiveGameClass
{
	static constexpr unsigned Version = 2; // 関数の型やこの表の配置を変更したら進める。
	const std::type_info* Type; // 登録したクラスそのもの。未登録の派生クラスには適用しない。
	const char* SourceFile; // 登録を記述した翻訳単位。保存監視の対象を絞るために使う。
	unsigned Size; // メンバーを含むクラスのサイズ。
	unsigned Alignment; // 配置に必要な境界。
	unsigned BaseSize; // ゲームオブジェクトまたはコンポーネントの基底部分のサイズ。
	void ( *Tick )( CObject&, float32 ); // 更新中だけ本体の物体または部品を借りる。
	void ( *Draw )( CGameObject&, FDrawContext& ); // ゲームオブジェクトの描画時だけ使う。
	bool ( *CanTick )( const CComponent&, ETickGroup ); // 部品だけが持つ更新順と有効状態の判定。
	const FLiveGameClass* Next; // 同じバイナリで登録された次の型。

	// 本体と各 DLL に一つずつ持つリスト。静的初期化後は読み取り専用。
	static const FLiveGameClass*& Head()
	{
		static const FLiveGameClass* First = nullptr; // 最後に登録した型。
		return First;
	}

	// ゲーム側の通常のメソッドを登録する。仮想呼び出しで旧版に戻らないよう型を明示する。
	template<typename T>
	static bool Register( const char* File )
	{
		constexpr bool bGameObject = bIsBaseOf<CGameObject, T> && !bIsSame<CGameObject, T>; // 物体には描画がある。
		constexpr bool bTickableComponent = bIsBaseOf<CComponent, T> && bIsBaseOf<ITickable, T>; // 自動更新される部品だけが対象。
		static_assert( !bIsAbstract<T> && ( bGameObject != bTickableComponent ), "Register a concrete CGameObject or a CComponent implementing ITickable" );
		static bool bRegistered = false; // 同じ型の二重登録でリストを循環させない。
		if ( bRegistered )
		{
			return false;
		}
		bRegistered = true;
		static const FLiveGameClass Entry = MakeEntry<T>( File ); // 型ごとに一つ。
		Head() = &Entry;
		return true;
	}

private:
	// 物体の描画と部品の更新条件は両立しない。対象にないメソッドを実体化しない。
	template<typename T>
	static FLiveGameClass MakeEntry( const char* File )
	{
		if constexpr ( bIsBaseOf<CComponent, T> )
		{
			return { &typeid( T ), File, sizeof( T ), alignof( T ), sizeof( CComponent ), &CallTick<T>, nullptr, &CanTickComponent<T>, Head() };
		}
		else
		{
			return { &typeid( T ), File, sizeof( T ), alignof( T ), sizeof( CGameObject ), &CallTick<T>, &CallDraw<T>, nullptr, Head() };
		}
	}

	// 更新順が異なるときは有効状態を問い合わせない。両方とも同じ世代の実装を呼ぶ。
	template<typename T>
	static bool CanTickComponent( const CComponent& Component, ETickGroup Group )
	{
		const T& Instance = static_cast<const T&>( Component ); // ITickable とは基底部分のアドレスが異なる場合がある。
		return Instance.T::GetTickGroup() == Group && Instance.T::IsTickable();
	}

	// 本体の型と完全一致した物体または部品だけを受け取る。
	template<typename T>
	static void CallTick( CObject& Object, float32 DeltaTime )
	{
		static_cast<T&>( Object ).T::Tick( DeltaTime );
	}

	// 記録先は本体が用意したものをそのまま使う。
	template<typename T>
	static void CallDraw( CGameObject& Object, FDrawContext& Commands )
	{
		static_cast<T&>( Object ).T::Draw( Commands );
	}
};

// ゲームの .cpp にクラスごとに一度置く。名前空間付きの型にも対応する。
#define MAZIGATI_LIVE_JOIN_INNER( A, B ) A##B
#define MAZIGATI_LIVE_JOIN( A, B ) MAZIGATI_LIVE_JOIN_INNER( A, B )
#define REGISTER_LIVE_GAME_CLASS( Type ) static const bool MAZIGATI_LIVE_JOIN( GRegisteredLiveClass, __LINE__ ) = FLiveGameClass::Register<Type>( __FILE__ );
