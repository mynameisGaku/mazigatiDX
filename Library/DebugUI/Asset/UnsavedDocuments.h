// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Collection/Array.h"
#include "Library/Core/Collection/String.h"
#include "Library/Core/Types/TypeDefinition.h"

struct FAssetToolsState;

// 変更を保存できる編集画面の文書。AI エディタはタブごとに別の文書を持つ。
enum class EEditorDocument : uint8
{
	World,
	SpriteSheet,
	ModelAnimation,
	Effect,
	Material,
	Sound,
	Blackboard,
	StateMachine,
	BehaviorTree,
};

// 保存していない変更がある文書。
struct FUnsavedDocument
{
	EEditorDocument Kind = EEditorDocument::World; // どの画面の文書か。
	FString SavePath; // 保存すると書き込む場所。空なら、その画面で名前を付けて保存する必要がある。
};

namespace NDebugUI
{
	// 保存していない変更がある文書を、閉じている画面の分も含めて集める。
	TArray<FUnsavedDocument> CollectUnsavedDocuments( const FAssetToolsState& State );
	// 文書を各画面の保存と同じ手順で保存する。保存先が無い・保存できないときは false。
	bool SaveUnsavedDocument( FAssetToolsState& State, EEditorDocument Kind );
	// その画面が直近に出した知らせ。保存できなかった理由の表示に使う。
	const FString& GetDocumentStatus( const FAssetToolsState& State, EEditorDocument Kind );
	// その文書の画面を開く。AI エディタは該当するタブを選ぶ。
	void ShowDocumentWindow( FAssetToolsState& State, EEditorDocument Kind );
}
