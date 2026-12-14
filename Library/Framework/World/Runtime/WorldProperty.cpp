// SPDX-License-Identifier: MIT
#include "WorldProperty.h"

#include "Library/Core/Collection/Map.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/Asset/Model/Import/ModelFormats.h"
#include "Library/Framework/Reflection/GXType.h"

const FWorldProp* NWorldProperty::FindLegacyActorProperty( const FWorldObject& Placement, const FGXType* Type, const FString& OldName, const FString& NewName )
{
	const auto* Legacy = Placement.FindClassProp( Placement.ActorClass, OldName ); // 既存の配置にだけ残っている旧名の候補。
	if ( !Legacy || Placement.FindClassProp( Placement.ActorClass, NewName ) || ( Type && Type->FindProperty( OldName ) ) )
	{
		return nullptr;
	}
	return Legacy;
}

const TArray<FString>& NWorldProperty::GetAssetExtensions( const FString& AssetType )
{
	if ( AssetType == "Model" )
	{
		// 編集中と実行中の描画方式は異なることがある。形状を含められる全形式を候補にする。
		static const TArray<FString> MeshFormats = []()
		{
			TArray<FString> Formats = NModelFormat::GetAllModelExtensions(); // 取り込み側の一覧は変えない。
			Formats.Remove( ".vmd" ); // モーション専用で、単体では面を持たない。
			return Formats;
		}();
		return MeshFormats;
	}
	// 読み込める音の形式は環境に依存する。設定の復元時は別環境で選んだ形式も許可する。
	static const TMap<FString, TArray<FString>> Extensions = []()
	{
		TMap<FString, TArray<FString>> Types; // 宣言する種類と、詳細欄で選べるファイル名の対応。
		Types.Add( "Texture", TArray<FString>{ ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".dds" } );
		Types.Add( "Sound", TArray<FString>{ ".wav", ".ogg", ".mp3", ".wma", ".aac", ".m4a", ".flac", ".opus", ".mp4" } );
		Types.Add( "World", TArray<FString>{ ".gxworld" } );
		Types.Add( "Effect", TArray<FString>{ ".gxeffect" } );
		Types.Add( "ModelAnimation", TArray<FString>{ ".gxmodelanim" } );
		Types.Add( "SpriteSheet", TArray<FString>{ ".gxsprite" } );
		Types.Add( "Blackboard", TArray<FString>{ ".gxblackboard" } );
		Types.Add( "StateMachine", TArray<FString>{ ".gxstate" } );
		Types.Add( "BehaviorTree", TArray<FString>{ ".gxbt" } );
		return Types;
	}();
	static const TArray<FString> Empty; // 不明な種類では全ファイルを候補にしない。
	const auto* Found = Extensions.Find( AssetType ); // 登録した種類だけを返す。
	return Found ? *Found : Empty;
}

bool NWorldProperty::Normalize( FWorldProp& Value, EWorldPropType Type, float64 Min, float64 Max, const FString& AssetType )
{
	if ( Value.Type != Type && !( Type == EWorldPropType::Float && Value.Type == EWorldPropType::Int ) )
	{
		return false;
	}
	switch ( Type )
	{
	case EWorldPropType::Asset:
	{
		const auto& Extensions = GetAssetExtensions( AssetType ); // 種類が変わった場合も別の素材として誤って読み込まない。
		return !Extensions.IsEmpty() && ( Value.StringValue.IsEmpty() || ( Extensions.ContainsByPredicate( [&]( const FString& Ext ) { return Value.StringValue.EndsWith( Ext, ESearchCase::IgnoreCase ); } ) && NWorld::IsValidClassProp( Value ) ) );
	}
	case EWorldPropType::Bool:
		return true;
	case EWorldPropType::Vector3:
		return NMath::IsFinite( Value.VectorValue.x ) && NMath::IsFinite( Value.VectorValue.y ) && NMath::IsFinite( Value.VectorValue.z );
	case EWorldPropType::Int:
	{
		if ( !( Min <= Max && Min >= TNumericLimits<int32>::Min() && Max <= TNumericLimits<int32>::Max() ) || static_cast<int32>( Min ) != Min || static_cast<int32>( Max ) != Max )
		{
			return false;
		}
		Value.IntValue = NMath::Clamp( Value.IntValue, static_cast<int64>( Min ), static_cast<int64>( Max ) );
		return true;
	}
	case EWorldPropType::Float:
	{
		const float64 Number = Value.Type == EWorldPropType::Int ? static_cast<float64>( Value.IntValue ) : Value.FloatValue; // JSON の整数表記も小数の入力として扱う。
		if ( !NMath::IsFinite( Number ) || !( Min <= Max && Min >= TNumericLimits<float32>::Lowest() && Max <= TNumericLimits<float32>::Max() ) )
		{
			return false;
		}
		Value.Type = EWorldPropType::Float;
		Value.FloatValue = static_cast<float32>( NMath::Clamp( Number, Min, Max ) );
		return true;
	}
	default:
		return false;
	}
}
