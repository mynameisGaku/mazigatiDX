// SPDX-License-Identifier: MIT
#pragma once

#include "Library/Framework/World/Definition/WorldDefinition.h"

namespace NWorldProperty
{
	// 編集と生成の両方で型と範囲をそろえる。型の不一致や無効な数値では値を変更せず失敗する。
	bool Normalize( FWorldProp& Value, EWorldPropType Type, float64 Min, float64 Max );
}

#if !defined( MAZIGATI_LIVE_CLASS_DLL )
// クラスごとに、配置から書き込めるメンバーを静的に連結する。配置物自体には追加の領域を持たせない。
template<typename TOwner>
class TWorldProperty
{
	using FWrite = void ( * )( TOwner&, const FWorldProp& ); // 宣言元のクラスだけが書き込めるメンバーへの代入。
	using FApplyParent = void ( * )( TOwner&, const FWorldObject&, const FString& ); // 登録した親クラスのメンバーも同じ配置名で探す。

public:
	// ヘッダーで宣言したメンバーを型ごとの一覧に連結する。型自体の登録との前後関係を問わない。
	TWorldProperty( const char* InName, EWorldPropType InType, float64 InMin, float64 InMax, FWrite InWrite )
		: Name( InName ), Type( InType ), Min( InMin ), Max( InMax ), Write( InWrite ), Next( First )
	{
		First = this;
	}

	// アクターまたはスクリプトの登録に成功したときだけ親の処理をつなぐ。
	template<typename TParent>
	static void RegisterParent()
	{
		ApplyParent = []( TOwner& Instance, const FWorldObject& Definition, const FString& ClassName )
		{
			TWorldProperty<TParent>::Apply( Instance, Definition, ClassName );
		};
	}

	// 所有者へ渡す直前に一度だけ、登録済みの親から順に上書きする。未知の値と不正な値は読み飛ばす。
	static void Apply( TOwner& Instance, const FWorldObject& Definition, const FString& ClassName )
	{
		if ( !ApplyParent || Definition.ClassProperties.IsEmpty() )
		{
			return;
		}
		ApplyParent( Instance, Definition, ClassName );
		for ( const TWorldProperty* Field = First; Field; Field = Field->Next )
		{
			if ( const FWorldProp* Saved = Definition.FindClassProp( ClassName, Field->Name ) )
			{
				FWorldProp Value = *Saved; // ファイルの値は保ち、今回のインスタンスに渡す値だけを丸める。
				if ( NWorldProperty::Normalize( Value, Field->Type, Field->Min, Field->Max ) )
				{
					Field->Write( Instance, Value );
				}
			}
		}
	}

private:
	inline static const TWorldProperty* First = nullptr; // このクラスで宣言された項目の先頭。
	inline static FApplyParent ApplyParent = nullptr; // 未登録の型に達したら親の探索を止める。
	const FString Name; // 保存時のメンバー名。
	const EWorldPropType Type; // メンバーに対応する保存値の型。
	const float64 Min; // 整数または小数の下限。
	const float64 Max; // 整数または小数の上限。
	const FWrite Write; // 検査済みの値を代入する関数。
	const TWorldProperty* const Next; // 同じクラスで先に登録された項目。
};

// メンバー宣言の直後に、非公開メンバーへも安全に代入できる関数を一つだけ持たせる。
#define MAZIGATI_WORLD_PROPERTY( Owner, Member, Kind, Source, Low, High ) ; static void WriteWorldProperty_##Member( Owner& WorldInstance, const FWorldProp& WorldValue ) { WorldInstance.Member = static_cast<decltype( WorldInstance.Member )>( WorldValue.Source ); } inline static const TWorldProperty<Owner> WorldProperty_##Member{ #Member, EWorldPropType::Kind, Low, High, &WriteWorldProperty_##Member }
#else
// DLL はゲーム本体にある値を参照する。解放される DLL 内の関数を登録しない。
#define MAZIGATI_WORLD_PROPERTY( Owner, Member, Kind, Source, Low, High )
#endif

// 配置物ごとに変更できる真偽値を宣言する。
#define WORLD_BOOL( Owner, Member, Default ) bool Member = Default MAZIGATI_WORLD_PROPERTY( Owner, Member, Bool, bValue, 0, 0 )
// 配置物ごとに変更できる整数を宣言する。配置から読み込むときに上下限を適用する。
#define WORLD_INT( Owner, Member, Default, Low, High ) int32 Member = Default MAZIGATI_WORLD_PROPERTY( Owner, Member, Int, IntValue, Low, High )
// 配置物ごとに変更できる小数を宣言する。配置から読み込むときに上下限を適用する。
#define WORLD_FLOAT( Owner, Member, Default, Low, High ) float32 Member = static_cast<float32>( Default ) MAZIGATI_WORLD_PROPERTY( Owner, Member, Float, FloatValue, Low, High )
// 配置物ごとに変更できる三次元ベクトルを宣言する。
#define WORLD_VECTOR3( Owner, Member, X, Y, Z ) FVector3 Member{ static_cast<float32>( X ), static_cast<float32>( Y ), static_cast<float32>( Z ) } MAZIGATI_WORLD_PROPERTY( Owner, Member, Vector3, VectorValue, 0, 0 )
