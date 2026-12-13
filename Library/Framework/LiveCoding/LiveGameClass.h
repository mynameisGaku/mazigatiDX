// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Framework/Scene/Scene.h"
#include <typeinfo>

// 本体と DLL の両方に登録する型。実体、コンポーネント、描画命令の所有者は本体のまま。
struct FLiveGameClass
{
	static constexpr unsigned Version = 3; // 関数の型やこの表の配置を変更したら進める。
	const std::type_info* Type; // 登録したクラスそのもの。未登録の派生クラスには適用しない。
	const char* SourceFile; // 登録を記述した翻訳単位。保存監視の対象を絞るために使う。
	unsigned Size; // メンバーを含むクラスのサイズ。
	unsigned Alignment; // 配置に必要な境界。
	unsigned BaseSize; // 物体、部品またはシーンの基底部分のサイズ。
	void ( *Tick )( CObject&, float32 ); // 更新中だけ本体のインスタンスを借りる。
	void ( *Draw )( CGameObject&, FDrawContext& ); // ゲームオブジェクトの描画時だけ使う。
	bool ( *CanTick )( const CComponent&, ETickGroup ); // 部品だけが持つ更新順と有効状態の判定。
	void ( *DrawScene )( CScene& ); // 物体の描画が終わった後、シーンの手前の表示を描く。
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
		constexpr bool bScene = bIsBaseOf<CScene, T> && !bIsSame<CScene, T>; // シーンは物体を束ねる更新と描画を持つ。
		static_assert( !bIsAbstract<T> && ( bGameObject + bTickableComponent + bScene == 1 ), "Register a concrete game object, tickable component or scene" );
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
	// 型の種類に合う呼び出しだけを用意する。生成や終了処理は本体に残す。
	template<typename T>
	static FLiveGameClass MakeEntry( const char* File )
	{
		if constexpr ( bIsBaseOf<CScene, T> )
		{
			return { &typeid( T ), File, sizeof( T ), alignof( T ), sizeof( CScene ), &CallSceneTick<T>, nullptr, nullptr, &CallSceneDraw<T>, Head() };
		}
		else if constexpr ( bIsBaseOf<CComponent, T> )
		{
			return { &typeid( T ), File, sizeof( T ), alignof( T ), sizeof( CComponent ), &CallTick<T>, nullptr, &CanTickComponent<T>, nullptr, Head() };
		}
		else
		{
			return { &typeid( T ), File, sizeof( T ), alignof( T ), sizeof( CGameObject ), &CallTick<T>, &CallDraw<T>, nullptr, nullptr, Head() };
		}
	}

	// シーン全体の更新順は本体に任せ、ゲーム側の処理だけを置き換える。
	template<typename T>
	static void CallSceneTick( CObject& Scene, float32 DeltaTime )
	{
		static_cast<T&>( Scene ).T::OnTick( DeltaTime );
	}

	// 通常の OnDraw と同じシーン、同じ描画先を使う。
	template<typename T>
	static void CallSceneDraw( CScene& Scene )
	{
		static_cast<T&>( Scene ).T::OnDraw();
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
