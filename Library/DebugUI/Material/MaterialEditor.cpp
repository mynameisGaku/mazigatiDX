// SPDX-License-Identifier: MIT
#include "MaterialEditor.h"
#include "MaterialLink.h"
#include "MaterialNodeText.h"

#include "Library/Core/File/File.h"
#include "Library/Core/Interfaces/Render/IDrawExecutor.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/DebugUI/Asset/AssetCreation.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "Library/DebugUI/Common/TextureField.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialCompiler.h"
#include "Library/Platform/System/FileSystem.h"

namespace
{
	constexpr float NodeWidth = 180.0f;
	constexpr float HeaderHeight = 24.0f;
	constexpr float RowHeight = 20.0f;
	constexpr float PinHitRadius = 9.0f;

	int32 NumRows( const FMaterialNode& Node )
	{
		return NMath::Max( 1, NMaterialNodes::GetInfo( Node.Kind ).NumPins );
	}

	ImVec2 NodeSize( int32 Rows )
	{
		return ImVec2( NodeWidth, HeaderHeight + RowHeight * static_cast<float>( Rows ) + 6.0f );
	}

	ImVec2 InputPinPosition( const FMaterialNode& Node, int32 Pin )
	{
		return ImVec2( Node.Position.x, Node.Position.y + HeaderHeight + RowHeight * ( static_cast<float>( Pin ) + 0.5f ) );
	}

	ImVec2 OutputPinPosition( const FMaterialNode& Node )
	{
		return ImVec2( Node.Position.x + NodeWidth, Node.Position.y + HeaderHeight + RowHeight * 0.5f );
	}

	ImU32 CategoryColor( const char* Category )
	{
		const FString Name( Category );
		if ( Name == "Values" )
		{
			return IM_COL32( 62, 96, 160, 255 );
		}
		if ( Name == "Inputs" )
		{
			return IM_COL32( 54, 128, 86, 255 );
		}
		if ( Name == "Utility" )
		{
			return IM_COL32( 160, 106, 52, 255 );
		}
		if ( Name == "Substrate" )
		{
			return IM_COL32( 128, 74, 160, 255 );
		}
		return IM_COL32( 86, 88, 100, 255 );
	}

	// ノードの見出し: 種類の名前と、名前のあるもの（パラメーターなど）は、その名前
	FString NodeTitle( const FMaterialNode& Node )
	{
		FString Title = NMaterialNodes::GetInfo( Node.Kind ).Name;
		if ( !Node.Name.IsEmpty() )
		{
			Title += " : " + Node.Name;
		}
		return Title;
	}

	// 型ごとの色。ピンと線で同じ色を使う
	ImU32 TypeColor( EMaterialValueType Type )
	{
		switch ( Type )
		{
		case EMaterialValueType::Float:
			return IM_COL32( 160, 215, 130, 255 );
		case EMaterialValueType::Float2:
			return IM_COL32( 90, 200, 230, 255 );
		case EMaterialValueType::Float3:
			return IM_COL32( 245, 200, 85, 255 );
		case EMaterialValueType::Float4:
			return IM_COL32( 240, 135, 165, 255 );
		case EMaterialValueType::Slab:
			return IM_COL32( 185, 140, 245, 255 );
		default:
			return IM_COL32( 170, 175, 190, 255 );
		}
	}

	ImU32 ExpectColor( EMaterialPinExpect Expect )
	{
		switch ( Expect )
		{
		case EMaterialPinExpect::Float:
			return TypeColor( EMaterialValueType::Float );
		case EMaterialPinExpect::Float2:
			return TypeColor( EMaterialValueType::Float2 );
		case EMaterialPinExpect::Float3:
			return TypeColor( EMaterialValueType::Float3 );
		case EMaterialPinExpect::Slab:
			return TypeColor( EMaterialValueType::Slab );
		default:
			return IM_COL32( 170, 175, 190, 255 );
		}
	}

	const char* ExpectLabel( EMaterialPinExpect Expect )
	{
		switch ( Expect )
		{
		case EMaterialPinExpect::Float:
			return "Float";
		case EMaterialPinExpect::Float2:
			return "Float2";
		case EMaterialPinExpect::Float3:
			return "Float3";
		case EMaterialPinExpect::Slab:
			return "Slab";
		default:
			return NEditorCulture::Text( "数かベクトル", "number or vector" );
		}
	}

	ImU32 WithAlpha( ImU32 Color, uint32 Alpha )
	{
		return ( Color & ~IM_COL32_A_MASK ) | ( Alpha << IM_COL32_A_SHIFT );
	}

	bool IsDiagnosed( const TArray<FMaterialDiagnostic>& Diagnostics, int32 NodeId, EMaterialSeverity Severity )
	{
		for ( int32 Index = 0; Index < Diagnostics.Num(); ++Index )
		{
			if ( Diagnostics[Index].NodeId == NodeId && Diagnostics[Index].Severity == Severity )
			{
				return true;
			}
		}
		return false;
	}

	void SetStatus( FMaterialEditorState& State, const FString& Message, bool bError )
	{
		State.StatusMessage = Message;
		State.bStatusIsError = bError;
	}

	bool IsReadOnlyPath( const FString& Path )
	{
		return Path.StartsWith( "Engine:" ) || Path.StartsWith( "engine:" ) || Path.StartsWith( "ENGINE:" );
	}

	void MarkChanged( FMaterialEditorState& State )
	{
		State.bDirty = true;
		State.bEditPending = true;
		NMaterialEditorUI::Recompile( State );
	}

	// 分類の見出し。色分けや検索に使う Category は、英語のまま変えない
	const char* CategoryLabel( const char* Category )
	{
		const FString Name( Category );
		if ( Name == "Values" )
		{
			return NEditorCulture::Text( "値", "Values" );
		}
		if ( Name == "Inputs" )
		{
			return NEditorCulture::Text( "入力", "Inputs" );
		}
		if ( Name == "Math" )
		{
			return NEditorCulture::Text( "計算", "Math" );
		}
		if ( Name == "Utility" )
		{
			return NEditorCulture::Text( "補助", "Utility" );
		}
		return Category;
	}

	const char* SeverityLabel( EMaterialSeverity Severity )
	{
		switch ( Severity )
		{
		case EMaterialSeverity::Error:
			return NEditorCulture::Text( "エラー", "Error" );
		case EMaterialSeverity::Warning:
			return NEditorCulture::Text( "注意", "Warning" );
		default:
			return NEditorCulture::Text( "知らせ", "Info" );
		}
	}

	// 検索の文字（大文字小文字は区別しない）に合うか
	bool MatchesSearch( const char* Name, const char* Search )
	{
		return Search[0] == '\0' || FString( Name ).Contains( FString( Search ), ESearchCase::IgnoreCase );
	}

	// 型 Source の値をつなげる、最初の入力のピン。無ければ -1
	int32 FindLinkPin( const FMaterialNodeInfo& Info, EMaterialValueType Source )
	{
		for ( int32 Pin = 0; Pin < Info.NumPins; ++Pin )
		{
			if ( NMaterialLink::GetRefusal( Source, Info.Pins[Pin].Expect ) == nullptr )
			{
				return Pin;
			}
		}
		return -1;
	}

	// ノードの一覧（分類ごと）。選ばれたら、種類を返す。LinkSource があれば、その型の値をつなげるノードだけを出す
	template<size_t SearchSize>
	bool DrawPalette( const FMaterialEditorState& State, char ( &Search )[SearchSize], const EMaterialValueType* LinkSource, EMaterialNodeKind& OutKind )
	{
		const auto IsListed = [&]( const FMaterialNodeInfo& Info, const char* Category )
		{
			return FString( Info.Category ) == Category && NMaterialNodes::IsAvailable( Info.Kind, State.Definition.Domain ) && ( MatchesSearch( Info.Name, Search ) || MatchesSearch( NMaterialEditorUI::GetNodeText( Info.Kind ).JapaneseName, Search ) )
				   && ( LinkSource == nullptr || FindLinkPin( Info, *LinkSource ) >= 0 );
		};
		ImGui::SetNextItemWidth( -FLT_MIN );
		ImGui::InputTextWithHint( "##search", NEditorCulture::Text( "ノードを検索", "search nodes" ), Search, SearchSize );
		bool bPicked = false;
		const char* Categories[] = { "Values", "Inputs", "Math", "Utility", "Substrate" };
		for ( const char* Category : Categories )
		{
			bool bAny = false;
			for ( int32 Index = 0; Index < static_cast<int32>( EMaterialNodeKind::Count ) && !bAny; ++Index )
			{
				bAny = IsListed( NMaterialNodes::GetInfo( static_cast<EMaterialNodeKind>( Index ) ), Category );
			}
			if ( !bAny )
			{
				continue;
			}
			ImGui::PushStyleColor( ImGuiCol_Text, CategoryColor( Category ) );
			const bool bOpen = ImGui::TreeNodeEx( Category, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth, "%s", CategoryLabel( Category ) );
			ImGui::PopStyleColor();
			if ( !bOpen )
			{
				continue;
			}
			for ( int32 Index = 0; Index < static_cast<int32>( EMaterialNodeKind::Count ); ++Index )
			{
				const FMaterialNodeInfo& Info = NMaterialNodes::GetInfo( static_cast<EMaterialNodeKind>( Index ) );
				if ( !IsListed( Info, Category ) )
				{
					continue;
				}
				if ( ImGui::Selectable( Info.Name ) )
				{
					OutKind = Info.Kind;
					bPicked = true;
				}
				const FMaterialNodeText NodeText = NMaterialEditorUI::GetNodeText( Info.Kind );
				ImGui::SetItemTooltip( "%s\n%s", NEditorCulture::Text( NodeText.JapaneseName, Info.Name ), NodeText.Description );
				ImGui::SameLine();
				ImGui::TextDisabled( "%s", NEditorCulture::Text( NodeText.JapaneseName, "" ) );
			}
			ImGui::TreePop();
		}
		return bPicked;
	}

	// 1 つのノードの、最初の名前・値
	FString UniqueName( const FMaterialEditorState& State, const char* Base )
	{
		for ( int32 Number = 1; Number < 1000; ++Number )
		{
			const FString Candidate = FString::Printf( "%s%d", Base, Number );
			bool bUsed = false;
			for ( int32 Index = 0; Index < State.Definition.Graph.Nodes.Num(); ++Index )
			{
				bUsed = bUsed || State.Definition.Graph.Nodes[Index].Name == Candidate;
			}
			if ( !bUsed )
			{
				return Candidate;
			}
		}
		return FString( Base );
	}
}

// ---- 操作 ----------------------------------------------------------------------------------------
namespace
{
	// 既定の画像を読み込む。同じ画像は読み直さない。見つからなかった画像は、次に呼ばれたときに探し直す
	void LoadPreviewTextures( FMaterialEditorState& State )
	{
		CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
		if ( !State.Material || Assets == nullptr )
		{
			return;
		}
		TArray<FMaterialEditorState::FPreviewTexture> Wanted;
		const TArray<FMaterialTextureSlot> Slots = State.Material->GetProgram().Textures;
		for ( const FMaterialTextureSlot& Slot : Slots )
		{
			if ( Slot.Source != EMaterialTextureSource::Parameter )
			{
				continue;
			}
			FMaterialEditorState::FPreviewTexture Texture;
			Texture.Name = Slot.Name;
			Texture.Path = Slot.DefaultPath;
			Texture.MipMode = Slot.MipMode;
			for ( const FMaterialEditorState::FPreviewTexture& Loaded : State.PreviewTextures )
			{
				Texture.bLoaded = Texture.bLoaded || ( Loaded.bLoaded && Loaded.Name == Texture.Name && Loaded.Path == Texture.Path && Loaded.MipMode == Texture.MipMode );
			}
			if ( !Texture.bLoaded )
			{
				TSharedPtr<CTexture> Image;
				if ( !Texture.Path.IsEmpty() && Assets->ResolvePath( Texture.Path ).IsSet() )
				{
					Image = Texture.MipMode == ETextureMipMode::LinearData ? Assets->LoadTextureData( Texture.Path ) : Assets->LoadTexture( Texture.Path );
				}
				State.Material->SetTexture( Texture.Name, Image ); // 読めなければ、前の画像も外す。
				Texture.bLoaded = Image.IsValid();
			}
			Wanted.Add( Texture );
		}
		State.PreviewTextures = Wanted;
	}
}

void NMaterialEditorUI::Recompile( FMaterialEditorState& State )
{
	if ( State.Material )
	{
		State.Material->Reload( State.Definition );
	}
	else
	{
		State.Material = CMaterial::Create( State.Definition );
		State.PreviewTextures.Empty();
	}
	LoadPreviewTextures( State );
	State.Diagnostics = State.Material->GetDiagnostics();
}

FMaterialDefinition NMaterialEditorUI::MakeInitialDefinition( EMaterialDomain Domain, EMaterialShading Shading )
{
	FMaterialDefinition Definition; // 未接続の出力は指定した陰影方式の既定値になる。
	Definition.Name = "NewMaterial";
	Definition.Domain = Domain;
	Definition.Shading = Shading;
	return Definition;
}

void NMaterialEditorUI::NewMaterial( FMaterialEditorState& State, EMaterialDomain Domain, EMaterialShading Shading )
{
	State.Definition = MakeInitialDefinition( Domain, Shading );
	State.bInitialized = true;
	State.OpenSelection.Empty();
	State.Material.Reset();
	State.FilePath.Empty();
	State.SaveAsPath.Empty(); // 新規作成後に直前のファイルを上書きしない。
	SelectNode( State, -1 );
	State.MovingNode = -1;
	State.DragFromNode = -1;
	State.View = FNodeGraphView();
	State.bDirty = false;
	ResetHistory( State );
	Recompile( State );
	SetStatus( State, NEditorCulture::Text( "新しいマテリアルを作成しました", "New material" ), false );
}

bool NMaterialEditorUI::OpenMaterial( FMaterialEditorState& State, const FString& Path )
{
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	const TOptional<FString> Resolved = Assets != nullptr ? Assets->ResolvePath( Path ) : TOptional<FString>();
	TArray<uint8> Bytes;
	if ( !Resolved.IsSet() || !NFile::ReadAllBytes( Resolved.GetValue(), Bytes ) )
	{
		SetStatus( State, FString::Printf( NEditorCulture::Text( "「%s」を読み込めません", "Cannot read '%s'" ), *Path ), true );
		return false;
	}
	int32 Start = 0;
	if ( Bytes.Num() >= 3 && Bytes[0] == 0xEF && Bytes[1] == 0xBB && Bytes[2] == 0xBF )
	{
		Start = 3;
	}
	TArray<char> Chars;
	for ( int32 Index = Start; Index < Bytes.Num(); ++Index )
	{
		Chars.Add( static_cast<char>( Bytes[Index] ) );
	}
	Chars.Add( '\0' );
	FMaterialDefinition Loaded;
	FString Error;
	if ( !FMaterialDefinition::FromJson( FString( Chars.GetData() ), Loaded, &Error ) )
	{
		SetStatus( State, FString::Printf( NEditorCulture::Text( "「%s」はマテリアルとして読み込めません: %s", "'%s' is not a material: %s" ), *Path, *Error ), true );
		return false;
	}
	// 位置が決まっていない（ノード同士が重なる）か、画面の外（負）にあるときは、並べ直す
	bool bStacked = false;
	bool bNegative = false;
	for ( int32 Index = 0; Index < Loaded.Graph.Nodes.Num(); ++Index )
	{
		const FMaterialNode& Node = Loaded.Graph.Nodes[Index];
		bNegative = bNegative || Node.Position.x < 0.0f || Node.Position.y < 0.0f;
		for ( int32 Other = 0; Other < Index; ++Other )
		{
			const FMaterialNode& Previous = Loaded.Graph.Nodes[Other];
			const bool bSeparatedX = Node.Position.x + NodeWidth <= Previous.Position.x || Previous.Position.x + NodeWidth <= Node.Position.x;
			const bool bSeparatedY = Node.Position.y + NodeSize( NumRows( Node ) ).y <= Previous.Position.y || Previous.Position.y + NodeSize( NumRows( Previous ) ).y <= Node.Position.y;
			bStacked = bStacked || ( !bSeparatedX && !bSeparatedY );
		}
	}
	State.Definition = Loaded;
	State.bInitialized = true; // ブラウザーから初めて開いた文書を初回描画で初期化し直さない。
	State.OpenSelection = Path;
	if ( bStacked || bNegative )
	{
		ArrangeNodes( State );
	}
	State.Material.Reset();
	State.FilePath = Path;
	State.SaveAsPath = Path;
	SelectNode( State, -1 );
	State.MovingNode = -1;
	State.DragFromNode = -1;
	State.View = FNodeGraphView();
	State.bDirty = false;
	ResetHistory( State );
	State.View.bFitted = false;
	Recompile( State );
	SetStatus( State, FString( NEditorCulture::Text( "マテリアルを開きました: ", "Opened " ) ) + Path, false );
	return true;
}

bool NMaterialEditorUI::SaveMaterial( FMaterialEditorState& State, const FString& InPath )
{
	const FString Path = InPath.IsEmpty() ? State.FilePath : InPath;
	if ( Path.IsEmpty() )
	{
		SetStatus( State, NEditorCulture::Text( "ファイル名を入力して「名前を付けて保存」を押してください", "Enter a file name (Save as)" ), true );
		return false;
	}
	if ( IsReadOnlyPath( Path ) )
	{
		SetStatus( State, FString::Printf( NEditorCulture::Text( "「%s」は組み込みの読み取り専用です。「名前を付けて保存」を使ってください", "'%s' is built in and read-only: use Save as" ), *Path ), true );
		return false;
	}
	if ( !Path.EndsWith( ".gxmaterial", ESearchCase::IgnoreCase ) )
	{
		SetStatus( State, NEditorCulture::Text( "ファイル名の最後は .gxmaterial にしてください", "The file name must end with .gxmaterial" ), true );
		return false;
	}
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	if ( Assets == nullptr )
	{
		SetStatus( State, NEditorCulture::Text( "アセットを管理する機能が動いていません", "The asset system is not available" ), true );
		return false;
	}
	FString SavedPath; // 保存に成功した場合だけ編集先を更新する。
	FString Error; // 名前やディスクへの書き込みで失敗した理由。
	if ( !NAssetCreation::SaveDocument( Assets->GetRootDirectory(), EAssetBrowserKind::Material, Path, State.FilePath, State.Definition.ToJson(), SavedPath, Error ) )
	{
		SetStatus( State, Error, true );
		return false;
	}
	State.FilePath = SavedPath;
	State.SaveAsPath = SavedPath;
	State.bDirty = false;
	State.SavedJson = State.Definition.ToJson();
	State.LastScanTime = -100.0;
	SetStatus( State, FString( NEditorCulture::Text( "マテリアルを保存しました: ", "Saved " ) ) + SavedPath, false );
	return true;
}

int32 NMaterialEditorUI::AddNodeWithDefaults( FMaterialEditorState& State, EMaterialNodeKind Kind, const ImVec2& WorldPosition )
{
	FMaterialGraph& Graph = State.Definition.Graph;
	const int32 Id = Graph.AddNode( Kind, FString(), FVector4( 0.0f, 0.0f, 0.0f, 0.0f ), FVector2( WorldPosition.x, WorldPosition.y ) );
	FMaterialNode* Node = Graph.FindNode( Id );
	switch ( Kind )
	{
	case EMaterialNodeKind::Constant:
		Node->Value = FVector4( 0.5f, 0.5f, 0.5f, 1.0f );
		break;
	case EMaterialNodeKind::ScalarParameter:
		Node->Name = UniqueName( State, "Scalar" );
		Node->Value = FVector4( 1.0f, 0.0f, 0.0f, 0.0f );
		break;
	case EMaterialNodeKind::VectorParameter:
		Node->Name = UniqueName( State, "Color" );
		Node->Value = FVector4( 1.0f, 1.0f, 1.0f, 1.0f );
		Node->bColor = true;
		break;
	case EMaterialNodeKind::ParameterCollectionScalar:
	case EMaterialNodeKind::ParameterCollectionVector:
		Node->ParameterCollection = "Collection";
		Node->Name = "Value";
		break;
	case EMaterialNodeKind::TextureSample:
	case EMaterialNodeKind::TextureSampleTiled:
		Node->Name = UniqueName( State, "Texture" );
		break;
	case EMaterialNodeKind::Mask:
		Node->Name = "xyz";
		break;
	case EMaterialNodeKind::Panner:
		Node->Value = FVector4( 0.1f, 0.0f, 0.0f, 0.0f );
		break;
	case EMaterialNodeKind::Tiling:
		Node->Value = FVector4( 1.0f, 1.0f, 0.0f, 0.0f );
		break;
	default:
		break;
	}
	return Id;
}

void NMaterialEditorUI::ArrangeNodes( FMaterialEditorState& State )
{
	FMaterialGraph& Graph = State.Definition.Graph;
	const int32 Count = Graph.Nodes.Num();
	TArray<int32> Level;
	Level.SetNum( Count, -1 );
	auto IndexOf = [&]( int32 Id )
	{
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			if ( Graph.Nodes[Index].Id == Id )
			{
				return Index;
			}
		}
		return -1;
	};
	// 出力へつながるノードが、段 0。そこへ入るノードは、1 つ左の段、と、行き着くまで繰り返す
	for ( int32 Index = 0; Index < Graph.Outputs.Num(); ++Index )
	{
		const int32 Node = IndexOf( Graph.Outputs[Index].SourceNode );
		if ( Node >= 0 )
		{
			Level[Node] = 0;
		}
	}
	for ( int32 Round = 0; Round < Count; ++Round )
	{
		bool bChanged = false;
		for ( int32 Index = 0; Index < Count; ++Index )
		{
			if ( Level[Index] < 0 )
			{
				continue;
			}
			for ( int32 Pin = 0; Pin < Graph.Nodes[Index].Inputs.Num(); ++Pin )
			{
				const int32 Source = IndexOf( Graph.Nodes[Index].Inputs[Pin] );
				if ( Source >= 0 && Level[Source] < Level[Index] + 1 && Level[Index] + 1 <= Count )
				{
					Level[Source] = Level[Index] + 1;
					bChanged = true;
				}
			}
		}
		if ( !bChanged )
		{
			break;
		}
	}
	int32 MaxLevel = 0;
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		MaxLevel = NMath::Max( MaxLevel, Level[Index] );
	}
	// つながらないノードは、いちばん左の、さらに左へ
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		if ( Level[Index] < 0 )
		{
			Level[Index] = MaxLevel + 1;
		}
	}
	TArray<float32> Heights;
	Heights.SetNum( MaxLevel + 2, 0.0f );
	for ( int32 Index = 0; Index < Count; ++Index )
	{
		FMaterialNode& Node = Graph.Nodes[Index];
		const int32 Column = Level[Index];
		Node.Position = FVector2( 24.0f + static_cast<float32>( MaxLevel + 1 - Column ) * ( NodeWidth + 44.0f ), 24.0f + Heights[Column] );
		Heights[Column] += NodeSize( NumRows( Node ) ).y + 24.0f;
	}
	State.bDirty = true;
	State.bEditPending = true;
	State.View.bFitted = false;
}

// ---- 描画 ----------------------------------------------------------------------------------------
namespace
{
	// すべてのノードが占める範囲（左上と右下）。ノードが無ければ、原点
	void MeasureNodes( const FMaterialGraph& Graph, ImVec2& OutMin, ImVec2& OutMax )
	{
		OutMin = ImVec2( 0.0f, 0.0f );
		OutMax = ImVec2( 0.0f, 0.0f );
		for ( int32 Index = 0; Index < Graph.Nodes.Num(); ++Index )
		{
			const FMaterialNode& Node = Graph.Nodes[Index];
			const ImVec2 Size = NodeSize( NumRows( Node ) );
			OutMin.x = Index == 0 ? Node.Position.x : NMath::Min( OutMin.x, Node.Position.x );
			OutMin.y = Index == 0 ? Node.Position.y : NMath::Min( OutMin.y, Node.Position.y );
			OutMax.x = Index == 0 ? Node.Position.x + Size.x : NMath::Max( OutMax.x, Node.Position.x + Size.x );
			OutMax.y = Index == 0 ? Node.Position.y + Size.y : NMath::Max( OutMax.y, Node.Position.y + Size.y );
		}
	}

	// 「Result」の左上。いちばん右のノードの、さらに右
	ImVec2 GetResultPosition( const FMaterialGraph& Graph )
	{
		ImVec2 Min;
		ImVec2 Max;
		MeasureNodes( Graph, Min, Max );
		return ImVec2( NMath::Max( Max.x, 0.0f ) + 90.0f, NMath::Min( Min.y, 0.0f ) );
	}

	// すべてのノードと「Result」が見えるように、表示を合わせる（ノードの位置は変えない）
	void FrameAllNodes( FMaterialEditorState& State )
	{
		const FMaterialGraph& Graph = State.Definition.Graph;
		const TArray<FMaterialOutputPin> OutputPins = NMaterialNodes::GetOutputPins( State.Definition.Domain, State.Definition.Shading );
		const ImVec2 ResultMin = GetResultPosition( Graph );
		const ImVec2 ResultSize = NodeSize( NMath::Max( 1, OutputPins.Num() ) );
		ImVec2 Min;
		ImVec2 Max;
		MeasureNodes( Graph, Min, Max );
		if ( Graph.Nodes.IsEmpty() )
		{
			Min = ResultMin;
		}
		Min.y = NMath::Min( Min.y, ResultMin.y );
		Max.x = ResultMin.x + ResultSize.x;
		Max.y = NMath::Max( Max.y, ResultMin.y + ResultSize.y );
		State.View.bFrameRequested = true;
		State.View.FrameMin = Min;
		State.View.FrameSize = ImVec2( Max.x - Min.x, Max.y - Min.y );
	}

	// 選んだすべてのノードが見えるように、表示を合わせる。選んでいなければ、全体
	void FrameSelectedNodes( FMaterialEditorState& State )
	{
		FMaterialGraph Selected; // 範囲を測るためだけの写し。
		for ( const FMaterialNode& Node : State.Definition.Graph.Nodes )
		{
			if ( NMaterialEditorUI::IsNodeSelected( State, Node.Id ) )
			{
				Selected.Nodes.Add( Node );
			}
		}
		if ( Selected.Nodes.IsEmpty() )
		{
			FrameAllNodes( State );
			return;
		}
		ImVec2 Min;
		ImVec2 Max;
		MeasureNodes( Selected, Min, Max );
		State.View.bFrameRequested = true;
		State.View.FrameMin = Min;
		State.View.FrameSize = ImVec2( Max.x - Min.x, Max.y - Min.y );
	}

	// 左の一覧から足す。選んだノードの右隣（選んでいなければ、画面の中央）の、ほかのノードと重ならない位置へ置く。番号を返す
	int32 AddNodeAtFreePosition( FMaterialEditorState& State, EMaterialNodeKind Kind )
	{
		constexpr float Gap = 24.0f; // ノードどうしの、上下の間。
		const FMaterialNode* Selected = State.Definition.Graph.FindNode( State.SelectedNode );
		const ImVec2 Wanted = Selected != nullptr ? ImVec2( Selected->Position.x + NodeWidth + 44.0f, Selected->Position.y ) : State.CanvasCenterWorld;
		const int32 Id = NMaterialEditorUI::AddNodeWithDefaults( State, Kind, Wanted );
		FMaterialGraph& Graph = State.Definition.Graph;
		FMaterialNode* Added = Graph.FindNode( Id );
		const ImVec2 Size = NodeSize( NumRows( *Added ) );
		// 重なる相手の下へずらす。下へしか動かないので、同じ相手に 2 度は当たらず、ノードの数だけ調べれば終わる
		for ( int32 Pass = 0; Pass < Graph.Nodes.Num(); ++Pass )
		{
			bool bMoved = false;
			for ( int32 Index = 0; Index < Graph.Nodes.Num(); ++Index )
			{
				const FMaterialNode& Other = Graph.Nodes[Index];
				const ImVec2 OtherSize = NodeSize( NumRows( Other ) );
				const bool bOverlapsX = Added->Position.x < Other.Position.x + OtherSize.x && Other.Position.x < Added->Position.x + Size.x;
				const bool bOverlapsY = Added->Position.y < Other.Position.y + OtherSize.y + Gap && Other.Position.y < Added->Position.y + Size.y + Gap;
				if ( Other.Id != Id && bOverlapsX && bOverlapsY )
				{
					Added->Position.y = Other.Position.y + OtherSize.y + Gap;
					bMoved = true;
				}
			}
			if ( !bMoved )
			{
				break;
			}
		}
		// 画面の外へ置いたときは、見える所まで動かす
		const bool bVisible = Added->Position.x >= State.CanvasVisibleMin.x && Added->Position.y >= State.CanvasVisibleMin.y && Added->Position.x + Size.x <= State.CanvasVisibleMax.x && Added->Position.y + Size.y <= State.CanvasVisibleMax.y;
		if ( !bVisible )
		{
			State.View.bCenterRequested = true;
			State.View.CenterWorld = ImVec2( Added->Position.x + Size.x * 0.5f, Added->Position.y + Size.y * 0.5f );
		}
		return Id;
	}

	// グラフ。変更したら true
	bool DrawGraph( FMaterialEditorState& State, float Height )
	{
		FMaterialGraph& Graph = State.Definition.Graph;
		const TArray<FMaterialOutputPin> OutputPins = NMaterialNodes::GetOutputPins( State.Definition.Domain, State.Definition.Shading );
		bool bChanged = false;

		// 全体の大きさと、Result の位置
		ImVec2 NodesMin;
		ImVec2 NodesMax;
		MeasureNodes( Graph, NodesMin, NodesMax );
		const ImVec2 ResultMin = GetResultPosition( Graph );
		const ImVec2 ResultSize = NodeSize( NMath::Max( 1, OutputPins.Num() ) );
		// グラフ全体の大きさ（原点から）。編集のたびに合わせ直すと、画面が勝手に動くので、合わせたあとは、そのときの大きさのまま（New / Open / Arrange で合わせ直す）
		const ImVec2 MeasuredContent( ResultMin.x + ResultSize.x + 60.0f, NMath::Max( NodesMax.y, ResultMin.y + ResultSize.y ) + 60.0f );
		const ImVec2 Content = State.View.bFitted ? State.View.FittedContent : MeasuredContent;

		FNodeGraphCanvas Canvas;
		State.View.bPanBlocked = State.bPanBlocked;
		if ( !Canvas.Begin( "##materialgraph", State.View, ImVec2( 0.0f, Height ), Content ) )
		{
			return false;
		}
		const ImVec2 Mouse = ImGui::GetMousePos();
		const float Zoom = Canvas.GetZoom();
		State.CanvasCenterWorld = Canvas.ToWorld( ImVec2( ImGui::GetWindowPos().x + ImGui::GetWindowSize().x * 0.5f, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y * 0.5f ) );
		State.PasteWorld = Canvas.IsHovered() ? Canvas.ToWorld( Mouse ) : State.CanvasCenterWorld;
		State.CanvasVisibleMin = Canvas.ToWorld( ImGui::GetWindowPos() );
		State.CanvasVisibleMax = Canvas.ToWorld( ImVec2( ImGui::GetWindowPos().x + ImGui::GetWindowSize().x, ImGui::GetWindowPos().y + ImGui::GetWindowSize().y ) );
		auto ScreenDistance = [&]( const ImVec2& World )
		{
			const ImVec2 Screen = Canvas.ToScreen( World );
			const float DX = Screen.x - Mouse.x;
			const float DY = Screen.y - Mouse.y;
			return NMath::Sqrt( DX * DX + DY * DY );
		};
		auto InsideNode = [&]( const ImVec2& WorldMin, const ImVec2& WorldSize )
		{
			const ImVec2 A = Canvas.ToScreen( WorldMin );
			const ImVec2 B = Canvas.ToScreen( ImVec2( WorldMin.x + WorldSize.x, WorldMin.y + WorldSize.y ) );
			return Canvas.IsHovered() && Mouse.x >= A.x && Mouse.x <= B.x && Mouse.y >= A.y && Mouse.y <= B.y;
		};

		// 何の上にマウスがあるか（ピンが、ノードの本体より先）
		int32 HoverOutputNode = -1;
		int32 HoverInputNode = -1;
		int32 HoverInputPin = -1;
		int32 HoverResultPin = -1;
		int32 HoverBodyNode = -1;
		for ( int32 Index = Graph.Nodes.Num() - 1; Index >= 0; --Index )
		{
			const FMaterialNode& Node = Graph.Nodes[Index];
			if ( Canvas.IsHovered() && ScreenDistance( OutputPinPosition( Node ) ) < PinHitRadius )
			{
				HoverOutputNode = Node.Id;
			}
			for ( int32 Pin = 0; Pin < Node.Inputs.Num(); ++Pin )
			{
				if ( Canvas.IsHovered() && ScreenDistance( InputPinPosition( Node, Pin ) ) < PinHitRadius )
				{
					HoverInputNode = Node.Id;
					HoverInputPin = Pin;
				}
			}
			if ( HoverBodyNode < 0 && InsideNode( ImVec2( Node.Position.x, Node.Position.y ), NodeSize( NumRows( Node ) ) ) )
			{
				HoverBodyNode = Node.Id;
			}
		}
		for ( int32 Pin = 0; Pin < OutputPins.Num(); ++Pin )
		{
			if ( Canvas.IsHovered() && ScreenDistance( ImVec2( ResultMin.x, ResultMin.y + HeaderHeight + RowHeight * ( static_cast<float>( Pin ) + 0.5f ) ) ) < PinHitRadius )
			{
				HoverResultPin = Pin;
			}
		}
		const bool bOverPin = HoverOutputNode >= 0 || HoverInputNode >= 0 || HoverResultPin >= 0;

		const TMap<int32, EMaterialValueType> ValueTypes = NMaterialLink::ResolveTypes( Graph );
		const auto TypeOf = [&]( int32 NodeId )
		{
			const EMaterialValueType* Type = ValueTypes.Find( NodeId );
			return Type != nullptr ? *Type : EMaterialValueType::Float;
		};
		// 引いている線をつなげない理由。つなげるか、線を引いていなければ nullptr
		const TArray<int32> DragSources = State.DragFromNode >= 0 ? NMaterialLink::CollectSources( Graph, State.DragFromNode ) : TArray<int32>();
		const auto GetInputRefusal = [&]( const FMaterialNode& Node, int32 Pin ) -> const char*
		{
			if ( State.DragFromNode < 0 )
			{
				return nullptr;
			}
			if ( DragSources.Contains( Node.Id ) )
			{
				return NEditorCulture::Text( "自分の値を使うことになるため、つなげません。", "This would make the node depend on its own result." );
			}
			return NMaterialLink::GetRefusal( TypeOf( State.DragFromNode ), NMaterialNodes::GetInfo( Node.Kind ).Pins[Pin].Expect );
		};
		const auto GetResultRefusal = [&]( int32 Pin ) -> const char*
		{
			return State.DragFromNode >= 0 ? NMaterialLink::GetRefusal( TypeOf( State.DragFromNode ), OutputPins[Pin].Type ) : nullptr;
		};

		// リンク。色は、流れる値の型。選んだノードの線は太くする
		auto DrawLink = [&]( const ImVec2& From, const ImVec2& To, ImU32 Color, bool bSelected )
		{
			const float MidX = ( From.x + To.x ) * 0.5f;
			const ImVec2 Route[4] = { From, ImVec2( MidX, From.y ), ImVec2( MidX, To.y ), To };
			Canvas.DrawElbowArrow( Route, 4, WithAlpha( Color, bSelected ? 255 : 170 ), bSelected ? 3.5f : 2.0f );
		};
		for ( int32 Index = 0; Index < Graph.Nodes.Num(); ++Index )
		{
			const FMaterialNode& Node = Graph.Nodes[Index];
			for ( int32 Pin = 0; Pin < Node.Inputs.Num(); ++Pin )
			{
				const FMaterialNode* Source = Graph.FindNode( Node.Inputs[Pin] );
				if ( Source != nullptr )
				{
					DrawLink( OutputPinPosition( *Source ), InputPinPosition( Node, Pin ), TypeColor( TypeOf( Source->Id ) ), NMaterialEditorUI::IsNodeSelected( State, Node.Id ) || NMaterialEditorUI::IsNodeSelected( State, Source->Id ) );
				}
			}
		}
		for ( int32 Pin = 0; Pin < OutputPins.Num(); ++Pin )
		{
			const FMaterialNode* Source = Graph.FindNode( Graph.GetOutput( OutputPins[Pin].Name ) );
			if ( Source != nullptr )
			{
				DrawLink( OutputPinPosition( *Source ), ImVec2( ResultMin.x, ResultMin.y + HeaderHeight + RowHeight * ( static_cast<float>( Pin ) + 0.5f ) ), TypeColor( TypeOf( Source->Id ) ), NMaterialEditorUI::IsNodeSelected( State, Source->Id ) );
			}
		}
		// つなぎ線を引いている最中
		const FMaterialNode* Dragging = Graph.FindNode( State.DragFromNode );
		if ( Dragging != nullptr )
		{
			Canvas.DrawLine( OutputPinPosition( *Dragging ), Canvas.ToWorld( Mouse ), TypeColor( TypeOf( Dragging->Id ) ), 3.0f );
		}
		// 線を放した所でノードを選んでいる間も、どこからつなぐかを見せる
		const FMaterialNode* PopupSource = Graph.FindNode( State.PopupLinkSource );
		if ( PopupSource != nullptr )
		{
			Canvas.DrawLine( OutputPinPosition( *PopupSource ), State.PopupWorld, TypeColor( TypeOf( PopupSource->Id ) ), 3.0f );
		}

		// ノード
		for ( int32 Index = 0; Index < Graph.Nodes.Num(); ++Index )
		{
			const FMaterialNode& Node = Graph.Nodes[Index];
			const FMaterialNodeInfo& Info = NMaterialNodes::GetInfo( Node.Kind );
			const ImVec2 Min( Node.Position.x, Node.Position.y );
			const ImVec2 Size = NodeSize( NumRows( Node ) );
			const bool bSelected = NMaterialEditorUI::IsNodeSelected( State, Node.Id );
			const bool bError = IsDiagnosed( State.Diagnostics, Node.Id, EMaterialSeverity::Error );
			const bool bWarning = IsDiagnosed( State.Diagnostics, Node.Id, EMaterialSeverity::Warning );
			const ImU32 Border = bError ? IM_COL32( 235, 70, 70, 255 ) : ( bSelected ? IM_COL32( 255, 255, 255, 255 ) : ( bWarning ? IM_COL32( 230, 190, 70, 255 ) : IM_COL32( 20, 22, 28, 255 ) ) );
			Canvas.DrawBox( Min, Size, IM_COL32( 40, 42, 52, 245 ), Border, bSelected || bError ? 2.5f : 1.5f );
			Canvas.DrawBand( Min, Size.x, HeaderHeight, CategoryColor( Info.Category ) );
			Canvas.DrawText( ImVec2( Min.x + 8.0f, Min.y + 5.0f ), IM_COL32( 245, 247, 252, 255 ), *NodeTitle( Node ), 13.0f, Min, ImVec2( Size.x - 6.0f, HeaderHeight ) );
			// 値を持つノードは、値も小さく見せる
			if ( Info.NumPins == 0 && ( Node.Kind == EMaterialNodeKind::Constant || Node.Kind == EMaterialNodeKind::ScalarParameter || Node.Kind == EMaterialNodeKind::VectorParameter ) )
			{
				const int32 Components = Node.Kind == EMaterialNodeKind::ScalarParameter ? 1 : NMath::Clamp( Node.ValueComponents, 1, 4 );
				const float32 Values[4] = { Node.Value.x, Node.Value.y, Node.Value.z, Node.Value.w };
				FString Text;
				for ( int32 Component = 0; Component < Components; ++Component )
				{
					Text += FString::Printf( Component == 0 ? "%.3g" : ", %.3g", Values[Component] );
				}
				Canvas.DrawText( ImVec2( Min.x + 10.0f, Min.y + HeaderHeight + 4.0f ), IM_COL32( 200, 205, 220, 255 ), *Text, 12.0f, Min, Size );
			}
			for ( int32 Pin = 0; Pin < Info.NumPins; ++Pin )
			{
				const ImVec2 Position = InputPinPosition( Node, Pin );
				const bool bLinked = Pin < Node.Inputs.Num() && Node.Inputs[Pin] >= 0;
				const bool bHot = HoverInputNode == Node.Id && HoverInputPin == Pin;
				const uint32 PinAlpha = GetInputRefusal( Node, Pin ) != nullptr ? 50 : 255; // 線を引いている間、つなげないピンは薄くする。
				const ImU32 PinColor = bLinked ? TypeColor( TypeOf( Node.Inputs[Pin] ) ) : ExpectColor( Info.Pins[Pin].Expect );
				Canvas.DrawRelay( Position, WithAlpha( bHot ? IM_COL32( 255, 255, 255, 255 ) : PinColor, PinAlpha ), bHot ? 6.5f : 5.0f, bLinked );
				FString Label = Info.Pins[Pin].Name;
				if ( !bLinked )
				{
					const float32 Default = Pin < Node.PinDefaults.Num() ? Node.PinDefaults[Pin] : Info.Pins[Pin].Default;
					Label += Info.Pins[Pin].bUvDefault ? FString( " (UV)" ) : FString::Printf( " = %.3g", Default );
				}
				Canvas.DrawText( ImVec2( Position.x + 10.0f, Position.y - 7.0f ), WithAlpha( bLinked ? IM_COL32( 225, 228, 238, 255 ) : IM_COL32( 160, 165, 180, 255 ), PinAlpha ), *Label, 12.0f, Min, Size );
			}
			const bool bOutHot = HoverOutputNode == Node.Id || State.DragFromNode == Node.Id;
			Canvas.DrawRelay( OutputPinPosition( Node ), bOutHot ? IM_COL32( 255, 255, 255, 255 ) : TypeColor( TypeOf( Node.Id ) ), bOutHot ? 6.5f : 5.0f );
		}

		// Result（出力のピン）
		Canvas.DrawBox( ResultMin, ResultSize, IM_COL32( 46, 40, 44, 245 ), IM_COL32( 150, 60, 70, 255 ), 2.0f );
		Canvas.DrawBand( ResultMin, ResultSize.x, HeaderHeight, IM_COL32( 150, 60, 70, 255 ) );
		Canvas.DrawText( ImVec2( ResultMin.x + 8.0f, ResultMin.y + 5.0f ), IM_COL32( 245, 247, 252, 255 ), FString::Printf( "Result (%s)", NMaterial::ToString( State.Definition.Domain ) ).GetData(), 13.0f );
		for ( int32 Pin = 0; Pin < OutputPins.Num(); ++Pin )
		{
			const ImVec2 Position( ResultMin.x, ResultMin.y + HeaderHeight + RowHeight * ( static_cast<float>( Pin ) + 0.5f ) );
			const bool bLinked = Graph.GetOutput( OutputPins[Pin].Name ) >= 0;
			const bool bHot = HoverResultPin == Pin;
			const uint32 PinAlpha = GetResultRefusal( Pin ) != nullptr ? 50 : 255;
			const ImU32 PinColor = bLinked ? TypeColor( TypeOf( Graph.GetOutput( OutputPins[Pin].Name ) ) ) : TypeColor( OutputPins[Pin].Type );
			Canvas.DrawRelay( Position, WithAlpha( bHot ? IM_COL32( 255, 255, 255, 255 ) : PinColor, PinAlpha ), bHot ? 6.5f : 5.0f, bLinked );
			Canvas.DrawText( ImVec2( Position.x + 10.0f, Position.y - 7.0f ), WithAlpha( bLinked ? IM_COL32( 225, 228, 238, 255 ) : IM_COL32( 160, 165, 180, 255 ), PinAlpha ), FString::Printf( "%s (%s)", OutputPins[Pin].Name, NMaterial::ToString( OutputPins[Pin].Type ) ).GetData(), 12.0f );
		}

		// ピンの型と説明。線を引いている間は、つなげない理由だけを出す
		const FMaterialNode* HoverNode = Graph.FindNode( HoverInputNode );
		const char* const Refusal = HoverNode != nullptr ? GetInputRefusal( *HoverNode, HoverInputPin ) : ( HoverResultPin >= 0 ? GetResultRefusal( HoverResultPin ) : nullptr );
		if ( Refusal != nullptr )
		{
			ImGui::SetTooltip( "%s", Refusal );
		}
		else if ( State.DragFromNode < 0 && ( HoverNode != nullptr || HoverResultPin >= 0 ) )
		{
			const char* const PinName = HoverNode != nullptr ? NMaterialNodes::GetInfo( HoverNode->Kind ).Pins[HoverInputPin].Name : OutputPins[HoverResultPin].Name;
			const char* const PinType = HoverNode != nullptr ? ExpectLabel( NMaterialNodes::GetInfo( HoverNode->Kind ).Pins[HoverInputPin].Expect ) : NMaterial::ToString( OutputPins[HoverResultPin].Type );
			const char* const Description = NMaterialEditorUI::GetPinDescription( PinName );
			ImGui::SetTooltip( Description != nullptr ? "%s (%s)\n%s" : "%s (%s)", PinName, PinType, Description );
		}
		else if ( State.DragFromNode < 0 && HoverOutputNode >= 0 )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "出力 (%s)", "Output (%s)" ), NMaterial::ToString( TypeOf( HoverOutputNode ) ) );
		}

		// 操作
		const bool bAddToSelection = ImGui::GetIO().KeyShift || ImGui::GetIO().KeyCtrl;
		if ( ImGui::IsMouseClicked( ImGuiMouseButton_Left ) && Canvas.IsHovered() )
		{
			State.bDragFromOutput = HoverOutputNode >= 0;
			if ( HoverOutputNode >= 0 )
			{
				State.DragFromNode = HoverOutputNode;
			}
			else if ( HoverInputNode >= 0 )
			{
				// つないである入力のピンを押すと、線を外して、つなぎ元から引き直す
				FMaterialNode* Node = Graph.FindNode( HoverInputNode );
				if ( Node != nullptr && HoverInputPin < Node->Inputs.Num() && Node->Inputs[HoverInputPin] >= 0 )
				{
					State.DragFromNode = Node->Inputs[HoverInputPin];
					Graph.Connect( HoverInputNode, HoverInputPin, -1 );
					bChanged = true;
				}
			}
			else if ( HoverResultPin >= 0 )
			{
				const int32 Source = Graph.GetOutput( OutputPins[HoverResultPin].Name );
				if ( Source >= 0 )
				{
					State.DragFromNode = Source;
					Graph.SetOutput( OutputPins[HoverResultPin].Name, -1 );
					bChanged = true;
				}
			}
			else if ( HoverBodyNode >= 0 && bAddToSelection )
			{
				NMaterialEditorUI::ToggleNodeSelection( State, HoverBodyNode );
			}
			else if ( HoverBodyNode >= 0 )
			{
				// 選んである中の 1 つを押したときは、まとめて動かせるように、選択を保つ
				State.bSelectOnRelease = State.SelectedNodes.Num() > 1 && NMaterialEditorUI::IsNodeSelected( State, HoverBodyNode );
				if ( !State.bSelectOnRelease )
				{
					NMaterialEditorUI::SelectNode( State, HoverBodyNode );
				}
				State.MovingNode = HoverBodyNode;
			}
			else if ( ImGui::GetIO().KeyShift )
			{
				State.bMarquee = true;
				State.MarqueeStart = Canvas.ToWorld( Mouse );
			}
			else if ( !bAddToSelection )
			{
				NMaterialEditorUI::SelectNode( State, -1 );
			}
		}
		if ( State.MovingNode >= 0 && ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			const ImVec2 Delta = ImGui::GetIO().MouseDelta;
			if ( Delta.x != 0.0f || Delta.y != 0.0f )
			{
				for ( FMaterialNode& Node : Graph.Nodes )
				{
					if ( NMaterialEditorUI::IsNodeSelected( State, Node.Id ) )
					{
						Node.Position = FVector2( Node.Position.x + Delta.x / Zoom, Node.Position.y + Delta.y / Zoom );
					}
				}
				State.bSelectOnRelease = false;
				State.bDirty = true;
				State.bEditPending = true;
			}
		}
		// 矩形で囲んだノードを、選択に加える
		if ( State.bMarquee )
		{
			const ImVec2 End = Canvas.ToWorld( Mouse );
			const ImVec2 Min( NMath::Min( State.MarqueeStart.x, End.x ), NMath::Min( State.MarqueeStart.y, End.y ) );
			const ImVec2 Max( NMath::Max( State.MarqueeStart.x, End.x ), NMath::Max( State.MarqueeStart.y, End.y ) );
			Canvas.DrawBox( Min, ImVec2( Max.x - Min.x, Max.y - Min.y ), IM_COL32( 120, 170, 255, 40 ), IM_COL32( 120, 170, 255, 220 ), 1.5f, 0.0f );
			if ( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
			{
				for ( const FMaterialNode& Node : Graph.Nodes )
				{
					const ImVec2 Size = NodeSize( NumRows( Node ) );
					const bool bInside = Node.Position.x < Max.x && Node.Position.x + Size.x > Min.x && Node.Position.y < Max.y && Node.Position.y + Size.y > Min.y;
					if ( bInside && !NMaterialEditorUI::IsNodeSelected( State, Node.Id ) )
					{
						NMaterialEditorUI::ToggleNodeSelection( State, Node.Id );
					}
				}
				State.bMarquee = false;
			}
		}
		// ノードを足すメニューを開くか。ポップアップは、キャンバスの ID の外で開く（中で開くと、BeginPopup と ID が合わない）
		bool bOpenAddMenu = false;
		bool bOpenNodeMenu = false;
		if ( ImGui::IsMouseReleased( ImGuiMouseButton_Left ) )
		{
			if ( State.DragFromNode >= 0 )
			{
				if ( Refusal != nullptr )
				{
					SetStatus( State, Refusal, true );
				}
				else if ( HoverInputNode >= 0 && HoverInputNode != State.DragFromNode )
				{
					Graph.Connect( HoverInputNode, HoverInputPin, State.DragFromNode );
					bChanged = true;
				}
				else if ( HoverResultPin >= 0 )
				{
					Graph.SetOutput( OutputPins[HoverResultPin].Name, State.DragFromNode );
					bChanged = true;
				}
				else if ( State.bDragFromOutput && !bOverPin && HoverBodyNode < 0 && Canvas.IsHovered() && !InsideNode( ResultMin, ResultSize ) && ImGui::GetIO().MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] > 100.0f )
				{
					// 新しく引いた線を、空いた所で放した: 足したノードへつなぐ（外した線を放したときは、外すだけ）
					State.PopupWorld = Canvas.ToWorld( Mouse );
					State.PopupLinkSource = State.DragFromNode;
					bOpenAddMenu = true;
				}
			}
			if ( State.bSelectOnRelease && State.MovingNode >= 0 )
			{
				NMaterialEditorUI::SelectNode( State, State.MovingNode );
			}
			State.bSelectOnRelease = false;
			State.DragFromNode = -1;
			State.MovingNode = -1;
		}
		// 右クリック: ノードを足す。ノードの上なら、選んで、そのノードへの操作を出す
		if ( ImGui::IsMouseClicked( ImGuiMouseButton_Right ) && Canvas.IsHovered() )
		{
			if ( HoverBodyNode >= 0 )
			{
				if ( !NMaterialEditorUI::IsNodeSelected( State, HoverBodyNode ) )
				{
					NMaterialEditorUI::SelectNode( State, HoverBodyNode );
				}
				bOpenNodeMenu = true;
			}
			else
			{
				State.PopupWorld = Canvas.ToWorld( Mouse );
				State.PopupLinkSource = -1;
				bOpenAddMenu = true;
			}
		}
		if ( ImGui::IsKeyPressed( ImGuiKey_Delete ) && Canvas.IsHovered() && !ImGui::GetIO().WantTextInput )
		{
			bChanged = NMaterialEditorUI::DeleteSelectedNodes( State ) || bChanged;
		}
		// A: 全体、F: 選んだノード（選んでいなければ、全体）を表示する
		if ( Canvas.IsHovered() && !ImGui::GetIO().WantTextInput && ImGui::GetIO().KeyMods == ImGuiMod_None )
		{
			if ( ImGui::IsKeyPressed( ImGuiKey_F, false ) )
			{
				FrameSelectedNodes( State );
			}
			else if ( ImGui::IsKeyPressed( ImGuiKey_A, false ) )
			{
				FrameAllNodes( State );
			}
		}
		// 次のフレームのパンを、止めるか: ノードやピンの上、動かしている・つないでいる最中、矩形で選ぶ間
		State.bPanBlocked = bOverPin || HoverBodyNode >= 0 || State.MovingNode >= 0 || State.DragFromNode >= 0 || State.bMarquee || ImGui::GetIO().KeyShift;
		Canvas.End();

		if ( bOpenAddMenu )
		{
			State.PopupSearchBuffer[0] = '\0';
			ImGui::OpenPopup( "##addnode" );
		}
		// ノードの種類が多いので、メニューが画面の高さいっぱいに伸びないようにする
		ImGui::SetNextWindowSizeConstraints( ImVec2( 320.0f, 0.0f ), ImVec2( 320.0f, 460.0f ) );
		if ( ImGui::BeginPopup( "##addnode" ) )
		{
			EMaterialNodeKind Kind = EMaterialNodeKind::Constant;
			if ( ImGui::IsWindowAppearing() )
			{
				ImGui::SetKeyboardFocusHere(); // 開いてすぐ、名前を打って絞り込める。
			}
			const EMaterialValueType* LinkSource = ValueTypes.Find( State.PopupLinkSource );
			if ( DrawPalette( State, State.PopupSearchBuffer, LinkSource, Kind ) )
			{
				const int32 LinkPin = LinkSource != nullptr ? FindLinkPin( NMaterialNodes::GetInfo( Kind ), *LinkSource ) : -1;
				ImVec2 Position = State.PopupWorld;
				if ( LinkPin >= 0 )
				{
					Position.y -= HeaderHeight + RowHeight * ( static_cast<float>( LinkPin ) + 0.5f ); // つなぐピンが、線を放した所に来るように置く。
				}
				const int32 Id = NMaterialEditorUI::AddNodeWithDefaults( State, Kind, Position );
				if ( LinkPin >= 0 )
				{
					Graph.Connect( Id, LinkPin, State.PopupLinkSource );
				}
				NMaterialEditorUI::SelectNode( State, Id );
				bChanged = true;
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndPopup();
		}
		else
		{
			State.PopupLinkSource = -1;
		}

		if ( bOpenNodeMenu )
		{
			ImGui::OpenPopup( "##nodemenu" );
		}
		if ( ImGui::BeginPopup( "##nodemenu" ) )
		{
			using NEditorCulture::Text;
			if ( ImGui::MenuItem( Text( "切り取り", "Cut" ), "Ctrl+X" ) )
			{
				bChanged = ( NMaterialEditorUI::CopySelectedNodes( State ) && NMaterialEditorUI::DeleteSelectedNodes( State ) ) || bChanged;
			}
			if ( ImGui::MenuItem( Text( "コピー", "Copy" ), "Ctrl+C" ) )
			{
				NMaterialEditorUI::CopySelectedNodes( State );
			}
			if ( ImGui::MenuItem( Text( "複製", "Duplicate" ), "Ctrl+D" ) )
			{
				bChanged = NMaterialEditorUI::DuplicateSelectedNodes( State ) || bChanged;
			}
			if ( ImGui::MenuItem( Text( "削除", "Delete" ), "Delete" ) )
			{
				bChanged = NMaterialEditorUI::DeleteSelectedNodes( State ) || bChanged;
			}
			ImGui::EndPopup();
		}
		return bChanged;
	}

	// 選んだノードの設定。変更したら true
	bool DrawDetails( FMaterialEditorState& State )
	{
		if ( State.SelectedNodes.Num() > 1 )
		{
			using NEditorCulture::Text;
			ImGui::Text( Text( "%d 個のノードを選択中", "%d nodes selected" ), State.SelectedNodes.Num() );
			bool bMultipleChanged = false;
			if ( ImGui::Button( Text( "複製", "Duplicate" ) ) )
			{
				bMultipleChanged = NMaterialEditorUI::DuplicateSelectedNodes( State );
			}
			ImGui::SameLine();
			if ( ImGui::Button( Text( "削除", "Delete" ) ) )
			{
				bMultipleChanged = NMaterialEditorUI::DeleteSelectedNodes( State ) || bMultipleChanged;
			}
			return bMultipleChanged;
		}
		FMaterialNode* Node = State.Definition.Graph.FindNode( State.SelectedNode );
		if ( Node == nullptr )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "ノードを選ぶと、ここで編集できます。", "Select a node to edit it." ) );
			return false;
		}
		bool bChanged = false;
		const FMaterialNodeInfo& Info = NMaterialNodes::GetInfo( Node->Kind );
		ImGui::Text( NEditorCulture::Text( "%s（ノード %d）", "%s  (node %d)" ), Info.Name, Node->Id );
		const FMaterialNodeText NodeText = NMaterialEditorUI::GetNodeText( Node->Kind );
		ImGui::PushStyleColor( ImGuiCol_Text, ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
		ImGui::TextWrapped( "%s", NodeText.Description );
		ImGui::PopStyleColor();
		ImGui::Separator();
		const bool bHasName = Node->Kind == EMaterialNodeKind::ScalarParameter || Node->Kind == EMaterialNodeKind::VectorParameter || Node->Kind == EMaterialNodeKind::ParameterCollectionScalar
							  || Node->Kind == EMaterialNodeKind::ParameterCollectionVector || Node->Kind == EMaterialNodeKind::TextureSample || Node->Kind == EMaterialNodeKind::TextureSampleTiled || Node->Kind == EMaterialNodeKind::Mask;
		if ( bHasName )
		{
			const char* Label = Node->Kind == EMaterialNodeKind::Mask ? NEditorCulture::Text( "成分 (xyzw / rgba)", "Letters (xyzw / rgba)" ) : NEditorCulture::Text( "名前", "Name" );
			bChanged = NDebugUI::InputString( Label, Node->Name ) || bChanged;
		}
		if ( Node->Kind == EMaterialNodeKind::ParameterCollectionScalar || Node->Kind == EMaterialNodeKind::ParameterCollectionVector )
		{
			bChanged = NDebugUI::InputString( NEditorCulture::Text( "パラメーターコレクション", "Parameter collection" ), Node->ParameterCollection ) || bChanged;
		}
		if ( Node->Kind == EMaterialNodeKind::TextureSample || Node->Kind == EMaterialNodeKind::TextureSampleTiled )
		{
			bChanged = NDebugUI::TextureField( NEditorCulture::Text( "既定の画像", "Default texture" ), Node->TexturePath, State.TextureFiles, NEditorCulture::Text( "（画像を選ぶ）", "(choose texture)" ) ) || bChanged;
			bool bLinearData = Node->TextureMipMode == ETextureMipMode::LinearData; // 色変換しないデータ画像か。
			if ( ImGui::Checkbox( NEditorCulture::Text( "色ではない画像（法線・粗さなど）", "Linear data (normal / roughness / masks)" ), &bLinearData ) )
			{
				Node->TextureMipMode = bLinearData ? ETextureMipMode::LinearData : ETextureMipMode::Color;
				bChanged = true;
			}
		}
		const bool bVector = Node->Kind == EMaterialNodeKind::Constant || Node->Kind == EMaterialNodeKind::VectorParameter || Node->Kind == EMaterialNodeKind::ParameterCollectionVector;
		if ( bVector )
		{
			int32 Components = NMath::Clamp( Node->ValueComponents, 1, 4 );
			if ( ImGui::SliderInt( NEditorCulture::Text( "成分の数", "Components" ), &Components, 1, 4 ) )
			{
				Node->ValueComponents = Components;
				bChanged = true;
			}
		}
		if ( Node->Kind == EMaterialNodeKind::VectorParameter )
		{
			bChanged = ImGui::Checkbox( NEditorCulture::Text( "色として扱う", "Color" ), &Node->bColor ) || bChanged;
		}
		const bool bScalar = Node->Kind == EMaterialNodeKind::ScalarParameter || Node->Kind == EMaterialNodeKind::ParameterCollectionScalar;
		if ( bScalar )
		{
			bChanged = ImGui::DragFloat( NEditorCulture::Text( "既定値", "Default" ), &Node->Value.x, 0.01f ) || bChanged;
		}
		else if ( bVector )
		{
			float Values[4] = { Node->Value.x, Node->Value.y, Node->Value.z, Node->Value.w };
			const int32 Components = NMath::Clamp( Node->ValueComponents, 1, 4 );
			bool bValueChanged = false;
			if ( Node->bColor && Components >= 3 )
			{
				bValueChanged = Components == 3 ? ImGui::ColorEdit3( NEditorCulture::Text( "値", "Value" ), Values ) : ImGui::ColorEdit4( NEditorCulture::Text( "値", "Value" ), Values );
			}
			else
			{
				bValueChanged = ImGui::DragScalarN( NEditorCulture::Text( "値", "Value" ), ImGuiDataType_Float, Values, Components, 0.01f );
			}
			if ( bValueChanged )
			{
				Node->Value = FVector4( Values[0], Values[1], Values[2], Values[3] );
				bChanged = true;
			}
		}
		if ( Node->Kind == EMaterialNodeKind::Panner )
		{
			float Speed[2] = { Node->Value.x, Node->Value.y };
			if ( ImGui::DragFloat2( NEditorCulture::Text( "速さ (/s)", "Speed (per second)" ), Speed, 0.01f ) )
			{
				Node->Value = FVector4( Speed[0], Speed[1], 0.0f, 0.0f );
				bChanged = true;
			}
		}
		if ( Node->Kind == EMaterialNodeKind::Tiling )
		{
			float Tiling[4] = { Node->Value.x, Node->Value.y, Node->Value.z, Node->Value.w };
			if ( ImGui::DragFloat4( NEditorCulture::Text( "倍率 xy・ずれ xy", "Scale xy, offset xy" ), Tiling, 0.01f ) )
			{
				Node->Value = FVector4( Tiling[0], Tiling[1], Tiling[2], Tiling[3] );
				bChanged = true;
			}
		}
		// つないでいないピンの数
		bool bHeader = false;
		for ( int32 Pin = 0; Pin < Info.NumPins; ++Pin )
		{
			const bool bLinked = Pin < Node->Inputs.Num() && Node->Inputs[Pin] >= 0;
			if ( bLinked || Info.Pins[Pin].bUvDefault || Info.Pins[Pin].bOptional || Info.Pins[Pin].Expect == EMaterialPinExpect::Slab )
			{
				continue;
			}
			if ( !bHeader )
			{
				ImGui::Separator();
				ImGui::TextDisabled( "%s", NEditorCulture::Text( "つないでいないピンの値", "Unlinked pins" ) );
				bHeader = true;
			}
			// 選んだだけでは定義を変えない。値を変えたときに、ピンの数だけ用意する
			float32 Value = Pin < Node->PinDefaults.Num() ? Node->PinDefaults[Pin] : Info.Pins[Pin].Default;
			if ( ImGui::DragFloat( Info.Pins[Pin].Name, &Value, 0.01f ) )
			{
				while ( Node->PinDefaults.Num() < Info.NumPins )
				{
					Node->PinDefaults.Add( Info.Pins[Node->PinDefaults.Num()].Default );
				}
				Node->PinDefaults[Pin] = Value;
				bChanged = true;
			}
			if ( const char* Description = NMaterialEditorUI::GetPinDescription( Info.Pins[Pin].Name ); Description != nullptr )
			{
				ImGui::SetItemTooltip( "%s", Description );
			}
		}
		ImGui::Separator();
		if ( ImGui::Button( NEditorCulture::Text( "ノードを削除", "Delete node" ) ) )
		{
			bChanged = NMaterialEditorUI::DeleteSelectedNodes( State ) || bChanged;
		}
		return bChanged;
	}

	// パラメーター（プレビューの値）
	void DrawParameters( FMaterialEditorState& State )
	{
		if ( !State.Material )
		{
			return;
		}
		const FMaterialProgram& Program = State.Material->GetProgram();
		bool bAny = false;
		// 見出し（Group）ごとにまとめて並べる（見出しの無いものが先、見出しは最初に現れた順）
		TArray<FString> Groups;
		Groups.Add( FString() );
		for ( const FMaterialParamSlot& Slot : Program.Params )
		{
			if ( !Groups.Contains( Slot.Group ) )
			{
				Groups.Add( Slot.Group );
			}
		}
		TArray<int32> Order;
		for ( const FString& Group : Groups )
		{
			for ( int32 Index = 0; Index < Program.Params.Num(); ++Index )
			{
				if ( Program.Params[Index].Group == Group )
				{
					Order.Add( Index );
				}
			}
		}
		FString CurrentGroup;
		for ( int32 Index : Order )
		{
			const FMaterialParamSlot& Slot = Program.Params[Index];
			// 見出し（パラメーターの Group）が変わるところに、区切りを出す
			if ( !Slot.Group.IsEmpty() && Slot.Group != CurrentGroup )
			{
				ImGui::SeparatorText( *Slot.Group );
				CurrentGroup = Slot.Group;
			}
			if ( Slot.IsFromParameterCollection() )
			{
				ImGui::TextDisabled( NEditorCulture::Text( "%s.%s（コレクション）", "%s.%s (collection)" ), *Slot.ParameterCollection, *Slot.Name );
				bAny = true;
				continue;
			}
			bAny = true;
			if ( Slot.Type == EMaterialValueType::Float )
			{
				float32 Value = 0.0f;
				State.Material->GetScalar( Slot.Name, Value );
				// 範囲（パラメーターの Range）があれば、スライダー
				const bool bEdited = Slot.HasRange() ? ImGui::SliderFloat( *Slot.Name, &Value, Slot.Range.x, Slot.Range.y ) : ImGui::DragFloat( *Slot.Name, &Value, 0.01f );
				if ( !Slot.Description.IsEmpty() && ImGui::IsItemHovered() )
				{
					ImGui::SetTooltip( "%s", *Slot.Description );
				}
				if ( bEdited )
				{
					State.Material->SetScalar( Slot.Name, Value );
				}
			}
			else
			{
				FVector4 Value;
				State.Material->GetVector( Slot.Name, Value );
				float Values[4] = { Value.x, Value.y, Value.z, Value.w };
				const int32 Components = NMaterial::NumComponents( Slot.Type );
				const bool bEdited = Slot.bColor && Components >= 3 ? ( Components == 3 ? ImGui::ColorEdit3( *Slot.Name, Values ) : ImGui::ColorEdit4( *Slot.Name, Values ) ) : ImGui::DragScalarN( *Slot.Name, ImGuiDataType_Float, Values, Components, 0.01f );
				if ( !Slot.Description.IsEmpty() && ImGui::IsItemHovered() )
				{
					ImGui::SetTooltip( "%s", *Slot.Description );
				}
				if ( bEdited )
				{
					State.Material->SetVector( Slot.Name, FVector4( Values[0], Values[1], Values[2], Values[3] ) );
				}
			}
		}
		for ( int32 Index = 0; Index < Program.Textures.Num(); ++Index )
		{
			if ( Program.Textures[Index].Source == EMaterialTextureSource::Parameter )
			{
				ImGui::TextDisabled( NEditorCulture::Text( "%s（画像 t%d%s）", "%s (texture t%d%s)" ), *Program.Textures[Index].Name, Program.Textures[Index].Register, Program.Textures[Index].DefaultPath.IsEmpty() ? NEditorCulture::Text( "、既定なし", ": none" ) : "" );
				bAny = true;
			}
		}
		if ( !bAny )
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "パラメーターはありません。", "No parameters." ) );
		}
	}

	void DrawDiagnostics( FMaterialEditorState& State )
	{
		if ( State.Diagnostics.IsEmpty() )
		{
			ImGui::TextColored( ImVec4( 0.5f, 0.85f, 0.55f, 1.0f ), "%s", NEditorCulture::Text( "問題はありません。", "No problems." ) );
			return;
		}
		for ( int32 Index = 0; Index < State.Diagnostics.Num(); ++Index )
		{
			const FMaterialDiagnostic& Diagnostic = State.Diagnostics[Index];
			const ImVec4 Color = Diagnostic.Severity == EMaterialSeverity::Error ? ImVec4( 1.0f, 0.45f, 0.45f, 1.0f ) : ( Diagnostic.Severity == EMaterialSeverity::Warning ? ImVec4( 1.0f, 0.85f, 0.4f, 1.0f ) : ImVec4( 0.7f, 0.78f, 0.9f, 1.0f ) );
			ImGui::PushStyleColor( ImGuiCol_Text, Color );
			ImGui::PushID( Index );
			const FString Text = FString::Printf( "[%s] %s%s", SeverityLabel( Diagnostic.Severity ), *Diagnostic.Message, Diagnostic.NodeId >= 0 ? FString::Printf( NEditorCulture::Text( "（ノード %d）", "  (node %d)" ), Diagnostic.NodeId ).GetData() : "" );
			if ( ImGui::Selectable( *Text ) && Diagnostic.NodeId >= 0 )
			{
				const FMaterialNode* Node = State.Definition.Graph.FindNode( Diagnostic.NodeId );
				if ( Node != nullptr )
				{
					NMaterialEditorUI::SelectNode( State, Node->Id );
					State.View.bCenterRequested = true;
					State.View.CenterWorld = ImVec2( Node->Position.x + NodeWidth * 0.5f, Node->Position.y + 30.0f );
				}
			}
			ImGui::PopID();
			ImGui::PopStyleColor();
		}
	}

	void DrawPreview( FMaterialEditorState& State )
	{
		if ( State.Definition.Domain == EMaterialDomain::Surface )
		{
			ImGui::Combo( NEditorCulture::Text( "形", "Shape" ), &State.PreviewShape, NEditorCulture::Text( "球\0立方体\0平面\0", "Sphere\0Cube\0Plane\0" ) );
			ImGui::Checkbox( NEditorCulture::Text( "回す", "Spin" ), &State.bPreviewSpin );
		}
		else if ( State.Definition.Domain == EMaterialDomain::UI )
		{
			ImGui::SliderFloat( NEditorCulture::Text( "ホバー", "Hover" ), &State.PreviewFrame.Hover, 0.0f, 1.0f );
			ImGui::SliderFloat( NEditorCulture::Text( "押し込み", "Press" ), &State.PreviewFrame.Press, 0.0f, 1.0f );
			ImGui::SliderFloat( NEditorCulture::Text( "値の割合##PreviewValue", "Value##PreviewValue" ), &State.PreviewFrame.Value, 0.0f, 1.0f );
		}
		IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
		const float Side = NMath::Min( ImGui::GetContentRegionAvail().x, static_cast<float>( FMaterialPreviewSurface::Size ) );
		if ( Executor == nullptr || !State.Material || !State.Material->IsValid() )
		{
			ImGui::Dummy( ImVec2( Side, Side ) );
			ImGui::TextDisabled( State.Material && !State.Material->IsValid() ? NEditorCulture::Text( "マテリアルにエラーがあります。", "The material has errors." ) : NEditorCulture::Text( "この描画方式では、プレビューを表示できません。", "No preview in this backend." ) );
			return;
		}
		State.PreviewFrame.Time = static_cast<float32>( ImGui::GetTime() );
		if ( State.bPreviewSpin )
		{
			State.PreviewYaw += ImGui::GetIO().DeltaTime * 0.6f;
		}
		const bool bRendered = State.Preview.Render( *State.Material, static_cast<EMaterialPreviewShape>( State.PreviewShape ), State.PreviewYaw, State.PreviewPitch, State.PreviewFrame, *Executor );
		const ImVec2 Origin = ImGui::GetCursorScreenPos();
		ImGui::Dummy( ImVec2( Side, Side ) );
		if ( bRendered && State.Preview.GetHandle() >= 0 )
		{
			ImGui::GetWindowDrawList()->AddImage( NDebugUI::GetImGuiTexture( State.Preview.GetHandle() ), Origin, ImVec2( Origin.x + Side, Origin.y + Side ) );
		}
		else
		{
			ImGui::TextDisabled( "%s", NEditorCulture::Text( "プレビューを描けませんでした（下の問題の一覧を見てください）。", "The preview could not be drawn (see the problems list)." ) );
		}
		// ドラッグで回す（Surface）
		if ( State.Definition.Domain == EMaterialDomain::Surface && ImGui::IsItemHovered() && ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			State.PreviewYaw += ImGui::GetIO().MouseDelta.x * 0.01f;
			State.PreviewPitch = NMath::Clamp( State.PreviewPitch + ImGui::GetIO().MouseDelta.y * 0.01f, -1.3f, 1.3f );
			State.bPreviewSpin = false;
		}
	}
}

namespace
{
	// 新規作成・読込の直前に変更を確認する。保存失敗やキャンセルでは編集内容を保つ。
	bool ConfirmMaterialReplacement( FMaterialEditorState& State, bool bRequested, const char* Popup )
	{
		using NEditorCulture::Text;
		if ( bRequested )
		{
			if ( !State.bDirty )
			{
				return true;
			}
			ImGui::OpenPopup( Popup );
		}
		if ( !ImGui::BeginPopupModal( Popup, nullptr, ImGuiWindowFlags_AlwaysAutoResize ) )
		{
			return false;
		}
		ImGui::TextUnformatted( State.FilePath.IsEmpty() ? Text( "名称未設定", "Untitled" ) : *State.FilePath );
		const bool bCancel = ImGui::Button( Text( "キャンセル", "Cancel" ) ) || ImGui::IsKeyPressed( ImGuiKey_Escape, false ); // 誤操作で変更を捨てないよう最初に選択する。
		ImGui::SetItemDefaultFocus();
		bool bProceed = false; // 明示的な破棄または保存成功時だけ次の操作を行う。
		if ( !State.FilePath.IsEmpty() && !IsReadOnlyPath( State.FilePath ) )
		{
			ImGui::SameLine();
			if ( ImGui::Button( Text( "保存", "Save" ) ) )
			{
				bProceed = NMaterialEditorUI::SaveMaterial( State, FString() );
			}
		}
		ImGui::SameLine();
		if ( ImGui::Button( Text( "変更を破棄", "Discard changes" ) ) )
		{
			bProceed = true;
		}
		if ( bCancel || bProceed )
		{
			ImGui::CloseCurrentPopup();
		}
		else if ( State.bStatusIsError )
		{
			ImGui::TextUnformatted( *State.StatusMessage );
		}
		ImGui::EndPopup();
		return bProceed && !bCancel;
	}
}

void DrawMaterialEditor( FMaterialEditorState& State, bool* bOpen )
{
	if ( !State.bInitialized )
	{
		NMaterialEditorUI::NewMaterial( State, EMaterialDomain::Surface, EMaterialShading::DefaultLit );
	}
	CAssetSubsystem* Assets = GetAppSubsystem<CAssetSubsystem>();
	if ( Assets != nullptr && ImGui::GetTime() - State.LastScanTime > 3.0 )
	{
		State.LastScanTime = ImGui::GetTime();
		State.Files = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), { ".gxmaterial" } );
		// エンジン組み込みのマテリアルも、選べるように
		const TArray<FString> Built = NFileSystem::ListFilesRecursive( Assets->GetEngineContentDirectory() / "Materials", { ".gxmaterial" } );
		for ( int32 Index = 0; Index < Built.Num(); ++Index )
		{
			State.Files.Add( "Engine:/Materials/" + Built[Index] );
		}
		State.TextureFiles = NDebugUI::ListTextureFiles( *Assets );
		LoadPreviewTextures( State ); // あとから置かれた画像も使う。
	}

	ImGui::SetNextWindowSize( ImVec2( 1500.0f, 800.0f ), ImGuiCond_FirstUseEver );
	if ( State.bFocusRequested )
	{
		ImGui::SetNextWindowCollapsed( false );
		ImGui::SetNextWindowFocus();
		State.bFocusRequested = false;
	}
	const FString Title = FString( NEditorCulture::Text( "マテリアル", "Material editor" ) ) + ( State.bDirty ? "*" : "" ) + "###MaterialEditor";
	if ( !ImGui::Begin( *Title, bOpen ) )
	{
		ImGui::End();
		return;
	}
	bool bChanged = false;

	// 上: ドメイン・ファイル
	int32 Domain = static_cast<int32>( State.Definition.Domain );
	ImGui::SetNextItemWidth( 130.0f );
	if ( ImGui::Combo( "##domain", &Domain, "UI\0Surface\0Particle\0PostProcess\0" ) )
	{
		State.Definition.Domain = static_cast<EMaterialDomain>( Domain );
		bChanged = true;
	}
	ImGui::SameLine();
	if ( State.Definition.Domain == EMaterialDomain::Surface )
	{
		int32 Shading = static_cast<int32>( State.Definition.Shading );
		ImGui::SetNextItemWidth( 120.0f );
		if ( ImGui::Combo( "##shading", &Shading, "Unlit\0DefaultLit\0Substrate\0" ) )
		{
			State.Definition.Shading = static_cast<EMaterialShading>( Shading );
			bChanged = true;
		}
		ImGui::SameLine();
	}
	using NEditorCulture::Text;
	if ( ConfirmMaterialReplacement( State, ImGui::Button( Text( "新規", "New" ) ), Text( "未保存の変更###NewMaterialConfirm", "Unsaved changes###NewMaterialConfirm" ) ) )
	{
		NMaterialEditorUI::NewMaterial( State, State.Definition.Domain, State.Definition.Shading );
	}
	ImGui::SameLine();
	if ( ImGui::Button( Text( "保存", "Save" ) ) )
	{
		NMaterialEditorUI::SaveMaterial( State, FString() );
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 220.0f );
	NDebugUI::InputStringWithHint( "##saveas", "Folder/Name.gxmaterial", State.SaveAsPath );
	ImGui::SameLine();
	if ( ImGui::Button( Text( "名前を付けて保存", "Save as" ) ) )
	{
		NMaterialEditorUI::SaveMaterial( State, State.SaveAsPath );
	}
	ImGui::SameLine();
	ImGui::SetNextItemWidth( 260.0f );
	NDebugUI::FileCombo( "##open", State.OpenSelection, State.Files, NEditorCulture::Text( "（開くマテリアルを選ぶ）", "(open a material)" ) );
	ImGui::SameLine();
	const bool bOpenRequested = ImGui::Button( Text( "開く", "Open" ) ) && !State.OpenSelection.IsEmpty(); // 未選択時は現在のマテリアルを維持する。
	if ( ConfirmMaterialReplacement( State, bOpenRequested, Text( "未保存の変更###OpenMaterialConfirm", "Unsaved changes###OpenMaterialConfirm" ) ) )
	{
		NMaterialEditorUI::OpenMaterial( State, State.OpenSelection );
	}
	ImGui::SameLine();
	ImGui::BeginDisabled( State.UndoHistory.IsEmpty() && !State.bEditPending );
	if ( ImGui::Button( Text( "元に戻す", "Undo" ) ) )
	{
		NMaterialEditorUI::Undo( State );
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip( "Ctrl+Z" );
	ImGui::SameLine();
	ImGui::BeginDisabled( State.RedoHistory.IsEmpty() );
	if ( ImGui::Button( Text( "やり直す", "Redo" ) ) )
	{
		NMaterialEditorUI::Redo( State );
	}
	ImGui::EndDisabled();
	ImGui::SetItemTooltip( "Ctrl+Y / Ctrl+Shift+Z" );
	ImGui::SameLine();
	if ( ImGui::Button( Text( "整列", "Arrange" ) ) )
	{
		NMaterialEditorUI::ArrangeNodes( State );
	}
	ImGui::SameLine();
	if ( ImGui::Button( Text( "全体を表示", "Show all" ) ) )
	{
		FrameAllNodes( State );
	}
	if ( ImGui::IsItemHovered( ImGuiHoveredFlags_ForTooltip ) )
	{
		ImGui::SetTooltip( "%s", Text( "ノードの位置は変えずに、全体が見えるようにします。グラフの上では、A で全体、F で選んだノードを表示します。", "Fits the whole graph without moving nodes. Over the graph: A shows everything, F shows the selected node." ) );
	}
	// 文字の入力中や、確認の画面を開いている間は、ほかの編集画面と同じく受け付けない
	if ( ImGui::IsWindowFocused( ImGuiFocusedFlags_RootAndChildWindows ) && !ImGui::GetIO().WantTextInput && !ImGui::IsPopupOpen( nullptr, ImGuiPopupFlags_AnyPopup ) )
	{
		if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_S ) )
		{
			NMaterialEditorUI::SaveMaterial( State, FString() );
		}
		// ノードを動かしている・線を引いている間は、対象のノードを消したり入れ替えたりしない
		if ( !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
		{
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_Z ) )
			{
				NMaterialEditorUI::Undo( State );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_Y ) || ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z ) )
			{
				NMaterialEditorUI::Redo( State );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_A ) )
			{
				NMaterialEditorUI::SelectAllNodes( State );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_C ) )
			{
				NMaterialEditorUI::CopySelectedNodes( State );
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_X ) )
			{
				bChanged = ( NMaterialEditorUI::CopySelectedNodes( State ) && NMaterialEditorUI::DeleteSelectedNodes( State ) ) || bChanged;
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_V ) )
			{
				bChanged = NMaterialEditorUI::PasteNodes( State, State.PasteWorld ) || bChanged;
			}
			if ( ImGui::IsKeyChordPressed( ImGuiMod_Ctrl | ImGuiKey_D ) )
			{
				bChanged = NMaterialEditorUI::DuplicateSelectedNodes( State ) || bChanged;
			}
		}
	}
	ImGui::Text( "%s%s", State.FilePath.IsEmpty() ? NEditorCulture::Text( "（未保存）", "(unsaved)" ) : *State.FilePath, State.Material && State.Material->IsValid() ? "" : NEditorCulture::Text( "  [エラーあり]", "  [errors]" ) );
	if ( !State.StatusMessage.IsEmpty() )
	{
		ImGui::TextColored( State.bStatusIsError ? ImVec4( 1.0f, 0.5f, 0.5f, 1.0f ) : ImVec4( 0.6f, 0.85f, 0.6f, 1.0f ), "%s", *State.StatusMessage );
	}
	ImGui::Separator();

	const ImVec2 Avail = ImGui::GetContentRegionAvail();
	const float LeftWidth = 250.0f;
	const float RightWidth = 310.0f;
	const float DiagnosticsHeight = 130.0f;
	const float GraphWidth = NMath::Max( 200.0f, Avail.x - LeftWidth - RightWidth - 16.0f );

	// 左: ノードの一覧
	if ( ImGui::BeginChild( "##left", ImVec2( LeftWidth, Avail.y ), ImGuiChildFlags_Borders ) )
	{
		ImGui::TextDisabled( "%s", NEditorCulture::Text( "ノード（グラフの右クリックでも追加）", "Nodes (or right-click the graph)" ) );
		EMaterialNodeKind Kind = EMaterialNodeKind::Constant;
		if ( DrawPalette( State, State.SearchBuffer, nullptr, Kind ) )
		{
			NMaterialEditorUI::SelectNode( State, AddNodeAtFreePosition( State, Kind ) );
			bChanged = true;
		}
	}
	ImGui::EndChild();
	ImGui::SameLine();

	// 中央: グラフと診断
	ImGui::BeginGroup();
	if ( ImGui::BeginChild( "##graphpanel", ImVec2( GraphWidth, Avail.y - DiagnosticsHeight - 6.0f ), ImGuiChildFlags_None, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse ) )
	{
		bChanged = DrawGraph( State, 0.0f ) || bChanged;
	}
	ImGui::EndChild();
	if ( ImGui::BeginChild( "##diagnostics", ImVec2( GraphWidth, DiagnosticsHeight ), ImGuiChildFlags_Borders ) )
	{
		DrawDiagnostics( State );
	}
	ImGui::EndChild();
	ImGui::EndGroup();
	ImGui::SameLine();

	// 右: プレビュー・ノードの設定・パラメーター。プレビューは、選ぶノードで位置が変わらないように、いちばん上に置く
	if ( ImGui::BeginChild( "##right", ImVec2( RightWidth, Avail.y ), ImGuiChildFlags_Borders ) )
	{
		// パラメーターやピンの名前は自由に付けられるので、同じ名前の欄が混ざらないように、区分ごとに識別子を分ける
		ImGui::PushID( "Preview" );
		DrawPreview( State );
		ImGui::PopID();
		ImGui::Separator();
		if ( ImGui::CollapsingHeader( NEditorCulture::Text( "ノードの設定###SectionNode", "Node settings###SectionNode" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			ImGui::PushID( "Node" );
			bChanged = DrawDetails( State ) || bChanged;
			ImGui::PopID();
		}
		if ( ImGui::CollapsingHeader( NEditorCulture::Text( "パラメーター（プレビューの値）###SectionParameters", "Parameters (preview values)###SectionParameters" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			ImGui::PushID( "Parameters" );
			DrawParameters( State );
			ImGui::PopID();
		}
	}
	ImGui::EndChild();

	if ( bChanged )
	{
		MarkChanged( State );
	}
	// ドラッグや文字の入力が終わったら、そこまでを 1 つの編集として残す
	if ( State.bEditPending && !ImGui::IsAnyItemActive() && !ImGui::IsMouseDown( ImGuiMouseButton_Left ) )
	{
		NMaterialEditorUI::CommitEdit( State );
	}
	ImGui::End();
}
