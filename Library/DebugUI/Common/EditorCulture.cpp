// SPDX-License-Identifier: MIT
#include "EditorCulture.h"

namespace
{
	// エディターの起動時に選択する。ゲーム内の従来の表示は英語のままにする。
	bool bJapanese = false;

	// 引数なしなら照会する。不正な言語はコマンド履歴で区別できるよう失敗を返す。
	bool ChangeCulture( FConsoleContext& Context, TOptional<FString> Language )
	{
		if ( Language.IsSet() && !NEditorCulture::Set( Language.GetValue() ) )
		{
			Context.Error( "culture: ja | en" );
			return false;
		}
		Context.Print( FString( "culture=" ) + NEditorCulture::Get() );
		return true;
	}
}

bool NEditorCulture::Set( const FString& Language )
{
	if ( Language.Equals( "ja", ESearchCase::IgnoreCase ) )
	{
		bJapanese = true;
	}
	else if ( Language.Equals( "en", ESearchCase::IgnoreCase ) )
	{
		bJapanese = false;
	}
	else
	{
		return false;
	}
	return true;
}

const char* NEditorCulture::Get()
{
	return bJapanese ? "ja" : "en";
}

const char* NEditorCulture::Text( const char* Japanese, const char* English )
{
	return bJapanese ? Japanese : English;
}

TArray<FConsoleRegistration> NEditorCulture::RegisterCommands( FConsoleRegistry& Registry )
{
	TArray<FConsoleRegistration> Commands; // 入力候補にも両言語を表示し、他のコマンドの構文には影響させない。
	Commands.Add( Registry.Add( "culture", "ja | en", []( FConsoleContext& Context, TOptional<FString> Language ) { return ChangeCulture( Context, Language ); }, { "language" } ) );
	Commands.Add( Registry.Add( "culture=ja", "日本語", []( FConsoleContext& Context ) { return ChangeCulture( Context, TOptional<FString>( FString( "ja" ) ) ); } ) );
	Commands.Add( Registry.Add( "culture=en", "English", []( FConsoleContext& Context ) { return ChangeCulture( Context, TOptional<FString>( FString( "en" ) ) ); } ) );
	return Commands;
}
