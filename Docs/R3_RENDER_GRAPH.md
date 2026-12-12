# R3 描画パスの登録と依存検査

`CRenderGraphBuilder` は既存の画像を使う描画パスを集め、宣言を検査してからフレーム内で実行する。各パスは名前、読み取る画像、書き込む色と深度、実行処理を持つ。パスを組み立てるコードを描画方式から分け、利用側は `AddPass`、`InsertPassBefore`、`InsertPassAfter`、`ReplacePass` で組み合わせる。

```cpp
CRenderGraphBuilder Graph;
Graph.ImportTexture( SceneColor, false );
Graph.ImportTexture( ResultColor, false );

FRenderGraphPassDesc Geometry;
Geometry.Name = "Geometry";
Geometry.Colors.Add( { SceneColor, FColor32( 0, 0, 0, 255 ), true } );
Graph.AddPass( Geometry, RecordGeometry );

FRenderGraphPassDesc Composite;
Composite.Name = "Composite";
Composite.Reads.Add( SceneColor );
Composite.Colors.Add( { ResultColor, FColor32( 0, 0, 0, 255 ), true } );
Graph.AddPass( Composite, RecordComposite );
Graph.ReplacePass( "Composite", RecordCustomComposite );

FString Error;
const bool bRecorded = Graph.Execute( RenderSurface, &Error );
```

```cpp
// 描画の直後に色を別の画像へ複写し、元の描画先を上書きしても後続が読めるようにする。
Graph.ImportTexture( SavedColor, false );
Graph.InsertTextureCopyPassAfter( "Geometry", "SaveSceneColor", SceneColor, SavedColor );
```

例の `RecordGeometry` などは `bool( const FRenderCommandContext& )` の処理。既存のフレーム内で実行し、渡された描画先の窓口は処理中だけ使う。各関数の戻り値を確認し、画像とパイプラインの所有を実行まで保つ。宣言と処理はグラフが値で保持する。処理が参照を取り込む場合は、その寿命を呼び出し側が保証する。

登録順が実行順になる。同じ名前の重複を拒否し、前後への挿入は対象の名前を指定する。名前だけで処理を差し替える場合は元の位置と資源宣言を維持する。宣言を変える場合は同名の `FRenderGraphPassDesc` を渡す。取り込み時に内容があると宣言した画像と、先行パスで書いた画像を後続が読める。既存内容を保持する描画先も、先行書き込みか外部の初期内容が必要。重複する描画先、同一パス内の読み書き、未登録・初期化前の読み取りは、全件を検査して実行前に拒否する。グラフは最大256パス、1024画像、各パス色1〜8枚と任意の明示深度を扱う。画像の実在・寸法・形式は既存の描画先が検査する。

処理は宣言した画像だけを使い、パスの開閉を行わない。実行中のグラフ変更と再入は拒否する。開始後に処理が失敗した場合もパスを閉じ、後続は実行しない。開始・終了などの実行時失敗が起きるまでに提出した処理は残る。アプリの `IRenderSurface` を使う場合はゲームスレッドで組み立てて実行する。DX12では既存の窓口が描画スレッドへの引き渡し、単一キューの順序、画像の状態遷移とGPU完了までの保持を担当する。[スレッドの契約](THREADING.md)

## DX12 で同じフレームの深度を使って遮蔽を判定する

手前の壁を描くパスと、壁の奥にある物体を描くパスを続けて登録する。色は `IRenderTextureResources::CreateRenderTargetRGBA8`、深度は同じ寸法の `CreateDepthTextureD32` であらかじめ作る。次の例では `Wall` と `Objects` が登録済みの頂点・添字・パイプラインを持つ `FGraphicsPipelineDraw`。`Meshlets` は物体の添字範囲全体を元の順に分けた列で、各 `FStaticModelMeshlet` の境界球に対応する頂点がすべて収まるようにする。

```cpp
CRenderGraphBuilder Graph;
if ( !Graph.ImportTexture( SceneColor, false ) || !Graph.ImportTexture( SceneDepth, false ) ) { return false; }

FRenderGraphPassDesc Walls;
Walls.Name = "Walls";
Walls.Colors.Add( { SceneColor, FColor32( 0, 0, 0, 255 ), true } );
Walls.Depth = SceneDepth;
Walls.ClearDepth = 1.0f;
Walls.bClearDepth = true;
if ( !Graph.AddPass( Walls, [&]( const FRenderCommandContext& Context ) { return Context.Geometry && Context.Geometry->DrawGraphicsPipeline( Wall ); } ) ) { return false; }

FRenderGraphPassDesc BehindWalls = Walls;
BehindWalls.Name = "BehindWalls";
BehindWalls.Colors[0].bClear = false;
BehindWalls.bClearDepth = false;
BehindWalls.bUseHierarchicalDepth = true;
Objects.Meshlets = Meshlets;
Objects.MeshletClipMatrix = LocalToClip; // 頂点シェーダーと同じローカル→クリップ変換。行順の float32[16]。
Objects.bCullMeshletsWithDepth = true;
if ( !Graph.AddPass( BehindWalls, [&]( const FRenderCommandContext& Context ) { return Context.Geometry && Context.Geometry->DrawGraphicsPipeline( Objects ); } ) ) { return false; }
return Graph.Execute( RenderSurface, &Error );
```

同じ視点で、壁は通常深度（手前が 0、奥が 1）を書き込み、物体は不透明・単一個体の三角形を `Less` または `LessEqual` で描く。深度は両パスの `Depth` にだけ指定する。DX12 は後段の開始時に保持された深度を縮小し、各まとまりが覆う画素のすべてで壁が確実に手前なら、そのまとまりの描画を省く。同一フレームに初期化した明示深度は最大 1,024 枚まで個別に識別する。別ビューの深度を使うパスや GPU の待機を挟んで元の描画先へ戻った場合も、その画像の実際の内容から階層を作り直す。前フレームにだけ初期化した深度や内部深度を使うパス、開始時に深度を消すパスでは通常の深度テストを使う。階層用メモリを確保できない場合も通常の深度テストで描く。パス途中の全面クリアも次のパスにとっては初期化になる。判定中のパスで深度を消すか、以前より奥へ書ける描画をすると、次のパスまでは深度による省略を止める。

上のように利用者が描画を登録する場合は、パスと描画の両方で指定すれば起動引数は不要。組み込みの Forward で固定モデルを描く場合は `--meshlet-hiz-culling` が対象のパスと描画を選ぶ。オフスクリーンでは明示深度を初期化して後続のパスで保持する。主画面の Forward ではゲーム側がパスを登録する必要はなく、先に深度を書いた後、最初の対象描画で階層を作る。`--meshlet-indirect-stats` のログで `hierarchical depth enabled` を確認できる。

## 画像のコピーパス

`AddTextureCopyPass` と `InsertTextureCopyPassAfter` は、同じ寸法・色形式の画像全体を複写する名前付きのパスを登録する。コピーは描画先を開かず、パスの外側でフレームのコマンド列へ記録するので、GPUの完了は待たない。後続のパスは、グラフの順序どおりにコピー先を読める。完了待ちを伴う `CRenderTarget::CaptureGpuColorVersion` が、材質へ固定するための入口であるのに対し、こちらはフレーム内で色を退避して後続のパスへ渡すための入口。

コピー元には、先行パスの書き込みか、取り込み時の内容が必要。コピー先は取り込み済みであればよく、全面を上書きするので初期内容は不要で、コピー後は読める。元と先が同じ、無効な画像、存在しない対象の名前は登録時に拒否する。コピーの名前は描画パスと同じ空間にあり、`ReplacePass` で処理を差し替えられない。形式違い・深度・書き込み中の画像など、記録できないコピーは実行時に名前つきの失敗になり、後続のパスは実行しない。利用者がコピー先を記録直後に解放しても、元と先はフレームの完了まで保持される。アプリの `IRenderSurface` ではゲームスレッドで実行し、`RecordTextureCopy` が描画スレッドの先行する命令の後に記録する。DxLibとNullは未対応で、失敗を返す。

## 固定モデルビューの標準パスを拡張する

`CScene::SetModelSceneView`、`CModelSceneView::Record`、`CModelSceneRenderer::Record` の末尾に `ModelSceneGraphSetup` を渡す。指定したときだけ、ビューごとに標準パスを登録し、利用者の組み立て処理を一度呼ぶ。省略時は同じ描画処理を続けて記録し、途中で色の描画先を開き直す回数を抑える。

| 登録順 | 処理と画像 |
| --- | --- |
| `Model.Lights` | 照明の定数を用意する。Forward+ と Deferred+ では区画ごとのライト一覧も作る。 |
| `Model.GBuffer` | Deferred 系のみ。通常材質と標準 Surface の不透明・切り抜き面を四枚の画像と深度へ書く。 |
| `Model.Opaque` | Forward 系は不透明・切り抜き面を描く。Deferred 系は G-buffer を照らす。どちらも HDR の色を初期化する。 |
| `Model.SpecialOpaque` | 既存の色と深度を保持し、特殊材質の不透明・切り抜き面を描く。 |
| `Model.OpaqueDepth` | 材質が要求した場合のみ。共有した D32 を線形距離の画像に変換する。 |
| `Model.Translucency` | 不透明深度を保ち、通常の半透明面と屈折ガラスなどを奥から合成する。 |
| `Model.Composite` | 出力先へ合成する場合のみ。完成した色を元の描画先に貼る。 |

例えば、合成後の画面に同じビューの縮小画像を重ねる。実装は `Render/Graph/RenderGraphBuilder.h` と `Render/Scene/Model/ModelSceneGraphInputs.h` を使う。

```cpp
ModelSceneGraphSetup Setup = []( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images )
{
    FRenderGraphDrawPassDesc Preview; // 完成した色を読み、元の画面へ重ねる。
    Preview.Name = "Game.Preview";
    Preview.Reads.Add( Images.Color );
    return Graph.InsertPassAfter( "Model.Composite", Preview, [Color = Images.Color]( FDrawContext& Draw )
    {
        Draw.ImageStretch( 40.0f, 200.0f, 296.0f, 344.0f, Color );
        return true;
    } );
};
Scene.SetModelSceneView( GetCamera, Background, NullOpt, {}, {}, {}, Setup );
```

- 記録用のグラフは `FImageHandle` を扱う。利用者側で所有する追加画像は `ImportImage` で取り込み、描画に必要な間は所有者が保持する。直接実行用の `ImportTexture` と同じグラフには混ぜられない。
- `Images.Color` は HDR 画像。2D 図形は通常の画面へ合成した後に描き、浮動小数点の描画先にはシェーダー描画を使う。`DepthOwner` は Forward 系では色自身、Deferred 系では G-buffer の地の色。`GBuffer`、`LightList`、`OpaqueDepth` は上表の生成条件を満たすときだけ有効。
- `Reads` は入力、`Writes` は全面上書き、`Loads` は既存の内容を残す書き込み。宣言を記録前に検査し、未初期化の参照・追記、同一パス内の入出力の衝突を拒否する。シェーダーが実際に読む画像や全画素に書いたかは推定しない。追加・置換した処理が宣言を守り、変更した描画状態を戻す。
- `AddPass` は末尾に追加する。`InsertPassBefore` と `InsertPassAfter` は指定した名前の直前・直後へ挿入する。`ReplaceDrawPass` は位置と画像宣言を保って処理を置換する。存在しない名前や重複登録は失敗するため、組み立て処理から失敗を返す。
- 組み立て中にグラフを実行せず、記録時に使う画像番号などは値で捕まえる。各パスは自分が開いた描画先だけを閉じる。`Record` は記録先のスレッドで同期的に呼び、失敗時はグラフが追加した命令だけを取り消す。外部への副作用は取り消せない。計測付きの記録が失敗すると計測を外して再試行するため、同じ入力から同じ命令を作る。置換時は元の計測範囲を保証できないのでそのビューの標準 GPU 計測を省く。

見本は `StaticModel --model-scene-path=deferred+ --model-scene-refraction=layers` に `--model-scene-graph=standard`（分割だけ）、`insert`（縮小表示を追加）、`replace`（半透明を省いて縮小表示）を加える。`RunDeferredTests.ps1 -GraphOnly` で四方式を比較できる。

## 現在の範囲

[固定モデルの四方式](R3_DEFERRED.md) が対象。互換用の描画命令は従来の順序で動く。グラフによる資源生成、深度だけの先行パス、compute、パスの自動並べ替えは今後の作業。

設計の参照 [EpicのRender Dependency Graph](https://dev.epicgames.com/documentation/unreal-engine/render-dependency-graph-in-unreal-engine)。
