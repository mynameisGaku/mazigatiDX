// SPDX-License-Identifier: MIT
#include "MaterialEditor.h"

#include "Library/DebugUI/Common/EditorCulture.h"

//=============================================================================
// マテリアルエディタの編集操作（選択・元に戻す・コピーと貼り付け）。描画は MaterialEditor.cpp
//=============================================================================
namespace
{
	constexpr int32 MaxHistory = 200; // 元に戻せる回数。

	// 履歴の定義へ入れ替える。消えたノードは選択から外す
	void RestoreDefinition( FMaterialEditorState& State, const FMaterialDefinition& Definition )
	{
		State.Definition = Definition;
		State.HistoryBaseline = Definition;
		State.bEditPending = false;
		State.MovingNode = -1;
		State.DragFromNode = -1;
		State.SelectedNodes.RemoveAll( [&]( int32 Id ) { return State.Definition.Graph.FindNode( Id ) == nullptr; } );
		State.SelectedNode = State.SelectedNodes.IsEmpty() ? -1 : State.SelectedNodes.Last();
		State.bDirty = State.Definition.ToJson() != State.SavedJson;
		NMaterialEditorUI::Recompile( State );
	}

	// 選んだノードだけの定義。選んでいないノードへの線は含めない
	FMaterialDefinition MakeSelectionDefinition( const FMaterialEditorState& State )
	{
		FMaterialDefinition Selection;
		Selection.Name = State.Definition.Name;
		Selection.Domain = State.Definition.Domain;
		Selection.Shading = State.Definition.Shading;
		for ( const FMaterialNode& Node : State.Definition.Graph.Nodes )
		{
			if ( !NMaterialEditorUI::IsNodeSelected( State, Node.Id ) )
			{
				continue;
			}
			FMaterialNode Copy = Node;
			for ( int32& Input : Copy.Inputs )
			{
				if ( !NMaterialEditorUI::IsNodeSelected( State, Input ) )
				{
					Input = -1;
				}
			}
			Selection.Graph.Nodes.Add( Copy );
		}
		return Selection;
	}

	// 左上が WorldPosition に来るように、ノードを新しい番号で足して選ぶ。足すノードどうしの線は保つ
	bool InsertNodes( FMaterialEditorState& State, const FMaterialGraph& Source, const ImVec2& WorldPosition )
	{
		if ( Source.Nodes.IsEmpty() )
		{
			return false;
		}
		FVector2 Min = Source.Nodes[0].Position;
		for ( const FMaterialNode& Node : Source.Nodes )
		{
			Min.x = NMath::Min( Min.x, Node.Position.x );
			Min.y = NMath::Min( Min.y, Node.Position.y );
		}
		FMaterialGraph& Graph = State.Definition.Graph;
		// 同じ場所へ続けて貼り付けても、前のノードに隠れないようにずらす
		constexpr float32 Step = 24.0f;
		FVector2 Offset( WorldPosition.x - Min.x, WorldPosition.y - Min.y );
		const auto IsCovering = [&]()
		{
			for ( const FMaterialNode& Node : Graph.Nodes )
			{
				if ( NMath::Abs( Node.Position.x - ( Source.Nodes[0].Position.x + Offset.x ) ) < 1.0f && NMath::Abs( Node.Position.y - ( Source.Nodes[0].Position.y + Offset.y ) ) < 1.0f )
				{
					return true;
				}
			}
			return false;
		};
		while ( IsCovering() )
		{
			Offset.x += Step;
			Offset.y += Step;
		}
		TArray<int32> AddedIds; // Source のノードと同じ順の、新しい番号。
		for ( const FMaterialNode& Node : Source.Nodes )
		{
			const int32 Id = Graph.AddNode( Node.Kind );
			FMaterialNode* const Added = Graph.FindNode( Id );
			*Added = Node;
			Added->Id = Id;
			Added->Position = FVector2( Node.Position.x + Offset.x, Node.Position.y + Offset.y );
			AddedIds.Add( Id );
		}
		for ( int32 Index = 0; Index < Source.Nodes.Num(); ++Index )
		{
			FMaterialNode* const Added = Graph.FindNode( AddedIds[Index] );
			for ( int32& Input : Added->Inputs )
			{
				int32 NewInput = -1;
				for ( int32 Other = 0; Other < Source.Nodes.Num(); ++Other )
				{
					if ( Input >= 0 && Source.Nodes[Other].Id == Input )
					{
						NewInput = AddedIds[Other];
					}
				}
				Input = NewInput;
			}
		}
		State.SelectedNodes = AddedIds;
		State.SelectedNode = AddedIds.Last();
		return true;
	}

	void SetMessage( FMaterialEditorState& State, const FString& Message, bool bError )
	{
		State.StatusMessage = Message;
		State.bStatusIsError = bError;
	}
}

// ---- 選択 ----------------------------------------------------------------------------------------
bool NMaterialEditorUI::IsNodeSelected( const FMaterialEditorState& State, int32 NodeId )
{
	return NodeId >= 0 && State.SelectedNodes.Contains( NodeId );
}

void NMaterialEditorUI::SelectNode( FMaterialEditorState& State, int32 NodeId )
{
	State.SelectedNodes.Reset();
	State.SelectedNode = NodeId;
	if ( NodeId >= 0 )
	{
		State.SelectedNodes.Add( NodeId );
	}
}

void NMaterialEditorUI::ToggleNodeSelection( FMaterialEditorState& State, int32 NodeId )
{
	if ( IsNodeSelected( State, NodeId ) )
	{
		State.SelectedNodes.Remove( NodeId );
		State.SelectedNode = State.SelectedNodes.IsEmpty() ? -1 : State.SelectedNodes.Last();
		return;
	}
	State.SelectedNodes.Add( NodeId );
	State.SelectedNode = NodeId;
}

void NMaterialEditorUI::SelectAllNodes( FMaterialEditorState& State )
{
	SelectNode( State, -1 );
	for ( const FMaterialNode& Node : State.Definition.Graph.Nodes )
	{
		State.SelectedNodes.Add( Node.Id );
		State.SelectedNode = Node.Id;
	}
}

// ---- 元に戻す ------------------------------------------------------------------------------------
void NMaterialEditorUI::ResetHistory( FMaterialEditorState& State )
{
	State.UndoHistory.Reset();
	State.RedoHistory.Reset();
	State.HistoryBaseline = State.Definition;
	State.SavedJson = State.Definition.ToJson();
	State.bEditPending = false;
}

void NMaterialEditorUI::CommitEdit( FMaterialEditorState& State )
{
	State.bEditPending = false;
	const FString Current = State.Definition.ToJson();
	State.bDirty = Current != State.SavedJson;
	// 線を外して同じ所へ戻したときなど、結果が変わらない操作は残さない
	if ( Current == State.HistoryBaseline.ToJson() )
	{
		return;
	}
	State.UndoHistory.Add( State.HistoryBaseline );
	if ( State.UndoHistory.Num() > MaxHistory )
	{
		State.UndoHistory.RemoveAt( 0 );
	}
	State.RedoHistory.Reset();
	State.HistoryBaseline = State.Definition;
}

bool NMaterialEditorUI::Undo( FMaterialEditorState& State )
{
	// 入力の直後にボタンで戻すときも、その入力を 1 つの編集として扱う
	if ( State.bEditPending )
	{
		CommitEdit( State );
	}
	if ( State.UndoHistory.IsEmpty() )
	{
		return false;
	}
	const FMaterialDefinition Previous = State.UndoHistory.Last();
	State.UndoHistory.Pop();
	State.RedoHistory.Add( State.Definition );
	RestoreDefinition( State, Previous );
	return true;
}

bool NMaterialEditorUI::Redo( FMaterialEditorState& State )
{
	if ( State.bEditPending )
	{
		CommitEdit( State );
	}
	if ( State.RedoHistory.IsEmpty() )
	{
		return false;
	}
	const FMaterialDefinition Next = State.RedoHistory.Last();
	State.RedoHistory.Pop();
	State.UndoHistory.Add( State.Definition );
	RestoreDefinition( State, Next );
	return true;
}

// ---- コピーと貼り付け ----------------------------------------------------------------------------
bool NMaterialEditorUI::CopySelectedNodes( FMaterialEditorState& State )
{
	const FMaterialDefinition Selection = MakeSelectionDefinition( State );
	if ( Selection.Graph.Nodes.IsEmpty() )
	{
		return false;
	}
	ImGui::SetClipboardText( *Selection.ToJson() );
	SetMessage( State, FString::Printf( NEditorCulture::Text( "%d 個のノードをコピーしました", "Copied %d node(s)" ), Selection.Graph.Nodes.Num() ), false );
	return true;
}

bool NMaterialEditorUI::PasteNodes( FMaterialEditorState& State, const ImVec2& WorldPosition )
{
	const char* const Clipboard = ImGui::GetClipboardText();
	FMaterialDefinition Source;
	if ( Clipboard == nullptr || !FMaterialDefinition::FromJson( FString( Clipboard ), Source ) || !InsertNodes( State, Source.Graph, WorldPosition ) )
	{
		SetMessage( State, NEditorCulture::Text( "クリップボードに、貼り付けられるノードがありません", "The clipboard has no nodes to paste" ), true );
		return false;
	}
	SetMessage( State, FString::Printf( NEditorCulture::Text( "%d 個のノードを貼り付けました", "Pasted %d node(s)" ), Source.Graph.Nodes.Num() ), false );
	return true;
}

bool NMaterialEditorUI::DuplicateSelectedNodes( FMaterialEditorState& State )
{
	constexpr float32 Distance = 30.0f; // 元のノードからのずれ。
	const FMaterialDefinition Selection = MakeSelectionDefinition( State );
	if ( Selection.Graph.Nodes.IsEmpty() )
	{
		return false;
	}
	FVector2 Min = Selection.Graph.Nodes[0].Position;
	for ( const FMaterialNode& Node : Selection.Graph.Nodes )
	{
		Min.x = NMath::Min( Min.x, Node.Position.x );
		Min.y = NMath::Min( Min.y, Node.Position.y );
	}
	return InsertNodes( State, Selection.Graph, ImVec2( Min.x + Distance, Min.y + Distance ) );
}

bool NMaterialEditorUI::DeleteSelectedNodes( FMaterialEditorState& State )
{
	bool bRemoved = false;
	for ( const int32 Id : State.SelectedNodes )
	{
		bRemoved = State.Definition.Graph.RemoveNode( Id ) || bRemoved;
	}
	SelectNode( State, -1 );
	return bRemoved;
}
