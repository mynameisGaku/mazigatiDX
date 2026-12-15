
#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Profiler/ProfilerScope.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/World/WorldEditorMeshMaterialPanel.h"
#include "Library/Framework/Asset/EditorAssetInfo.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/Asset/Model/StaticModelSurfaceData.h"
#include "Library/Framework/Engine/Engine.h"
#include "Library/Framework/Material/MaterialSubsystem.h"
#include "Library/Framework/Render/Scene/SurfaceSceneCapture.h"
#include "Library/Platform/System/FileSystem.h"
#include "Library/Framework/World/Mesh/EditMeshPrimitives.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"
#include "Library/Framework/World/Runtime/WorldRender.h"

//=============================================================================
// ワールドエディタの、編集メッシュ（Mesh 部品）の画面
//   - 描画: メッシュを、実行時と同じ FMeshRenderer（NWorld::MakeMeshRenderer）で描く。内容が変わったときだけ、描く形を作り直す。
//   - 編集中: 頂点・辺・面を重ね描きし（選んだもの・マウスの下のもの）、ツールバー（押し出し・差す・消す・つなぐ・割る・材質）を出す。
//   - Inspector の Mesh 部品: 大きさ・材質の一覧と、編集の始め / 終わり。
//   編集の中身は World/Editor（EditorSession.h の「編集メッシュの編集」）。ここは画面だけ。
//=============================================================================
namespace
{
	using FState = FWorldEditorState;
	using NEditMesh::EEditMeshElement;

	// 選択中の要素を、ツールバーとビューポートに同じ名前で表示する。
	const char* ElementName( EEditMeshElement Element )
	{
		switch ( Element )
		{
		case EEditMeshElement::Vertex: return NEditorCulture::Text( "頂点", "Vertex" );
		case EEditMeshElement::Edge: return NEditorCulture::Text( "辺", "Edge" );
		case EEditMeshElement::Face: return NEditorCulture::Text( "面", "Face" );
		default: return "";
		}
	}

	ImU32 WithAlpha( ImU32 Color, int32 Alpha )
	{
		return ( Color & ~IM_COL32_A_MASK ) | ( static_cast<ImU32>( NMath::Clamp( Alpha, 0, 255 ) ) << IM_COL32_A_SHIFT );
	}

	FColor32 ToColor32( const float ( &Rgb )[3] )
	{
		const auto Byte = [] ( float V ) { return static_cast<uint8>( NMath::Clamp( static_cast<int32>( NMath::Round( V * 255.0f ) ), 0, 255 ) ); };
		return FColor32( Byte( Rgb[0] ), Byte( Rgb[1] ), Byte( Rgb[2] ), 255 );
	}

	void SectionLabel( const char* Text )
	{
		ImGui::Spacing();
		ImGui::TextColored( ImVec4( 0.55f, 0.75f, 1.0f, 1.0f ), "%s", Text );
	}
}

//=============================================================================
// 描く（キャッシュつき）
//=============================================================================
bool NWorldEditorUI::RecordMeshObject( FWorldEditorState& S, const FWorldObject& Object, const FTransform& Placed, FDrawContext& Draw, int32 CacheKey, CMeshSurfacePass* Scene, TOptional<uint32> Revision )
{
	PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "Mesh" );
	if ( !Object.Mesh.IsSet() || !Object.bEnabled )
	{
		return false;
	}
	FAssetEditorInfo* Info = S.AssetInfo.Get();
	if ( Info == nullptr )
	{
		return false;
	}

	FState::FMeshView& View = S.MeshViews.FindOrAdd( CacheKey );
	if ( !Revision.IsSet() || !View.Revision.IsSet() || View.Revision.GetValue() != Revision.GetValue() )
	{
		const uint64 Hash = Object.Mesh.GetValue().ComputeHash(); // 姿勢だけが変わった場合は描画用の形状を維持する。
		if ( !View.bBuilt || View.Hash != Hash )
		{
			PROFILE_SCOPE_OWNER( NProfileCategory::Debug, "WorldEditor", "BuildMesh" );
			View.Renderer = NWorld::MakeMeshRenderer( Object.Mesh.GetValue(), [Info]( const FString& Path ) { return Info->GetTexture( Path ); } );
			View.Hash = Hash;
			View.bBuilt = true;
		}
		View.Revision = Revision;
	}
	if ( !View.Renderer.IsValid() )
	{
		return false;
	}
	NWorld::RecordPlacedMesh( Draw, View.Renderer, Placed, Scene );
	return true;
}

void NWorldEditorUI::PruneMeshViews( FWorldEditorState& S, const TSet<int32>& Seen )
{
	TArray<int32> Gone;
	for ( const auto& Pair : S.MeshViews )
	{
		if ( !Seen.Contains( Pair.Key ) )
		{
			Gone.Add( Pair.Key );
		}
	}
	for ( const int32 Id : Gone )
	{
		S.MeshViews.Remove( Id );
	}
}

// 現在ownerが残っているmesh rendererの材質時計を一度だけ進める。
void NWorldEditorUI::UpdateMeshMaterialPreviews( FWorldEditorState& S, float32 DeltaTime )
{
	// viewごとのrenderer clockをRecordSceneより前に更新する。
	for ( auto& Pair : S.MeshViews )
	{
		FWorldEditorState::FMeshView& View = Pair.Value;
		if ( View.bBuilt )
		{
			View.Renderer.Update( DeltaTime );
		}
	}
}

//=============================================================================
// 作る・始める・終わる
//=============================================================================
void NWorldEditorUI::CreateMeshAtView( FWorldEditorState& S, EEditMeshPrimitive Kind )
{
	if ( S.Session.IsMeshEditing() )
	{
		S.Session.EndMeshEdit();
	}
	S.Session.CreateMesh( Kind, GetViewCenterPlacement( S ) );
}

void NWorldEditorUI::ToggleMeshEdit( FWorldEditorState& S )
{
	CWorldEditorSession& Session = S.Session;
	if ( Session.IsMeshEditing() )
	{
		Session.EndMeshEdit();
		return;
	}
	const int32 Id = Session.GetPrimary();
	if ( Id == WorldNoId || !Session.BeginMeshEdit( Id ) )
	{
		SetStatus( S, NEditorCulture::Text( "メッシュを選択してください", "Select a mesh" ), true );
	}
}

//=============================================================================
// 編集中の重ね描き
//=============================================================================
void NWorldEditorUI::DrawMeshOverlay( FWorldEditorState& S, ImDrawList* DrawList, const ImVec2& Origin )
{
	CWorldEditorSession& Session = S.Session;
	const FEditMesh* Mesh = Session.GetEditedMesh();
	if ( Mesh == nullptr )
	{
		return;
	}
	const FTransform World = Session.GetEditedWorldTransform();
	const FEditMeshSelection& Selection = Session.GetMeshSelection();
	const EEditMeshElement Element = Session.GetMeshElement();

	// 頂点の画面の位置
	const int32 NumVertices = Mesh->GetNumVertices();
	TArray<ImVec2> Pixels;
	TArray<bool> OnScreen;
	Pixels.Init( ImVec2( 0.0f, 0.0f ), NumVertices );
	OnScreen.Init( false, NumVertices );
	for ( int32 i = 0; i < NumVertices; ++i )
	{
		FVector2 Pixel;
		if ( Session.Camera.WorldToScreen( S.View, World.TransformPoint( Mesh->Vertices[i] ), Pixel ) )
		{
			Pixels[i] = ImVec2( Origin.x + Pixel.x, Origin.y + Pixel.y );
			OnScreen[i] = true;
		}
	}
	const auto Polygon = [&]( const TArray<int32>& Indices, TArray<ImVec2>& Out )
	{
		Out.Reset();
		for ( const int32 Index : Indices )
		{
			if ( !Mesh->Vertices.IsValidIndex( Index ) || !OnScreen[Index] )
			{
				return false;
			}
			Out.Add( Pixels[Index] );
		}
		return Out.Num() >= 3;
	};

	// 選んだ面（塗り）と、マウスの下の面
	TArray<ImVec2> Points;
	for ( const int32 Face : Selection.Faces )
	{
		if ( Mesh->Faces.IsValidIndex( Face ) && Polygon( Mesh->Faces[Face].Indices, Points ) )
		{
			DrawList->AddConvexPolyFilled( Points.GetData(), Points.Num(), IM_COL32( 255, 150, 40, 90 ) );
		}
	}
	const FEditMeshHit& Hover = S.HoverMeshHit;
	if ( Hover.bHit && Hover.Element == EEditMeshElement::Face && Mesh->Faces.IsValidIndex( Hover.Index ) && Polygon( Mesh->Faces[Hover.Index].Indices, Points ) )
	{
		DrawList->AddConvexPolyFilled( Points.GetData(), Points.Num(), IM_COL32( 255, 235, 120, 60 ) );
	}

	// 辺（多いときは、選んだものとマウスの下のものだけ）
	const TArray<int64> Edges = NEditMesh::GetAllEdges( *Mesh );
	const bool bDrawAllEdges = Edges.Num() <= 30000;
	if ( bDrawAllEdges )
	{
		for ( const int64 Edge : Edges )
		{
			int32 A = 0, B = 0;
			NEditMesh::SplitEdgeKey( Edge, A, B );
			if ( !OnScreen[A] || !OnScreen[B] )
			{
				continue;
			}
			DrawList->AddLine( Pixels[A], Pixels[B], IM_COL32( 15, 15, 25, 170 ), 3.0f );   // 暗い縁取りの上に明るい線（どの色の面の上でも見える）
			DrawList->AddLine( Pixels[A], Pixels[B], IM_COL32( 235, 240, 255, 230 ), 1.2f );
		}
	}
	for ( const int64 Edge : Selection.Edges )
	{
		int32 A = 0, B = 0;
		NEditMesh::SplitEdgeKey( Edge, A, B );
		if ( Mesh->Vertices.IsValidIndex( A ) && Mesh->Vertices.IsValidIndex( B ) && OnScreen[A] && OnScreen[B] )
		{
			DrawList->AddLine( Pixels[A], Pixels[B], NWorldEditorUI::ColorSelected, 3.0f );
		}
	}
	if ( Hover.bHit && Hover.Element == EEditMeshElement::Edge )
	{
		int32 A = 0, B = 0;
		NEditMesh::SplitEdgeKey( Hover.Edge, A, B );
		if ( Mesh->Vertices.IsValidIndex( A ) && Mesh->Vertices.IsValidIndex( B ) && OnScreen[A] && OnScreen[B] )
		{
			DrawList->AddLine( Pixels[A], Pixels[B], NWorldEditorUI::ColorHighlight, 3.0f );
		}
	}
	if ( Hover.bHit && Hover.Element == EEditMeshElement::Face && Mesh->Faces.IsValidIndex( Hover.Index ) && Polygon( Mesh->Faces[Hover.Index].Indices, Points ) )
	{
		for ( int32 i = 0; i < Points.Num(); ++i )
		{
			DrawList->AddLine( Points[i], Points[( i + 1 ) % Points.Num()], NWorldEditorUI::ColorHighlight, 2.0f );
		}
	}

	// 頂点（頂点の選択のときは大きく。多いときは、選んだものだけ）
	const bool bVertexMode = Element == EEditMeshElement::Vertex;
	if ( NumVertices <= 8000 )
	{
		TArray<bool> Used;
		Used.Init( false, NumVertices );
		for ( int32 Face = 0; Face < Mesh->GetNumFaces(); ++Face )
		{
			if ( !Mesh->IsFaceValid( Face ) )
			{
				continue;
			}
			for ( const int32 Index : Mesh->Faces[Face].Indices )
			{
				Used[Index] = true;
			}
		}
		for ( int32 i = 0; i < NumVertices; ++i )
		{
			if ( !Used[i] || !OnScreen[i] )
			{
				continue;
			}
			DrawList->AddCircleFilled( Pixels[i], bVertexMode ? 4.5f : 3.0f, IM_COL32( 15, 15, 25, 200 ) );
			DrawList->AddCircleFilled( Pixels[i], bVertexMode ? 3.0f : 2.0f, IM_COL32( 245, 248, 255, 255 ) );
		}
	}
	for ( const int32 Vertex : NEditMesh::GetAffectedVertices( *Mesh, Selection ) )
	{
		if ( OnScreen[Vertex] )
		{
			DrawList->AddCircleFilled( Pixels[Vertex], bVertexMode ? 5.0f : 3.0f, NWorldEditorUI::ColorSelected );
		}
	}
	if ( Hover.bHit && Hover.Element == EEditMeshElement::Vertex && Mesh->Vertices.IsValidIndex( Hover.Index ) && OnScreen[Hover.Index] )
	{
		DrawList->AddCircle( Pixels[Hover.Index], 8.0f, NWorldEditorUI::ColorHighlight, 16, 2.0f );
	}

	// 選択中の要素と数
	const int32 NumChosen = Element == EEditMeshElement::Vertex ? Selection.Vertices.Num() : Element == EEditMeshElement::Edge ? Selection.Edges.Num() : Selection.Faces.Num();
	const FString Text = FString::Printf( NEditorCulture::Text( "%s   選択 %d", "%s   %d selected" ), ElementName( Element ), NumChosen );
	// 左下（軸の目印の右）
	DrawList->AddText( ImVec2( Origin.x + 96.0f, Origin.y + S.ViewSize.y - 20.0f ), IM_COL32( 0, 0, 0, 220 ), UI_TEXT( Text ) );
	DrawList->AddText( ImVec2( Origin.x + 95.0f, Origin.y + S.ViewSize.y - 21.0f ), IM_COL32( 255, 205, 90, 245 ), UI_TEXT( Text ) );
}

//=============================================================================
// 編集中のツールバー
//=============================================================================
void NWorldEditorUI::DrawMeshToolbar( FWorldEditorState& S )
{
	CWorldEditorSession& Session = S.Session;
	if ( !Session.IsMeshEditing() )
	{
		return;
	}
	const bool bHasChosen = !Session.GetMeshSelection().IsEmpty();
	const bool bBusy = Session.IsGizmoDragging();

	// 前の部品の右に続けて置く。右端に収まらなければ、次の行に折り返す（ウィンドウが狭くても、はみ出さない）
	const auto Continue = [] ( float NextWidth )
	{
		const ImGuiStyle& Style = ImGui::GetStyle();
		const float Right = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - Style.WindowPadding.x;
		if ( ImGui::GetItemRectMax().x + Style.ItemSpacing.x + NextWidth <= Right )
		{
			ImGui::SameLine();
		}
	};
	const auto ButtonWidth = [] ( const char* Label ) { return ImGui::CalcTextSize( Label ).x + ImGui::GetStyle().FramePadding.x * 2.0f; };
	const float FieldHeight = ImGui::GetFrameHeight();

	// 選ぶ要素
	for ( int32 i = 0; i < 3; ++i )
	{
		const bool bActive = static_cast<int32>( Session.GetMeshElement() ) == i;
		if ( bActive )
		{
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::GetStyleColorVec4( ImGuiCol_ButtonActive ) );
		}
		if ( ImGui::Button( ElementName( static_cast<EEditMeshElement>( i ) ) ) )
		{
			Session.SetMeshElement( static_cast<EEditMeshElement>( i ) );
		}
		if ( bActive )
		{
			ImGui::PopStyleColor();
		}
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "%s  [%d]", "%s  [%d]" ), ElementName( static_cast<EEditMeshElement>( i ) ), i + 1 );
		}
		Continue( ButtonWidth( ElementName( static_cast<EEditMeshElement>( ( i + 1 ) % 3 ) ) ) );
	}

	ImGui::BeginDisabled( bBusy );
	if ( ImGui::Button( NEditorCulture::Text( "すべて", "All" ) ) )
	{
		Session.MeshSelectAll();
	}
	Continue( ButtonWidth( NEditorCulture::Text( "解除", "None" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "解除", "None" ) ) )
	{
		Session.MeshSelectNone();
	}
	Continue( ButtonWidth( NEditorCulture::Text( "反転", "Invert" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "反転", "Invert" ) ) )
	{
		Session.MeshInvertSelection();
	}
	Continue( ButtonWidth( NEditorCulture::Text( "連結", "Linked" ) ) );
	ImGui::BeginDisabled( !bHasChosen );
	if ( ImGui::Button( NEditorCulture::Text( "連結", "Linked" ) ) )
	{
		Session.MeshSelectLinked();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "連結部を選択  [L]", "Select linked  [L]" ) );
	}
	ImGui::EndDisabled();
	Continue( ButtonWidth( NEditorCulture::Text( "完了", "Done" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "完了", "Done" ) ) )
	{
		Session.EndMeshEdit();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "編集完了  [Tab]", "Finish  [Tab]" ) );
	}

	// 形を変える操作（選んだものが無いと、押せない）
	ImGui::BeginDisabled( !bHasChosen );
	ImGui::SetNextItemWidth( 56.0f );
	ImGui::DragFloat( "##ExtrudeDistance", &S.MeshExtrudeDistance, 0.02f, -100.0f, 100.0f, "%.2f" );
	Continue( ButtonWidth( NEditorCulture::Text( "押し出し", "Extrude" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "押し出し", "Extrude" ) ) && !Session.MeshExtrude( S.MeshExtrudeDistance ) )
	{
		SetStatus( S, NEditorCulture::Text( "面を選択してください", "Select faces" ), true );
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "押し出し距離", "Extrusion distance" ) );
	}
	Continue( 48.0f );
	ImGui::SetNextItemWidth( 48.0f );
	ImGui::DragFloat( "##InsetAmount", &S.MeshInsetAmount, 0.01f, 0.0f, 0.95f, "%.2f" );
	Continue( ButtonWidth( NEditorCulture::Text( "差し込み", "Inset" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "差し込み", "Inset" ) ) && !Session.MeshInset( S.MeshInsetAmount ) )
	{
		SetStatus( S, NEditorCulture::Text( "面を選択してください", "Select faces" ), true );
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "差し込み幅", "Inset amount" ) );
	}
	Continue( ButtonWidth( NEditorCulture::Text( "削除", "Delete" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "削除", "Delete" ) ) )
	{
		Session.MeshDeleteSelection();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "面を削除  [Del]", "Delete faces  [Del]" ) );
	}
	Continue( ButtonWidth( NEditorCulture::Text( "裏返す", "Flip" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "裏返す", "Flip" ) ) )
	{
		Session.MeshFlip();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "表裏を反転", "Flip faces" ) );
	}
	Continue( ButtonWidth( NEditorCulture::Text( "統合", "Merge" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "統合", "Merge" ) ) )
	{
		Session.MeshMerge();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "頂点を中心に統合", "Merge at center" ) );
	}
	Continue( ButtonWidth( NEditorCulture::Text( "分割", "Split" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "分割", "Split" ) ) )
	{
		Session.MeshSubdivide();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "四角形に分割", "Split into quads" ) );
	}
	Continue( ButtonWidth( NEditorCulture::Text( "三角形化", "Triangulate" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "三角形化", "Triangulate" ) ) )
	{
		Session.MeshTriangulate();
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "三角形に分割", "Split into triangles" ) );
	}
	ImGui::EndDisabled();
	Continue( 60.0f );
	ImGui::SetNextItemWidth( 60.0f );
	ImGui::DragFloat( "##WeldDistance", &S.MeshWeldDistance, 0.001f, 0.0001f, 10.0f, "%.4f" );
	Continue( ButtonWidth( NEditorCulture::Text( "溶接", "Weld" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "溶接", "Weld" ) ) && !Session.MeshWeld( S.MeshWeldDistance ) )
	{
		SetStatus( S, NEditorCulture::Text( "範囲内に頂点なし", "No nearby vertices" ) );
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "近い頂点を統合", "Merge nearby vertices" ) );
	}

	// 基本の形を足す
	Continue( 86.0f + FieldHeight );
	ImGui::SetNextItemWidth( 86.0f );
	const char* Shapes[NEditMesh::NumPrimitives]; // 追加メニューと同じ順序で形状名を並べる。
	for ( int32 Index = 0; Index < NEditMesh::NumPrimitives; ++Index )
	{
		Shapes[Index] = GetShapeLabel( static_cast<EEditMeshPrimitive>( Index ) );
	}
	ImGui::Combo( "##AppendKind", &S.MeshAppendKind, Shapes, NEditMesh::NumPrimitives );
	Continue( ButtonWidth( NEditorCulture::Text( "形状を追加", "Add shape" ) ) );
	if ( ImGui::Button( NEditorCulture::Text( "形状を追加", "Add shape" ) ) )
	{
		Session.MeshAppendPrimitive( static_cast<EEditMeshPrimitive>( S.MeshAppendKind ), GetViewCenterPlacement( S ) );
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "視点の中央に追加", "Add at view center" ) );
	}
	ImGui::EndDisabled();
}

//=============================================================================
// モデルと編集メッシュに共通の表面マテリアル
//=============================================================================
namespace
{
	// 確定時に一度だけ読み込む。表面に使えない材質は拒否し、表示だけができない場合は警告する。
	bool CanAssignMaterial( FState& S, const FString& Path )
	{
		if ( Path.IsEmpty() )
		{
			return true;
		}
		auto* Materials = GetAppSubsystem<CMaterialSubsystem>(); // 実行時にも同じキャッシュを使う。
		const auto Material = Materials && NWorld::IsValidMaterialAssetPath( Path ) ? Materials->LoadMaterial( Path ) : nullptr; // 不正な参照は読み込まない。
		if ( !Material || !NWorld::CanApplyMeshSurface( *Material ) )
		{
			NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "メッシュに使用できないマテリアル：", "Unsupported mesh material: " ) + Path, true );
			return false;
		}
		const auto& Program = Material->GetProgram(); // プレビューに対応しない場合も保存先のマテリアルは変更できる。
		if ( !CSurfaceSceneCapture::SupportsInputs( Program.bUsesOpaqueDepth, Program.bUsesGlassTransmission ) )
		{
			NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "割り当て済み。表示には DX12 で再起動してください", "Assigned. Restart with DX12 to preview." ), true );
			return true;
		}
		if ( Materials->GetCapabilities().bPixelShaders && !Material->PrepareShaders() )
		{
			NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "シェーダーを準備できません：", "Cannot prepare material shaders: " ) + Path, true );
			return false;
		}
		return true;
	}

	// 詳細欄を開いた際に一度だけ候補を作り、既存のアセット再走査で更新する。
	const TArray<FString>& GetMeshMaterialFiles( FState& S )
	{
		if ( const auto* Cached = S.ClassAssetFiles.Find( "MeshMaterial" ) )
		{
			return *Cached;
		}
		auto& Files = S.ClassAssetFiles.FindOrAdd( "MeshMaterial" ); // 複数のスロットやモデルから共有する一覧。
		if ( auto* Assets = NWorldEditorUI::GetAssets() )
		{
			const TArray<FString> Extensions = { ".gxmaterial", ".gxmaterialinstance" }; // 材質本体と、その設定を変えたインスタンス。
			Files = NFileSystem::ListFilesRecursive( Assets->GetRootDirectory(), Extensions );
			const FString EngineRoot = Assets->GetEngineContentDirectory(); // 同梱の表面はプロジェクトの候補の後に並べる。
			if ( !EngineRoot.IsEmpty() )
			{
				for ( const FString& File : NFileSystem::ListFilesRecursive( EngineRoot / "Materials/Surface", Extensions ) )
				{
					Files.Add( "Engine:/Materials/Surface/" + File );
				}
			}
		}
		return Files;
	}

	// ビューポートは現在の選択、詳細は固定先、単体の編集命令は指定した一体を使う。
	enum class EMaterialScope : uint8
	{
		Single, // 選択状態を参照しない。
		Viewport, // 見えない配置にはドロップしない。
		Details, // 錠をかけたパネルは固定先だけを変更する。
	};

	// 一回の操作中に対象の配列は増減しない。番号を保持し、書き込み時の再検索を省く。
	struct FMaterialTarget
	{
		int32 ObjectIndex; // ワールド内の配置の位置。
		int32 Count; // この部品にある材質スロットの数。
		bool bModel; // 真なら静的モデル、偽なら編集メッシュ。
	};

	// 有効なスロット数を返す。静的な面を取得できない配置にも単体での上書き解除は許す。
	int32 MaterialSlotCount( const FState& S, const FWorldObject& Object, bool bModel, bool bClearSaved )
	{
		if ( !bModel )
		{
			return Object.Mesh ? NMath::Max( Object.Mesh->Materials.Num(), 1 ) : 0;
		}
		if ( !Object.Model )
		{
			return 0;
		}
		const auto& Model = Object.Model.GetValue(); // 材質効果や変形が有効なモデルは対象にしない。
		if ( !S.AssetInfo || !Model.Clip.IsEmpty() || ( Model.MaterialEffect && Model.MaterialEffect->Effect.Material.bEnabled ) )
		{
			return bClearSaved ? Model.MaterialAssets.Num() : 0;
		}
		const auto* Data = S.AssetInfo->GetModelSurfaceData( Model.Path ); // モデルごとに保持されている描画面の情報。
		const int32 Count = Data ? Data->Materials.Num() : 0; // 既定のままのスロットも有効な解除先。
		return bClearSaved ? NMath::Max( Count, Model.MaterialAssets.Num() ) : Count;
	}

	// 詳細で選んだ二部品は、固定先または単一選択中の所有者だけに結び付ける。
	bool UsesComponentSelection( const FState& S, int32 ObjectId, bool bViewport )
	{
		if ( S.InspectorObject != ObjectId || S.InspectorComponents.Num() != 2 || !S.InspectorComponents.Contains( "Mesh" ) || !S.InspectorComponents.Contains( "Model" ) )
		{
			return false;
		}
		if ( S.PinnedObject != WorldNoId )
		{
			return !bViewport && S.PinnedObject == ObjectId;
		}
		return S.Session.GetSelection().Num() == 1 && S.Session.GetPrimary() == ObjectId;
	}

	// 適用先を先に確定する。ドロップ先に指定番号がなければ、他の選択物だけを変えることもない。
	TArray<FMaterialTarget> GetMaterialTargets( const FState& S, int32 ObjectId, int32 Slot, bool bModel, EMaterialScope Scope, bool bClearSaved = false )
	{
		TArray<FMaterialTarget> Targets; // 先頭は実際に操作した部品。
		const auto& World = S.Session.Document.Get(); // 選択の順序とワールドの並びは一致しない。
		const int32 First = World.FindIndexById( ObjectId ); // 同一配置に両部品がある場合は指定を厳守する。
		if ( First == INDEX_NONE || Slot < INDEX_NONE || ( Scope == EMaterialScope::Details && S.PinnedObject != WorldNoId && S.PinnedObject != ObjectId ) )
		{
			return Targets;
		}
		const auto Add = [&]( int32 Index, bool bUseModel )
		{
			const auto& Object = World.Objects[Index]; // 未表示の配置はビューポートからは書き換えない。
			if ( Scope == EMaterialScope::Viewport && ( !Object.bEnabled || S.HiddenInEditor.Contains( Object.Id ) ) )
			{
				return;
			}
			const int32 Count = MaterialSlotCount( S, Object, bUseModel, bClearSaved ); // Shift 時も個別の上限を使う。
			if ( Count > 0 && Slot < Count )
			{
				Targets.Add( FMaterialTarget{ Index, Count, bUseModel } );
			}
		};
		Add( First, bModel );
		if ( Targets.IsEmpty() || Scope == EMaterialScope::Single )
		{
			return Targets;
		}
		if ( UsesComponentSelection( S, ObjectId, Scope == EMaterialScope::Viewport ) )
		{
			Add( First, !bModel );
			return Targets;
		}
		const auto& Selection = S.Session.GetSelection(); // 選択外へのドロップでは既存の選択を変更しない。
		if ( ( Scope == EMaterialScope::Details && S.PinnedObject != WorldNoId ) || Selection.Num() < 2 || !Selection.Contains( ObjectId ) )
		{
			return Targets;
		}
		const TSet<int32> Selected( Selection ); // 配置を一度だけ走査し、選択数分の線形検索を避ける。
		Targets.Reserve( Selection.Num() );
		for ( int32 Index = 0; Index < World.Objects.Num(); ++Index )
		{
			const auto& Object = World.Objects[Index]; // 両部品を持つ場合は操作元と同じ種類を優先する。
			if ( Index != First && Selected.Contains( Object.Id ) && ( Object.Model || Object.Mesh ) )
			{
				Add( Index, Object.Model && ( bModel || !Object.Mesh ) );
			}
		}
		return Targets;
	}

	// 未設定のスロットは空のパスと区別しない。空欄を補うための配列は作らない。
	const FString& MaterialPath( const FWorldDefinition& World, const FMaterialTarget& Target, int32 Slot )
	{
		const auto& Object = World.Objects[Target.ObjectIndex]; // 表示中の部品または同じ番号を持つ選択物。
		if ( !Target.bModel )
		{
			return Object.Mesh->GetMaterial( Slot ).MaterialAsset;
		}
		static const FString Default; // モデル側は末尾の空スロットを保存しない。
		const auto& Paths = Object.Model->MaterialAssets; // 配置ごとの上書き。
		return Paths.IsValidIndex( Slot ) ? Paths[Slot] : Default;
	}

	// 表面とシェーダーを一度だけ調べ、最初の実変更で一回分の取り消しを記録する。戻り値には同じ材質の対象も含む。
	int32 AssignMaterial( FState& S, const TArray<FMaterialTarget>& Targets, int32 Slot, const FString& Path )
	{
		if ( Targets.IsEmpty() )
		{
			NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "変更できるマテリアルスロットがありません", "No editable material slots" ), true );
			return 0;
		}
		NWorldEditorUI::SetStatus( S, FString() ); // 以前の警告が次の割り当てに残らないようにする。
		if ( !CanAssignMaterial( S, Path ) )
		{
			return 0;
		}
		auto& Document = S.Session.Document; // 再指定だけのときは取り消し履歴も保存状態も変えない。
		FWorldDefinition* Edited = nullptr; // 部品の値だけを変更し、配置や選択は作り直さない。
		const auto Edit = [&]( int32 Index ) -> FWorldObject&
		{
			if ( !Edited )
			{
				Edited = &Document.BeginEdit();
			}
			return Edited->Objects[Index];
		};
		for ( const auto& Target : Targets )
		{
			const auto& Object = Document.Get().Objects[Target.ObjectIndex]; // 変更前の値。
			if ( Target.bModel )
			{
				const auto& Model = Object.Model.GetValue(); // 元のモデルファイルには書き込まない。
				TArray<FString> Changed = Model.MaterialAssets; // 空の途中要素は後ろの材質番号を保つために残す。
				if ( Slot == INDEX_NONE )
				{
					Changed.Init( Path, Target.Count );
				}
				else
				{
					if ( !Changed.IsValidIndex( Slot ) )
					{
						Changed.SetNum( Slot + 1 );
					}
					Changed[Slot] = Path;
				}
				while ( !Changed.IsEmpty() && Changed.Last().IsEmpty() )
				{
					Changed.Pop();
				}
				if ( Changed != Model.MaterialAssets || Model.bInvalidMaterialAssets )
				{
					auto& Saved = Edit( Target.ObjectIndex ).Model.GetValue(); // 既存の不正な参照の印も解除する。
					Saved.MaterialAssets = MoveTemp( Changed );
					Saved.bInvalidMaterialAssets = false;
				}
				continue;
			}
			const int32 Begin = Slot == INDEX_NONE ? 0 : Slot; // Shift の場合は先頭から。
			const int32 End = Slot == INDEX_NONE ? Target.Count : Slot + 1; // この部品での終端。
			for ( int32 Index = Begin; Index < End; ++Index )
			{
				if ( Object.Mesh->GetMaterial( Index ).MaterialAsset == Path )
				{
					continue;
				}
				auto& Materials = Edit( Target.ObjectIndex ).Mesh->Materials; // 暗黙の 0 番は初めて設定するときだけ作る。
				if ( Materials.IsEmpty() )
				{
					Materials.AddDefaulted();
				}
				Materials[Index].MaterialAsset = Path;
			}
		}
		return Targets.Num();
	}
}

bool NWorldEditorUI::SetMeshMaterialAsset( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path )
{
	return AssignMaterial( S, GetMaterialTargets( S, ObjectId, Slot, false, EMaterialScope::Single ), Slot, Path ) > 0;
}

bool NWorldEditorUI::SetModelMaterialAsset( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path )
{
	return AssignMaterial( S, GetMaterialTargets( S, ObjectId, Slot, true, EMaterialScope::Single, Path.IsEmpty() ), Slot, Path ) > 0;
}

int32 NWorldEditorUI::GetMaterialSelectionSize( const FWorldEditorState& S, int32 ObjectId, bool bViewport )
{
	if ( UsesComponentSelection( S, ObjectId, bViewport ) )
	{
		return S.InspectorComponents.Num();
	}
	if ( ( !bViewport && S.PinnedObject != WorldNoId ) || !S.Session.IsSelected( ObjectId ) )
	{
		return 1;
	}
	return S.Session.GetSelection().Num();
}

int32 NWorldEditorUI::CountViewportMaterialTargets( const FWorldEditorState& S, int32 ObjectId, int32 Slot, bool bModel )
{
	return GetMaterialTargets( S, ObjectId, Slot, bModel, EMaterialScope::Viewport ).Num();
}

int32 NWorldEditorUI::ApplyViewportMaterial( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path, bool bModel )
{
	return AssignMaterial( S, GetMaterialTargets( S, ObjectId, Slot, bModel, EMaterialScope::Viewport ), Slot, Path );
}

TArray<NWorldEditorUI::FMaterialSlotState> NWorldEditorUI::GetMaterialSlotStates( const FWorldEditorState& S, int32 ObjectId, int32 Count, bool bModel )
{
	TArray<FMaterialSlotState> Slots; // 複数選択のときだけ表示行に対応する集計を作る。
	if ( Count <= 0 || GetMaterialSelectionSize( S, ObjectId, false ) < 2 )
	{
		return Slots;
	}
	Slots.SetNum( Count );
	const auto& World = S.Session.Document.Get(); // 確定までは上書きに触れない。
	const auto Targets = GetMaterialTargets( S, ObjectId, INDEX_NONE, bModel, EMaterialScope::Details ); // 同じ部品の全行で検索結果を共有する。
	for ( const auto& Target : Targets )
	{
		const int32 End = NMath::Min( Count, NMath::Min( Target.Count, Targets[0].Count ) ); // 表示元と相手の両方にある番号だけを数える。
		for ( int32 Slot = 0; Slot < End; ++Slot )
		{
			auto& State = Slots[Slot]; // 混在が確定した後は数だけを更新する。
			++State.TargetCount;
			if ( !State.bMixed && State.TargetCount > 1 )
			{
				State.bMixed = MaterialPath( World, Targets[0], Slot ) != MaterialPath( World, Target, Slot );
			}
		}
	}
	return Slots;
}

void NWorldEditorUI::DrawSelectedComponentMaterials( FWorldEditorState& S, const FWorldObject& Object )
{
	using NEditorCulture::Text;
	if ( !ImGui::CollapsingHeader( Text( "マテリアル", "Materials" ), ImGuiTreeNodeFlags_DefaultOpen ) )
	{
		return;
	}
	const int32 MeshCount = MaterialSlotCount( S, Object, false, false ); // 材質未設定のメッシュにも 0 番がある。
	const int32 ModelCount = MaterialSlotCount( S, Object, true, false ); // 静的な面が使えない場合は 0。
	const bool bModel = ModelCount > MeshCount; // 表示元に全番号が揃っていれば片方にしかない行も編集できる。
	const int32 Count = NMath::Max( MeshCount, ModelCount ); // スロットの和集合。
	const auto& World = S.Session.Document.Get(); // 値の更新中も配置の並びは変わらない。
	const FMaterialTarget Source{ World.FindIndexById( Object.Id ), Count, bModel }; // 行ごとに配置を探し直さない。
	const auto Slots = GetMaterialSlotStates( S, Object.Id, Count, bModel ); // 表示と変更に同じ対象判定を使う。
	for ( int32 Slot = 0; Slot < Count; ++Slot )
	{
		ImGui::PushID( Slot );
		ImGui::Text( Text( "スロット %d", "Slot %d" ), Slot );
		if ( Slot >= MeshCount || Slot >= ModelCount )
		{
			ImGui::SameLine();
			ImGui::TextDisabled( "%s", bModel ? Text( "モデルのみ", "Model only" ) : Text( "メッシュのみ", "Mesh only" ) );
		}
		DrawMaterialAssetSlot( S, Object.Id, Slot, MaterialPath( World, Source, Slot ), bModel, Slots );
		ImGui::PopID();
	}
}

void NWorldEditorUI::DrawMaterialAssetSlot( FWorldEditorState& S, int32 ObjectId, int32 Slot, const FString& Path, bool bModel, const TArray<FMaterialSlotState>& Slots )
{
	using NEditorCulture::Text;
	const bool bMulti = Slots.IsValidIndex( Slot ); // 複数の配置または同じ配置の部品をまとめて編集する。
	const bool bMixed = bMulti && Slots[Slot].bMixed; // 表示元の値だけを選択全体の値として見せない。
	FString Candidate = Path; // 選択またはドロップが確定するまでは文書を編集しない。
	ImGui::SetNextItemWidth( -FLT_MIN );
	bool bChanged = NDebugUI::FileCombo( "##SurfaceMaterial", Candidate, GetMeshMaterialFiles( S ), Text( "既定", "Default" ), true, bMixed ); // 既定を選ぶと元の色や画像が復元される。
	if ( ImGui::IsItemHovered( ImGuiHoveredFlags_ForTooltip ) )
	{
		// 選択全体の確認は説明を表示する一行だけで行う。
		if ( bMulti )
		{
			ImGui::SetTooltip( Text( "適用対象 %d / %d", "Applies to %d of %d" ), Slots[Slot].TargetCount, GetMaterialSelectionSize( S, ObjectId, false ) );
		}
		else
		{
			ImGui::SetTooltip( "%s", Path.IsEmpty() ? Text( "表面マテリアル", "Surface material" ) : *Path );
		}
	}
	if ( ImGui::BeginDragDropTarget() )
	{
		const auto* Payload = ImGui::GetDragDropPayload(); // 型違いはドロップ先として強調しない。
		if ( Payload && Payload->IsDataType( AssetPayloadType ) && Payload->Data && Payload->DataSize > 1 )
		{
			const char* Data = static_cast<const char*>( Payload->Data ); // アセットブラウザーが渡した終端付きの相対パス。
			const FString Dropped( Data, Payload->DataSize - 1 ); // 有効な長さを越えて読み込まない。
			if ( Data[Payload->DataSize - 1] == 0 && !Dropped.IsEmpty() && NWorld::IsValidMaterialAssetPath( Dropped ) && ImGui::AcceptDragDropPayload( AssetPayloadType ) )
			{
				Candidate = Dropped;
				bChanged = true;
			}
		}
		ImGui::EndDragDropTarget();
	}
	if ( bChanged )
	{
		if ( bMulti )
		{
			AssignMaterial( S, GetMaterialTargets( S, ObjectId, Slot, bModel, EMaterialScope::Details ), Slot, Candidate );
		}
		else if ( bModel )
		{
			SetModelMaterialAsset( S, ObjectId, Slot, Candidate );
		}
		else
		{
			SetMeshMaterialAsset( S, ObjectId, Slot, Candidate );
		}
	}
}

//=============================================================================
// Inspector の Mesh 部品
//=============================================================================
void NWorldEditorUI::DrawMeshComponentBody( FWorldEditorState& S, const FWorldObject& Object )
{
	CWorldEditorSession& Session = S.Session;
	const int32 Id = Object.Id;
	const FEditMesh& Mesh = Object.Mesh.GetValue();
	const bool bEditing = Session.GetMeshObjectId() == Id;

	FVector3 Min = FVector3::Zero, Max = FVector3::Zero;
	const bool bHasBounds = Mesh.GetBounds( Min, Max );
	ImGui::TextDisabled( NEditorCulture::Text( "頂点 %d   面 %d（三角形 %d）", "%d vertices, %d faces (%d triangles)" ), Mesh.GetNumVertices(), Mesh.GetNumFaces(), Mesh.GetNumTriangles() );
	if ( bHasBounds )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "サイズ %.2f × %.2f × %.2f", "size %.2f x %.2f x %.2f" ), Max.x - Min.x, Max.y - Min.y, Max.z - Min.z );
	}
	const int32 NumOpen = NEditMesh::CountOpenEdges( Mesh );
	if ( NumOpen > 0 )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "開いた辺 %d", "%d open edges" ), NumOpen );
	}

	if ( ImGui::Button( bEditing ? NEditorCulture::Text( "編集完了  [Tab]", "Finish editing  [Tab]" ) : NEditorCulture::Text( "メッシュを編集  [Tab]", "Edit mesh  [Tab]" ) ) )
	{
		if ( bEditing )
		{
			Session.EndMeshEdit();
		}
		else
		{
			Session.BeginMeshEdit( Id );
		}
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "頂点・辺・面の編集", "Edit geometry" ) );
	}

	float32 Smooth = Mesh.SmoothAngle;
	ImGui::SetNextItemWidth( 120.0f );
	if ( ImGui::SliderFloat( NEditorCulture::Text( "平滑化角度", "Smooth angle" ), &Smooth, 0.0f, 90.0f, "%.0f deg" ) )
	{
		NWorldEdit::EditObject( Session.Document, Id, "Inspector.Mesh.Smooth" )->Mesh.GetValue().SmoothAngle = Smooth;
	}
	if ( ImGui::IsItemHovered() )
	{
		ImGui::SetTooltip( NEditorCulture::Text( "平滑化する最大角度", "Maximum smooth angle" ) );
	}

	// 材質
	SectionLabel( NEditorCulture::Text( "マテリアル", "Materials" ) );
	const int32 Count = Mesh.Materials.Num(); // ドロップで初めて 0 番を作ったフレームに、同じ入力欄を二度描かない。
	const auto Slots = GetMaterialSlotStates( S, Id, NMath::Max( 1, Count ), false ); // 材質がない形状にも 0 番を表示する。
	if ( Count == 0 )
	{
		DrawMaterialAssetSlot( S, Id, 0, FString(), false, Slots );
	}
	int32 RemoveIndex = -1;
	for ( int32 i = 0; i < Count; ++i )
	{
		ImGui::PushID( i );
		// UI変更でmaterial配列参照を保持しないslot設定値。
		const FEditMeshMaterial Material = Mesh.Materials[i];
		FString Title = FString::Printf( "%d  %s", i, Material.Name.IsEmpty() ? NEditorCulture::Text( "無名", "Unnamed" ) : *Material.Name );
		const bool bOpen = ImGui::TreeNodeEx( "##Material", ImGuiTreeNodeFlags_AllowOverlap | ImGuiTreeNodeFlags_DefaultOpen, "%s", UI_TEXT( Title ) );
		ImGui::SameLine( ImGui::GetWindowWidth() - 36.0f );
		if ( ImGui::SmallButton( "x" ) )
		{
			RemoveIndex = i;
		}
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "削除して 0 に戻す", "Remove and reset to 0" ) );
		}
		if ( bOpen )
		{
			DrawMaterialAssetSlot( S, Id, i, Material.MaterialAsset, false, Slots );
			FString Name = Material.Name;
			ImGui::SetNextItemWidth( -FLT_MIN );
			if ( NDebugUI::InputStringWithHint( "##Name", NEditorCulture::Text( "名前", "Name" ), Name ) )
			{
				NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Mesh.Name.%d", i ) )->Mesh.GetValue().Materials[i].Name = Name;
			}
			float Color[3] = { Material.Color.r / 255.0f, Material.Color.g / 255.0f, Material.Color.b / 255.0f };
			if ( ImGui::ColorEdit3( NEditorCulture::Text( "色", "Color" ), Color, ImGuiColorEditFlags_NoInputs ) )
			{
				const FColor32 Picked = ToColor32( Color );
				FEditMeshMaterial& Target = NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Mesh.Color.%d", i ) )->Mesh.GetValue().Materials[i];
				Target.Color = Picked;
			}
			FString Texture = Material.Texture;
			bool bChanged = false;
			ImGui::TextUnformatted( NEditorCulture::Text( "画像", "Image" ) );
			ImGui::SetNextItemWidth( -FLT_MIN );
			bChanged = NDebugUI::FileCombo( "##Texture", Texture, S.TextureFiles, NEditorCulture::Text( "なし", "None" ) );
			if ( bChanged )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Mesh.GetValue().Materials[i].Texture = Texture;
			}
			if ( !Texture.IsEmpty() && S.AssetInfo.IsValid() && !S.AssetInfo->Exists( Texture ) )
			{
				ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), NEditorCulture::Text( "未検出：%s", "Missing: %s" ), UI_TEXT( Texture ) );
			}
			float32 Tile = Material.Tile;
			if ( ImGui::DragFloat( NEditorCulture::Text( "タイル幅 (m)", "Tile (m)" ), &Tile, 0.02f, 0.01f, 1000.0f, "%.2f" ) )
			{
				NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Mesh.Tile.%d", i ) )->Mesh.GetValue().Materials[i].Tile = NMath::Max( Tile, 0.001f );
			}
			float32 Offset[2] = { Material.Offset.x, Material.Offset.y };
			if ( ImGui::DragFloat2( NEditorCulture::Text( "オフセット", "Offset" ), Offset, 0.01f ) )
			{
				NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Mesh.Offset.%d", i ) )->Mesh.GetValue().Materials[i].Offset = FVector2( Offset[0], Offset[1] );
			}
			bool bTwoSided = Material.bTwoSided;
			if ( ImGui::Checkbox( NEditorCulture::Text( "両面", "Two-sided" ), &bTwoSided ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Mesh.GetValue().Materials[i].bTwoSided = bTwoSided;
			}
			if ( bEditing )
			{
				ImGui::BeginDisabled( Session.GetMeshSelection().IsEmpty() );
				if ( ImGui::Button( NEditorCulture::Text( "選択面に割り当て", "Assign to selection" ) ) )
				{
					Session.MeshSetMaterial( i );
				}
				ImGui::EndDisabled();
			}
			ImGui::Separator();
			// 現在のslot効果を一時値で編集し、変更後に一度だけdocumentへ戻す。
			FMeshMaterialEffectDefinition Effect = Material.Effect;
			FString EffectTexture = Material.Texture;
			// viewportが前frameまでに作った選択objectのpreview renderer。
			FWorldEditorState::FMeshView* MeshView = S.MeshViews.Find( Id );
			FMeshRenderer* PreviewRenderer = MeshView != nullptr && MeshView->bBuilt ? &MeshView->Renderer : nullptr;
			// 切替と数値入力の終了を呼出側のworld履歴へ通知する。
			bool bEffectInputEnded = false;
			if ( NWorldEditorUI::DrawMeshMaterialEffectPanel( Effect, EffectTexture, S.TextureFiles, PreviewRenderer, bEffectInputEnded ) )
			{
				FWorldObject* EditedObject = NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Mesh.MaterialEffect.%d.%d", Id, i ) );
				if ( EditedObject != nullptr && EditedObject->Mesh.IsSet() && EditedObject->Mesh.GetValue().Materials.IsValidIndex( i ) )
				{
					EditedObject->Mesh.GetValue().Materials[i].Effect = Effect;
					EditedObject->Mesh.GetValue().Materials[i].Texture = EffectTexture;
				}
			}
			if ( bEffectInputEnded )
			{
				Session.Document.EndEditSession();
			}
			ImGui::TreePop();
		}
		ImGui::PopID();
	}
	if ( RemoveIndex >= 0 )
	{
		// 同frameの入力で保存された変更を保つ最新documentから削除する。
		const FWorldObject* CurrentObject = Session.Document.Get().FindObject( Id );
		if ( CurrentObject == nullptr || !CurrentObject->Mesh.IsSet() )
		{
			return;
		}
		FEditMesh Edited = CurrentObject->Mesh.GetValue();
		NEditMesh::RemoveMaterial( Edited, RemoveIndex );
		NWorldEdit::EditObject( Session.Document, Id )->Mesh = Edited;
	}
	if ( ImGui::Button( NEditorCulture::Text( "マテリアルを追加", "Add material" ) ) )
	{
		// 同frameの入力で保存された変更を保つ最新documentから追加する。
		const FWorldObject* CurrentObject = Session.Document.Get().FindObject( Id );
		if ( CurrentObject == nullptr || !CurrentObject->Mesh.IsSet() )
		{
			return;
		}
		FEditMesh Edited = CurrentObject->Mesh.GetValue();
		FEditMeshMaterial Fresh;
		Fresh.Name = FString::Printf( "Material %d", Edited.Materials.Num() );
		// 材質が 0 個のとき、面は既定の材質を使っている。足した材質が、いまの見た目と同じ 0 番になるように、先に既定の 1 つを足す
		if ( Edited.Materials.IsEmpty() )
		{
			Edited.Materials.Add( FEditMeshMaterial() );
		}
		else
		{
			Fresh.Color = Edited.Materials.Last().Color;
		}
		Edited.Materials.Add( Fresh );
		NWorldEdit::EditObject( Session.Document, Id )->Mesh = Edited;
	}
}
