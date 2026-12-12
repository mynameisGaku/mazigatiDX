# R3 描画パスの登録と依存検査

`CRenderGraphBuilder` は外部画像や一時画像を使う描画パスを集め、宣言を検査してからフレーム内で実行する。各パスは名前、読み取る画像、書き込む色と深度、実行処理を持つ。パスを組み立てるコードを描画方式から分け、利用側は `AddPass`、`InsertPassBefore`、`InsertPassAfter`、`ReplacePass` で組み合わせる。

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

既定では登録順が実行順になる。同じ名前の重複を拒否し、前後への挿入は対象の名前を指定する。名前だけで処理を差し替える場合は元の位置と資源宣言を維持する。宣言を変える場合は同名の `FRenderGraphPassDesc` を渡す。取り込み時に内容があると宣言した画像と、先行パスで書いた画像を後続が読める。既存内容を保持する描画先も、先行書き込みか外部の初期内容が必要。重複する描画先、同一パス内の読み書き、未登録・初期化前の読み取りは、全件を検査して実行前に拒否する。グラフは最大256パス、1024画像、各パス色1〜8枚と任意の明示深度を扱う。画像の実在・寸法・形式は既存の描画先が検査する。

処理は宣言した画像だけを使い、パスの開閉を行わない。実行中のグラフ変更と再入は拒否する。開始後に処理が失敗した場合もパスを閉じ、後続は実行しない。開始・終了などの実行時失敗が起きるまでに提出した処理は残る。アプリの `IRenderSurface` を使う場合はゲームスレッドで組み立てて実行する。DX12では既存の窓口が描画スレッドへの引き渡し、単一キューの順序、画像の状態遷移とGPU完了までの保持を担当する。[スレッドの契約](THREADING.md)

## 依存関係に従って並べ替える

パスを別々の機能から登録し、入力を作るパスが後から決まる場合は、全件を登録した後、`Record` または `Execute` の前に `if ( !Graph.SortByDependencies( &Error ) ) { return false; }` を呼ぶ。既に検査を通る順序は変わらない。実行中には呼べない。

- 初期内容のない画像・バッファでは最初の全面上書きを初期化として扱い、それを必要とする読み取りと部分更新の前に置く。例えば、コピー元を計算で作り、その入力を描画で作る場合、逆順に登録しても描画、計算、コピーの順に実行できる。
- 取り込み時の初期内容を読む処理は次の上書きより前に置く。初期化後も同じ資源の書き込み順を保ち、読み取りが終わるまで次の書き込みを待つ。`Loads` と `ReadWrite` は前の内容を保持したまま更新する。
- 実行できる候補が複数あれば登録位置の早いパスを選ぶ。循環、未登録の資源、初期化漏れなどで検査に失敗すると、順序を変えずに `false` を返す。
- 名前による挿入位置は並べ替え前の位置。宣言にない画面への描画、外部状態の変更、計測区間の順序は推定しない。これらの前後関係が必要な場合は登録順を使うか、関連する読み書きを明示する。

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

`CScene::SetModelSceneView`、`CModelSceneView::Record`、`CModelSceneRenderer::Record` の `SetupGraph` に `ModelSceneGraphSetup` を渡す。指定したときだけ、ビューごとに標準パスを登録し、利用者の組み立て処理を一度呼ぶ。省略時は同じ描画処理を続けて記録し、途中で色の描画先を開き直す回数を抑える。

| 登録順 | 処理と画像 |
| --- | --- |
| `Model.Lights` | 照明の定数を用意する。Forward+ と Deferred+ では区画ごとのライト一覧も作る。 |
| `Model.DepthPrepass` | 有効時のみ。色と深度を初期化し、通常材質の不透明・切り抜き面の深度を先に書く。 |
| `Model.GBuffer` | Deferred 系のみ。通常材質と標準 Surface の不透明・切り抜き面を四枚の画像と深度へ書く。 |
| `Model.Opaque` | Forward 系は不透明・切り抜き面を描く。Deferred 系は G-buffer を照らす。Forward 系で先行描画がある場合は初期色を保持し、それ以外は HDR の色を初期化する。 |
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

見本は `StaticModel --model-scene-path=deferred+ --model-scene-refraction=layers` に `--model-scene-graph=standard`（分割だけ）、`insert`（縮小表示を追加）、`temporary`（一時画像に縮小してから表示）、`replace`（半透明を省いて縮小表示）を加える。`RunDeferredTests.ps1 -GraphOnly` で四方式を比較できる。

## 固定モデルの深度を先に描く

`CScene::SetModelSceneView` と `CModelSceneView::Record` の末尾の `bDepthPrepass` は既定で無効。描画側を直接使う場合は `CModelSceneRenderer::Initialize` で指定する。設定変更時にビューの描画資源を作り直す。

```cpp
// グラフの拡張なしで、ビュー単位で有効にする。
Scene.SetModelSceneView( GetCamera, Background, NullOpt, {}, {}, {}, {}, true );
```

1. Forward 系は HDR 色、Deferred 系は G-buffer の地の色を初期化し、その画像に付属する D32 深度を消去する。描画先の色一枚を接続したまま、DX12 の [RenderTargetWriteMask](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ns-d3d12-d3d12_render_target_blend_desc) を 0 にして深度だけを更新する。
2. `ModelDepthPrepass.hlsl` は本描画と同じ頂点変換と切り抜き判定を使う。本描画では通常材質を深度一致、書き込みなしで描く。パスを置換する場合は初期化、頂点位置、表裏の判定、切り抜き条件を両パスで一致させる。
3. 個別に指定した Surface、特殊材質、半透明は先行描画に含めず、従来の深度判定を使う。屈折で使う `Model.OpaqueDepth` は特殊材質も反映した後の深度から作る。

重なった面の照明を減らせる一方、頂点の変換と切り抜き判定が増える。先行描画の時間は不透明描画の GPU 計測に含まれないため、この値だけでは有効化の効果を比較できない。

`StaticModel --model-scene-path=deferred+ --model-scene-transparency=cutout --model-scene-graph=depth` は名前付きパスで深度を先に描く。`depth-direct` はグラフを組み立てずに同じ処理を行う。`RunDeferredTests.ps1 -DepthPrepassOnly` で四方式とも無効時の色と比較できる。

## 描画の間に計算パスを挟む

`FRenderGraphComputePassDesc` 一つで計算シェーダーを一回実行する。`AddComputePass`、`InsertComputePassBefore`、`InsertComputePassAfter` で登録し、同じ名前の計算は `ReplaceComputePass` で入れ替えられる。置換はスロット宣言も含むので、後続の入力が初期化されるかを改めて検査する。

次はモデルビューの合成後に計算する例。ゲームスレッドでビューを組み立てる際に、`Source` へ `ITextureDrawSource` の所有元を渡す。`Output` は同じ大きさの `CComputeTexture` の画像番号。例のプログラムは 8×8 スレッドで、画面外を除外し、RGBA16F の HDR 画像を読み、表示用の RGBA8 画像の全画素を書く。計算した画像を表示する場合は、後続の描画パスの `Reads` に `Output` を追加する。

```cpp
// 既存のモデルビューへ計算を追加する。画像を解決できなければ登録を中止する。
bool AddDisplayPass( CRenderGraphBuilder& Graph, const FModelSceneGraphInputs& Images, ITextureDrawSource& Source, FImageHandle Output, FComputePipelineHandle Pipeline, uint32 Width, uint32 Height )
{
    FTextureResourceHandle InputTexture; // ビューが取り込んだ HDR の色。
    FTextureResourceHandle OutputTexture; // 利用者が用意した計算用画像。
    if ( !Graph.ImportImage( Output, false ) || !Graph.BindComputeImage( Images.Color, Source, InputTexture ) || !Graph.BindComputeImage( Output, Source, OutputTexture ) ) { return false; }
    FRenderGraphComputePassDesc Pass; // バッファと画像はプログラムの登録順に指定する。
    Pass.Name = "Game.Display";
    Pass.Pipeline = Pipeline;
    Pass.GroupsX = ( Width + 7 ) / 8;
    Pass.GroupsY = ( Height + 7 ) / 8;
    Pass.Textures.Add( { InputTexture, FRenderGraphComputePassDesc::EAccess::Read } );
    Pass.Textures.Add( { OutputTexture, FRenderGraphComputePassDesc::EAccess::Write } );
    return Graph.InsertComputePassAfter( "Model.Composite", Pass );
}
```

| 指定 | 事前に内容が必要な条件 |
| --- | --- |
| `Read` | 読み取り専用。読み取る値が必要。 |
| `Write` | 全体を上書きする場合だけ指定する。初期値は不要。 |
| `ReadWrite` | 読み書きや一部の更新。保持する値が必要。 |

- 直接実行する場合は GPU 画像を `ImportTexture` で取り込み、`Execute` から描画面の `RecordCompute` へ渡す。命令記録では `ImportImage` 済みの画像を `BindComputeImage` で解決し、`Record` から `FDrawContext::Dispatch` へ渡す。両経路とも `ImportBuffer` でバッファを取り込める。画像とバッファの同じ数値は別々に検査する。
- 外部資源とプログラムについては番号と宣言を複写する。呼び出し側は提出までそれらを保持し、番号の対応を変えない。先に宣言だけ行い、全件が揃ってから実行できる。既定では登録順に使う。DX12 では描画先を閉じた後、同じキューに先行描画、計算、後続描画を並べる。途中で CPU へ結果を読み戻さない。
- グループ数は各軸 1～65,535。画像とバッファは各 64 スロットまで。画像は先頭ミップ一段で、同一計算内で同じ資源の複数指定は不可。画像配列や別のミップを使う場合は従来の `FComputeDispatch::TextureViews` を使う。宣言と実際のシェーダー処理を合わせる責任は登録側にあり、実行先でプログラムのスロット・形式・資源の有効性を照合する。
- `Execute` が失敗した場合は後続を止める。`Record` の成功は命令への記録までを表す。GPU での実行時に発生するエラーは記録時には検出できない。
- 検査は `Tools/RunAllChecks.ps1 -SkipBuild -Filter "draw dispatch contracts *"`。DXC で検査用シェーダーをコンパイルし、実 GPU と WARP の一フレーム内で、描画→計算→コピー→描画と、描画→計算→描画の両方を照合する。

設計の参考にした資料は [Epic の RDG](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine)、Microsoft の [Dispatch](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-dispatch) と [資源の状態遷移と同期](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)。

## 一時画像とバッファをグラフで管理する

直接実行するグラフでは、途中だけで使う画像とバッファをその場で作成できる。次の例は一時的な色と深度を使って描画し、結果だけを同じ寸法の外部 RGBA8 画像に残す。`Textures`、`RenderSurface`、`Output` は同じ描画デバイスのものを使う。

```cpp
CRenderGraphBuilder Graph; // 作成元の Textures より先に破棄する。
const auto Color = Graph.CreateRenderTarget( Textures, Width, Height ); // 一時的な RGBA8。
const auto Depth = Graph.CreateDepthTexture( Textures, Width, Height ); // 一時的な D32。
if ( !Color.IsValid() || !Depth.IsValid() || !Graph.ImportTexture( Output, false ) ) { return false; }

FRenderGraphPassDesc Scene; // 初回は色と深度を消去する。
Scene.Name = "Game.Scene";
Scene.Colors.Add( { Color, FColor32::Black, true } );
Scene.Depth = Depth;
if ( !Graph.AddPass( Scene, RecordGeometry ) || !Graph.AddTextureCopyPass( "Game.Publish", Color, Output ) ) { return false; }
return Graph.Execute( RenderSurface, &Error );
```

| 作成関数 | 形式と初期状態 |
| --- | --- |
| `CreateRenderTarget` | RGBA8、RGBA16F、R32Float。消去または画像全体のコピー後に読める。 |
| `CreateDepthTexture` | D32。初回に消去する。 |
| `CreateComputeTexture` に形式を指定 | R8UNorm または R32UInt の一段。最初に `Write` で全面を埋める。 |
| `CreateComputeTexture` に画素を指定 | `FColor32` は RGBA8、`FColor` は RGBA16F。幅×高さの初期値を渡す。 |
| `CreateBuffer` | 4 バイトの倍数で空でない初期値を渡す。`Read` は入力専用、`ReadWrite` は入出力に使用できる。 |

- 作成は即時。未対応の形式や確保失敗は無効な番号を返す。作成済みの資源は自動で登録される。`Validate` は同時に使う一時描画先の寸法と用途、一時画像間のコピー形式・寸法、計算の書き込み権限を調べる。外部画像の寸法やシェーダーとの一致は提出先で確認する。
- `Execute` 後も資源は残り、同じグラフを再実行できる。初期データの転送は作成時だけ。毎回同じ初期値が必要な場合は初期化パスを登録する。`Reset` または破棄でパスを外し、作成した番号だけを元の管理先に返す。実行中の `Reset` は失敗する。作成元の窓口はグラフより長く保持し、同じ所有スレッドで操作する。
- 番号の解放と GPU 上の処理完了は別。既に提出した処理の寿命管理はバックエンドが担当する。`Record` では次の記録用の関数を使う。
- 設計資料は [Epic の Render Dependency Graph](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine) と [Microsoft のフェンスによる資源管理](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management)。

## 命令を記録して後から実行する場合

固定モデルの `ModelSceneGraphSetup` など、`Record` を使うグラフには次の三つの関数がある。作成はゲームスレッドで行う。失敗すると無効な番号が返る。直接実行用の作成関数とは同じグラフで混ぜられない。

| 関数 | 使い方 |
| --- | --- |
| `CreateDrawTarget( Backend, Desc )` | `FRenderTargetDesc` の色と専用深度を使う。最初に `Writes` で全面を描く。計算では入力専用。 |
| `CreateDrawComputeImage( Backend, Width, Height )` | 計算で書き込める RGBA8。`BindComputeImage` で実際の GPU 番号を取得し、最初に `Write` で全面に書く。通常の描画では入力専用。 |
| `CreateDrawBuffer( Buffers, Bytes, Access )` | `IRenderBufferResources` に初期値を複写する。長さは正の 4 の倍数。`Read` の場合は計算での書き込みを拒否する。 |

例は合成後に読み出す画像を一度縮小する。`Backend` は `CAssetSubsystem::GetBackend()` で取得し、無効なら登録を中止する。名前を介さず毎回独立した画像を作る。

```cpp
FRenderTargetDesc Desc; // 縮小後の寸法。
Desc.Width = 256;
Desc.Height = 144;
Desc.bDepth = false;
const auto Preview = Graph.CreateDrawTarget( *Backend, Desc ); // 自動でグラフに登録される。
if ( !Preview.IsValid() ) { return false; }

FRenderGraphDrawPassDesc Resize; // 元の画面を読み、一時画像の全体を書く。
Resize.Name = "Game.Downsample";
Resize.Reads.Add( Images.Color );
Resize.Writes.Add( Preview );
if ( !Graph.InsertPassAfter( "Model.Composite", Resize, [Preview, Color = Images.Color]( FDrawContext& Draw )
{
    if ( !Draw.PushTarget( Preview ) ) { return false; }
    Draw.Blend( EDrawBlend::Opaque );
    Draw.ImageStretch( 0, 0, 256, 144, Color );
    Draw.PopTarget();
    return true;
} ) ) { return false; }

FRenderGraphDrawPassDesc Show; // 縮小後の画像を画面に出す。
Show.Name = "Game.Preview";
Show.Reads.Add( Preview );
return Graph.InsertPassAfter( Resize.Name, Show, [Preview]( FDrawContext& Draw )
{
    Draw.Blend( EDrawBlend::Opaque );
    Draw.ImageStretch( 40, 200, 296, 344, Preview );
    return true;
} );
```

- 命令が増えた場合だけ `Record` が一時資源の参照を `FDrawBuffer` に追加する。グラフの `Reset` 後も再生できる。同じグラフを繰り返し記録すると同じ資源を共有する。独立した内容が必要なら別々に作る。
- `TryRecord` が失敗すると、その内側で追加した参照と命令だけが取り消される。バッファを再生しても自動では空にならない。最後の実行後に `Clear` するかバッファを破棄する。`FImmediateDraw` は `Flush` で実行して空にする。
- `FDrawSpan` は参照先の寿命を延ばさない。呼び出しを越えて命令を複写する際は `FDrawBuffer` ごと複写するか、`Resources` が指す参照も複写する。シーンのオブジェクト収集と描画一覧はこの処理に対応している。参照の上限は命令バッファごとに 65,536 件。
- 最後の参照をワーカーが手放したときは `NGameThread::Enqueue` でゲームスレッドへ返却を依頼する。作成元はすべてのグラフと記録を破棄し、[ゲームスレッドの残りの仕事](THREADING.md)を処理するまで生存させる。外部から取り込んだ画像・バッファや計算プログラムは呼び出し側が保持する。
- 動作確認は `RunDrawDispatchTests.ps1` と `RunDeferredTests.ps1 -GraphOnly`。一時画像の計算と表示、入れ子の取り消し、収集後の再生、別スレッドでの破棄を調べ、固定モデルの四方式で `temporary` と `insert` の画素を比較する。

## 現在の範囲

[固定モデルの四方式](R3_DEFERRED.md) が対象。互換用の描画命令は従来の順序で動く。最終使用後の領域再利用、複数キューでの並行実行は未対応。
