// SPDX-License-Identifier: MIT
#include "WorldAssetUse.h"

TArray<FWorldAssetUse> NWorld::FindAssetUses( const FWorldDefinition& Definition, const FString& AssetPath )
{
	TArray<FWorldAssetUse> Uses;
	if ( AssetPath.IsEmpty() )
	{
		return Uses;
	}
	const FString Target = NormalizeAssetPath( AssetPath );
	for ( const FWorldObject& Object : Definition.Objects )
	{
		const auto Check = [&]( const FString& Path, const FString& Component, int32 Slot = INDEX_NONE )
		{
			if ( !Path.IsEmpty() && NormalizeAssetPath( Path ) == Target )
			{
				FWorldAssetUse Use;
				Use.ObjectId = Object.Id;
				Use.ObjectName = Object.Name;
				Use.Component = Slot == INDEX_NONE ? Component : FString::Printf( "%s[%d]", *Component, Slot );
				Uses.Add( Use );
			}
		};
		// 同じ文字列でも説明文は参照に含めず、型付きのアセットだけを項目名付きで返す。
		for ( const FWorldProp& Value : Object.Props )
		{
			if ( Value.Type == EWorldPropType::Asset )
			{
				Check( Value.StringValue, Value.Name );
			}
		}
		for ( const auto& [ClassName, Values] : Object.ClassProperties )
		{
			for ( const FWorldProp& Value : Values )
			{
				if ( Value.Type == EWorldPropType::Asset )
				{
					Check( Value.StringValue, ClassName + "." + Value.Name );
				}
			}
		}
		if ( Object.Model.IsSet() )
		{
			Check( Object.Model.GetValue().Path, "Model" );
			Check( Object.Model.GetValue().Animations, "Model animations" );
			const auto& Materials = Object.Model->MaterialAssets; // 別個体の同じモデルでも、この配置で指定した材質だけを含める。
			for ( int32 Slot = 0; Slot < Materials.Num(); ++Slot )
			{
				Check( Materials[Slot], "Model.MaterialAssets", Slot );
			}
		}
		if ( Object.Mesh )
		{
			const auto& Materials = Object.Mesh->Materials; // 同じ材質を複数の番号で使う場合も各番号を返す。
			for ( int32 Slot = 0; Slot < Materials.Num(); ++Slot )
			{
				Check( Materials[Slot].MaterialAsset, "Mesh.Materials", Slot );
			}
		}
		if ( Object.Billboard.IsSet() )
		{
			Check( Object.Billboard.GetValue().Texture, "Billboard" );
		}
		if ( Object.Sound.IsSet() )
		{
			Check( Object.Sound.GetValue().Path, "Sound" );
		}
		if ( Object.Effect.IsSet() )
		{
			Check( Object.Effect.GetValue().Path, "Effect" );
		}
		if ( Object.Collider.IsSet() )
		{
			Check( Object.Collider.GetValue().Mesh, "Collider mesh" );
		}
		if ( Object.Prefab.IsSet() )
		{
			Check( Object.Prefab.GetValue().Path, "Prefab" );
		}
	}
	return Uses;
}
