#include "Library/DebugUI/Common/EditorCulture.h"
#include "Library/Core/Collection/ArrayView.h"
#include "Library/Core/Collection/Map.h"
#include "Library/Core/Render/SceneMeteringMask.h"
#include "Library/Core/Types/Numeric.h"
#include "Library/Core/Types/TypeTraits.h"
#include "Library/DebugUI/Common/EditorCommon.h"
#include "Library/DebugUI/Asset/AssetBrowser.h"
#include "Library/DebugUI/Common/ImGuiTexture.h"
#include "Library/DebugUI/World/WorldEditorInternal.h"
#include "Library/DebugUI/World/WorldEditorModelMaterialPanel.h"
#include "Library/Framework/Asset/AssetSubsystem.h"
#include "Library/Framework/World/Editor/EditorOutliner.h"
#include "Library/Framework/World/Runtime/WorldCollision.h"
#include "Library/Framework/World/Definition/WorldHierarchy.h"

//=============================================================================
// インスペクター
//=============================================================================
namespace
{
	using FState = FWorldEditorState;
	using NWorldEditorUI::ObjectLabel;
	using NWorldEditorUI::SectionTitle;

	const char* const BusNames[] = { "Master", "Music", "Sfx", "Ambient", "Voice", "Ui" };
	const char* const PropTypeNames[] = { "Bool", "Int", "Float", "String", "Vector3", "Asset", "Object" };

	// 項目を 1 つ、「リセット」の小さなボタンつきで出す
	bool ResetButton( const char* Id )
	{
		ImGui::SameLine();
		const bool bPressed = ImGui::SmallButton( Id );
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "リセット", "Reset" ) );
		}
		return bPressed;
	}

	// 部品の見出し: 右端に削除ボタン。開いているときに true
	bool ComponentHeader( const char* Title, bool& bOutRemove )
	{
		bOutRemove = false;
		const bool bOpen = ImGui::CollapsingHeader( Title, ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_AllowOverlap );
		ImGui::SameLine( ImGui::GetWindowWidth() - 36.0f );
		ImGui::PushID( Title );
		bOutRemove = ImGui::SmallButton( "x" );
		if ( ImGui::IsItemHovered() )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "削除", "Remove" ) );
		}
		ImGui::PopID();
		return bOpen;
	}

	void DrawAssetPathField( FState& S, const char* Label, FString& Path, const TArray<FString>& Files, bool& bOutChanged )
	{
		ImGui::TextUnformatted( Label );
		// 専用のエディタがある種類（.gxeffect / .gxmodelanim / .gxworld など）の欄には、右に Open ボタンを出す（ツール同士の連携）
		EAssetBrowserKind Kind = EAssetBrowserKind::Texture;
		const bool bCanOpen = !Path.IsEmpty() && NDebugUI::TryGetAssetBrowserKind( Path, Kind ) && NDebugUI::HasEditor( Kind ) && S.AssetInfo.IsValid() && S.AssetInfo->Exists( Path );
		ImGui::SetNextItemWidth( bCanOpen ? -56.0f : -FLT_MIN );
		ImGui::PushID( Label );
		bOutChanged = NDebugUI::FileCombo( "##Path", Path, Files, NEditorCulture::Text( "なし", "None" ) );
		if ( bCanOpen )
		{
			ImGui::SameLine();
			if ( ImGui::Button( NEditorCulture::Text( "開く", "Open" ) ) )
			{
				NDebugUI::RequestOpenAssetInEditor( Path );
			}
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( NEditorCulture::Text( "%s を開く", "Open %s" ), NDebugUI::ToString( Kind ) );
			}
		}
		ImGui::PopID();
		if ( !Path.IsEmpty() && S.AssetInfo.IsValid() && !S.AssetInfo->Exists( Path ) )
		{
			ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), NEditorCulture::Text( "未検出：%s", "Missing: %s" ), UI_TEXT( Path ) );
		}
	}

	// スケール行の鍵は比率の維持、各行の矢印はその項目だけの初期化に使う。
	bool TransformButton( bool bLock, bool bClosed )
	{
		using NEditorCulture::Text;
		const float32 Size = ImGui::GetFrameHeight(); // 数値欄と同じ高さの押下領域。
		const bool bClicked = ImGui::InvisibleButton( bLock ? "##scaleLock" : "##reset", ImVec2( Size, Size ), ImGuiButtonFlags_EnableNav ); // 行内で用途を分ける。
		const bool bHover = ImGui::IsItemHovered(); // ポインターを重ねた操作を強調する。
		const ImVec2 Min = ImGui::GetItemRectMin(); // 記号を描く範囲の左上。
		const float32 Unit = Size / 20.0f; // 画面倍率に合わせる基準。
		const auto Point = [&]( float32 X, float32 Y ) { return ImVec2( Min.x + X * Unit, Min.y + Y * Unit ); }; // ボタン内の描画位置。
		auto& Draw = *ImGui::GetWindowDrawList(); // パネルと同じクリップ範囲を使う。
		const ImU32 Ink = ImGui::GetColorU32( bHover || bClosed ? ImGuiCol_Text : ImGuiCol_TextDisabled ); // 鍵を閉じた状態を明るくする。
		if ( bHover || bClosed )
		{
			Draw.AddRectFilled( Min, ImGui::GetItemRectMax(), ImGui::GetColorU32( bClosed ? ImGuiCol_ButtonActive : ImGuiCol_ButtonHovered ), 3 );
		}
		if ( bLock )
		{
			Draw.PathArcTo( Point( 10, 7 ), 3 * Unit, -NMath::PI, 0.0f, 12 );
			Draw.PathStroke( Ink, 0, 1.5f * Unit );
			Draw.AddLine( Point( 7, 7 ), Point( 7, 11 ), Ink, 1.5f * Unit );
			if ( bClosed )
			{
				Draw.AddLine( Point( 13, 7 ), Point( 13, 11 ), Ink, 1.5f * Unit );
			}
			Draw.AddRectFilled( Point( 5, 10 ), Point( 15, 17 ), Ink, 1.5f * Unit );
			ImGui::SetItemTooltip( "%s", bClosed ? Text( "スケールの固定を解除", "Unlock scale" ) : Text( "スケールの比率を固定", "Lock scale ratio" ) );
		}
		else
		{
			Draw.PathArcTo( Point( 10, 10 ), 5 * Unit, -2.65f, 2.48f, 18 );
			Draw.PathStroke( Ink, 0, 1.5f * Unit );
			Draw.AddTriangleFilled( Point( 4, 10 ), Point( 4, 4 ), Point( 10, 9 ), Ink );
			ImGui::SetItemTooltip( "%s", Text( "既定値に戻す", "Reset to default" ) );
		}
		return bClicked;
	}

	// 操作開始時の比率から毎回計算する。途中でゼロを通ってもドラッグ開始時の比率を失わない。
	FVector3 LinkedScale( const FVector3& Before, int32 Axis, float32 Value )
	{
		auto* Storage = ImGui::GetStateStorage(); // 編集欄を所有するウィンドウに開始時の三軸を預ける。
		FVector3 Start = Before; // 入力開始時点のスケール。
		for ( int32 Index = 0; Index < 3; ++Index )
		{
			const ImGuiID Key = ImGui::GetID( Index ); // 編集対象と操作中の軸ごとに分離する。
			if ( ImGui::IsItemActivated() )
			{
				Storage->SetFloat( Key, Before[Index] );
			}
			Start[Index] = Storage->GetFloat( Key, Before[Index] );
		}
		FVector3 Result = Start; // 基準の軸だけがゼロなら、残りの軸を維持する。
		if ( Start[Axis] != 0.0f )
		{
			Result *= Value / Start[Axis];
		}
		else if ( Start.IsNearlyZero( 0.0f ) )
		{
			Result = FVector3::One * Value;
		}
		Result[Axis] = Value;
		return Result;
	}

	// 位置・回転・スケールは左端と各入力欄をそろえ、幅が足りないときだけ見出しを一段上げる。
	void DrawTransformSection( FState& S, const FWorldObject& Object )
	{
		using NEditorCulture::Text;
		if ( !ImGui::CollapsingHeader( Text( "トランスフォーム###Transform", "Transform###Transform" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			return;
		}
		const int32 Id = Object.Id; // 編集による文書の更新後も同じ対象を指定する。
		const bool bHasParent = Object.Parent != WorldNoId; // 子の場合だけワールド位置を併記する。
		const FWorldTransform Local = Object.Transform; // 編集を確定する前の相対座標。
		const float32 Width = ImGui::GetContentRegionAvail().x; // スクロールバーを除くパネルの幅。
		const float32 Button = ImGui::GetFrameHeight(); // 鍵とリセットの幅。
		const float32 Gap = 2.0f; // 三軸間の間隔。
		const float32 LabelWidth = NMath::Max( ImGui::CalcTextSize( Text( "スケール", "Scale" ) ).x + Button + 6, ImGui::CalcTextSize( Text( "回転", "Rotation" ) ).x + 8 ); // 最も長い見出しと鍵を収める。
		const bool bStack = Width < LabelWidth + Button + 3 * 34 + 3 * Gap; // 狭いときも三軸は横に並べる。
		const float32 Indent = bStack ? 0.0f : NMath::Max( LabelWidth, NMath::Floor( Width * 0.29f ) ); // 数値欄の開始位置。
		const float32 FieldWidth = NMath::Max( 8.0f, NMath::Floor( ( Width - Indent - Button - 3 * Gap ) / 3 ) ); // 右端にはリセットの余白を常に残す。
		constexpr ImU32 Colors[] = { IM_COL32( 218, 66, 71, 255 ), IM_COL32( 92, 176, 58, 255 ), IM_COL32( 46, 135, 234, 255 ) }; // X、Y、Z の目印。
		ImGui::PushID( Id );
		ImGui::PushStyleColor( ImGuiCol_FrameBg, IM_COL32( 15, 15, 15, 255 ) );
		ImGui::PushStyleVar( ImGuiStyleVar_FrameRounding, 3.0f );
		// 一つの軸の入力を行単位で記録し、リセットだけは独立して元に戻せるようにする。
		const auto DrawRow = [&]( const char* Key, const char* Label, FVector3 FWorldTransform::* Field, float32 Step, const FVector3& DefaultValue )
		{
			ImGui::PushID( Key );
			const float32 Left = ImGui::GetCursorPosX(); // この行の左端。
			const bool bScale = Field == &FWorldTransform::Scale; // スケールにだけ鍵を置く。
			FVector3 Current = Local.*Field; // 確定前の三軸の値。
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted( Label );
			if ( bScale )
			{
				ImGui::SameLine( 0, Gap );
				ImGui::SetCursorPosX( Left + ( bStack ? Width : Indent ) - Button - Gap );
				if ( TransformButton( true, S.bUniformScale ) )
				{
					S.bUniformScale = !S.bUniformScale;
				}
			}
			if ( !bStack )
			{
				ImGui::SameLine( 0, Gap );
				ImGui::SetCursorPosX( Left + Indent );
			}
			for ( int32 Axis = 0; Axis < 3; ++Axis )
			{
				if ( Axis > 0 )
				{
					ImGui::SameLine( 0, Gap );
				}
				ImGui::PushID( Axis );
				ImGui::SetNextItemWidth( FieldWidth );
				const char* Format = FieldWidth < 40 ? "%.3g" : ( Field == &FWorldTransform::RotationDegrees ? "%.1f" : "%.3f" ); // 狭い欄でも表示だけを丸める。
				float32 Input = Current[Axis]; // 他軸に反映する前の値。
				const bool bChanged = ImGui::DragFloat( "##axis", &Input, Step, 0, 0, Format, ImGuiSliderFlags_NoRoundToFormat ); // ドラッグと直接入力を共用する。
				if ( bScale && S.bUniformScale && ( ImGui::IsItemActivated() || bChanged ) )
				{
					Current = LinkedScale( Current, Axis, Input );
				}
				else if ( bChanged )
				{
					Current[Axis] = Input;
				}
				const ImVec2 Min = ImGui::GetItemRectMin(); // 入力欄の左に軸色を重ねる。
				ImGui::GetWindowDrawList()->AddRectFilled( ImVec2( Min.x, Min.y + 1 ), ImVec2( Min.x + 3, ImGui::GetItemRectMax().y - 1 ), Colors[Axis], 1.5f );
				ImGui::SetItemTooltip( "%s %c  %.7g", Label, 'X' + Axis, Input );
				ImGui::PopID();
			}
			const bool bChanged = !Current.Equals( Local.*Field, 0.0f ); // 変更のない行を履歴に積まない。
			bool bReset = false; // 既定値との差があるときだけ矢印を表示する。
			if ( !Current.Equals( DefaultValue, 0.0f ) )
			{
				ImGui::SameLine( 0, Gap );
				bReset = TransformButton( false, false );
			}
			if ( bReset || ( bChanged && NMath::IsFinite( Current.x ) && NMath::IsFinite( Current.y ) && NMath::IsFinite( Current.z ) ) )
			{
				NWorldEdit::EditObject( S.Session.Document, Id, bReset ? nullptr : Key )->Transform.*Field = bReset ? DefaultValue : Current;
			}
			ImGui::PopID();
		};
		DrawRow( "Inspector.Position", Text( "位置", "Location" ), &FWorldTransform::Position, 0.05f, FVector3::Zero );
		DrawRow( "Inspector.Rotation", Text( "回転", "Rotation" ), &FWorldTransform::RotationDegrees, 0.5f, FVector3::Zero );
		DrawRow( "Inspector.Scale", Text( "スケール", "Scale" ), &FWorldTransform::Scale, 0.01f, FVector3::One );
		ImGui::PopStyleVar();
		ImGui::PopStyleColor();
		ImGui::PopID();
		if ( bHasParent )
		{
			const FTransform World = NWorld::ComputeWorldTransform( S.Session.Document.Get(), Id ); // 子の編集中にも現在のワールド位置を参照できるようにする。
			ImGui::TextDisabled( Text( "ワールド  %.3f  %.3f  %.3f", "World position  %.3f  %.3f  %.3f" ), World.Position.x, World.Position.y, World.Position.z );
		}
	}

	void DrawTagsSection( FState& S, const FWorldObject& Object )
	{
		CWorldEditorSession& Session = S.Session;
		SectionTitle( NEditorCulture::Text( "タグ", "Tags" ) );

		const TArray<FString> Tags = Object.Tags;
		for ( int32 i = 0; i < Tags.Num(); ++i )
		{
			ImGui::PushID( i );
			if ( i > 0 && ImGui::GetContentRegionAvail().x > ImGui::CalcTextSize( UI_TEXT( Tags[i] ) ).x + 60.0f )
			{
				ImGui::SameLine();
			}
			ImGui::PushStyleColor( ImGuiCol_Button, ImVec4( 0.25f, 0.38f, 0.58f, 1.0f ) );
			const FString Chip = Tags[i] + "  x";
			if ( ImGui::SmallButton( UI_TEXT( Chip ) ) )
			{
				NWorldEdit::RemoveTag( Session.Document, Object.Id, Tags[i] );
			}
			ImGui::PopStyleColor();
			ImGui::PopID();
		}
		if ( Tags.IsEmpty() )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "なし", "None" ) );
		}

		ImGui::SetNextItemWidth( 140.0f );
		const bool bEnter = NDebugUI::InputStringWithHint( "##NewTag", NEditorCulture::Text( "新規タグ", "New tag" ), S.NewTag, ImGuiInputTextFlags_EnterReturnsTrue );
		ImGui::SameLine();
		if ( ( ImGui::Button( NEditorCulture::Text( "タグを追加", "Add tag" ) ) || bEnter ) && !S.NewTag.TrimStartAndEnd().IsEmpty() )
		{
			NWorldEdit::AddTag( Session.Document, Object.Id, S.NewTag );
			S.NewTag = FString();
		}

		// すでにワールドにあるタグから選ぶ
		TArray<FString> Known;
		for ( const FWorldObject& Other : Session.Document.Get().Objects )
		{
			for ( const FString& Tag : Other.Tags )
			{
				if ( !Object.HasTag( Tag ) )
				{
					Known.AddUnique( Tag );
				}
			}
		}
		if ( !Known.IsEmpty() )
		{
			Known.Sort();
			ImGui::SameLine();
			ImGui::SetNextItemWidth( 120.0f );
			if ( ImGui::BeginCombo( "##KnownTags", NEditorCulture::Text( "既存...", "Existing..." ), ImGuiComboFlags_HeightLarge ) )
			{
				for ( const FString& Tag : Known )
				{
					if ( ImGui::Selectable( UI_TEXT( Tag ) ) )
					{
						NWorldEdit::AddTag( Session.Document, Object.Id, Tag );
					}
				}
				ImGui::EndCombo();
			}
		}
	}

	void DrawPropEditor( FState& S, const FWorldObject& Object, const FWorldProp& Prop )
	{
		CWorldEditorSession& Session = S.Session;
		FWorldProp Edited = Prop;
		const FString Key = "Inspector.Prop." + Prop.Name;
		bool bChanged = false;
		ImGui::SetNextItemWidth( -FLT_MIN );
		switch ( Prop.Type )
		{
		case EWorldPropType::Bool: bChanged = ImGui::Checkbox( "##V", &Edited.bValue ); break;
		case EWorldPropType::Int: bChanged = ImGui::InputScalar( "##V", ImGuiDataType_S64, &Edited.IntValue ); break;
		case EWorldPropType::Float: bChanged = ImGui::DragScalar( "##V", ImGuiDataType_Double, &Edited.FloatValue, 0.01f, nullptr, nullptr, "%.4f" ); break;
		case EWorldPropType::String: bChanged = NDebugUI::InputString( "##V", Edited.StringValue ); break;
		case EWorldPropType::Vector3: bChanged = ImGui::DragFloat3( "##V", &Edited.VectorValue.x, 0.05f ); break;
		case EWorldPropType::Asset:
		{
			// 画像・モデル・音のどれのファイルでも選べるように、全部をまとめた一覧から
			TArray<FString> All = S.ModelFiles;
			All.Append( S.TextureFiles );
			All.Append( S.SoundFiles );
			bChanged = NDebugUI::FileCombo( "##V", Edited.StringValue, All, NEditorCulture::Text( "なし", "None" ) );
			break;
		}
		case EWorldPropType::Object:
		{
			const FWorldObject* Target = Session.Document.Get().FindObject( Edited.ObjectId );
			const FString Preview = Edited.ObjectId == WorldNoId ? FString( NEditorCulture::Text( "なし", "None" ) ) : Target != nullptr ? ObjectLabel( *Target ) : FString::Printf( NEditorCulture::Text( "不明 #%d", "Missing #%d" ), Edited.ObjectId );
			if ( Edited.ObjectId != WorldNoId && Target == nullptr )
			{
				ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ) );
			}
			const bool bOpen = ImGui::BeginCombo( "##V", UI_TEXT( Preview ) );
			if ( Edited.ObjectId != WorldNoId && Target == nullptr )
			{
				ImGui::PopStyleColor();
			}
			if ( bOpen )
			{
				if ( ImGui::Selectable( NEditorCulture::Text( "なし", "None" ), Edited.ObjectId == WorldNoId ) )
				{
					Edited.ObjectId = WorldNoId;
					bChanged = true;
				}
				for ( const FWorldObject& Other : Session.Document.Get().Objects )
				{
					if ( Other.Id == Object.Id )
					{
						continue;
					}
					if ( ImGui::Selectable( UI_TEXT( ObjectLabel( Other ) ), Other.Id == Edited.ObjectId ) )
					{
						Edited.ObjectId = Other.Id;
						bChanged = true;
					}
				}
				ImGui::EndCombo();
			}
			break;
		}
		}
		if ( bChanged )
		{
			NWorldEdit::SetProp( Session.Document, Object.Id, Edited, *Key );
		}
	}

	void DrawPropsSection( FState& S, const FWorldObject& Object )
	{
		CWorldEditorSession& Session = S.Session;
		SectionTitle( NEditorCulture::Text( "プロパティ", "Properties" ) );
		const TArray<FWorldProp> Props = Object.Props;
		for ( int32 i = 0; i < Props.Num(); ++i )
		{
			ImGui::PushID( i );
			if ( ImGui::SmallButton( "x" ) )
			{
				NWorldEdit::RemoveProp( Session.Document, Object.Id, Props[i].Name );
				ImGui::PopID();
				break;
			}
			ImGui::SameLine();
			ImGui::Text( "%s", UI_TEXT( Props[i].Name ) );
			ImGui::SameLine();
			ImGui::TextDisabled( "(%s)", ToString( Props[i].Type ) );
			DrawPropEditor( S, Object, Props[i] );
			ImGui::PopID();
		}
		if ( Props.IsEmpty() )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "なし", "None" ) );
		}

		ImGui::SetNextItemWidth( 110.0f );
		NDebugUI::InputStringWithHint( "##NewPropName", NEditorCulture::Text( "名前", "Name" ), S.NewPropName );
		ImGui::SameLine();
		ImGui::SetNextItemWidth( 90.0f );
		ImGui::Combo( "##NewPropType", &S.NewPropType, "Bool\0Int\0Float\0String\0Vector3\0Asset\0Object\0" );
		ImGui::SameLine();
		const FString Name = S.NewPropName.TrimStartAndEnd();
		ImGui::BeginDisabled( Name.IsEmpty() || Object.FindProp( Name ) != nullptr );
		if ( ImGui::Button( NEditorCulture::Text( "追加", "Add" ) ) )
		{
			FWorldProp Prop;
			switch ( static_cast<EWorldPropType>( S.NewPropType ) )
			{
			case EWorldPropType::Bool: Prop = FWorldProp::MakeBool( Name, false ); break;
			case EWorldPropType::Int: Prop = FWorldProp::MakeInt( Name, 0 ); break;
			case EWorldPropType::Float: Prop = FWorldProp::MakeFloat( Name, 0.0 ); break;
			case EWorldPropType::String: Prop = FWorldProp::MakeString( Name, FString() ); break;
			case EWorldPropType::Vector3: Prop = FWorldProp::MakeVector3( Name, FVector3::Zero ); break;
			case EWorldPropType::Asset: Prop = FWorldProp::MakeAsset( Name, FString() ); break;
			case EWorldPropType::Object: Prop = FWorldProp::MakeObject( Name, WorldNoId ); break;
			}
			NWorldEdit::SetProp( Session.Document, Object.Id, Prop );
			S.NewPropName = FString();
		}
		ImGui::EndDisabled();
		if ( Object.FindProp( Name ) != nullptr )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "名前が重複しています", "Duplicate name" ) );
		}
	}

	// 入力した語で、日英どちらの見出しも探せるようにする。
	bool MatchesSection( const FState& S, const char* Keywords )
	{
		return S.InspectorFilter.IsEmpty() || FString( Keywords ).Contains( S.InspectorFilter, ESearchCase::IgnoreCase );
	}

	// アクター行なら全コンポーネント、子の行ならそのコンポーネントに絞る。
	bool MatchesComponent( const FState& S, const char* Key, const char* Keywords )
	{
		return ( S.InspectorComponents.IsEmpty() || S.InspectorComponents.Contains( Key ) ) && MatchesSection( S, Keywords );
	}

	// 名前と追加操作は、下部のプロパティをスクロールしても表示する。
	void DrawActorHeader( FState& S, const FWorldObject& Object )
	{
		using NEditorCulture::Text;
		auto& Session = S.Session; // ロック中は選択の変更先に書き込まない。
		const int32 Id = Object.Id; // 項目の名前や順序に依存しない識別子。
		FString Name = Object.Name; // フォーカス中の名前。
		const float32 Height = ImGui::GetFrameHeight(); // 錠のボタンと名前を同じ高さに揃える。
		const char* Add = Text( "+ 追加", "+ Add" ); // コンポーネントの追加。
		ImGui::SetNextItemWidth( NMath::Max( 38.0f, ImGui::GetContentRegionAvail().x - ImGui::CalcTextSize( Add ).x - Height - ImGui::GetStyle().FramePadding.x * 2 - ImGui::GetStyle().ItemSpacing.x * 2 ) );
		if ( NDebugUI::InputStringWithHint( "##Name", Text( "名前", "Name" ), Name ) )
		{
			NWorldEdit::EditObject( Session.Document, Id, "Inspector.Name" )->Name = Name;
		}
		ImGui::SameLine();
		ImGui::PushStyleColor( ImGuiCol_Text, IM_COL32( 162, 216, 109, 255 ) );
		if ( ImGui::Button( Add ) )
		{
			ImGui::OpenPopup( "##AddComponent" );
		}
		ImGui::PopStyleColor();
		ImGui::SetItemTooltip( "%s", Text( "コンポーネントを追加", "Add component" ) );
		ImGui::SameLine();
		if ( ImGui::InvisibleButton( "##Pin", ImVec2( Height, Height ) ) )
		{
			S.PinnedObject = S.PinnedObject == Id ? WorldNoId : Id;
			if ( S.PinnedObject == WorldNoId )
			{
				S.InspectorComponents.Reset();
			}
		}
		const bool bPinned = S.PinnedObject == Id; // 固定状態が分かるように錠の色と開き方を変える。
		const ImVec2 Start = ImGui::GetItemRectMin(); // 錠の描画領域。
		const ImVec2 Center( Start.x + Height * 0.5f, Start.y + Height * 0.5f ); // 錠の中心。
		const ImU32 Color = bPinned ? IM_COL32( 76, 164, 255, 255 ) : ImGui::GetColorU32( ImGuiCol_Text ); // 固定中は青。
		ImDrawList* List = ImGui::GetWindowDrawList(); // フォントにない記号も同じ形で描く。
		List->AddRectFilled( ImVec2( Center.x - 5, Center.y - 1 ), ImVec2( Center.x + 5, Center.y + 6 ), Color, 1.2f );
		List->PathArcTo( ImVec2( Center.x + ( bPinned ? 0 : 3 ), Center.y - 1 ), 3.5f, NMath::PI, bPinned ? NMath::PI * 2 : NMath::PI * 1.85f, 10 );
		List->PathStroke( Color, 0, 1.5f );
		ImGui::SetItemTooltip( "%s", bPinned ? Text( "固定を解除", "Unlock details" ) : Text( "詳細を固定", "Lock details" ) );
		if ( ImGui::BeginPopup( "##AddComponent" ) )
		{
			if ( ImGui::MenuItem( NEditorCulture::Text( "モデル", "Model" ), nullptr, false, !Object.Model.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Model = FWorldModel();
			}
			if ( ImGui::MenuItem( Text( "カメラ", "Camera" ), nullptr, false, !Object.Camera.IsSet() ) )
			{
				FWorldCamera Camera; // 最初の一台だけを開始時の視点にする。
				Camera.bAutoActivate = !Session.Document.Get().Objects.ContainsByPredicate( []( const FWorldObject& Actor ) { return Actor.Camera.IsSet(); } );
				NWorldEdit::EditObject( Session.Document, Id )->Camera = Camera;
				S.InspectorComponents = { "Camera" };
				S.InspectorFilter.Empty();
			}
			if ( ImGui::MenuItem( Text( "ポストプロセスボリューム", "Post Process Volume" ), nullptr, false, !Object.PostProcessVolume.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->PostProcessVolume = FWorldPostProcessVolume();
				S.InspectorComponents = { "PostProcessVolume" };
				S.InspectorFilter.Empty();
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "メッシュ", "Mesh" ), nullptr, false, !Object.Mesh.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Mesh = NEditMesh::MakePrimitive( EEditMeshPrimitive::Box );
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "プレハブ", "Prefab" ), nullptr, false, !Object.Prefab.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Prefab = FWorldPrefab();
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "ビルボード", "Billboard" ), nullptr, false, !Object.Billboard.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Billboard = FWorldBillboard();
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "サウンド", "Sound" ), nullptr, false, !Object.Sound.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Sound = FWorldSound();
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "エフェクト", "Effect" ), nullptr, false, !Object.Effect.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Effect = FWorldEffect();
			}
			if ( ImGui::MenuItem( NEditorCulture::Text( "コライダー", "Collider" ), nullptr, false, !Object.Collider.IsSet() ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Collider = FWorldCollider();
			}
			NWorldEditorUI::DrawScriptMenu( S, Object );
			ImGui::EndPopup();
		}
	}

	// 視界に表示する形と同じ情報で、配置の固定形状を優先しない場合を判定する。
	bool UsesClassCollider( const FState& S, const FWorldObject& Object )
	{
		if ( ( Object.Collider && Object.Collider->bSimulatePhysics ) || ( Object.ActorClass.IsEmpty() && Object.Scripts.IsEmpty() ) )
		{
			return false;
		}
		TArray<FEditorShape> Shapes; // 選択中の一体のみ。ゲームのクラスや物理ワールドを作らない。
		NWorldEditorUI::AppendClassColliders( S, Object, FTransform::Identity, Shapes );
		return !Shapes.IsEmpty();
	}

	// 配置ごとのマテリアルを持つ部品かを判定する。
	bool IsSurfaceComponent( const FString& Key )
	{
		return Key == "Mesh" || Key == "Model";
	}

	// 名前欄の下に選択中のアクターと実際に持っている部品を並べる。
	void DrawComponentTree( FState& S, const FWorldObject& Object, bool bClassCollider )
	{
		using NEditorCulture::Text;
		const float32 Height = NMath::Clamp( ImGui::GetContentRegionAvail().y * 0.23f, 58.0f, 130.0f ); // 下の値編集にも領域を残す。
		ImGui::SetNextWindowSizeConstraints( ImVec2( 0, 42 ), ImVec2( FLT_MAX, NMath::Max( 60.0f, ImGui::GetContentRegionAvail().y - 90.0f ) ) );
		ImGui::PushStyleColor( ImGuiCol_ChildBg, IM_COL32( 28, 28, 28, 255 ) );
		if ( ImGui::BeginChild( "##ComponentTree", ImVec2( 0, Height ), ImGuiChildFlags_ResizeY | ImGuiChildFlags_Borders ) )
		{
			ImGui::SetNextItemOpen( true, ImGuiCond_Once );
			const bool bExpanded = ImGui::TreeNodeEx( "##Actor", ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth | ( S.InspectorComponents.IsEmpty() ? ImGuiTreeNodeFlags_Selected : 0 ), "%s", UI_TEXT( ObjectLabel( Object ) ) ); // 折り畳んでも選択は保持する。
			if ( ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen() )
			{
				S.InspectorComponents.Reset();
			}
			if ( bExpanded )
			{
				const auto Row = [&]( bool bExists, const char* Key, const char* Label )
				{
					if ( bExists )
					{
						ImGui::PushID( Key );
						if ( ImGui::Selectable( Label, S.InspectorComponents.Contains( Key ) ) )
						{
							NWorldEditorUI::SelectInspectorComponent( S, Key, ImGui::GetIO().KeyCtrl );
						}
						const bool bJoinable = ( Object.Mesh && Object.Model && IsSurfaceComponent( Key ) ) || ( Object.Scripts.Num() > 1 && FString( Key ).StartsWith( "Script." ) ); // 共通の編集欄がある種類だけに操作方法を示す。
						if ( bJoinable && ( S.PinnedObject == Object.Id || S.Session.GetSelection().Num() == 1 ) )
						{
							ImGui::SetItemTooltip( "%s", Text( "Ctrl+クリックで部品を追加選択・解除", "Ctrl+click to add or remove a component" ) );
						}
						ImGui::PopID();
					}
				};
				Row( Object.Model.IsSet(), "Model", Text( "モデル", "Model" ) );
				Row( Object.Camera.IsSet(), "Camera", Text( "カメラ", "Camera" ) );
				Row( Object.PostProcessVolume.IsSet(), "PostProcessVolume", Text( "ポストプロセスボリューム", "Post Process Volume" ) );
				Row( Object.Mesh.IsSet(), "Mesh", Text( "メッシュ", "Mesh" ) );
				Row( Object.Prefab.IsSet(), "Prefab", Text( "プレハブ", "Prefab" ) );
				Row( Object.Billboard.IsSet(), "Billboard", Text( "ビルボード", "Billboard" ) );
				Row( Object.Sound.IsSet(), "Sound", Text( "サウンド", "Sound" ) );
				Row( Object.Effect.IsSet(), "Effect", Text( "エフェクト", "Effect" ) );
				Row( bClassCollider, "ClassCollider", Text( "球コリジョン（継承）", "Sphere Collision (Inherited)" ) );
				Row( Object.Collider.IsSet(), "Collider", bClassCollider ? Text( "コライダー（未使用）", "Collider (Inactive)" ) : Text( "コライダー", "Collider" ) );
				for ( const FString& Name : Object.Scripts )
				{
					const FString Key = "Script." + Name; // 組み込みの部品と同じ名前でも別々に選べる。
					const auto* Script = NWorldEditorUI::FindClassChoice( S.ScriptClasses, Name ); // 再ビルドで表示名が変わっても部品の選択は保持する。
					const FString& Label = Script && !Script->DisplayName.IsEmpty() ? Script->DisplayName : Name; // 詳細のクラス選択欄と同じ表示。
					Row( true, *Key, Label.IsEmpty() ? Text( "無効な型名", "Invalid class" ) : *Label );
				}
				ImGui::TreePop();
			}
		}
		ImGui::EndChild();
		ImGui::PopStyleColor();
		ImGui::SetNextItemWidth( S.InspectorFilter.IsEmpty() ? -FLT_MIN : -28.0f );
		NDebugUI::InputStringWithHint( "##DetailFilter", Text( "詳細を検索", "Search details" ), S.InspectorFilter );
		if ( !S.InspectorFilter.IsEmpty() )
		{
			ImGui::SameLine();
			if ( ImGui::Button( "x##ClearDetailFilter" ) )
			{
				S.InspectorFilter.Empty();
			}
		}
	}

	// カメラの描画範囲と開始時のプレイヤーを編集する。視野角は表示時にだけ度数に直す。
	void DrawCameraSettings( FState& S, int32 Id, FWorldCamera Camera )
	{
		using NEditorCulture::Text;
		const float32 Width = ImGui::GetContentRegionAvail().x; // プロパティ欄に使える幅。
		const float32 Gap = ImGui::GetStyle().ItemSpacing.x; // 値とリセットの間隔。
		const float32 Button = ImGui::GetFrameHeight(); // トランスフォームと同じリセット領域。
		const char* Activate = Text( "自動有効化", "Auto Activate" ); // 最長の見出しを基準に入力欄をそろえる。
		const float32 Indent = NMath::Max( ImGui::CalcTextSize( Activate ).x + Gap, NMath::Floor( Width * 0.4f ) ); // 各行の入力欄の左端。
		const bool bStack = Width < Indent + Button + 76.0f + Gap; // 狭いパネルではラベルの下に入力欄を置く。
		const FWorldCamera Defaults; // 初期値に戻すときも手前と奥の面の順序を守る。
		// 値をドラッグしたときも直接入力したときも同じ列を使う。
		const auto BeginRow = [&]( const char* Label )
		{
			const float32 Left = ImGui::GetCursorPosX(); // この行の開始位置。
			ImGui::AlignTextToFramePadding();
			ImGui::TextUnformatted( Label );
			if ( !bStack )
			{
				ImGui::SameLine( 0, Gap );
				ImGui::SetCursorPosX( Left + Indent );
			}
		};
		// 一度のドラッグをまとめて履歴に残し、他の項目を無効にするリセットは表示しない。
		const auto DrawLens = [&]( const char* Key, const char* Label, float32 FWorldCamera::* Field, float32 Step, float32 Min, float32 Max )
		{
			ImGui::PushID( Key );
			BeginRow( Label );
			const bool bDegrees = Field == &FWorldCamera::FovY; // 視野角だけ単位を変える。
			float32 Value = bDegrees ? NMath::ToDegrees( Camera.*Field ) : Camera.*Field; // 入力の確定前は定義に触れない。
			ImGui::SetNextItemWidth( NMath::Max( 8.0f, ImGui::GetContentRegionAvail().x - Button - Gap ) );
			const bool bChanged = ImGui::DragFloat( "##value", &Value, Step, Min, Max, bDegrees ? "%.2f°" : "%.6g", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat ); // 手入力でも有効範囲を超えない。
			FWorldCamera Candidate = Camera; // 他の値との組み合わせを検査してから採用する。
			Candidate.*Field = Defaults.*Field;
			bool bReset = false; // リセットは直前のドラッグと別の履歴にする。
			if ( Candidate.*Field != Camera.*Field && Candidate.IsValid() )
			{
				ImGui::SameLine( 0, Gap );
				bReset = TransformButton( false, false );
			}
			if ( !bReset )
			{
				Candidate.*Field = bDegrees ? NMath::ToRadians( Value ) : Value;
			}
			if ( ( bChanged || bReset ) && Candidate.IsValid() && Candidate.*Field != Camera.*Field )
			{
				Camera = Candidate;
				NWorldEdit::EditObject( S.Session.Document, Id, bReset ? nullptr : Key )->Camera = Camera;
			}
			ImGui::PopID();
		};
		DrawLens( "Inspector.Camera.FovY", Text( "縦視野角", "Vertical FOV" ), &FWorldCamera::FovY, 0.1f, 1.0f, 179.0f );
		DrawLens( "Inspector.Camera.Near", Text( "手前の面", "Near Clip" ), &FWorldCamera::Near, 0.001f, 0.001f, NMath::NextAfter( Camera.Far, 0.0f ) );
		DrawLens( "Inspector.Camera.Far", Text( "奥の面", "Far Clip" ), &FWorldCamera::Far, 1.0f, NMath::NextAfter( Camera.Near, TNumericLimits<float32>::Max() ), TNumericLimits<float32>::Max() );
		BeginRow( Activate );
		const char* const Players[] = { Text( "無効", "Disabled" ), Text( "プレイヤー 0", "Player 0" ) }; // プレイヤー番号は現在 0 のみ。
		int32 Player = Camera.bAutoActivate ? 1 : 0; // 開始時にこのカメラを使うか。
		ImGui::SetNextItemWidth( -FLT_MIN );
		if ( ImGui::Combo( "##AutoActivate", &Player, Players, IM_ARRAYSIZE( Players ) ) )
		{
			FWorldDefinition& World = S.Session.Document.BeginEdit(); // 切り替え前のカメラも一度の取り消しで復元する。
			for ( auto& Actor : World.Objects )
			{
				if ( Actor.Camera.IsSet() && ( Actor.Id == Id || Player != 0 ) )
				{
					Actor.Camera->bAutoActivate = Actor.Id == Id && Player != 0;
				}
			}
		}
		if ( ImGui::Button( Text( "現在の視点に合わせる", "Align to View" ), ImVec2( -FLT_MIN, 0 ) ) )
		{
			NWorldEditorUI::AlignCameraToView( S, Id );
		}
	}

	// 一覧と編集欄で同じマスクを描く。白い部分ほど明るさの測定に強く反映する。
	void DrawMeteringMaskPixels( const FSceneMeteringMask& Mask, ImVec2 Origin, ImVec2 Size, bool bGrid )
	{
		auto& Draw = *ImGui::GetWindowDrawList(); // 画像を GPU に登録せず、文書内の重みを直接表示する。
		constexpr int32 Count = FSceneMeteringMask::Size; // 一辺の区画数。
		const float32 Gap = bGrid ? 1.0f : 0.0f; // 拡大した編集欄だけ区切り線を残す。
		for ( int32 Y = 0; Y < Count; ++Y )
		{
			for ( int32 X = 0; X < Count; ++X )
			{
				const uint8 Weight = Mask.GetWeight( X, Y ); // 暗い灰色から白までの重み。
				const ImVec2 Min( Origin.x + Size.x * X / Count, Origin.y + Size.y * Y / Count ); // 区画の左上。
				const ImVec2 Max( Origin.x + Size.x * ( X + 1 ) / Count - Gap, Origin.y + Size.y * ( Y + 1 ) / Count - Gap ); // 区画の右下。
				Draw.AddRectFilled( Min, Max, ImGui::GetColorU32( IM_COL32( Weight, Weight, Weight, 255 ) ) );
			}
		}
	}

	// 画像のドロップを確定した時だけ読み込み、失敗した場合は編集前の値を残す。
	bool AcceptMeteringMaskImage( FState& S, FSceneMeteringMask& Mask )
	{
		if ( !ImGui::BeginDragDropTarget() )
		{
			return false;
		}
		bool bLoaded = false; // プレビュー中や画像以外の項目では文書を更新しない。
		if ( const auto* Payload = ImGui::AcceptDragDropPayload( NWorldEditorUI::AssetPayloadType ) )
		{
			const FString Path( static_cast<const char*>( Payload->Data ) ); // ブラウザーが渡したアセット相対パス。
			EAssetBrowserKind Kind = EAssetBrowserKind::Texture; // 画像だけを測光の重みに変換する。
			CAssetSubsystem* Assets = NWorldEditorUI::GetAssets(); // エディターが使っているアセットの読み込み先。
			if ( Assets && NDebugUI::TryGetAssetBrowserKind( Path, Kind ) && Kind == EAssetBrowserKind::Texture )
			{
				const FPixelImage Image = Assets->LoadPixelImage( Path ); // 画像ファイルへの参照は残さない。
				bLoaded = Image.IsValid() && Mask.SetFromImage( Image.GetPixels(), Image.GetWidth(), Image.GetHeight() );
			}
			if ( !bLoaded )
			{
				NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "測光マスクに使える画像を読み込めません", "Could not load a metering mask image" ), true );
			}
		}
		ImGui::EndDragDropTarget();
		return bLoaded;
	}

	// 拡大した測光マスクを編集する。ドラッグ中だけ同じ編集履歴にまとめる。
	bool DrawMeteringMaskPopup( FSceneMeteringMask& Mask )
	{
		using NEditorCulture::Text;
		if ( !ImGui::BeginPopup( "##MaskPalette" ) )
		{
			return false;
		}
		if ( ImGui::Button( Text( "中央重点", "Center Weighted" ) ) )
		{
			Mask.SetCenterWeighted();
		}
		ImGui::SameLine();
		if ( ImGui::Button( Text( "白", "White" ) ) )
		{
			Mask.SetUniform( 255 );
		}
		ImGui::SameLine();
		if ( ImGui::Button( Text( "黒", "Black" ) ) )
		{
			Mask.SetUniform( 0 );
		}
		const float32 Cell = ImGui::GetFrameHeight(); // 表示倍率に合わせた区画の大きさ。
		const float32 Side = Cell * FSceneMeteringMask::Size; // 編集用の正方形の一辺。
		const ImGuiID BrushId = ImGui::GetID( "##Weight" ); // 筆の濃さはワールドに保存しない。
		int32 Brush = ImGui::GetStateStorage()->GetInt( BrushId, 255 ); // 左ボタンで塗る値。
		ImGui::SetNextItemWidth( Side );
		if ( ImGui::SliderInt( "##Brush", &Brush, 0, 255, Text( "重み  %d", "Weight  %d" ), ImGuiSliderFlags_AlwaysClamp ) )
		{
			ImGui::GetStateStorage()->SetInt( BrushId, Brush );
		}
		ImGui::InvisibleButton( "##MaskGrid", ImVec2( Side, Side ), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight );
		const ImVec2 Origin = ImGui::GetItemRectMin(); // グリッド左上の画面座標。
		const bool bPainting = ImGui::IsItemActive() && ImGui::IsItemHovered(); // 押したまま外へ出たら塗らない。
		if ( bPainting )
		{
			const ImGuiIO& IO = ImGui::GetIO(); // 同じドラッグの前回位置まで補間し、速く動かしても途切れさせない。
			const auto CellIndex = [&]( float32 Value ) { return NMath::Clamp( static_cast<int32>( Value / Cell ), 0, FSceneMeteringMask::Size - 1 ); }; // 格子の右端と下端を含める。
			const int32 X = CellIndex( IO.MousePos.x - Origin.x ); // 今回の列。
			const int32 Y = CellIndex( IO.MousePos.y - Origin.y ); // 今回の行。
			const float32 LastX = IO.MousePos.x - IO.MouseDelta.x - Origin.x; // 前回の横位置。
			const float32 LastY = IO.MousePos.y - IO.MouseDelta.y - Origin.y; // 前回の縦位置。
			const bool bContinue = !ImGui::IsItemActivated() && LastX >= 0 && LastX < Side && LastY >= 0 && LastY < Side; // 外から戻った時は現在の区画から塗る。
			const int32 FromX = bContinue ? CellIndex( LastX ) : X; // 塗り始めの列。
			const int32 FromY = bContinue ? CellIndex( LastY ) : Y; // 塗り始めの行。
			const int32 Steps = NMath::Max( NMath::Abs( X - FromX ), NMath::Abs( Y - FromY ) ); // 通過した区画数。
			const uint8 Weight = ImGui::IsMouseDown( ImGuiMouseButton_Right ) ? 0 : static_cast<uint8>( Brush ); // 右ボタンは測光から外す。
			for ( int32 Step = 1; Step < Steps; ++Step )
			{
				Mask.SetWeight( ( FromX * ( Steps - Step ) + X * Step + Steps / 2 ) / Steps, ( FromY * ( Steps - Step ) + Y * Step + Steps / 2 ) / Steps, Weight );
			}
			Mask.SetWeight( X, Y, Weight );
		}
		DrawMeteringMaskPixels( Mask, Origin, ImVec2( Side, Side ), true );
		ImGui::SetItemTooltip( "%s", Text( "左で塗る・右で消す", "Left to paint, right to erase" ) );
		ImGui::EndPopup();
		return bPainting;
	}

	// カメラと領域の画面効果を編集する。各効果のチェックを外しても入力済みの値は残す。
	template<typename TSettings>
	void DrawPostProcessSettings( FState& S, int32 Id, TSettings Settings )
	{
		using NEditorCulture::Text;
		constexpr bool bVolume = bIsSame<TSettings, FWorldPostProcessVolume>; // 領域のときだけ範囲と優先度を編集する。
		const TSettings Defaults; // 各数値を個別に戻す初期値。
		const bool bAll = MatchesSection( S, bVolume ? "ポストプロセスボリューム 設定 post process volume postprocessvolume settings" : "カメラのポストプロセス カメラ設定 camera post process camera settings postprocess" ); // 種類名で検索した場合は全項目を表示する。
		const bool bPriority = bVolume && ( bAll || MatchesSection( S, "優先度 priority" ) ); // 優先度の行。
		const bool bRadius = bVolume && ( bAll || MatchesSection( S, "ブレンド半径 blend radius blendradius" ) ); // 範囲外の移行距離。
		const bool bWeight = bAll || MatchesSection( S, "ポストプロセスブレンドウェイト 強さ post process blend weight postprocessblendweight" ); // 各効果に掛ける強さ。
		const bool bEnabled = bVolume && ( bAll || MatchesSection( S, "有効 enabled" ) ); // 部品の有効状態。
		const bool bUnbound = bVolume && ( bAll || MatchesSection( S, "無限範囲 全域 infinite extent unbound" ) ); // 影響範囲の制限。
		const bool bExtent = bVolume && ( bAll || MatchesSection( S, "範囲の半径 サイズ 箱 half extent halfextent box size" ) ); // 箱の寸法。
		const bool bExposure = bAll || MatchesSection( S, "画面効果 上書き 露出補正 override exposure compensation ev exposureev" ); // 露出補正の行。
		const bool bVignette = bAll || MatchesSection( S, "画面効果 上書き 周辺減光 override vignette" ); // 周辺減光の行。
		const bool bDesaturation = bAll || MatchesSection( S, "画面効果 上書き 彩度低下 override desaturation" ); // 彩度低下の行。
		const bool bBloomIntensity = bAll || MatchesSection( S, "画面効果 上書き ブルーム強度 にじみ override bloom intensity bloomintensity" ); // 光のにじみの強さ。
		const bool bBloomThreshold = bAll || MatchesSection( S, "画面効果 上書き ブルームしきい値 閾値 にじみ override bloom threshold bloomthreshold" ); // 光がにじみ始める明るさ。
		const bool bAutoGroup = bAll || MatchesSection( S, "画面効果 上書き 自動露出 順応 override auto exposure autoexposure eye adaptation" ); // 自動露出を検索したら全項目を表示する。
		const bool bMetering = bAutoGroup || MatchesSection( S, "測光モード 固定 自動（基本） 自動（ヒストグラム） metering mode fixed auto (basic) auto basic auto (histogram) auto histogram histogramexposure" ); // 明るさの測り方。
		const bool bMinEv = bAutoGroup || MatchesSection( S, "最小 EV 最小EV 下限 min ev minev autominev" ); // 暗くできる下限。
		const bool bMaxEv = bAutoGroup || MatchesSection( S, "最大 EV 最大EV 上限 max ev maxev automaxev" ); // 明るくできる上限。
		const bool bKey = bAutoGroup || MatchesSection( S, "目標輝度 中間灰色 target luminance middle gray autokey" ); // 明るさの目標。
		const bool bSpeed = bAutoGroup || MatchesSection( S, "順応速度（共通） 速さ common speed adaptation speed autospeed" ); // 方向を指定しないときの速度。
		const bool bSpeedUp = bAutoGroup || MatchesSection( S, "明順応速度 暗所から明所 speed up autospeedup" ); // 明るい場所へ出るとき。
		const bool bSpeedDown = bAutoGroup || MatchesSection( S, "暗順応速度 明所から暗所 speed down autospeeddown" ); // 暗い場所へ入るとき。
		const bool bMask = bAutoGroup || MatchesSection( S, "測光マスク 中央重点 metering mask meteringmask center weighted" ); // 画面内の重み。
		const bool bLowPercent = bAutoGroup || MatchesSection( S, "ヒストグラム 測光下限 下限パーセント histogram low percent lowpercent autolowpercent" ); // 測光する範囲の始点。
		const bool bHighPercent = bAutoGroup || MatchesSection( S, "ヒストグラム 測光上限 上限パーセント histogram high percent highpercent autohighpercent" ); // 測光する範囲の終点。
		const bool bShowAuto = bMetering || bMinEv || bMaxEv || bKey || bSpeed || bSpeedUp || bSpeedDown || bMask || bLowPercent || bHighPercent; // 検索結果がないときは小見出しも隠す。
		if ( !bPriority && !bRadius && !bWeight && !bEnabled && !bUnbound && !bExtent && !bExposure && !bVignette && !bDesaturation && !bBloomIntensity && !bBloomThreshold && !bShowAuto )
		{
			return;
		}
		if constexpr ( bVolume )
		{
			bool bRemove = false; // 折りたたみ中も部品の取り外しは受け付ける。
			if ( !ComponentHeader( Text( "ポストプロセス", "Post Process" ), bRemove ) || bRemove )
			{
				if ( bRemove )
				{
					NWorldEdit::EditObject( S.Session.Document, Id )->PostProcessVolume.Reset();
					S.InspectorComponents.Reset();
				}
				return;
			}
		}
		else if ( !ImGui::CollapsingHeader( Text( "カメラのポストプロセス", "Camera Post Process" ), ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			return;
		}
		const float32 Gap = ImGui::GetStyle().ItemSpacing.x; // 値とリセットの間隔。
		const float32 Button = ImGui::GetFrameHeight(); // チェックとリセットの幅。
		const float32 Width = ImGui::GetContentRegionAvail().x; // 詳細の現在幅。
		const float32 ExposureLabelWidth = NMath::Max( ImGui::CalcTextSize( Text( "目標輝度", "Target Luminance" ) ).x, ImGui::CalcTextSize( Text( "順応速度（共通）", "Common Speed" ) ).x ); // 英語表示で長い自動露出のラベル。
		const float32 LabelWidth = NMath::Max( ImGui::CalcTextSize( Text( "ブルームしきい値", "Bloom Threshold" ) ).x, ExposureLabelWidth ); // 日英それぞれで最も長い見出しの幅。
		const float32 Indent = NMath::Max( ImGui::CalcTextSize( Text( "ブレンドウェイト", "Blend Weight" ) ).x, LabelWidth + Button + Gap ) + Gap; // 上書き用のチェックを置いても数値欄がずれない幅。
		// 設定の切り替えとリセットは独立した履歴にする。数値のドラッグ中は同じ項目をまとめる。
		const auto Commit = [&]( TSettings Edited, const char* Key )
		{
			// 両端を指定したときだけ、今動かした側を優先してもう一方を同じ履歴内でそろえる。
			if ( Edited.bOverrideAutoMinEv && Edited.bOverrideAutoMaxEv && Edited.AutoMinEv > Edited.AutoMaxEv )
			{
				if ( !Settings.bOverrideAutoMinEv || Edited.AutoMinEv != Settings.AutoMinEv )
				{
					Edited.AutoMaxEv = Edited.AutoMinEv;
				}
				else
				{
					Edited.AutoMinEv = Edited.AutoMaxEv;
				}
			}
			if ( Edited.bOverrideAutoLowPercent && Edited.bOverrideAutoHighPercent )
			{
				const bool bKeepLow = !Settings.bOverrideAutoLowPercent || Edited.AutoLowPercent != Settings.AutoLowPercent; // 新しく指定・変更した側を優先する。
				FWorldPostProcessSettings::ConstrainHistogramRange( Edited.AutoLowPercent, Edited.AutoHighPercent, bKeepLow );
			}
			if ( Edited.IsValid() )
			{
				Settings = Edited;
				FWorldObject& Actor = *NWorldEdit::EditObject( S.Session.Document, Id, Key ); // 同じアクターに両方あっても編集した側だけを反映する。
				if constexpr ( bVolume )
				{
					Actor.PostProcessVolume = Settings;
				}
				else
				{
					Actor.Camera->PostProcess = Settings;
				}
			}
		};
		// 狭いパネルでは数値欄をラベルの下に移す。
		const auto BeginValue = [&]( float32 Left, float32 Minimum )
		{
			if ( Width >= Indent + Button + Gap + Minimum )
			{
				ImGui::SameLine( 0, Gap );
				ImGui::SetCursorPosX( Left + Indent );
			}
			ImGui::SetNextItemWidth( NMath::Max( 8.0f, ImGui::GetContentRegionAvail().x - Button - Gap ) );
		};
		// 数値と測光モードで同じ上書き操作を使う。解除した項目の入力値も保持する。
		const auto DrawOverride = [&]( const char* Label, bool TSettings::* Override )
		{
			TSettings Edited = Settings; // 値の編集と上書きの切り替えは別操作。
			if ( ImGui::Checkbox( Label, &( Edited.*Override ) ) )
			{
				Commit( Edited, nullptr );
			}
			ImGui::SetItemTooltip( "%s", Text( "この項目を上書き", "Override this property" ) );
		};
		// チェックした効果だけを上書きする。共通の合成条件は常に直接編集する。
		const auto DrawValue = [&]( const char* Key, const char* Label, bool bShow, float32 TSettings::* Field, float32 Step, float32 Min, float32 Max, const char* Format, bool TSettings::* Override = nullptr )
		{
			if ( !bShow )
			{
				return;
			}
			ImGui::PushID( Key );
			const float32 Left = ImGui::GetCursorPosX(); // ラベルと値を同じ位置から配置する。
			if ( Override )
			{
				DrawOverride( Label, Override );
			}
			else
			{
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( Label );
			}
			ImGui::BeginDisabled( Override && !( Settings.*Override ) );
			BeginValue( Left, 64.0f );
			TSettings Edited = Settings; // 手入力による無効な数値を文書に残さない。
			const ImGuiSliderFlags Flags = ImGuiSliderFlags_NoRoundToFormat | ( Min < Max ? ImGuiSliderFlags_AlwaysClamp : 0 ); // 優先度は有限なら負数も許す。
			const bool bChanged = ImGui::DragFloat( "##value", &( Edited.*Field ), Step, Min, Max, Format, Flags ); // クリックによる直接入力も同じ範囲に制限。
			ImGui::EndDisabled();
			bool bReset = false; // 初期値と違うときだけ矢印を表示する。
			if ( Settings.*Field != Defaults.*Field )
			{
				ImGui::SameLine( 0, Gap );
				bReset = TransformButton( false, false );
				if ( bReset )
				{
					Edited.*Field = Defaults.*Field;
				}
			}
			if ( ( bChanged || bReset ) && Edited.*Field != Settings.*Field )
			{
				Commit( Edited, bReset ? nullptr : Key );
			}
			ImGui::PopID();
		};
		if constexpr ( bVolume )
		{
			DrawValue( "Inspector.Volume.Priority", Text( "優先度", "Priority" ), bPriority, &TSettings::Priority, 0.1f, 0.0f, 0.0f, "%.5g" );
			ImGui::BeginDisabled( Settings.bUnbound );
			DrawValue( "Inspector.Volume.Radius", Text( "ブレンド半径", "Blend Radius" ), bRadius, &TSettings::BlendRadius, 0.05f, 0.0f, TNumericLimits<float32>::Max(), "%.5g" );
			ImGui::EndDisabled();
		}
		DrawValue( bVolume ? "Inspector.Volume.Weight" : "Inspector.Camera.Weight", Text( "ブレンドウェイト", "Blend Weight" ), bWeight, &TSettings::BlendWeight, 0.01f, 0.0f, 1.0f, "%.2f" );
		if constexpr ( bVolume )
		{
			if ( bEnabled )
			{
				TSettings Edited = Settings; // アクターの有効状態とは別に領域だけを切り替える。
				if ( ImGui::Checkbox( Text( "有効", "Enabled" ), &Edited.bEnabled ) )
				{
					Commit( Edited, nullptr );
				}
			}
			if ( bUnbound )
			{
				TSettings Edited = Settings; // 全域を選んでも箱の大きさとブレンド半径を残す。
				if ( ImGui::Checkbox( Text( "無限範囲", "Infinite Extent (Unbound)" ), &Edited.bUnbound ) )
				{
					Commit( Edited, nullptr );
				}
			}
			if ( bExtent )
			{
				ImGui::PushID( "Inspector.Volume.HalfExtent" );
				ImGui::BeginDisabled( Settings.bUnbound );
				const float32 Left = ImGui::GetCursorPosX(); // 横並びのときはほかの数値欄に合わせる。
				ImGui::AlignTextToFramePadding();
				ImGui::TextUnformatted( Text( "範囲の半径", "Half Extent" ) );
				ImGui::SetItemTooltip( "%s", Text( "箱の中心から各面までの距離", "Distance from the box center to each face" ) );
				BeginValue( Left, 112.0f );
				TSettings Edited = Settings; // スケールを掛ける前のローカル座標で扱う。
				if ( ImGui::DragFloat3( "##size", &Edited.HalfExtent.x, 0.05f, TNumericLimits<float32>::Min(), TNumericLimits<float32>::Max(), "%.4g", ImGuiSliderFlags_NoRoundToFormat | ImGuiSliderFlags_AlwaysClamp ) )
				{
					Commit( Edited, "Inspector.Volume.HalfExtent" );
				}
				if ( !( Settings.HalfExtent == Defaults.HalfExtent ) )
				{
					ImGui::SameLine( 0, Gap );
					if ( TransformButton( false, false ) )
					{
						Edited.HalfExtent = Defaults.HalfExtent;
						Commit( Edited, nullptr );
					}
				}
				ImGui::EndDisabled();
				ImGui::PopID();
			}
		}
		DrawValue( bVolume ? "Inspector.Volume.BloomIntensity" : "Inspector.Camera.BloomIntensity", Text( "ブルーム強度", "Bloom Intensity" ), bBloomIntensity, &TSettings::BloomIntensity, 0.01f, 0.0f, 8.0f, "%.2f", &TSettings::bOverrideBloomIntensity );
		DrawValue( bVolume ? "Inspector.Volume.BloomThreshold" : "Inspector.Camera.BloomThreshold", Text( "ブルームしきい値", "Bloom Threshold" ), bBloomThreshold, &TSettings::BloomThreshold, 0.01f, 0.0f, 64.0f, "%.2f", &TSettings::bOverrideBloomThreshold );
		DrawValue( bVolume ? "Inspector.Volume.Exposure" : "Inspector.Camera.Exposure", Text( "露出補正", "Exposure" ), bExposure, &TSettings::ExposureEV, 0.02f, -4.0f, 4.0f, "%+.2f EV", &TSettings::bOverrideExposure );
		DrawValue( bVolume ? "Inspector.Volume.Vignette" : "Inspector.Camera.Vignette", Text( "周辺減光", "Vignette" ), bVignette, &TSettings::Vignette, 0.01f, 0.0f, 1.0f, "%.2f", &TSettings::bOverrideVignette );
		DrawValue( bVolume ? "Inspector.Volume.Desaturation" : "Inspector.Camera.Desaturation", Text( "彩度低下", "Desaturation" ), bDesaturation, &TSettings::Desaturation, 0.01f, 0.0f, 1.0f, "%.2f", &TSettings::bOverrideDesaturation );

		if ( !bShowAuto )
		{
			return;
		}
		if ( !S.InspectorFilter.IsEmpty() )
		{
			ImGui::SetNextItemOpen( true );
		}
		const bool bExpanded = ImGui::TreeNodeEx( "##AutoExposure", ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_NoTreePushOnOpen, "%s", Text( "自動露出", "Auto Exposure" ) ); // 折りたたんでも他の効果と同じ列を使う。
		ImGui::SetItemTooltip( "%s", Text( "DX12 の標準表示で有効", "Requires DX12 Standard" ) );
		if ( !bExpanded )
		{
			return;
		}
		if ( bMetering )
		{
			ImGui::PushID( bVolume ? "Inspector.Volume.AutoExposure" : "Inspector.Camera.AutoExposure" );
			const float32 Left = ImGui::GetCursorPosX(); // 数値と同じ左位置にそろえる。
			DrawOverride( Text( "測光モード", "Metering Mode" ), &TSettings::bOverrideAutoExposure );
			const char* const Modes[] = { Text( "固定", "Fixed" ), Text( "自動（基本）", "Auto (Basic)" ), Text( "自動（ヒストグラム）", "Auto (Histogram)" ) }; // 固定と二つの測光方式。
			int32 Mode = Settings.bAutoExposure ? ( Settings.bHistogramExposure ? 2 : 1 ) : 0; // 上書きしないときも直前の選択を表示する。
			ImGui::BeginDisabled( !Settings.bOverrideAutoExposure );
			BeginValue( Left, ImGui::CalcTextSize( Modes[2] ).x + Button + Gap );
			const bool bChanged = ImGui::Combo( "##value", &Mode, Modes, IM_ARRAYSIZE( Modes ) ); // 選択の確定後に一度だけ記録する。
			ImGui::EndDisabled();
			bool bReset = false; // 数値と同様に上書きの有無を変えずモードだけ戻す。
			if ( Settings.bAutoExposure != Defaults.bAutoExposure || Settings.bHistogramExposure != Defaults.bHistogramExposure )
			{
				ImGui::SameLine( 0, Gap );
				bReset = TransformButton( false, false );
			}
			if ( bChanged || bReset )
			{
				TSettings Edited = Settings; // ほかの領域から継承する値には触れない。
				Edited.bAutoExposure = bReset ? Defaults.bAutoExposure : Mode != 0;
				Edited.bHistogramExposure = bReset ? Defaults.bHistogramExposure : Mode == 2;
				Commit( Edited, nullptr );
			}
			ImGui::PopID();
		}
		DrawValue( bVolume ? "Inspector.Volume.AutoMinEv" : "Inspector.Camera.AutoMinEv", Text( "最小 EV", "Min EV" ), bMinEv, &TSettings::AutoMinEv, 0.05f, FSceneExposure::MinEv, FSceneExposure::MaxEv, "%+.2f", &TSettings::bOverrideAutoMinEv );
		DrawValue( bVolume ? "Inspector.Volume.AutoMaxEv" : "Inspector.Camera.AutoMaxEv", Text( "最大 EV", "Max EV" ), bMaxEv, &TSettings::AutoMaxEv, 0.05f, FSceneExposure::MinEv, FSceneExposure::MaxEv, "%+.2f", &TSettings::bOverrideAutoMaxEv );
		DrawValue( bVolume ? "Inspector.Volume.AutoKey" : "Inspector.Camera.AutoKey", Text( "目標輝度", "Target Luminance" ), bKey, &TSettings::AutoKey, 0.001f, TSettings::MinAutoKey, TSettings::MaxAutoKey, "%.3f", &TSettings::bOverrideAutoKey );
		DrawValue( bVolume ? "Inspector.Volume.AutoSpeed" : "Inspector.Camera.AutoSpeed", Text( "順応速度（共通）", "Common Speed" ), bSpeed, &TSettings::AutoSpeed, 0.05f, TSettings::MinAutoSpeed, TSettings::MaxAutoSpeed, "%.2f", &TSettings::bOverrideAutoSpeed );
		DrawValue( bVolume ? "Inspector.Volume.AutoSpeedUp" : "Inspector.Camera.AutoSpeedUp", Text( "明順応速度", "Speed Up" ), bSpeedUp, &TSettings::AutoSpeedUp, 0.05f, TSettings::MinAutoSpeed, TSettings::MaxAutoSpeed, "%.2f EV/s", &TSettings::bOverrideAutoSpeedUp );
		DrawValue( bVolume ? "Inspector.Volume.AutoSpeedDown" : "Inspector.Camera.AutoSpeedDown", Text( "暗順応速度", "Speed Down" ), bSpeedDown, &TSettings::AutoSpeedDown, 0.05f, TSettings::MinAutoSpeed, TSettings::MaxAutoSpeed, "%.2f EV/s", &TSettings::bOverrideAutoSpeedDown );
		// 領域から測光方式を引き継ぐカメラでも、明るさの分布のどこを使うかだけ指定できる。
		DrawValue( bVolume ? "Inspector.Volume.AutoLowPercent" : "Inspector.Camera.AutoLowPercent", Text( "測光下限", "Low Percent" ), bLowPercent, &TSettings::AutoLowPercent, 0.1f, 0.0f, 100.0f - FSceneExposure::MinPercentSpan, "%.1f%%", &TSettings::bOverrideAutoLowPercent );
		DrawValue( bVolume ? "Inspector.Volume.AutoHighPercent" : "Inspector.Camera.AutoHighPercent", Text( "測光上限", "High Percent" ), bHighPercent, &TSettings::AutoHighPercent, 0.1f, FSceneExposure::MinPercentSpan, 100.0f, "%.1f%%", &TSettings::bOverrideAutoHighPercent );
		if ( bMask )
		{
			const char* Key = bVolume ? "Inspector.Volume.MeteringMask" : "Inspector.Camera.MeteringMask"; // マスクの一筆をほかの項目と区別する。
			ImGui::PushID( Key );
			const float32 Left = ImGui::GetCursorPosX(); // 他の数値欄と同じ位置にそろえる。
			DrawOverride( Text( "測光マスク", "Metering Mask" ), &TSettings::bOverrideMeteringMask );
			BeginValue( Left, 64.0f );
			ImGui::BeginDisabled( !Settings.bOverrideMeteringMask );
			if ( ImGui::Button( "##MaskPreview", ImVec2( ImGui::CalcItemWidth(), Button ) ) )
			{
				ImGui::OpenPopup( "##MaskPalette" );
			}
			const ImVec2 Min = ImGui::GetItemRectMin(); // ボタンの内側にプレビューを収める。
			const ImVec2 Size = ImGui::GetItemRectSize(); // 枠はホバー時も見えるように残す。
			DrawMeteringMaskPixels( Settings.MeteringMask, ImVec2( Min.x + 2, Min.y + 2 ), ImVec2( Size.x - 4, Size.y - 4 ), false );
			ImGui::EndDisabled();
			ImGui::SetItemTooltip( "%s", Text( "クリックで編集・画像をドロップして読み込み", "Click to edit or drop an image" ) );
			TSettings Edited = Settings; // 読み込み時の上書きの有効化もまとめて記録する。
			if ( AcceptMeteringMaskImage( S, Edited.MeteringMask ) )
			{
				Edited.bOverrideMeteringMask = true;
			}
			if ( !Settings.MeteringMask.IsWhite() )
			{
				ImGui::SameLine( 0, Gap );
				if ( TransformButton( false, false ) )
				{
					Edited.MeteringMask = Defaults.MeteringMask;
				}
			}
			const bool bPainting = DrawMeteringMaskPopup( Edited.MeteringMask ); // 筆の濃さや表示だけの変更は履歴に残さない。
			if ( Edited.bOverrideMeteringMask != Settings.bOverrideMeteringMask || Edited.MeteringMask != Settings.MeteringMask )
			{
				Commit( Edited, bPainting ? Key : nullptr );
			}
			ImGui::PopID();
		}
	}

	void DrawComponents( FState& S, const FWorldObject& Object, bool bClassCollider )
	{
		CWorldEditorSession& Session = S.Session;
		const int32 Id = Object.Id;
		bool bRemove = false;

		if ( Object.Model.IsSet() && MatchesComponent( S, "Model", "モデル model animation materials マテリアル アニメーション" ) )
		{
			ImGui::PushID( "Model" );
			if ( ComponentHeader( NEditorCulture::Text( "モデル", "Model" ), bRemove ) && !bRemove )
			{
				FWorldModel Model = Object.Model.GetValue();
				bool bChanged = false;
				DrawAssetPathField( S, NEditorCulture::Text( "ファイル", "File" ), Model.Path, S.ModelFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Model.GetValue().Path = Model.Path;
				}
				DrawAssetPathField( S, NEditorCulture::Text( "アニメーション", "Animation" ), Model.Animations, S.AnimationFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Model.GetValue().Animations = Model.Animations;
				}
				if ( NDebugUI::InputStringWithHint( "##Clip", NEditorCulture::Text( "クリップ", "Clip" ), Model.Clip ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Model.Clip" )->Model.GetValue().Clip = Model.Clip;
				}
				if ( ImGui::DragFloat( NEditorCulture::Text( "速度", "Speed" ), &Model.Speed, 0.01f, 0.0f, 10.0f ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Model.Speed" )->Model.GetValue().Speed = Model.Speed;
				}
				ImGui::BeginDisabled( !S.AssetInfo.IsValid() || Object.Mesh.IsSet() );
				if ( ImGui::Button( NEditorCulture::Text( "メッシュに変換", "Convert to mesh" ) ) && S.AssetInfo.IsValid() )
				{
					TWorldDocument::FBatch Batch( Session.Document );
					if ( !NWorldEditor::ConvertModelToMesh( Session.Document, Id, *S.AssetInfo ) )
					{
						NWorldEditorUI::SetStatus( S, NEditorCulture::Text( "メッシュ読込失敗", "Mesh unavailable" ), true );
					}
				}
				ImGui::EndDisabled();
				if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
				{
					ImGui::SetTooltip( NEditorCulture::Text( "画像と色は対象外", "Excludes images and colors" ) );
				}
				NWorldEditorUI::DrawModelMaterialEffectPanel( S, Id );
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Model.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Camera.IsSet() && MatchesComponent( S, "Camera", "カメラ camera settings 設定 縦視野角 画角 vertical field of view FOV 手前の面 奥の面 near far clip 自動有効化 auto activate player プレイヤー 視点 align" ) )
		{
			ImGui::PushID( "Camera" );
			if ( ComponentHeader( NEditorCulture::Text( "カメラ設定", "Camera Settings" ), bRemove ) && !bRemove )
			{
				DrawCameraSettings( S, Id, Object.Camera.GetValue() );
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Camera.Reset();
				S.InspectorComponents.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Camera.IsSet() && ( S.InspectorComponents.IsEmpty() || S.InspectorComponents.Contains( "Camera" ) ) )
		{
			ImGui::PushID( "Camera.PostProcess" );
			DrawPostProcessSettings( S, Id, Object.Camera->PostProcess );
			ImGui::PopID();
		}

		if ( Object.PostProcessVolume.IsSet() && ( S.InspectorComponents.IsEmpty() || S.InspectorComponents.Contains( "PostProcessVolume" ) ) )
		{
			ImGui::PushID( "PostProcessVolume" );
			DrawPostProcessSettings( S, Id, Object.PostProcessVolume.GetValue() );
			ImGui::PopID();
		}

		if ( Object.Mesh.IsSet() && MatchesComponent( S, "Mesh", "メッシュ mesh materials マテリアル 形状 geometry" ) )
		{
			ImGui::PushID( "Mesh" );
			if ( ComponentHeader( NEditorCulture::Text( "メッシュ", "Mesh" ), bRemove ) && !bRemove )
			{
				NWorldEditorUI::DrawMeshComponentBody( S, Object );
			}
			if ( bRemove )
			{
				if ( Session.GetMeshObjectId() == Id )
				{
					Session.EndMeshEdit();
				}
				NWorldEdit::EditObject( Session.Document, Id )->Mesh.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Prefab.IsSet() && MatchesComponent( S, "Prefab", "プレハブ prefab world ワールド" ) )
		{
			ImGui::PushID( "Prefab" );
			if ( ComponentHeader( NEditorCulture::Text( "プレハブ", "Prefab" ), bRemove ) && !bRemove )
			{
				FString Path = Object.Prefab.GetValue().Path;
				bool bChanged = false;
				DrawAssetPathField( S, NEditorCulture::Text( "ワールド", "World" ), Path, S.WorldFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Prefab.GetValue().Path = Path;
				}
				const FWorldDefinition* Contents = S.AssetInfo.IsValid() && !Path.IsEmpty() ? S.AssetInfo->GetWorld( Path ) : nullptr;
				if ( Contents != nullptr )
				{
					ImGui::TextDisabled( NEditorCulture::Text( "%d 個", "%d objects" ), Contents->Objects.Num() );
				}
				else if ( !Path.IsEmpty() )
				{
					ImGui::TextDisabled( NEditorCulture::Text( "読込失敗", "Unavailable" ) );
				}
				if ( !Path.IsEmpty() && NWorld::NormalizeAssetPath( Path ) == NWorld::NormalizeAssetPath( Session.FilePath ) )
				{
					ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), NEditorCulture::Text( "ワールドの自己参照", "Self-reference" ) );
				}
				ImGui::BeginDisabled( Path.IsEmpty() );
				if ( ImGui::Button( NEditorCulture::Text( "開く", "Open" ) ) )
				{
					NWorldEditorUI::RequestOpenWorld( S, Path );
				}
				ImGui::EndDisabled();
				if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
				{
					ImGui::SetTooltip( NEditorCulture::Text( "プレハブを編集", "Edit prefab" ) );
				}
				ImGui::SameLine();
				ImGui::BeginDisabled( Contents == nullptr || !S.AssetInfo.IsValid() );
				if ( ImGui::Button( NEditorCulture::Text( "展開", "Unpack" ) ) && S.AssetInfo.IsValid() )
				{
					Session.UnpackPrefabs( TArray<int32>{ Id }, *S.AssetInfo );
				}
				ImGui::EndDisabled();
				if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
				{
					ImGui::SetTooltip( NEditorCulture::Text( "プレハブを子に展開", "Unpack as children" ) );
				}
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Prefab.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Billboard.IsSet() && MatchesComponent( S, "Billboard", "ビルボード billboard texture image テクスチャ 画像" ) )
		{
			ImGui::PushID( "Billboard" );
			if ( ComponentHeader( NEditorCulture::Text( "ビルボード", "Billboard" ), bRemove ) && !bRemove )
			{
				FWorldBillboard Board = Object.Billboard.GetValue();
				bool bChanged = false;
				DrawAssetPathField( S, NEditorCulture::Text( "画像", "Image" ), Board.Texture, S.TextureFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Billboard.GetValue().Texture = Board.Texture;
				}
				int32 Mode = static_cast<int32>( Board.Mode );
				ImGui::SetNextItemWidth( -FLT_MIN );
				const char* const BillboardModeNames[] = { NEditorCulture::Text( "カメラ", "Camera" ), NEditorCulture::Text( "カメラ Y 軸", "Camera Y" ), NEditorCulture::Text( "ワールド", "World" ) }; // 板の向き。
				if ( ImGui::Combo( "##Mode", &Mode, BillboardModeNames, 3 ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Billboard.GetValue().Mode = static_cast<EWorldBillboardMode>( Mode );
				}
				if ( ImGui::DragFloat2( NEditorCulture::Text( "サイズ", "Size" ), &Board.Size.x, 0.01f, 0.0f, 0.0f, "%.3f" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Billboard.Size" )->Billboard.GetValue().Size = Board.Size;
				}
				if ( ImGui::DragFloat2( NEditorCulture::Text( "ピボット", "Pivot" ), &Board.Pivot.x, 0.005f, 0.0f, 1.0f, "%.3f" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Billboard.Pivot" )->Billboard.GetValue().Pivot = Board.Pivot;
				}
				if ( ImGui::IsItemHovered() )
				{
					ImGui::SetTooltip( NEditorCulture::Text( "画像の基準点", "Image pivot" ) );
				}
				float32 Tint[4] = { Board.Tint.r / 255.0f, Board.Tint.g / 255.0f, Board.Tint.b / 255.0f, Board.Tint.a / 255.0f };
				if ( ImGui::ColorEdit4( NEditorCulture::Text( "色", "Tint" ), Tint ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Billboard.Tint" )->Billboard.GetValue().Tint = FColor32( static_cast<uint8>( Tint[0] * 255.0f + 0.5f ), static_cast<uint8>( Tint[1] * 255.0f + 0.5f ), static_cast<uint8>( Tint[2] * 255.0f + 0.5f ), static_cast<uint8>( Tint[3] * 255.0f + 0.5f ) );
				}
				if ( ImGui::Checkbox( NEditorCulture::Text( "左右反転", "Flip X" ), &Board.bFlipX ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Billboard.GetValue().bFlipX = Board.bFlipX;
				}
				ImGui::SameLine();
				if ( ImGui::Checkbox( NEditorCulture::Text( "上下反転", "Flip Y" ), &Board.bFlipY ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Billboard.GetValue().bFlipY = Board.bFlipY;
				}
				ImGui::SameLine();
				if ( ImGui::Checkbox( NEditorCulture::Text( "切り抜き", "Crop" ), &Board.bUseRect ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Billboard.GetValue().bUseRect = Board.bUseRect;
				}
				if ( Board.bUseRect )
				{
					int32 Rect[4] = { Board.RectX, Board.RectY, Board.RectWidth, Board.RectHeight };
					if ( ImGui::DragInt4( "x y w h", Rect, 1.0f, 0, 16384 ) )
					{
						FWorldBillboard& Target = NWorldEdit::EditObject( Session.Document, Id, "Inspector.Billboard.Rect" )->Billboard.GetValue();
						Target.RectX = Rect[0];
						Target.RectY = Rect[1];
						Target.RectWidth = Rect[2];
						Target.RectHeight = Rect[3];
					}
				}
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Billboard.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Sound.IsSet() && MatchesComponent( S, "Sound", "サウンド sound audio 音量 volume" ) )
		{
			ImGui::PushID( "Sound" );
			if ( ComponentHeader( NEditorCulture::Text( "サウンド", "Sound" ), bRemove ) && !bRemove )
			{
				FWorldSound Sound = Object.Sound.GetValue();
				bool bChanged = false;
				DrawAssetPathField( S, NEditorCulture::Text( "ファイル", "File" ), Sound.Path, S.SoundFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Sound.GetValue().Path = Sound.Path;
				}
				int32 Bus = 3;
				for ( int32 i = 0; i < 6; ++i )
				{
					if ( Sound.Bus.Equals( BusNames[i], ESearchCase::IgnoreCase ) )
					{
						Bus = i;
					}
				}
				ImGui::SetNextItemWidth( 140.0f );
				if ( ImGui::Combo( NEditorCulture::Text( "バス", "Bus" ), &Bus, BusNames, 6 ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Sound.GetValue().Bus = BusNames[Bus];
				}
				if ( ImGui::SliderFloat( NEditorCulture::Text( "音量", "Volume" ), &Sound.Volume, 0.0f, 2.0f ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Sound.Volume" )->Sound.GetValue().Volume = Sound.Volume;
				}
				if ( ImGui::SliderFloat( NEditorCulture::Text( "ピッチ", "Pitch" ), &Sound.Pitch, 0.25f, 4.0f ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Sound.Pitch" )->Sound.GetValue().Pitch = Sound.Pitch;
				}
				if ( ImGui::Checkbox( NEditorCulture::Text( "ループ", "Loop" ), &Sound.bLoop ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Sound.GetValue().bLoop = Sound.bLoop;
				}
				ImGui::SameLine();
				if ( ImGui::Checkbox( NEditorCulture::Text( "自動再生", "Auto play" ), &Sound.bAutoPlay ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Sound.GetValue().bAutoPlay = Sound.bAutoPlay;
				}
				float32 Range[2] = { Sound.MinDistance, Sound.MaxDistance };
				if ( ImGui::DragFloat2( NEditorCulture::Text( "近距離 / 遠距離", "Near / far" ), Range, 0.1f, 0.0f, 10000.0f ) )
				{
					FWorldSound& Target = NWorldEdit::EditObject( Session.Document, Id, "Inspector.Sound.Range" )->Sound.GetValue();
					Target.MinDistance = Range[0];
					Target.MaxDistance = Range[1];
				}
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Sound.Reset();
			}
			ImGui::PopID();
		}

		if ( Object.Effect.IsSet() && MatchesComponent( S, "Effect", "エフェクト effect particle パーティクル" ) )
		{
			ImGui::PushID( "Effect" );
			if ( ComponentHeader( NEditorCulture::Text( "エフェクト", "Effect" ), bRemove ) && !bRemove )
			{
				FWorldEffect Effect = Object.Effect.GetValue();
				bool bChanged = false;
				DrawAssetPathField( S, NEditorCulture::Text( "ファイル", "File" ), Effect.Path, S.EffectFiles, bChanged );
				if ( bChanged )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().Path = Effect.Path;
				}
				if ( !Effect.Path.IsEmpty() && FEffectBackendRegistry::Global().Find( Effect.Path ) == nullptr )
				{
					ImGui::TextColored( ImVec4( 1.0f, 0.85f, 0.4f, 1.0f ), NEditorCulture::Text( "未対応の形式", "Unsupported format" ) );
				}
				if ( ImGui::Checkbox( NEditorCulture::Text( "自動再生", "Auto play" ), &Effect.bAutoPlay ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().bAutoPlay = Effect.bAutoPlay;
				}
				if ( ImGui::DragFloat( NEditorCulture::Text( "スケール", "Scale" ), &Effect.Scale, 0.01f, 0.01f, 100.0f, "%.2f" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Effect.Scale" )->Effect.GetValue().Scale = Effect.Scale;
				}
				if ( ImGui::DragFloat( NEditorCulture::Text( "速度", "Speed" ), &Effect.Speed, 0.01f, 0.0f, 10.0f, "%.2f" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Effect.Speed" )->Effect.GetValue().Speed = Effect.Speed;
				}
				if ( ImGui::InputInt( NEditorCulture::Text( "シード", "Seed" ), &Effect.Seed ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Effect.Seed" )->Effect.GetValue().Seed = NMath::Max( Effect.Seed, 0 );
				}
				const char* TargetPreview = Effect.Target == WorldNoId ? NEditorCulture::Text( "なし", "None" ) : "(missing object)";
				if ( const FWorldObject* TargetObject = Session.Document.Get().FindObject( Effect.Target ); TargetObject != nullptr )
				{
					TargetPreview = UI_TEXT( TargetObject->Name );
				}
				if ( ImGui::BeginCombo( NEditorCulture::Text( "対象", "Target" ), TargetPreview ) )
				{
					if ( ImGui::Selectable( NEditorCulture::Text( "なし", "None" ), Effect.Target == WorldNoId ) )
					{
						NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().Target = WorldNoId;
					}
					for ( const FWorldObject& Candidate : Session.Document.Get().Objects )
					{
						if ( Candidate.Id == Id )
						{
							continue;
						}
						ImGui::PushID( Candidate.Id );
						if ( ImGui::Selectable( UI_TEXT( Candidate.Name ), Effect.Target == Candidate.Id ) )
						{
							NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().Target = Candidate.Id;
						}
						ImGui::PopID();
					}
					ImGui::EndCombo();
				}
				FVector3 TargetOffset = NMath::IsFinite( Effect.TargetOffset.x ) && NMath::IsFinite( Effect.TargetOffset.y ) && NMath::IsFinite( Effect.TargetOffset.z ) ? Effect.TargetOffset : FVector3::Zero;
				if ( ImGui::DragFloat3( NEditorCulture::Text( "対象位置の補正", "Target offset" ), &TargetOffset.x, 0.05f, 0.0f, 0.0f, "%.3f" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Effect.TargetOffset" )->Effect.GetValue().TargetOffset = TargetOffset;
				}
				if ( ResetButton( "R##EffectTargetOffset" ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().TargetOffset = FVector3::Zero;
				}
				int32 Loop = Effect.Loop + 1;   // 0: エフェクトの指定のまま / 1: 繰り返さない / 2: 繰り返す
				ImGui::SetNextItemWidth( 180.0f );
				if ( ImGui::Combo( NEditorCulture::Text( "ループ", "Loop" ), &Loop, NEditorCulture::Text( "既定\0一度\0ループ\0", "Default\0Once\0Loop\0" ) ) )
				{
					NWorldEdit::EditObject( Session.Document, Id )->Effect.GetValue().Loop = Loop - 1;
				}
				if ( CAssetSubsystem* Assets = NWorldEditorUI::GetAssets(); Assets != nullptr && !Effect.Path.IsEmpty() )
				{
					if ( const TSharedPtr<CEffectAsset> Asset = Assets->LoadEffect( Effect.Path ); Asset.IsValid() )
					{
						const FString Summary = Asset->Describe();
						ImGui::TextDisabled( "%s", UI_TEXT( Summary ) );
					}
				}
				if ( ImGui::Button( NEditorCulture::Text( "再生し直す", "Restart" ) ) )
				{
					++S.EffectRestartSerial;
				}
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Effect.Reset();
			}
			ImGui::PopID();
		}

		if ( ( !bClassCollider || S.InspectorComponents.Contains( "Collider" ) ) && Object.Collider.IsSet() && MatchesComponent( S, "Collider", "コライダー collider collision trigger 当たり判定 トリガー" ) )
		{
			ImGui::PushID( "Collider" );
			if ( ComponentHeader( NEditorCulture::Text( "コライダー", "Collider" ), bRemove ) && !bRemove )
			{
				FWorldCollider Collider = Object.Collider.GetValue();
				int32 Shape = static_cast<int32>( Collider.Shape );
				ImGui::SetNextItemWidth( 140.0f );
				const char* const ShapeNames[] = { NEditorCulture::Text( "箱", "Box" ), NEditorCulture::Text( "球", "Sphere" ), NEditorCulture::Text( "カプセル", "Capsule" ), NEditorCulture::Text( "メッシュ", "Mesh" ) }; // 形状名。
				if ( ImGui::Combo( NEditorCulture::Text( "形状", "Shape" ), &Shape, ShapeNames, 4 ) )
				{
					Collider.Shape = static_cast<EWorldColliderShape>( Shape );
					if ( Collider.Shape == EWorldColliderShape::Mesh )
					{
						Collider.bSimulatePhysics = false;
					}
					NWorldEdit::EditObject( Session.Document, Id )->Collider = Collider;
				}

				// モデルの大きさに合わせる（選んでいるすべてのオブジェクトに。Model を持つものだけ）
				ImGui::BeginDisabled( !S.AssetInfo.IsValid() );
				ImGui::TextDisabled( NEditorCulture::Text( "モデルに合わせる", "Fit to model" ) );
				for ( const EWorldColliderShape Fit : { EWorldColliderShape::Box, EWorldColliderShape::Sphere, EWorldColliderShape::Capsule } )
				{
					ImGui::SameLine();
					if ( ImGui::SmallButton( ShapeNames[static_cast<int32>( Fit )] ) && S.AssetInfo.IsValid() )
					{
						Session.FitSelectionColliders( Fit, *S.AssetInfo );
					}
				}
				ImGui::EndDisabled();
				if ( ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
				{
					ImGui::SetTooltip( NEditorCulture::Text( "選択中のモデルに適用", "Apply to selection" ) );
				}

				if ( Collider.Shape == EWorldColliderShape::Mesh )
				{
					bool bChanged = false;
					FString MeshFile = Collider.Mesh;
					DrawAssetPathField( S, NEditorCulture::Text( "参照メッシュ", "Source mesh" ), MeshFile, S.ModelFiles, bChanged );
					if ( bChanged )
					{
						NWorldEdit::EditObject( Session.Document, Id )->Collider.GetValue().Mesh = MeshFile;
					}
					const FString Source = NWorld::GetColliderMeshPath( Object );
					if ( NWorld::UsesEditMeshCollider( Object ) )
					{
						ImGui::TextDisabled( NEditorCulture::Text( "メッシュ：%d 三角形", "Mesh: %d triangles" ), Object.Mesh.GetValue().GetNumTriangles() );
					}
					else if ( Source.IsEmpty() )
					{
						ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), NEditorCulture::Text( "三角形なし", "No triangles" ) );
					}
					else if ( const FEditorCollisionMesh* Mesh = S.AssetInfo.IsValid() ? S.AssetInfo->GetCollisionMesh( Source ) : nullptr )
					{
						constexpr int32 HeavyTriangles = 30000;
						ImGui::TextDisabled( NEditorCulture::Text( "%d 三角形（%s）", "%d triangles (%s)" ), Mesh->GetNumTriangles(), UI_TEXT( Source ) );
						if ( Mesh->GetNumTriangles() > HeavyTriangles )
						{
							ImGui::TextColored( ImVec4( 1.0f, 0.75f, 0.4f, 1.0f ), NEditorCulture::Text( "三角形が多すぎます", "High triangle count" ) );
						}
					}
					else
					{
						ImGui::TextDisabled( NEditorCulture::Text( "メッシュ読込失敗：%s", "Mesh unavailable: %s" ), UI_TEXT( Source ) );
					}
					ImGui::TextDisabled( NEditorCulture::Text( "静的・片面のみ", "Static, one-sided" ) );
				}
				else if ( Collider.Shape == EWorldColliderShape::Box )
				{
					if ( ImGui::DragFloat3( NEditorCulture::Text( "サイズ", "Size" ), &Collider.Size.x, 0.02f, 0.001f, 10000.0f ) )
					{
						NWorldEdit::EditObject( Session.Document, Id, "Inspector.Collider.Size" )->Collider.GetValue().Size = Collider.Size;
					}
				}
				else
				{
					if ( ImGui::DragFloat( NEditorCulture::Text( "半径", "Radius" ), &Collider.Radius, 0.01f, 0.001f, 10000.0f ) )
					{
						NWorldEdit::EditObject( Session.Document, Id, "Inspector.Collider.Radius" )->Collider.GetValue().Radius = Collider.Radius;
					}
					if ( Collider.Shape == EWorldColliderShape::Capsule && ImGui::DragFloat( NEditorCulture::Text( "高さ", "Height" ), &Collider.Height, 0.02f, 0.001f, 10000.0f ) )
					{
						NWorldEdit::EditObject( Session.Document, Id, "Inspector.Collider.Height" )->Collider.GetValue().Height = Collider.Height;
					}
				}
				if ( Collider.Shape != EWorldColliderShape::Mesh && ImGui::DragFloat3( NEditorCulture::Text( "オフセット", "Offset" ), &Collider.Offset.x, 0.02f ) )
				{
					NWorldEdit::EditObject( Session.Document, Id, "Inspector.Collider.Offset" )->Collider.GetValue().Offset = Collider.Offset;
				}
				if ( ImGui::Checkbox( NEditorCulture::Text( "トリガー", "Trigger" ), &Collider.bTrigger ) )
				{
					if ( Collider.bTrigger )
					{
						Collider.bSimulatePhysics = false;
					}
					NWorldEdit::EditObject( Session.Document, Id )->Collider = Collider;
				}
			}
			if ( bRemove )
			{
				NWorldEdit::EditObject( Session.Document, Id )->Collider.Reset();
			}
			ImGui::PopID();
		}

		if ( !S.InspectorComponents.IsEmpty() )
		{
			return;
		}
		for ( const FWorldRawComponent& Raw : Object.RawComponents )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "%s（編集不可）", "%s (read only)" ), UI_TEXT( Raw.Type ) );
		}


	}

	// 物理で動かせる形だけを有効にする。CCD の指定は当たり判定の詳細に独立して保持する。
	void DrawPhysicsSection( FState& S, const FWorldObject& Object )
	{
		SectionTitle( NEditorCulture::Text( "物理", "Physics" ) );
		const auto& Collider = Object.Collider.GetValue(); // 取り消し用の変更は文書を経由する。
		bool bSimulate = Collider.bSimulatePhysics; // 無効な外部データはチェックを外して修正できる。
		const bool bCanSimulate = !Collider.bTrigger && Collider.Shape != EWorldColliderShape::Mesh; // 三角形とセンサーは物理で動かさない。
		ImGui::BeginDisabled( !bCanSimulate && !bSimulate );
		if ( ImGui::Checkbox( NEditorCulture::Text( "物理シミュレーション", "Simulate Physics" ), &bSimulate ) )
		{
			NWorldEdit::EditObject( S.Session.Document, Object.Id )->Collider.GetValue().bSimulatePhysics = bSimulate;
		}
		ImGui::EndDisabled();
		if ( !bCanSimulate && ImGui::IsItemHovered( ImGuiHoveredFlags_AllowWhenDisabled ) )
		{
			ImGui::SetTooltip( NEditorCulture::Text( "トリガー以外の箱・球・カプセルが対象", "Requires a non-trigger box, sphere or capsule" ) );
		}
	}

	// 判定の有効・無効と、詳細に分類される連続衝突判定を編集する。
	void DrawCollisionSection( FState& S, const FWorldObject& Object, bool bClassCollider )
	{
		CWorldEditorSession& Session = S.Session;
		SectionTitle( NEditorCulture::Text( "当たり判定", "Collision" ) );
		int32 Mode = static_cast<int32>( Object.Collision );
		ImGui::SetNextItemWidth( -FLT_MIN );
		const char* const CollisionModeNames[] = { NEditorCulture::Text( "自動", "Auto" ), NEditorCulture::Text( "有効", "On" ), NEditorCulture::Text( "無効", "Off" ) }; // 判定方法。
		if ( ImGui::Combo( "##CollisionMode", &Mode, CollisionModeNames, 3 ) )
		{
			NWorldEdit::EditObject( Session.Document, Object.Id )->Collision = static_cast<EWorldCollisionMode>( Mode );
		}

		const FWorldCollisionDecision Decision = NWorld::ResolveCollision( Session.Document.Get().Settings, Object, bClassCollider );
		if ( Decision.Reason == EWorldCollisionReason::NoCollider )
		{
			ImGui::TextDisabled( NEditorCulture::Text( "形状なし", "No collider" ) );
			return;
		}
		const char* Status = Decision.bEnabled ? NEditorCulture::Text( "有効", "Enabled" ) : NEditorCulture::Text( "無効", "Disabled" ); // タグによる切り替えも反映した最終結果。
		ImGui::TextColored( Decision.bEnabled ? ImVec4( 0.5f, 0.9f, 0.55f, 1.0f ) : ImVec4( 0.85f, 0.6f, 0.5f, 1.0f ), "%s", Status );
		if ( Decision.Reason == EWorldCollisionReason::TagRule )
		{
			ImGui::SameLine();
			ImGui::TextDisabled( NEditorCulture::Text( "タグ：%s", "Tag: %s" ), UI_TEXT( Decision.Detail ) );
		}
		const bool bSearching = !S.InspectorFilter.IsEmpty(); // CCD を検索したときは折りたたみの外に表示する。
		if ( !bClassCollider && Object.Collider && ( bSearching || ImGui::TreeNodeEx( "##CollisionAdvanced", ImGuiTreeNodeFlags_SpanAvailWidth, "%s", NEditorCulture::Text( "詳細設定", "Advanced" ) ) ) )
		{
			bool bUseCCD = Object.Collider->bContinuousCollision; // 物理が無効な配置も、再度有効にしたときに同じ設定を使う。
			if ( ImGui::Checkbox( NEditorCulture::Text( "CCD を使用", "Use CCD" ), &bUseCCD ) )
			{
				NWorldEdit::EditObject( Session.Document, Object.Id )->Collider.GetValue().bContinuousCollision = bUseCCD;
			}
			if ( ImGui::IsItemHovered() )
			{
				ImGui::SetTooltip( NEditorCulture::Text( "物理で動く箱・球・カプセルのすり抜けを抑える", "Reduce tunneling for simulated boxes, spheres and capsules" ) );
			}
			if ( !bSearching )
			{
				ImGui::TreePop();
			}
		}
	}
}

bool NWorldEditorUI::DrawResetButton()
{
	return TransformButton( false, false );
}

void NWorldEditorUI::SelectInspectorComponent( FWorldEditorState& S, const FString& Key, bool bToggle )
{
	S.Session.Document.EndEditSession(); // 同じ欄を操作しても、選択対象が変わる前のドラッグとは取り消しを分ける。
	auto& Selected = S.InspectorComponents; // 詳細で選択した部品だけを保持する。
	if ( Key.IsEmpty() )
	{
		Selected.Reset();
		return;
	}
	const bool bPinnedActor = S.PinnedObject == S.InspectorObject && S.PinnedObject != WorldNoId; // 固定先では別の配置を選んでも部品を選べる。
	const bool bOnlySelected = S.Session.GetSelection().Num() == 1 && S.Session.GetPrimary() == S.InspectorObject; // 複数アクターの場合は従来の一括編集を保つ。
	const bool bSameGroup = !Selected.IsEmpty() && ( ( IsSurfaceComponent( Key ) && IsSurfaceComponent( Selected[0] ) ) || ( Key.StartsWith( "Script." ) && Selected[0].StartsWith( "Script." ) ) ); // 材質と C++ の設定は別々に編集する。
	if ( bToggle && ( bPinnedActor || bOnlySelected ) && bSameGroup )
	{
		if ( !Selected.RemoveSingle( Key ) )
		{
			Selected.Add( Key );
		}
		return;
	}
	Selected = { Key };
}

void NWorldEditorUI::SyncInspectorSelection( FWorldEditorState& S )
{
	const auto& Session = S.Session; // パネルが閉じている間もビューポートで使う選択を更新する。
	const auto& World = Session.Document.Get(); // 削除や取り消しを反映した現在の配置。
	if ( S.PinnedObject != WorldNoId && !World.FindObject( S.PinnedObject ) )
	{
		S.PinnedObject = WorldNoId;
	}
	const int32 Id = S.PinnedObject != WorldNoId ? S.PinnedObject : Session.GetPrimary(); // 詳細の表示先。
	auto& Selected = S.InspectorComponents; // 部品の選択は同じ配置の中だけで有効。
	if ( Id != S.InspectorObject || Id == WorldNoId || ( Selected.Num() > 1 && S.PinnedObject == WorldNoId && Session.GetSelection().Num() != 1 ) )
	{
		S.InspectorObject = Id;
		Selected.Reset();
		return;
	}
	if ( Selected.IsEmpty() )
	{
		return;
	}
	const FWorldObject* Object = World.FindObject( Id ); // 取り消しで消えた部品の選択は復活させない。
	Selected.RemoveAll( [&]( const FString& Key )
	{
		return !Object || ( Key == "Mesh" && !Object->Mesh ) || ( Key == "Model" && !Object->Model ) || ( Key.StartsWith( "Script." ) && !Object->Scripts.Contains( Key.Mid( 7 ) ) );
	} );
}

void NWorldEditorUI::DrawInspector( FWorldEditorState& S )
{
	if ( !BeginPanel( S, NEditorCulture::Text( "詳細###World Inspector", "Details###World Inspector" ), &S.bShowInspector, 0.60f, 0.38f, 0.39f, 0.60f ) )
	{
		return;
	}
	CWorldEditorSession& Session = S.Session;
	SyncInspectorSelection( S );
	const FWorldObject* Object = Session.Document.Get().FindObject( S.InspectorObject ); // ロック中は選択が変わっても対象を保つ。
	if ( Object == nullptr )
	{
		const char* Hint = NEditorCulture::Text( "詳細を表示するオブジェクトを選択", "Select an object to see details" ); // 未選択時は一行だけ表示する。
		const float Width = ImGui::GetContentRegionAvail().x; // 狭いパネルでは短い表記にする。
		if ( ImGui::CalcTextSize( Hint ).x > Width )
		{
			Hint = NEditorCulture::Text( "未選択", "No selection" );
		}
		ImGui::SetCursorPos( ImVec2( ImGui::GetCursorPosX() + NMath::Max( 0.0f, ( Width - ImGui::CalcTextSize( Hint ).x ) * 0.5f ), ImGui::GetCursorPosY() + 14.0f ) );
		ImGui::TextDisabled( "%s", Hint );
		ImGui::End();
		return;
	}
	const int32 Id = Object->Id;
	ImGui::PushID( Id );
	DrawActorHeader( S, *Object );
	Object = Session.Document.Get().FindObject( Id );
	const bool bClassCollider = UsesClassCollider( S, *Object ); // 親クラスを変更した場合も現在の部品に合わせる。
	if ( ( S.InspectorComponents.Contains( "ClassCollider" ) && !bClassCollider ) || ( S.InspectorComponents.Contains( "Collider" ) && !Object->Collider ) )
	{
		S.InspectorComponents.Reset();
	}
	DrawComponentTree( S, *Object, bClassCollider );
	if ( S.InspectorComponents.Num() > 1 )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "%d コンポーネント選択中", "%d components selected" ), S.InspectorComponents.Num() );
	}
	else if ( S.PinnedObject == WorldNoId && Session.GetSelection().Num() > 1 )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "%d 個選択中", "%d selected" ), Session.GetSelection().Num() );
		ImGui::SetItemTooltip( "%s", NEditorCulture::Text( "クラス・C++ 設定・材質は一括編集", "Edit classes, C++ settings and materials together" ) );
	}
	if ( !ImGui::BeginChild( "##Properties" ) )
	{
		ImGui::EndChild();
		ImGui::PopID();
		ImGui::End();
		return;
	}
	if ( S.InspectorComponents.Num() > 1 )
	{
		// 共通の編集欄だけを一度描く。個々の形状の削除や変換とは分ける。
		if ( S.InspectorComponents[0].StartsWith( "Script." ) )
		{
			DrawSelectedScriptProperties( S, *Object );
		}
		else if ( MatchesSection( S, "マテリアル 材質 スロット メッシュ モデル materials slot mesh model" ) )
		{
			DrawSelectedComponentMaterials( S, *Object );
		}
		ImGui::EndChild();
		ImGui::PopID();
		ImGui::End();
		return;
	}
	if ( MatchesSection( S, "トランスフォーム 位置 移動 回転 スケール 拡縮 transform location position rotation scale" ) )
	{
		DrawTransformSection( S, *Object );
	}
	Object = Session.Document.Get().FindObject( Id );
	NWorldEditorUI::DrawClassSettings( S, *Object );
	Object = Session.Document.Get().FindObject( Id );
	if ( S.InspectorComponents.Contains( "ClassCollider" ) )
	{
		NWorldEditorUI::DrawClassColliderProperties( S, *Object );
		Object = Session.Document.Get().FindObject( Id );
	}
	DrawComponents( S, *Object, bClassCollider );
	Object = Session.Document.Get().FindObject( Id );
	if ( ( !bClassCollider || S.InspectorComponents.Contains( "Collider" ) ) && Object->Collider && MatchesComponent( S, "Collider", "コライダー 物理シミュレーション collider simulate physics" ) )
	{
		DrawPhysicsSection( S, *Object );
		Object = Session.Document.Get().FindObject( Id );
	}
	if ( MatchesComponent( S, bClassCollider ? "ClassCollider" : "Collider", "当たり判定 コライダー collision collider 連続衝突判定 use ccd" ) )
	{
		DrawCollisionSection( S, *Object, bClassCollider );
	}
	if ( S.InspectorComponents.IsEmpty() )
	{
		if ( MatchesSection( S, "アクター 有効 親 actor enabled parent" ) && ImGui::CollapsingHeader( NEditorCulture::Text( "アクター", "Actor" ), S.InspectorFilter.IsEmpty() ? 0 : ImGuiTreeNodeFlags_DefaultOpen ) )
		{
			bool bEnabled = Object->bEnabled; // ゲーム側で有効にするか。
			if ( ImGui::Checkbox( NEditorCulture::Text( "有効", "Enabled" ), &bEnabled ) )
			{
				NWorldEdit::EditObject( Session.Document, Id )->bEnabled = bEnabled;
			}
			ImGui::SameLine();
			ImGui::TextDisabled( "ID %d", Id );
			if ( const FWorldObject* Parent = Session.Document.Get().FindObject( Object->Parent ) )
			{
				ImGui::TextDisabled( NEditorCulture::Text( "親  %s", "Parent  %s" ), UI_TEXT( ObjectLabel( *Parent ) ) );
			}
		}
		if ( MatchesSection( S, "タグ tags" ) )
		{
			DrawTagsSection( S, *Session.Document.Get().FindObject( Id ) );
		}
		if ( MatchesSection( S, "プロパティ properties" ) )
		{
			DrawPropsSection( S, *Session.Document.Get().FindObject( Id ) );
		}
	}
	Object = Session.Document.Get().FindObject( Id );
	// この物の検証の問題
	bool bShownHeader = false;
	for ( const FWorldIssue& Issue : S.Issues )
	{
		if ( Issue.ObjectId != Id )
		{
			continue;
		}
		if ( !bShownHeader )
		{
			SectionTitle( NEditorCulture::Text( "問題", "Problems" ) );
			bShownHeader = true;
		}
		ImGui::PushStyleColor( ImGuiCol_Text, Issue.Severity == EWorldIssueSeverity::Error ? ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ) : ImVec4( 1.0f, 0.85f, 0.4f, 1.0f ) );
		ImGui::TextWrapped( "%s", *NWorldEditorUI::GetIssueText( Issue ) );
		ImGui::PopStyleColor();
	}
	if ( Object != nullptr && !Object->Extra.is_null() && !Object->Extra.empty() )
	{
		ImGui::TextDisabled( NEditorCulture::Text( "未対応の項目 %d 件（保持）", "%d unknown fields preserved" ), static_cast<int32>( Object->Extra.size() ) );
	}
	ImGui::EndChild();
	ImGui::PopID();
	ImGui::End();
}
