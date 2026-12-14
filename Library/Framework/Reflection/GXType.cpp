// SPDX-License-Identifier: MIT
#include "GXReflection.h"
#include "Library/Framework/Object/Object.h"
#include "Library/Framework/World/Runtime/WorldProperty.h"

FGXType::FGXType( EGXTypeKind InKind, const FString& InName, const FString& InParent, const FString& InDisplayName, const FString& InToolTip )
	: Kind( InKind ), Name( InName ), Parent( InParent ), DisplayName( InDisplayName.IsEmpty() ? InName : InDisplayName ), ToolTip( InToolTip )
{
}

void FGXType::AddEnumValue( const FString& InName, int32 Value, const FString& InDisplayName )
{
	EnumValues.Add( FGXEnumValue{ InName, Value, InDisplayName.IsEmpty() ? InName : InDisplayName } );
}

const FGXEnumValue* FGXType::FindEnumValue( int64 Value ) const
{
	return EnumValues.FindByPredicate( [Value]( const FGXEnumValue& Entry ) { return Entry.Value == Value; } );
}

const FGXProperty* FGXType::FindProperty( const FString& Path ) const
{
	const void* Address = nullptr; // 実体なしで型情報だけをたどる。
	return Resolve( Path, Address, false );
}

const FGXProperty* FGXType::Resolve( const FString& Path, const void*& Address, bool bWrite ) const
{
	const FGXType* Owner = this; // 各階層で、いま照合するメンバーを所有する型。
	int32 Start = 0; // 次に読むメンバー名の先頭。
	while ( Start < Path.Len() )
	{
		const int32 Dot = Path.Find( ".", ESearchCase::CaseSensitive, Start ); // 子項目への境界。
		const FString Part = Dot == INDEX_NONE ? Path.Mid( Start ) : Path.Mid( Start, Dot - Start ); // 保存時の名前で直接照合する。
		const FGXProperty* Field = nullptr; // 現在の型に見つからない場合は基底を順に調べる。
		while ( Owner )
		{
			Field = Owner->Properties.FindByPredicate( [&]( const FGXProperty& Entry ) { return Entry.Name == Part; } );
			if ( Field || !Owner->ParentType )
			{
				break;
			}
			if ( Address )
			{
				Address = Owner->Upcast( Address );
			}
			Owner = NGXReflection::FindType( *Owner->ParentType );
		}
		if ( !Field || ( bWrite && ( Field->bReadOnly || Field->bHidden ) ) )
		{
			return nullptr;
		}
		if ( Address )
		{
			Address = Field->Address( Address );
		}
		if ( Dot == INDEX_NONE )
		{
			return Field;
		}
		if ( !Field->bStruct )
		{
			return nullptr;
		}
		Owner = NGXReflection::FindType( *Field->MemberType );
		if ( !Owner || Owner->Kind != EGXTypeKind::Struct || Owner->Name != Field->TypeName )
		{
			return nullptr;
		}
		Start = Dot + 1;
	}
	return nullptr;
}

bool FGXType::ReadValue( const void* Instance, const FString& Path, FWorldProp& Out ) const
{
	const void* Address = Instance; // 型を確認した所有者から、指定された項目へ移動する。
	const FGXProperty* Field = Resolve( Path, Address, false ); // 構造体全体の読み出しには対応しない。
	if ( !Field || !Field->Read )
	{
		return false;
	}
	FWorldProp Value = Field->Read( Address, Path ); // 保存できない実体では元の出力を変更しない。
	if ( Value.Name.IsEmpty() )
	{
		return false;
	}
	Out = MoveTemp( Value );
	return true;
}

bool FGXType::GetEditableProperties( const CObject& Instance, TArray<FWorldProp>& Out ) const
{
	if ( !NativeType || *NativeType != typeid( Instance ) || Kind != EGXTypeKind::Class )
	{
		return false;
	}
	// 多重継承でも、基底部分ではなく型登録時のクラス全体のアドレスから読み始める。
	const void* Address = dynamic_cast<const void*>( AddressOf( Instance ) );
	TArray<FWorldProp> Values; // すべての項目を検査するまでは出力を変更しない。
	if ( !CollectValues( Address, FString(), Values ) )
	{
		return false;
	}
	Out = MoveTemp( Values );
	return true;
}

bool FGXType::CollectValues( const void* Instance, const FString& Prefix, TArray<FWorldProp>& Values ) const
{
	const FGXType* Owner = this; // 継承元へ移動するときは実体のアドレスも一緒に変換する。
	while ( Owner )
	{
		for ( const FGXProperty& Field : Owner->Properties )
		{
			// 派生側が同じ名前を使う場合は、代入時に選ばれる項目だけを保存する。
			if ( Field.bReadOnly || Field.bHidden || ( Owner != this && FindProperty( Field.Name ) != &Field ) )
			{
				continue;
			}
			const FString Path = Prefix + Field.Name; // 構造体の子は「親.子」の名前で保存する。
			const void* Address = Field.Address( Instance ); // 宣言元のメンバーポインターで求めた位置。
			if ( Field.bStruct )
			{
				const FGXType* Child = NGXReflection::FindType( *Field.MemberType ); // 同名の別の型は使用しない。
				if ( !Child || Child->Kind != EGXTypeKind::Struct || Child->Name != Field.TypeName || !Child->CollectValues( Address, Path + ".", Values ) )
				{
					return false;
				}
				continue;
			}
			FWorldProp Value = Field.Read( Address, Path ); // 保存時点の実値。宣言の初期値にも戻せるよう省略しない。
			FWorldProp Checked = Value; // 再生成時の補正で別の値になる場合は保存できない。
			if ( !NWorld::IsValidClassProp( Value ) || !NormalizeValue( Field, Checked ) || !NWorld::IsSameClassValue( Checked, Value ) )
			{
				return false;
			}
			Values.Add( MoveTemp( Value ) );
		}
		if ( !Owner->ParentType )
		{
			break;
		}
		Instance = Owner->Upcast( Instance );
		Owner = NGXReflection::FindType( *Owner->ParentType );
	}
	return true;
}

bool FGXType::NormalizeValue( const FGXProperty& Field, FWorldProp& Value )
{
	if ( Field.bEnum )
	{
		const FGXType* Enum = NGXReflection::FindType( *Field.MemberType ); // 無効な選択を数値範囲の端に丸めない。
		return Value.Type == EWorldPropType::Int && Enum && Enum->Kind == EGXTypeKind::Enum && Enum->Name == Field.TypeName && Enum->FindEnumValue( Value.IntValue );
	}
	return NWorldProperty::Normalize( Value, Field.Default.Type, Field.Min, Field.Max, Field.AssetType );
}

bool FGXType::WriteValue( void* Instance, const FWorldProp& Value ) const
{
	const void* Address = Instance; // 読み取りと同じ経路で、変更の許可も親から順に調べる。
	const FGXProperty* Field = Resolve( Value.Name, Address, true ); // 未登録の項目は実体を変更しない。
	if ( !Field || !Field->Write )
	{
		return false;
	}
	FWorldProp Checked = Value; // ワールドと呼び出し元の値をそのまま残す。
	if ( !NormalizeValue( *Field, Checked ) )
	{
		return false;
	}
	// 書き込み入口の実体は非 const、登録時に const メンバーも除いている。
	return Field->Write( const_cast<void*>( Address ), Checked );
}
