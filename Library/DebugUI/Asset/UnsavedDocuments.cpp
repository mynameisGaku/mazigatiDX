// SPDX-License-Identifier: MIT
#include "UnsavedDocuments.h"
#include "AssetTools.h"

namespace
{
	// AI の文書に対応するタブ。AI 以外の文書には使わない。
	EAIEditorTab GetAITab( EEditorDocument Kind )
	{
		if ( Kind == EEditorDocument::Blackboard )
		{
			return EAIEditorTab::Blackboard;
		}
		return Kind == EEditorDocument::StateMachine ? EAIEditorTab::StateMachine : EAIEditorTab::BehaviorTree;
	}
}

TArray<FUnsavedDocument> NDebugUI::CollectUnsavedDocuments( const FAssetToolsState& State )
{
	TArray<FUnsavedDocument> Documents; // 画面に並べる順。
	const auto Add = [&Documents]( bool bDirty, EEditorDocument Kind, const FString& SavePath )
	{
		if ( bDirty )
		{
			Documents.Add( FUnsavedDocument{ Kind, SavePath } );
		}
	};
	Add( State.WorldEditor.Session.Document.IsDirty(), EEditorDocument::World, State.WorldEditor.Session.FilePath );
	Add( State.SpriteSheet.Document.IsDirty(), EEditorDocument::SpriteSheet, State.SpriteSheet.FilePath );
	Add( State.ModelAnimation.Document.IsDirty(), EEditorDocument::ModelAnimation, State.ModelAnimation.FilePath );
	Add( State.EffectEditor.Document.IsDirty(), EEditorDocument::Effect, State.EffectEditor.FilePath );
	Add( State.MaterialEditor.bDirty, EEditorDocument::Material, State.MaterialEditor.FilePath );
	// サウンドは元のファイルを残し、保存欄で指定した先へ書き出す。
	Add( State.SoundEditor.bDirty, EEditorDocument::Sound, State.SoundEditor.SaveAsPath );
	Add( State.AIEditor.Blackboard.IsDirty(), EEditorDocument::Blackboard, State.AIEditor.BlackboardPath );
	Add( State.AIEditor.StateMachine.IsDirty(), EEditorDocument::StateMachine, State.AIEditor.StateMachinePath );
	Add( State.AIEditor.BehaviorTree.IsDirty(), EEditorDocument::BehaviorTree, State.AIEditor.BehaviorTreePath );
	return Documents;
}

bool NDebugUI::SaveUnsavedDocument( FAssetToolsState& State, EEditorDocument Kind )
{
	switch ( Kind )
	{
	case EEditorDocument::World: return SaveWorldFile( State.WorldEditor );
	case EEditorDocument::SpriteSheet: return SaveSpriteSheetFile( State.SpriteSheet );
	case EEditorDocument::ModelAnimation: return SaveModelAnimationFile( State.ModelAnimation );
	case EEditorDocument::Effect: return SaveEffectFile( State.EffectEditor );
	case EEditorDocument::Material: return NMaterialEditorUI::SaveMaterial( State.MaterialEditor, FString() );
	case EEditorDocument::Sound: return SaveSoundFile( State.SoundEditor );
	case EEditorDocument::Blackboard:
	case EEditorDocument::StateMachine:
	case EEditorDocument::BehaviorTree: return SaveAIEditorFile( State.AIEditor, GetAITab( Kind ) );
	}
	return false;
}

const FString& NDebugUI::GetDocumentStatus( const FAssetToolsState& State, EEditorDocument Kind )
{
	switch ( Kind )
	{
	case EEditorDocument::World: return State.WorldEditor.StatusMessage;
	case EEditorDocument::SpriteSheet: return State.SpriteSheet.StatusMessage;
	case EEditorDocument::ModelAnimation: return State.ModelAnimation.StatusMessage;
	case EEditorDocument::Effect: return State.EffectEditor.StatusMessage;
	case EEditorDocument::Material: return State.MaterialEditor.StatusMessage;
	case EEditorDocument::Sound: return State.SoundEditor.StatusMessage;
	default: return State.AIEditor.StatusMessage;
	}
}

void NDebugUI::ShowDocumentWindow( FAssetToolsState& State, EEditorDocument Kind )
{
	switch ( Kind )
	{
	case EEditorDocument::World: State.bShowWorldEditor = true; break;
	case EEditorDocument::SpriteSheet: State.bShowSpriteSheetEditor = true; break;
	case EEditorDocument::ModelAnimation: State.bShowModelAnimationEditor = true; break;
	case EEditorDocument::Effect: State.bShowEffectEditor = true; break;
	case EEditorDocument::Material: State.bShowMaterialEditor = true; break;
	case EEditorDocument::Sound: State.bShowSoundEditor = true; break;
	case EEditorDocument::Blackboard:
	case EEditorDocument::StateMachine:
	case EEditorDocument::BehaviorTree:
		State.bShowAIEditor = true;
		State.AIEditor.Tab = GetAITab( Kind );
		State.AIEditor.bSelectTabRequested = true;
		break;
	}
}
