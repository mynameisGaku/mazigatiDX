// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Thread/GameThread.h"
#include "Library/Core/Types/Utility.h"
#include "Library/Framework/Asset/AssetRef.h"
#include "Library/Framework/Reflection/GXEnumValue.h"
#include "Library/Framework/Reflection/GXProperty.h"
#include "Library/Framework/Reflection/GXTypeKind.h"

class CObject;
struct FGXType;

namespace NGXReflection
{
	// C++ の参照型ごとに、設定時にパスだけを保持するか、実体も読み込むかを決める。
	template<typename T> inline constexpr bool bIsAssetRef = false;
	template<typename T> inline constexpr bool bIsAssetRef<TAssetRef<T>> = true;
	template<typename T> inline constexpr bool bIsSharedAsset = false;
	template<typename T> inline constexpr bool bIsSharedAsset<TSharedPtr<T>> = true;

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
	// 公開した親を指定すると、基底部分への変換も登録される。登録は本体だけが行う。
	template<typename T, typename TParent = void>
	bool Register( FGXType&& Type );
#endif
}

// 一つのクラス、構造体、列挙型の宣言。ゲーム本体への登録後は読み取り専用で共有する。
struct FGXType
{
	EGXTypeKind Kind; // 元の宣言の種類。
	FString Name; // 名前空間を含む C++ の型名。
	FString Parent; // 最初の基底クラスの型名。継承がなければ空。
	FString DisplayName; // エディターで使用する名前。
	FString ToolTip; // 型の補足。
	TArray<FGXProperty> Properties; // この型自身に宣言されたメンバー。
	TArray<FGXEnumValue> EnumValues; // 宣言順の列挙子。

	// 生成された型情報の入れ物を作る。表示名を省略すると型名を使う。
	FGXType( EGXTypeKind InKind, const FString& InName, const FString& InParent, const FString& InDisplayName, const FString& InToolTip );

	// 指定の整数を持つ列挙子を探す。未定義の値では nullptr を返す。
	const FGXEnumValue* FindEnumValue( int64 Value ) const;

	// 親や入れ子の構造体を含めてメンバーを探す。未知の名前や不正な経路では nullptr を返す。
	const FGXProperty* FindProperty( const FString& Path ) const;

	// 配置から復元できる全項目を読み取る。実体の型が違うか、再設定で値が変わる場合は出力を変えずに失敗する。
	bool GetEditableProperties( const CObject& Instance, TArray<FWorldProp>& Out ) const;

	// 生成された列挙子の情報を追加する。列挙値は連続していなくてもよい。
	void AddEnumValue( const FString& InName, int32 Value, const FString& InDisplayName );

	// 生成されたメンバー情報を追加する。アドレスは C++ のメンバーポインターから求める。
	template<typename TOwner, typename TMember>
	void AddProperty( const FString& InName, const FString& TypeName, const FWorldProp& Default, float64 Min, float64 Max, const FString& InDisplayName, const FString& Category, const FString& InToolTip, float64 Step, bool bReadOnly, bool bHidden, TMember TOwner::* Member, const FString& AssetType = FString() )
	{
		constexpr bool bAsset = NGXReflection::bIsAssetRef<TMember> || NGXReflection::bIsSharedAsset<TMember>; // 保存形式はどちらもアセットのパス。
		static_assert( bIsOneOf<TMember, bool, int32, float32, FVector3> || bIsEnum<TMember> || bAsset, "Unsupported GX property type" );
		auto& Field = AddMember( InName, TypeName, InDisplayName, Category, InToolTip, bReadOnly, bHidden, Member ); // 変換処理は実際の C++ 型に合わせる。
		Field.Default = Default;
		Field.Min = Min;
		Field.Max = Max;
		Field.Step = Step;
		Field.bEnum = bIsEnum<TMember>;
		Field.AssetType = AssetType;
		Field.Read = []( const void* Address, const FString& Path )
		{
			const auto& Value = *static_cast<const TMember*>( Address ); // メンバーへの参照は呼び出し中だけ保持する。
			if constexpr ( bIsSame<TMember, bool> )
			{
				return FWorldProp::MakeBool( Path, Value );
			}
			else if constexpr ( bIsSame<TMember, float32> )
			{
				return FWorldProp::MakeFloat( Path, Value );
			}
			else if constexpr ( bIsSame<TMember, FVector3> )
			{
				return FWorldProp::MakeVector3( Path, Value );
			}
			else if constexpr ( NGXReflection::bIsAssetRef<TMember> )
			{
				return FWorldProp::MakeAsset( Path, Value.GetPath() );
			}
			else if constexpr ( NGXReflection::bIsSharedAsset<TMember> )
			{
				GAME_THREAD_ONLY( FWorldProp() );
				const FString AssetPath = NAssetRef::GetPath( Value ); // ファイルに対応しない実体を空の参照に変えない。
				return Value && AssetPath.IsEmpty() ? FWorldProp() : FWorldProp::MakeAsset( Path, AssetPath );
			}
			else
			{
				return FWorldProp::MakeInt( Path, static_cast<int64>( Value ) );
			}
		};
		Field.Write = []( void* Address, const FWorldProp& Value )
		{
			auto& Target = *static_cast<TMember*>( Address ); // 書き込み先の型と数値の範囲は呼び出し前に照合済み。
			if constexpr ( bIsSame<TMember, bool> )
			{
				Target = Value.bValue;
			}
			else if constexpr ( bIsSame<TMember, float32> )
			{
				Target = static_cast<float32>( Value.FloatValue );
			}
			else if constexpr ( bIsSame<TMember, FVector3> )
			{
				Target = Value.VectorValue;
			}
			else if constexpr ( NGXReflection::bIsAssetRef<TMember> )
			{
				Target = TMember( Value.StringValue );
			}
			else if constexpr ( NGXReflection::bIsSharedAsset<TMember> )
			{
				GAME_THREAD_ONLY( false );
				if ( Value.StringValue.IsEmpty() )
				{
					Target.Reset();
					return true;
				}
				auto Loaded = NAssetRef::Load<typename TMember::ElementType>( Value.StringValue ); // 読めることを確認してから置き換える。
				if ( !Loaded )
				{
					return false;
				}
				Target = MoveTemp( Loaded );
			}
			else
			{
				Target = static_cast<TMember>( Value.IntValue );
			}
			return true;
		};
		constexpr auto Expected = bIsSame<TMember, bool> ? EWorldPropType::Bool : bIsSame<TMember, float32> ? EWorldPropType::Float : bIsSame<TMember, FVector3> ? EWorldPropType::Vector3 : bAsset ? EWorldPropType::Asset : EWorldPropType::Int; // 生成した記述と実体の一致を確かめる。
		bValid &= Expected == Default.Type && InName == Default.Name;
		bValid &= bAsset == !AssetType.IsEmpty();
	}

	// 構造体を入れ子の項目として追加する。子の構造体の登録順には依存しない。
	template<typename TOwner, typename TMember>
	void AddStruct( const FString& InName, const FString& TypeName, const FString& InDisplayName, const FString& Category, const FString& InToolTip, bool bReadOnly, bool bHidden, TMember TOwner::* Member )
	{
		AddMember( InName, TypeName, InDisplayName, Category, InToolTip, bReadOnly, bHidden, Member ).bStruct = true;
	}

	// 指定された型が一致したときだけ値を読み取る。構造体そのものは子項目ごとに読む。
	template<typename T>
	bool GetProperty( const T& Instance, const FString& Path, FWorldProp& Out ) const
	{
		return NativeType && *NativeType == typeid( T ) && ReadValue( AddressOf( Instance ), Path, Out );
	}

	// 指定された型が一致したときだけ値を設定する。書き込みが禁止された経路は拒否する。
	template<typename T>
	bool SetProperty( T& Instance, const FWorldProp& Value ) const
	{
		return NativeType && *NativeType == typeid( T ) && WriteValue( AddressOf( Instance ), Value );
	}

private:
#if !defined( MAZIGATI_LIVE_CLASS_DLL )
	template<typename T, typename TParent>
	friend bool NGXReflection::Register( FGXType&& Type );
#endif
	const std::type_info* NativeType = nullptr; // 読み書きの入口で照合する型。
	const std::type_info* ParentType = nullptr; // 基底部分の実際の型。
	const void* ( *Upcast )( const void* ) = nullptr; // 多重継承でも基底への変換をコンパイラーに任せる。
	bool bValid = true; // メンバー宣言に矛盾があった型は公開しない。

	// 説明と取得方法を同時に保存する。宣言元とメンバーの両方を実際の型で記録する。
	template<typename TOwner, typename TMember>
	FGXProperty& AddMember( const FString& InName, const FString& TypeName, const FString& InDisplayName, const FString& Category, const FString& InToolTip, bool bReadOnly, bool bHidden, TMember TOwner::* Member )
	{
		static_assert( !bIsConst<TMember>, "Use ReadOnly for non-editable GX properties" );
		bValid &= Member != nullptr && !Properties.ContainsByPredicate( [&]( const FGXProperty& Existing ) { return Existing.Name == InName; } );
		FGXProperty& Field = Properties.EmplaceGetRef(); // 構造体と通常の項目で共通の表示情報。
		Field.Name = InName;
		Field.TypeName = TypeName;
		Field.DisplayName = InDisplayName.IsEmpty() ? InName : InDisplayName;
		Field.Category = Category;
		Field.ToolTip = InToolTip;
		Field.bReadOnly = bReadOnly;
		Field.bHidden = bHidden;
		Field.OwnerType = &typeid( TOwner );
		Field.MemberType = &typeid( TMember );
		Field.Address = [Member]( const void* Instance ) -> const void*
		{
			return AddressOf( static_cast<const TOwner*>( Instance )->*Member );
		};
		return Field;
	}

	// 登録時にメンバーの所有者と C++ の型を照合する。名前や型の重複時は偽。
	bool Publish( const std::type_info& Native, bool bEnum );

	// 名前をたどる。実体を渡したときは末端のメンバーのアドレスも求める。
	const FGXProperty* Resolve( const FString& Path, const void*& Address, bool bWrite ) const;

	// 型を確認した実体から入力名の値を取り出す。見つからない場合は偽。
	bool ReadValue( const void* Instance, const FString& Path, FWorldProp& Out ) const;

	// 型に対応する実体から継承元と入れ子をたどる。無効な値があれば途中で中断する。
	bool CollectValues( const void* Instance, const FString& Prefix, TArray<FWorldProp>& Values ) const;

	// 代入と保存で共通の型と範囲を検査する。数値は宣言した範囲に収め、不明な列挙値は拒否する。
	static bool NormalizeValue( const FGXProperty& Field, FWorldProp& Value );

	// 型を確認した実体を書き換える。変更禁止、型の不一致、不正な列挙値は偽。
	bool WriteValue( void* Instance, const FWorldProp& Value ) const;
};
