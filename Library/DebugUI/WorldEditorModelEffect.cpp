#include "Library/DebugUI/EditorCommon.h"
#include "Library/DebugUI/WorldEditorInternal.h"
#include "Library/DebugUI/WorldEditorMeshMaterialPanel.h"
#include "Library/Framework/Asset/EditorAssetInfo.h"
#include "Library/Framework/Engine/Engine.h"

//=============================================================================
// ワールドエディタの、モデルの材質効果（Model 部品の Effect）の画面
//   - 描画: 実行時と同じ FModelMaterialEffectRenderer で描く。モデル・材質番号・設定が変わったときだけ、作り直す。
//     準備できないとき・アニメーションを指定しているときは、通常のモデルで描く（設置したときと同じ）。
//   - Inspector の Model 部品: 材質番号・両面・効果の設定と、視界の再生操作。
//=============================================================================

//=============================================================================
// 描く（キャッシュつき）
//=============================================================================
bool NWorldEditorUI::RecordModelObject( FWorldEditorState& S, const FWorldObject& Object, const FTransform& Placed, FDrawContext& Draw, int32 CacheKey, TSet<int32>& Seen )
{
	if ( !Object.Model.IsSet() || !Object.bEnabled ) return false;
	FAssetEditorInfo* Info = S.AssetInfo.Get();
	if ( Info == nullptr ) return false;
	// 描くモデルの設定。
	const FWorldModel& Spec = Object.Model.GetValue();
	// エディタ用の、読み込み済みのインスタンス。
	const TSharedPtr<CModelInstance> Instance = Info->GetModelInstance( Spec.Path );
	if ( !Instance.IsValid() ) return false;

	// 効果は、アニメーションを指定していない読み込み済みのモデルだけに付ける。
	const TSharedPtr<CModel>& Source = Instance->GetSource();
	if ( Spec.Effect.Material.bEnabled && Spec.Clip.IsEmpty() && Source.IsValid() && Source->IsReady() )
	{
		Seen.Add( CacheKey );
		// このオブジェクトの、準備した効果。
		FWorldEditorState::FModelEffectView& View = S.ModelEffectViews.FindOrAdd( CacheKey );
		if ( !View.bBuilt || View.Source != Source || View.Material != Spec.EffectMaterial || View.bTwoSided != Spec.bEffectTwoSided || !View.Effect.IsSameAs( Spec.Effect ) )
		{
			View.Source = Source;
			View.Material = Spec.EffectMaterial;
			View.bTwoSided = Spec.bEffectTwoSided;
			View.Effect = Spec.Effect;
			View.bBuilt = true;
			View.Renderer.Clear();
			// 視界を描く実行先。無ければ通常のモデルで描く。
			const IDrawExecutor* Executor = GetAppSubsystem<IDrawExecutor>();
			if ( Executor != nullptr ) View.Renderer.Prepare( Source, Spec.EffectMaterial, Spec.Effect, [Info]( const FString& Path ) { return Info->GetTexture( Path ); }, *Executor, Spec.bEffectTwoSided );
		}
		if ( View.Renderer.Record( Draw, Instance, Placed.ToMatrix() ) ) return true;
	}
	Draw.Model( Instance->GetHandle(), Placed.ToMatrix() );
	return true;
}

void NWorldEditorUI::UpdateModelEffectPreviews( FWorldEditorState& S, float32 DeltaTime )
{
	// view ごとの再生時計を RecordScene より前に進める。
	for ( auto& Pair : S.ModelEffectViews ) Pair.Value.Renderer.Update( DeltaTime );
}

void NWorldEditorUI::PruneModelEffectViews( FWorldEditorState& S, const TSet<int32>& Seen )
{
	// 効果が無くなった鍵。
	TArray<int32> Gone;
	for ( const auto& Pair : S.ModelEffectViews )
	{
		if ( !Seen.Contains( Pair.Key ) ) Gone.Add( Pair.Key );
	}
	for ( const int32 Key : Gone ) S.ModelEffectViews.Remove( Key );
}

//=============================================================================
// Inspector
//=============================================================================
void NWorldEditorUI::DrawModelMaterialEffectSection( FWorldEditorState& S, const FWorldObject& Object )
{
	if ( !Object.Model.IsSet() || !ImGui::TreeNode( "Material effect" ) ) return;
	CWorldEditorSession& Session = S.Session;
	const int32 Id = Object.Id;
	// 一時値で編集し、変わったときだけ document へ戻す。
	FWorldModel Model = Object.Model.GetValue();
	bool bChanged = false;

	// 読み込めたモデルの材質の数。取れなければ -1。
	const int32 Count = S.AssetInfo.IsValid() ? S.AssetInfo->GetModelMaterialCount( Model.Path ) : -1;
	if ( Count > 0 )
	{
		if ( ImGui::BeginCombo( "Material", UI_TEXT( FString::Printf( "Material %d", Model.EffectMaterial ) ) ) )
		{
			for ( int32 i = 0; i < Count; ++i )
			{
				if ( ImGui::Selectable( UI_TEXT( FString::Printf( "Material %d", i ) ), i == Model.EffectMaterial ) )
				{
					Model.EffectMaterial = i;
					bChanged = true;
				}
			}
			ImGui::EndCombo();
		}
		if ( Model.EffectMaterial < 0 || Model.EffectMaterial >= Count ) ImGui::TextColored( ImVec4( 1.0f, 0.5f, 0.4f, 1.0f ), "This model has no material %d", Model.EffectMaterial );
	}
	else ImGui::TextDisabled( "(the model's materials cannot be read; only static models can have an effect)" );
	if ( ImGui::Checkbox( "Two-sided effect", &Model.bEffectTwoSided ) ) bChanged = true;
	if ( Model.Effect.Material.bEnabled && !Model.Clip.IsEmpty() ) ImGui::TextWrapped( "The effect is not drawn while an animation clip is set; clear the clip to see it." );

	// 視界が前の frame までに準備した、このオブジェクトの効果。
	FWorldEditorState::FModelEffectView* View = S.ModelEffectViews.Find( Id );
	FModelMaterialEffectRenderer* PreviewRenderer = View != nullptr ? &View->Renderer : nullptr;
	// 切替と数値入力の終了を world の履歴へ知らせる。
	bool bInputEnded = false;
	if ( NWorldEditorUI::DrawModelMaterialEffectPanel( Model.Effect, S.TextureFiles, PreviewRenderer, bInputEnded ) ) bChanged = true;
	if ( bChanged )
	{
		FWorldObject* Edited = NWorldEdit::EditObject( Session.Document, Id, *FString::Printf( "Inspector.Model.MaterialEffect.%d", Id ) );
		if ( Edited != nullptr && Edited->Model.IsSet() )
		{
			Edited->Model.GetValue().EffectMaterial = Model.EffectMaterial;
			Edited->Model.GetValue().bEffectTwoSided = Model.bEffectTwoSided;
			Edited->Model.GetValue().Effect = Model.Effect;
		}
	}
	if ( bInputEnded ) Session.Document.EndEditSession();
	ImGui::TreePop();
}
