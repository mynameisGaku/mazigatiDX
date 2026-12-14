// SPDX-License-Identifier: MIT
#include "WorldRegeneration.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Framework/World/Definition/WorldValidate.h"

namespace
{
	constexpr const char* GenerationKey = "GXWorldGeneration"; // ワールド保存と操作履歴の両方に含める追加情報。

	// 保存される JSON を比較する。既存のバイト列ハッシュと 64 ビットの FNV-1a を組み合わせ、形状を二重保存しない。
	uint64 Digest( const NlohmannJson& Value )
	{
		const auto Bytes = Value.dump(); // キー順を固定した保存形式の文字列。
		uint64 Hash = 14695981039346656037ull; // FNV-1a の初期値。
		for ( const unsigned char Byte : Bytes )
		{
			Hash = ( Hash ^ Byte ) * 1099511628211ull;
		}
		return Hash ^ ( static_cast<uint64>( HashBytes( Bytes.data(), Bytes.size() ) ) << 32 );
	}

	// 未知の形式や途中で切れた比較表を、生成物のない空のワールドとして扱わない。
	bool ReadHistory( const FWorldDefinition& World, TMap<int32, uint64>& History )
	{
		const auto It = World.Extra.find( GenerationKey ); // 既存のユーザーデータには自動で履歴を付けない。
		if ( It == World.Extra.end() || !It->is_object() || It->size() != 3 || !It->contains( "Version" ) || ( *It )["Version"] != 1 || !It->contains( "Actors" ) || !It->contains( "Check" ) )
		{
			return false;
		}
		const auto& Actors = ( *It )["Actors"]; // アクター番号と生成時の比較値。
		const auto& Check = ( *It )["Check"]; // 編集対象の消失や追加による表の破損を検出する。
		if ( !Actors.is_object() || !Check.is_number_unsigned() )
		{
			return false;
		}
		for ( auto Entry = Actors.begin(); Entry != Actors.end(); ++Entry )
		{
			const FString Key = NJson::FromJsonString( Entry.key() ); // 小数や符号付きなど同じ番号の別表記は受け付けない。
			const auto Id = Key.TryParseInt(); // 削除済みの配置の番号も次の発行番号より小さい。
			if ( !Id.IsSet() || *Id <= WorldNoId || *Id >= World.NextId || FString::FromInt( *Id ) != Key || !Entry->is_number_unsigned() )
			{
				return false;
			}
			History.Add( static_cast<int32>( *Id ), Entry->get<uint64>() );
		}
		return Check.get<uint64>() == Digest( Actors );
	}

	// 削除済みの番号も残し、次回以降に手で消した配置が復活することを防ぐ。
	void WriteHistory( FWorldDefinition& World, const TMap<int32, uint64>& History )
	{
		NlohmannJson Actors = NlohmannJson::object(); // 番号順が変わっても同一内容の表になる。
		for ( const auto& [Id, Hash] : History )
		{
			Actors[NJson::ToJsonString( FString::FromInt( Id ) )] = Hash;
		}
		auto& Data = World.Extra[GenerationKey] = NlohmannJson::object(); // この機能以外の項目は元のまま保つ。
		Data["Version"] = 1;
		Data["Check"] = Digest( Actors );
		Data["Actors"] = MoveTemp( Actors );
	}

	// 検証を通った定義だけで比較する。発行番号の巻き戻りと上限への到達も拒否する。
	bool IsUsable( const FWorldDefinition& World )
	{
		if ( World.Version != WorldFormatVersion || World.NextId <= WorldNoId || World.NextId >= TNumericLimits<int32>::Max() || !( World.Extra.is_null() || World.Extra.is_object() ) )
		{
			return false;
		}
		for ( const auto& Object : World.Objects )
		{
			if ( Object.Id >= World.NextId )
			{
				return false;
			}
		}
		return !NWorld::HasErrors( NWorld::ValidateWorld( World, nullptr ) );
	}

	// 編集履歴と同じ公開の保存経路を使い、並べ替えの影響を受けないよう配置単位で比較する。
	TMap<int32, uint64> Fingerprints( const FWorldDefinition& World )
	{
		const auto Json = World.ToJson(); // 設定と現在の順序は比較対象外。
		TMap<int32, uint64> Result; // 配置の固有番号から比較値を引く。
		for ( const auto& Object : Json.at( "Objects" ) )
		{
			Result.Add( Object.at( "Id" ).get<int32>(), Digest( Object ) );
		}
		return Result;
	}
}

bool NWorldEdit::StartGenerated( const FWorldDefinition& Initial, FWorldDefinition& Out )
{
	if ( Initial.Extra.contains( GenerationKey ) || !IsUsable( Initial ) )
	{
		return false;
	}
	FWorldDefinition Copy = Initial; // 初期配置と編集用の複製を独立させる。
	WriteHistory( Copy, Fingerprints( Initial ) );
	Out = MoveTemp( Copy );
	return true;
}

bool NWorldEdit::IsGenerated( const FWorldDefinition& Current )
{
	TMap<int32, uint64> History; // 形式と比較表の整合性を確認する。
	return ReadHistory( Current, History );
}

bool NWorldEdit::Regenerate( const FWorldDefinition& Current, const FWorldDefinition& Fresh, FWorldDefinition& Out, FWorldRegenerationReport& Report, FString& OutError )
{
	TMap<int32, uint64> History; // 最後にコードから取り込んだ配置のみを追跡する。
	if ( !ReadHistory( Current, History ) || !IsUsable( Current ) || !IsUsable( Fresh ) )
	{
		OutError = "生成履歴、編集中のワールド、または生成元の配置が無効です。";
		return false;
	}
	FWorldRegenerationReport Changes; // 参照の検証を通った場合だけ呼び出し元へ渡す。
	const auto Before = Fingerprints( Current ); // 手編集後の値。
	const auto After = Fingerprints( Fresh ); // 新たにコードが生成した値。
	FWorldDefinition Result = Current; // 照明、衝突設定、未知の項目、手動の並び順を保つ。
	Result.NextId = NMath::Max( Current.NextId, Fresh.NextId );
	Result.Objects.Reset();
	for ( const FWorldObject& Item : Current.Objects )
	{
		const uint64* Previous = History.Find( Item.Id ); // 履歴にない配置は手動追加なので置き換えない。
		const uint64* Next = After.Find( Item.Id ); // 生成元から消えた場合は空。
		if ( !Previous && Next )
		{
			OutError = FString::Printf( "手動配置と生成元の番号 %d が重複しています。", Item.Id );
			return false;
		}
		if ( !Previous || *Previous != Before[Item.Id] )
		{
			Result.Objects.Add( Item );
			++Changes.Preserved;
		}
		else if ( !Next )
		{
			History.Remove( Item.Id );
			++Changes.Removed;
		}
		else if ( *Next != *Previous )
		{
			Result.Objects.Add( *Fresh.FindObject( Item.Id ) );
			History.Add( Item.Id, *Next );
			++Changes.Updated;
		}
		else
		{
			Result.Objects.Add( Item );
		}
	}
	for ( const FWorldObject& Item : Fresh.Objects )
	{
		if ( Before.Contains( Item.Id ) )
		{
			continue;
		}
		if ( History.Contains( Item.Id ) )
		{
			++Changes.Preserved; // 手で消した配置は生成元が更新されても復活させない。
			continue;
		}
		Result.Objects.Add( Item );
		History.Add( Item.Id, After[Item.Id] );
		++Changes.Added;
	}
	if ( !IsUsable( Result ) )
	{
		OutError = "手編集を維持すると親子関係や配置先への参照が壊れるため、更新できません。";
		return false;
	}
	WriteHistory( Result, History );
	Out = MoveTemp( Result );
	Report = Changes;
	OutError = FString();
	return true;
}
