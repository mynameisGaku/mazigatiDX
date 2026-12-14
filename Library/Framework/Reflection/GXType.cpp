// SPDX-License-Identifier: MIT
#include "GXReflection.h"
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
	Out = Field->Read( Address, Path );
	return true;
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
	if ( Field->bEnum )
	{
		const FGXType* Enum = NGXReflection::FindType( *Field->MemberType ); // 無効な選択を数値範囲の端に丸めない。
		if ( Checked.Type != EWorldPropType::Int || !Enum || Enum->Kind != EGXTypeKind::Enum || Enum->Name != Field->TypeName || !Enum->FindEnumValue( Checked.IntValue ) )
		{
			return false;
		}
	}
	else if ( !NWorldProperty::Normalize( Checked, Field->Default.Type, Field->Min, Field->Max ) )
	{
		return false;
	}
	// 書き込み入口の実体は非 const、登録時に const メンバーも除いている。
	Field->Write( const_cast<void*>( Address ), Checked );
	return true;
}
