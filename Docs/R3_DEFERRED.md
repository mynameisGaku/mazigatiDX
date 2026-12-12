# R3 G-buffer と Deferred 照明

2026-11-21。R3 の「G-buffer、深度からの位置再構成、Deferred 照明、HDR のシーンカラーから SDR 表示まで」の最初の縦の経路を、公開のシェーダー窓口（`CShader`・複数出力 `ShaderOutputTarget`・`ShaderTexture`）の上に作った。DxLib・DX12 のどちらでも、同じコードと同じ HLSL で動く。描画先は 8 ビット・16 ビット・32 ビットの浮動小数点を混ぜた 4 枚で、DX12 の MRT と DxLib の複数出力の既存の接続を使う。

## 構成

|配置|役割|
|---|---|
|`Library/Framework/Render/Deferred/GBuffer.*`|`CGBuffer`: 描画先 4 枚の作成・受け取り（形式の検査つき）、ジオメトリのパスの始まりと終わり、ライティングのパスの画像の置き方を記録する|
|`Library/Framework/Render/Deferred/GBufferView.*`|`FGBufferView`: 深度と画面の位置から世界の位置を求める基準。CPU の計算と、64 バイトのシェーダー定数を兼ねる|
|`Library/Framework/Render/Deferred/DeferredShaders.*`|`NDeferredShaders`: 製品の HLSL の正本（G-buffer の書き出し・読み出し）を文字列で渡す|
|`EngineContent/Shaders/Deferred/GBufferWrite.hlsli`・`GBufferRead.hlsli`|G-buffer へ書く（`PackGBuffer`）部品と、読んで位置を再構成する（`LoadGBuffer`・`ReconstructWorldPosition`）部品|
|`EngineContent/SampleShaders/Deferred/Sample*.hlsl`・`Sample*.hlsli`|サンプルが実行時に読む照明・合成・固定モデル用シェーダーと共通の部品。製品の G-buffer とライトカリングの部品と連ねてコンパイルする（[シェーダーの管理](SHADERS.md)）|
|`Samples/Source/Deferred`|サンプル `Deferred`: 夜の広場（動く光 64 個・光る溝・球と柱・半透明のガラス）を Forward と Deferred で描く。光は、タイルごとの一覧で絞れる（[R4 ライトカリング](R4_LIGHT_CULLING.md)）|

## 固定モデルを描く

ゲームスレッドでモデルの下位段を登録し、個体を作って `FModelPoseSnapshot::Capture(*Instance)` でその時点の形状・不透明度を取得する。固定形状を提供する DX12 バックエンドで利用できる。`Pose.GetView()` が有効なら、`FStaticModelPassMesh::Create(*Pose.GetView(), Textures)` が各段の三角形を材質順に一度だけ準備する。`Textures` には同じ描画先の `ITextureDrawSource` を使う。画像を持たないモデルでは省略できる。

`CStaticModelGBufferPass::Initialize()` は、固定モデル用の頂点シェーダーと、単色・画像付き・切り抜き用の画素シェーダーを準備する。次の順序で、不透明な面を現在の G-buffer に書き込める。

```cpp
if ( GBuffer.BeginGeometryPass( Draw ) )
{
    const bool bRecorded = ModelPass.Record( Draw, Mesh, World, Camera, Viewport );
    GBuffer.EndGeometryPass( Draw );
    // bRecorded が false なら、呼び出し側で別経路への振り分けを判断する。
}
```

- 各ビューのカメラから段を選び、頂点色と拡散画像、ワールド行列の逆転置で変換した法線、カメラ前方の奥行き、発光ゼロを四枚に書く。下位段を持たないモデルは元の形状を使う。描画先とカメラの画面サイズを揃え、透視カメラを指定する。
- 標準の G-buffer への一括記録は、選択した詳細度の不透明・切り抜き範囲を扱う。半透明の範囲を含むモデルは `CModelSceneRenderer` へ渡す。個別に組む場合は `RecordSection` で不透明・切り抜き範囲だけを G-buffer に記録し、半透明範囲は同じ描画先の深度でテストする Forward パスで合成する。画像は全域を使用する。部分画像やスキニングのある個体では準備に失敗する。透過する画像・頂点を使う材質には切り抜きか半透明の指定が必要。個体の外観を変えたときは再取得する。描画が実行されるまでパス、準備済みの形状、指定したシェーダーを保持する。
- 直接照明を計算する場合は、単色・拡散画像用の二つの画素シェーダーと画像段を `Record` に渡す。切り抜きを含む段には追加の画素シェーダーを末尾の MaskedPixel に渡す。b12.x にしきい値、b12.y に画像の有無（1 または 0）が入る。シェーダーが足りない場合は命令を追加する前に失敗する。サンプルの Forward+ はライト一覧を t0、モデルの画像を t1 で読み、Deferred+ は G-buffer を照らすときに同じ一覧を読む。`EngineContent/SampleShaders/Deferred/SampleForwardModel.hlsl` が差し替えの例。

## ゲームのモデルとライトを四方式で描く

`Library/Framework/Render/Scene/Model` にある `CModelSceneRenderer` は、一つのビューをゲーム側で所有して使う。DX12 で `StaticModel` に `--model-scene-path=forward`、`forward+`、`deferred`、`deferred+` のいずれかを指定すると、同じ二つのモデル配置を点光源とスポットライトで照らす。方式を変えてもモデル・ライト・カメラの記録は共通。

1. ゲームスレッドで `Renderer.Initialize(*Assets, ViewName, Path, Viewport, &Reason)` を呼ぶ。同時に使うビューは別の名前を持つ。初期化時に形式と描画先の枚数を調べ、その方式に必要な資源を準備する。
2. `FDrawContext` に通常の `Draw.Model`、`PushLight`、`AmbientLight` 等を記録する。ゲームスレッドで `Scene.Capture(Draw.GetCommands(), Camera, Viewport, *Models, Textures, &Reason)` を呼ぶ。照明や配置が動く場合は新しい命令で取り込み直す。同じ形状・版・画像・詳細度を持つモデルは準備結果を再利用する。
3. 初期状態の独立した描画範囲で `Renderer.Record(Output, Scene, Background, &Reason)` を呼び、成功した場合に `Renderer.GetColor()` の HDR 画像を後段のパスや表示に渡す。記録はワーカースレッドでも行える。再初期化・サイズ変更・破棄は、そのビューの記録と使用が終わってから行う。別のスレッドが旧版を記録中の場合は `Scene` のコピーで旧版の所有を保つ。

対応するのは、透視カメラ、全モデルに共通する照明、固定モデルの個体不透明度、不透明・切り抜き・半透明の材質範囲。材質はつや消しとして地色に環境光と拡散光を掛ける。鏡面・影・スキニング・個体ごとの照明状態は今後の対象。対応外の入力や方式の準備失敗では理由を返す。取り込みに失敗しても直前の版を保持し、描画に失敗しても出力には途中の命令を残さない。

四方式とも製品の `EngineContent/Shaders/ModelScene` にある照明関数を使う。方向光は全画素に適用し、点・スポットは距離、減衰係数と円錐角を使う。「+」では32×32画素・対数奥行き16層の区画ごとに GPU が局所光を列挙する。一つの区画が24灯を超えた場合はその画素で全局所光を評価する。一つのビューには既定方向光を含めて合計254灯まで渡せる。 深度からの位置復元で境界上の面が一方の方式だけ暗くなるのを防ぐため、局所光の到達距離には浮動小数点数二つ分の余裕を持たせる。光源の中心から距離 1e-8 以内では向きを定められず、点光源は環境光だけを加え、スポットライトの寄与はゼロになる。

形状の変換結果は個体間で共有する。現経路は材質範囲ごとにシェーダー用の頂点命令を記録し、照明配列の定数バッファを描画時に束縛する。方式ごとの GPU 時間は同じビューで測定できる。多数個体の GPU バッファ共有、インスタンシングと CPU の内訳は今後の対象。[モデルビューの計時](R4_LIGHT_CULLING.md#モデルビューの-gpu-時間)

### 材質ごとの切り抜き

OBJ の MTL では、穴を開けたい材質の `newmtl` ブロックに `GXOpacityCutoff 0.5` を置く。FBX では材質に同名の数値プロパティを設定する。これはこのフレームワークの拡張で、有効範囲は 0～1。数値として解釈できない値や範囲外の値を指定すると、読み込み時に材質名つきのエラーが返る。[二材質の MTL 見本](../Samples/Assets/StaticModel/Cutout/Grate.mtl)

四方式は同じ式を使う。補間した材質・頂点のアルファと拡散画像のアルファ（画像なしは 1）の積がしきい値を下回る画素を捨てる。等しい画素は残る。既存の `.gxmaterial` の Surface 切り抜きは等値を捨てる別の規約を持つ。個体の不透明度が 1 なら、残った画素は不透明として色と深度を書く。穴はどちらにも書かない。個体の不透明度を下げると、同じ穴を保ったまま、残った部分だけを奥から順にアルファ合成する。しきい値は材質・詳細度ごとに保持する。切り抜き・半透明のどちらも指定していない材質に中間アルファが含まれる場合、ビュー全体が従来の描画へ戻る。その経路は GXOpacityCutoff を評価しないため、同じビューの格子も穴の色や深度が変わりうる。[Microsoft の HLSL clip](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-clip)・[Epic Games の Masked 材質](https://dev.epicgames.com/documentation/en-us/unreal-engine/material-blend-modes-in-unreal-engine)

`--model-scene-path=deferred+ --model-scene-transparency=cutout` で、同じモデルに属する無地の銅板と格子、その奥の壁とガラスを比較できる。`cutout-front` は前板だけ、`cutout-back` は壁とガラス、`cutout-wall` は壁だけ。`cutout-fade` は前板全体の不透明度を 0.5 にする。四方式の画像を原画のアルファ値と照合する検査は `Source/SelfTest/RunDeferredTests.ps1 -CutoutOnly`。

### 材質ごとの半透明

OBJ の MTL では材質のブロックに `GXSurfaceBlend Translucent` を置く。FBX では材質に文字列プロパティ `GXSurfaceBlend` を作り、値を `Translucent` にする。この指定と `GXOpacityCutoff` の併用は読み込みエラーになる。拡散画像を指定した材質では、ピクセルの不透明度に画像のアルファ・頂点側のアルファ（材質の `d` を含む）・個体の不透明度を掛け合わせる。画像のない材質は画像アルファを 1 として扱う。[MTL の見本](../Samples/Assets/StaticModel/Cutout/LayeredPanel.mtl)

一つのモデルに三種類の材質を混在させられる。選択した詳細度の不透明・切り抜き範囲は先に深度を書き、半透明範囲はビュー全体で奥から順に重ねる。Deferred 系では照明後の色に Forward または Forward+ で合成し、不透明面の深度で隠れる部分を省く。同じモデルをフェードさせると、不透明だった範囲も半透明パスに移る。切り抜きの穴はそのまま残る。[Epic Games の半透明ライティング](https://dev.epicgames.com/documentation/en-us/unreal-engine/lit-translucency-in-unreal-engine)・[Microsoft のアルファ合成](https://learn.microsoft.com/en-us/windows/win32/direct3d11/d3d10-graphics-programming-guide-blend-state)

半透明材質を明示した段では、各範囲の境界中心をカメラの前向きに測って並べる。同じ深度では個体の入力順、その中では材質範囲の順を保存する。明示した `SceneDrawKey3D(Translucent, Depth)` があれば、その個体の半透明範囲すべてに指定の深度を使う。不透明・切り抜き範囲の深度書き込みは先に行う。明示した半透明材質がない個体のフェードには基準形状全体の中心を使う。展開できる材質範囲は一つのビューで1,048,576まで。交差する範囲や同じ範囲の三角形を画素ごとに並べ直す処理は今後の対象。

`--model-scene-path=deferred+ --model-scene-transparency=mixed-glass` で、一個体に含まれる前後のガラスと、間に挟んだ別個体のガラスを表示できる。`mixed-glass-reversed` は個体の登録順を逆にする。`mixed-glass-fade` と `mixed-glass-zero` は前後のガラスと銅板・格子を持つ個体の不透明度をそれぞれ 0.5、0 にする。四方式の画像比較は `Source/SelfTest/RunDeferredTests.ps1 -MaterialBlendOnly`。

### 個体の不透明度と描画順

同じ元形状の個体に `Instance->GetAppearance().SetOpacity(0.5f)` を設定できる。1 の個体では不透明・切り抜き範囲が深度を書き、0 の個体は描画を省く。中間値は各層の照明を計算後、一度だけアルファ合成する。Forward／Forward+ は不透明面が書いた深度バッファを読み取り専用にする。Deferred／Deferred+ は照明後の HDR 色に重ねる際、対応する画素の G-buffer 法線と R32 線形深度を読む。法線がゼロの背景は通し、不透明面より奥にある画素を捨てる。各層は自分の奥行きでライト一覧を引く。遠方で極めて近接する面では、Forward の射影後深度と Deferred の線形深度の丸め方の違いが境界に現れうる。[Microsoft のテクセル読み取り](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-to-load)・[Epic の半透明面への照明](https://dev.epicgames.com/documentation/en-us/unreal-engine/lit-translucency-in-unreal-engine)

各オブジェクトと ECS の入力を全部受け取ってから、半透明個体を奥から手前に並べる。明示した `SceneDrawKey3D` があればその深度を使い、省略時は基準 LOD の境界中心（境界未登録なら配置原点）をカメラの前向きに測る。同じ深度では元の順序を保つ。交差する個体や一つのメッシュ内の三角形の順序は解決しない。切り抜き・半透明の指定がない画像や頂点が透けるモデル、明示キーと個体の分類が異なるビューは元の命令に戻る。

`Samples.exe --backend=dx12 --sample=StaticModel --model-scene-path=deferred+ --model-scene-transparency=layers` の二色の板で確認できる。`reversed` は同じ配置の登録順を逆にする。`opaque`、`front`、`behind`、`coplanar`、`zero` は不透明な板と一枚の前後関係を比較し、`gold`、`blue`、`gold-coplanar` は各層の合成前の色を示す。

### ゲームオブジェクトと ECS の描画を集める

`CScene::SetObjectDrawPass` にビューの処理を登録すると、シーンは描画順に並べた各オブジェクトの `Draw` と、それに続く ECS 描画システムの出力を一度ずつ渡す。非表示・破棄済みのオブジェクトは含まれない。一つのオブジェクトが変更したライトやカメラは、次のオブジェクトには引き継がれない。

コールバックはゲームスレッドで入力の範囲を借りる。`CModelSceneCommands::CaptureSpans` でカメラと照明を確認し、`CModelSceneRenderer::Record` で描画を記録する。完成した画像を出力に記録して成功を返すと、シーンは置き換え後の命令を実行する。出力が空で成功を返すと、そのビューのオブジェクト描画を省く。入力が空のフレームはコールバックを呼ばずにオーバーレイへ進む。切り抜き・半透明の指定がない透過画像や特殊材質などを扱えず失敗を返した場合は、途中まで書いた出力を破棄し、元の命令を元の区切りと順序で一度ずつ実行する。収集する命令が16 MiB、または65,536範囲を超えるフレームも元の経路で描く。すでに集めた範囲から順に実行し、以後の範囲は直接渡す。シーンに登録したオーバーレイと `OnDraw` はその後に描く。

例えば、以下はシーンが所有するビュー・カメラと準備済みの資源を使うコールバックである。`CaptureSpans` の第2引数で各範囲の開始時に適用する照明・カメラの状態を指定できる。サンプルでは元の命令にも同じ状態を記録するため、ここには空の範囲を渡す。

```cpp
SetObjectDrawPass( [this]( TArrayView<const FDrawSpan> Spans, FDrawContext& Output )
{
    if ( !Commands.CaptureSpans( Spans, {}, Camera, Viewport, *Models, Textures, &Reason ) ) { return false; }
    if ( !Renderer.Record( Output, Commands, Background, &Reason ) ) { return false; }
    Output.Image( 0.0f, 0.0f, Renderer.GetColor() );
    return true;
} );
```

登録中のオブジェクトや描画システムは `FDrawContext` に記録し、描画中の資源を全オブジェクトの記録・実行が済むまで保持する。モデルシーンの準備結果はビュー側で所有し、描画スレッドに可変なゲームオブジェクトを渡さない。高解像度・被写体指定などで `RedrawForCapture` が呼ばれると、撮影用のフィルターと描画先で元の命令を再生する。

ビューごとに描画情報を集めて各パスへ渡す設計では、Unreal Engine のシーンプロキシとメッシュパスの責務分担を参照した。このエンジンでは既存のゲームスレッド記録と ECS の並列記録を利用する。[Epic Games の Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)

## ゲームの既定方式

`--scene-render-path=forward|forward+|deferred|deferred+` で、ゲームが所有するモデルビューの既定方式を指定できます。空の値・不明な名前・重複指定や、バックエンドの能力で使えない指定はログに理由を出して起動を中止します。ゲームスレッドでは `CGameInstance::SetSceneRenderPath` からも、対応を確認したうえで設定できます。無効な要求は直前の設定を保持します。空のオプションを渡すと設定を解除できます。

シーンで `SetModelSceneView` に透視カメラの取得関数と背景色を渡すと、既定方式を継承するビューを登録できます。第三引数でビュー固有の方式を指定するとそちらを使います。画面サイズまたは方式が変わると描画先を作り直します。通常の表示で対応外の命令が混ざったときは、取得した範囲を元の順に実行し、理由をログに出します。オーバーレイはビューの後に描き、撮影用の再描画は `RedrawForCapture` の規則で行います。

```cpp
SetModelSceneView( [this]() { return Camera; }, FColor32( 22, 27, 37 ) );
```

`StaticModel` はゲームの既定方式を継承します。`--model-scene-path` を指定すると見本のビューだけ方式を上書きできます。計測を組み合わせるビューは `CModelSceneView::Record` を `SetObjectDrawPass` の中で呼び出せます。

## 不透明な特殊材質を Forward で描く

`CScene::SetModelSceneView` の第四引数か `CModelSceneView::Record` の `ForwardOpaque` に `ModelSceneForwardOpaquePass` を渡すと、固定モデルを描いた後に不透明な特殊材質を記録できます。Deferred 系では G-buffer を照明した後、Forward 系では通常の不透明モデルを描いた後です。どちらも半透明のモデルを描く前に実行します。

色の描画先を切り替えるときは `PushTargetWithDepth` で G-buffer の Albedo が持つ D32 を借ります。パス開始時に色だけを背景色に初期化し、Deferred 照明では深度を変えず、特殊材質はそこへ深度を書き足し、半透明面は読み取り専用で比較します。G-buffer の R32Float に保持する線形深度は、引き続き照明と位置の再構成に使います。[Epic Games のメッシュパス分類](https://dev.epicgames.com/documentation/unreal-engine/mesh-drawing-pipeline-in-unreal-engine)・[Unity URP の Forward 専用材質](https://docs.unity.com/en-us/engine/6000.0/manual/render-pipelines/universal-render-pipeline/introduction/urp-concepts/rendering-paths/deferred-rendering-path/make-shader-compatible-with-deferred)

コールバックは借りたカメラと描画先寸法を使い、シェーダーの設定、画像、カリング、フィルターと三次元のシェーダー描画を記録します。深度・ブレンド・描画先の切り替えや画面の消去が混ざった場合は、ビューの命令をまとめて取り消します。材質とシェーダーはゲームスレッドで事前に準備し、描画が実行されるまでゲーム側で保持します。記録が再試行されても設定やゲームの状態を変えない処理を登録してください。材質定義から分類する場合は、以下の `FModelSceneSurfaceDraw` を使えます。

`StaticModel` を `--scene-render-path=deferred+ --model-scene-forward-material=front` で起動すると、通常の板に重なる Substrate の `RustedMetal` を表示します。`behind` は錆板を通常の不透明板の後ろ、既存の半透明板の手前に置きます。`--model-scene-transparency=opaque` を加えると半透明板のない画像を比較できます。画像検査は `Source/SelfTest/RunDeferredTests.ps1 -ForwardOpaqueOnly` を使います。

## 特殊材質の分類と屈折

`FModelSceneSurfaceDraw` を材質範囲ごとに作り、`CMaterial::ConfigureModelSceneSurface` で gxmaterial の `SurfaceBlend` とシェーダーが使う場面画像を反映します。`Opaque` と `Masked` は通常モデルと共用の深度へ色と深度を書きます。`Translucent` は `WorldCenter` のカメラ前方距離で通常モデルの半透明範囲と一緒に並び、遠い順に合成します。同じ距離では通常モデルが先で、特殊材質同士は登録順です。`Manual` の材質は呼び出し元で合成規則を決めます。

シーンが保持する配列を `SetModelSceneView` の第五引数で毎フレーム渡すか、`CModelSceneView::Record` の最後の引数に渡します。配列とカメラを読むのはゲームスレッドです。`Record` の中では、借りたカメラ・描画先寸法を `FMaterialSceneState::SetCamera` に設定し、入力の `OpaqueDepth` を `OpaqueDepthImage`、`BackgroundColor` を `OpaqueColor` に渡します。コールバックでの状態変更の制限は不透明パスと同じです。材質と形状は命令の実行まで呼び出し元が保持します。レンダラーを直接使う場合は、ゲームスレッドで `PrepareSurfaceInputs` を先に呼んでください。

ガラスなどが深度を要求するビューでは、不透明の描画をすべて終えて D32 を書き込み先から外し、透視投影の逆算で `Near / (Near + (Far - Near) * (1 - deviceDepth))` を R32Float に一度だけ書きます。これはカメラ前方距離を Far で割った値で、最遠面と背景は 1 です。切り抜きの穴や Forward で追加した不透明材質も、実際に深度を書いた画素の通りに反映されます。再度開いた HDR 描画先へ合成する際は、色も深度も保持します。[Microsoft の D3D12 資源状態の規則](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)

場面の色を読む面の直前では、現在までの色を別の RGBA16F 画像へ GPU 内で複写します。この色には、その面より奥にある通常の半透明や先に描いたガラスも含まれます。屈折先の深度探索は不透明面を使います。画面外や深度を取得できない光線は既存のガラスシェーダーが環境光で補います。交差する透明物も範囲の中心で順序を決めます。深度画像と色の複写先は要求時だけ作り、同じビュー内で再利用します。

DX12 の `StaticModel` を `--scene-render-path=deferred+ --model-scene-refraction=front` で起動すると、通常モデルに重ねた Substrate ガラスを確認できます。`middle` と `behind` は通常モデルの半透明板と不透明板の前後を変え、`layers` はガラスを二枚重ね、`neutral` は屈折率と透過率が 1 の板を使います。必要に応じて `--model-scene-transparency=refraction-opaque` を指定すると、通常の半透明を省いて比較できます。四方式は `Source/SelfTest/RunDeferredTests.ps1 -RefractionOnly` から撮影できます。

## モデル個体の材質スロットに Surface 材質を割り当てる

ゲームスレッドで、描く `CModelInstance`、元の材質番号、読み込んだ Surface 材質を `FModelSceneMaterialBinding` に渡します。元の材質番号は `Model->GetSource()->FindMaterial( "Gold" )` などで取得できます。割り当ての一覧は `SetModelSceneView` の第六引数に取得関数として渡すか、`CModelSceneView::Record` の `MaterialBindings` に渡します。 レンダラーを直接使う場合は、`CaptureSpans` で取り込んだ `GetBoundSurfaces()` を `PrepareSurfaceInputs` の第四引数へ渡し、同じゲームスレッドで記録します。

同じ `Draw.Model` から形状・配置・個体不透明度を取得し、一致する範囲へだけ Surface 材質を割り当てます。範囲の置換は一体ごとです。複数の個体は固定頂点データを共有し、配置を変えて複数回描いた場合は各配置に同じ割り当てが適用されます。個体が破棄されると適用を解除します。元の材質に戻すには、一覧からその割り当てを外します。割り当てには分類が明示された生成 Surface 材質を使います。同じ個体・同じ段・同じ材質を二重に登録すると、ビューは通常描画へ戻ります。

`Level` の既定値 0 は元の形状です。別々に作った下位段では材質番号もその形状のものなので、下位段に同じ材質を使う場合は段と材質番号を組にして追加します。Substrate などの特殊材質の照明には最初の平行光、先頭の点光源最大四灯、ビューの環境光を使います。半透明は選択した範囲の中心、または明示した 3D 描画キーの奥行きで合成します。不透明度が 0.5 の個体では、ガラスの描画結果を背景と半分ずつ混ぜます。不透明度 0 ではその個体の描画を省きます。

`StaticModel` の `--scene-render-path=deferred+ --model-scene-refraction=slot` は二色のモデルの片側だけにガラスを割り当てます。`slot-base` は割り当てを外した比較用、`slot-fade` と `slot-zero` は個体の不透明度の比較用です。`Source/SelfTest/RunDeferredTests.ps1 -MaterialBindingOnly` で四方式を検査できます。

## 固定モデルの標準 Surface と照明

個体に割り当てる生成材質で、陰影を `DefaultLit` または `Unlit`、`SurfaceBlend` を `Opaque` または `Masked` にすると、モデルビューが描画方式に応じて出力を選びます。材質グラフのパラメーター、画像、頂点移動、切り抜きのしきい値を共有します。グラフから生成する画素シェーダーは G-buffer、Forward、Forward+ の三種類で、必要になった版を材質ごとに一度準備します。

- Deferred と Deferred+ は他の固定モデルと同じ四枚へ書き込み、照明パスで世界位置を復元します。切り抜きは深度と四枚の書き込みの前に判定します。
- Forward と Forward+ は同じグラフの出力をその場で照らします。どの方式も個体のフェード中は Forward 側で半透明を合成し、深度は読み取りだけにします。
- `DefaultLit` は直接光に Substrate の等方性 GGX を使い、環境色を拡散成分に掛けて発光を加えます。`Unlit` は発光だけを表示します。多層の Substrate や屈折材質は引き続き専用の Forward パスで合成します。
- 標準材質はビューの方向光、点光源、スポットライトを合わせて最大 254 灯使えます。照明定数は b7～b11 と b13、材質は b4～b6 を使います。クラスタの一覧があふれた区画では全灯を評価します。Forward+ の生成材質が画像の全 16 段を使う場合も全灯を評価します。

`StaticModel` を `--scene-render-path=deferred+ --model-scene-surface=lit` で起動し、`lit` を `metal`、`unlit`、`masked`、`fade` に変えて比較できます。`Source/SelfTest/RunDeferredTests.ps1 -StandardSurfaceOnly` は四方式の画素、穴の内外、金属度、発光、個体のフェードと、同じ区画に 24 灯と 25 灯が届くときの照明を比較します。

## G-buffer の中身

ジオメトリのパスのピクセルシェーダーが `PackGBuffer` の結果を返すと、1 回の描画で次の 4 枚へ書かれる（`EGBufferTarget` の並びが、出力 `SV_Target0〜3` と、ライティングで画像を置く段 `t0〜t3` に対応する）。

|出力・段|内容|形式|何も描かれていない画素|
|---|---|---|---|
|0 Albedo|地の色 rgb、標準材質の金属度 a|8 ビット RGBA。ジオメトリのパスの描き先で、奥行きバッファを持つ|黒|
|1 Normal|世界の法線 xyz（長さ 1）、標準材質は a に −1 − 粗さ|16 ビット浮動小数点 RGBA|0|
|2 Depth|カメラの前向きの奥行き / Far|32 ビット浮動小数点 R|1|
|3 Emission|自分で光る色 rgb（1 を超えてよい）、標準材質の鏡面反射 a|16 ビット浮動小数点 RGBA|0|

`CGBuffer::Adopt` は、4 枚が同じ大きさで、この表の形式・チャンネル数・奥行きバッファの有無・マルチサンプルなしに合うときだけ受け取る（違えば何も変えず `false`）。`Create` は `CAssetSubsystem` で 4 枚を作ってから、同じ検査を通す。

## 深度と位置の再構成

深度には **カメラの前向きの奥行き / Far** を保存する。視錐台内で 0 から 1 に収まり、位置の再構成に使う。遠平面上の面もクリアした画素も深度は 1 になる。`LoadGBuffer` は記録済みの単位法線とクリア時のゼロ法線で両者を区別する。

`FGBufferView::Make( Camera, Viewport, View )` は、Far の面の画面の端の位置を、射影行列と同じ規則（縦横比 ÷ 横の拡大、レンズのずらし）で、逆行列を使わずに求め、「カメラから Far の面の点までのベクトル」を画面の位置 UV の一次式（`RayOrigin + RayU * u + RayV * v`）で表す。世界の位置は `CameraPosition + (そのベクトル) * 深度`。正射影は、光線の始点が画面の位置で変わるので扱わず、`Make` は `false` を返す。

```cpp
CGBuffer GBuffer;
GBuffer.Create( *Assets, "scene", 1280, 720 );

// ジオメトリのパス（FDrawContext の中。ピクセルシェーダーは PackGBuffer を返す）
GBuffer.BeginGeometryPass( CommandList );
// ... UseVertexShader / UsePixelShader、PrimitiveIndexedShader3D ...
GBuffer.EndGeometryPass( CommandList );

// ライティングのパス: 画像の段 0〜3 に G-buffer を置いて、画面全体の四角形を描く
FGBufferView View;
FGBufferView::Make( Camera, FCameraViewport { 1280, 720 }, View );
CommandList.PushTarget( HdrColor );
GBuffer.UseForLighting( CommandList );
CommandList.ShaderConstants( EShaderStage::Pixel, CGBuffer::ViewConstantSlot, View );
CommandList.UsePixelShader( Lighting );
CommandList.ShaderRect( 0.0f, 0.0f, 1280.0f, 720.0f );
CommandList.PopTarget();
```

画像は最近傍・端は伸ばす設定で読む（`UseForLighting` が設定する）。四角形は、G-buffer と同じ大きさの描画先の全体へ描く。

## Forward と同じ絵になること

サンプル `Deferred` は、Forward（物を描くときに光を計算する）と Deferred（G-buffer へ書いて、読み戻して計算する）が、同じ光の式 `ShadeView`（`SampleCommon.hlsli`）を使う。キー 1 で見せるもの（仕上がり・地の色・法線・位置・深度・自分で光る色）、キー 2 で Forward / Deferred を切り替える。**位置**は、再構成した世界の位置を `0.5 + 0.5 * sin( 位置 * 4 )` の模様にしたもので、再構成が少しでもずれると、模様がずれて画素の差になる。

仕上がりは、16 ビット浮動小数点の場面の色へ描いたあと、露出と ACES のトーンマップで画面へ貼る。

コマンドラインで設定を固定できる（絵を比べる検査に使う）: `--deferred-view=<0〜6>`、`--deferred-ao`（環境遮蔽を入にする）、`--deferred-forward`、`--deferred-time=<秒>`（時間を止め、ひとりで回るのもやめる）。

## 環境遮蔽（CORTAO の組み込み）

G-buffer の深度と法線から、画面の空間の環境遮蔽（周りの物に遮られて、環境光が届きにくい所）を求め、**環境光だけ**に掛ける。点光源・スポットライト・自分で光る色・UI には掛けない。実装は `CAmbientOcclusion`（`Library/Framework/Render/AmbientOcclusion`）。公式の CORTAO（MIT、固定したコミット）の計算シェーダーを、そのまま公開の計算 API（`FDrawContext::Dispatch`）で動かす。

- **流れ（1 フレームの描画命令の中）**: G-buffer を作ったあと、(1) アダプターのピクセルシェーダー（`EngineContent/Shaders/AmbientOcclusion/OcclusionInputs.hlsl`）が、G-buffer の深度から「透視射影のデバイス深度」を、法線から「視点空間の法線」を、2 枚の描画先へ書く。(2) 1 回の `Dispatch` で、prepass（段ごとの画像へ詰める）→ main（遮蔽）→ filter（ぼかし）→ expand（可視率を RGBA8 の画像へ広げる）を順に実行する。(3) ライティングが、その画像（`t5`）を読む。
- **規約の橋渡し**: フレームワークは前が +Z の左手系、CORTAO は前が −Z の右手系。法線の Z を反転して渡し、深度は Near / Far から透視射影のデバイス深度へ変える。空は深度 1.0。定数は `NAmbientOcclusion::MakeConstants` が作り（公式の `populate*Parameters` の移植）、レンズ・設定が変わったときだけ作り直す。正射影・レンズのずらし（`ScreenOffset`）は未対応。
- **結果**: `GetTexture()` は可視率（R = G = B、1 = 遮られない）。失敗したとき（計算を持たない DxLib、整数サンプリングの無い GPU、`dxcompiler.dll` が無い、など）は、そのフレームは可視率 1（遮蔽なし）として描く。
- **必要なもの**: Shader Model 6.7 と整数テクスチャのサンプリング（`Caps.bIntegerSampling`）、実行ファイルの隣（または System32）の `dxcompiler.dll` / `dxil.dll`（ビルドの後処理 `CopyDxcDlls` が Windows SDK から複写する）。DXIL と表は `EngineContent/AmbientOcclusion/`（`Tools/BuildAmbientOcclusionShaders.ps1` で作り、`-Check` で公式のコミットから作り直した結果と資源の対応を照合する）。
- **サンプル**: キー 5 で切り替える（既定は切。Forward と Deferred の画像が同じになる検査を保つため）。キー 1 の 7 番目（`--deferred-view=6`）が可視率そのものの表示。`--deferred-ao` で最初から入にできる。

## 半透明の合成（Forward 透明合成）

不透明の物だけを G-buffer へ書き、光を当てた場面の色へ、半透明の物（サンプルのガラスの球 2 つと板 1 つ）を、あとから重ねる。半透明の物は、Forward で（描きながら光を計算して）、奥から手前の順に、アルファ合成で描く。奥行きは書かない（あとの半透明の物の邪魔をしない）。不透明度は、物の定数 `g_Albedo.w`。

- **Forward 経路**: 場面の色の描き先が、不透明の物の奥行きバッファを持つので、ハードウェアの奥行きの比べ（書かずに比べるだけ）で、不透明の物より奥の画素を省く。
- **Deferred 経路**: 不透明の物の奥行きバッファは G-buffer の地の色の描き先が持ち、場面の色の描き先とは別なので、ハードウェアの比べが使えない。半透明のピクセルシェーダー（`SampleTransparent.hlsl`）が、G-buffer の深度を読んで（画面の位置は `SV_Position / 描画先の大きさ`）、不透明の物より奥の画素を `clip` で省く。
- **並べ替え**: 物の中心のカメラからの距離で、奥から手前へ並べる簡単な方法。1 つの物の中の表裏は、メッシュの順。食い込んだ半透明の物どうしや、物の中を別の物が通るときの、正しい合成は扱わない。両経路が同じ順を使うので、画像の比べは、順が正しいことは確かめない（同じであることだけ）。
- **置き方**: ガラスは、地面・光る玉の輪・不透明の物と食い込まない位置に置く（食い込む線の上では、ハードウェアの奥行きバッファの精度と、線形の深度の比べで、1 画素ほど境目がずれることがある）。

## 検査

`Source/SelfTest/RunDeferredTests.ps1 -FrameworkRoot <ルート> -Configuration Debug|Release [-Platform]`

`-ModelSceneOnly -Modes dx12` は `StaticModel` の四方式を実機で比較する。`-Modes warp` はソフトウェア描画で同じ比較を行う。左右のモデル、白い材質に当たる点光源とスポットライト、方式間の画素差、空・重複・未知の指定を検査する。

- **契約（83 項目）**: `FGBufferView` が、6 種類のカメラ（既定・向きと正方形・横の拡大・レンズのずらし・広角・狭い視野）で、`WorldToScreen`（逆行列を使わない射影）で画面へ進めた点を、画素と深度から戻す誤差が、距離の 2e-6 倍未満（実測は 5e-8〜4e-7 倍）。深度が Far の面の隅でも 1 を超えず、距離なら 1.2 倍を超える点があること。作れない入力（正射影・使えないカメラ・空の大きさ）の拒否。`CGBuffer` の形式、`Adopt` が受け取れない 9 通りの拒否と状態の保持、ジオメトリのパス・終わり・ライティングで記録する命令の列。C++ と HLSL の取り決め（定数のスロット 6・画像の段・出力の並び）。
- 固定モデルの20項目では、近景・遠景・別ビュー、配置と逆転置法線、材質範囲の添字と UV、画像・段の寿命、透過画像や不正な範囲の拒否を記録済みの命令で調べる。
- **HLSL の計算を、WARP の D3D11 のコンピュートシェーダーで実際に走らせ**（`Source/SelfTest/DeferredContract.hlsl`）、C++ の再構成（位置・Far の面までのベクトル）と `PackGBuffer` の 4 つの出力を比べる。定数バッファは、`FGBufferView` のメモリをそのまま渡す。差は 0。
- サンプルのシェーダーは、サンプルの実行で、実際にコンパイルして描くので、下の画像の比べで確かめる（コンパイルに失敗すると、ログの `Cannot compile` で検査が失敗する）。
- **`-Platform`**: `Deferred` サンプルを、DX12・WARP・DxLib の 3 つの実行先で、見せるもの 6 種類ずつ、Forward と Deferred で撮って、全画素を比べる（半透明のガラス 3 つを含む）。差が 3 を超える画素が 0（実測の最大差は 1）。場面が描かれていること（画面の 2 割以上）と、見せるものが実際に絵を変えることも確かめる。
- **変異検査**: 下の「変異検査の結果」。C++ 側の 17 件（固定モデルの段選択、材質の画素シェーダー、画像の透明判定を含む）は `RunDeferredMutationTests.ps1` として、`RunAllChecks.ps1` に登録している。

## 変異検査の結果

契約の実行ファイルは `x64/<構成>/mazigatiDX.lib` にリンクし、HLSL はライブラリへ埋め込まれるので、変異ごとにライブラリを作り直して確かめた。

- **契約（Debug）37 件**: 光線の基準 12 件（Far の面の端の位置・上下の向き・レンズのずらし・横の拡大・視野角・奥行きを距離にする・カメラの位置を足さない・正射影を受ける・UV の取り違えなど）、描画先と記録 16 件（深度の消去値・出力の番号・終わりの後始末・画像の段の順・フィルター・端の扱い・`Adopt` の各検査・消去の漏れなど）、HLSL 9 件（再構成の UV の取り違え・深度を掛けない・カメラの位置を足さない・定数のスロット・法線の正規化・深度の反転・自分で光る色・色の並び・出力の並び）。**37 件すべて検出**（生き残りなし）。
- **画像でだけ見つかる HLSL の変異 12 件**（空の画素を描かれた画素として扱う・自分で光る色を半分にする・世界の位置の UV を取り違える・地の色を別の画像から読む・ライティングで深度を別のチャンネルから読む・地面の法線を下向きにする・深度を別の値で割る、半透明の奥行きの比べを外す・逆にする・画面の位置の上下を反転する、不透明度を無視する、Forward 側の不透明度を無視する）は、実行先を DX12 に絞ったサンプルの比べ（`-Platform -Modes dx12`）で確かめた。**12 件すべて検出**（差のある画素は 3,700〜55 万。地面の法線が下向きの変異は、場面が暗くなって「描かれていない」と検出）。サンプルの素材の HLSL は実行時に読むので、ライブラリを作り直さずに確かめられる。

## 現在の範囲

- 固定モデルビューの四方式は[描画の各段階に利用者のパスを登録](R3_RENDER_GRAPH.md#描画の途中に自分のパスを追加する)できる。[名前付きの標準パス](R3_RENDER_GRAPH.md#固定モデルビューの標準パスを拡張する)を追加・置換できる。通常材質の不透明・切り抜き面には[深度の先行描画](R3_RENDER_GRAPH.md#固定モデルの深度を先に描く)を指定できる。半透明は、サンプルの中の簡単な並べ替えで、`BeginScene3D` の分類・並べ替え（R2）とは接続していない。サンプルは、公開のシェーダー窓口を直接使う。
- 固定モデルビューの標準材質は法線の a が −1 以下の画素を識別します。従来の拡散面と発光だけの面は a が 1 です。独立した Deferred サンプルは空・月・点の光を使う専用の照明式で比較します。
- この G-buffer は単一サンプル。深度の再構成には専用の R32Float 色出力を読む。
- Forward と Deferred は全灯を評価する。Forward+ と Deferred+ は同じ GPU ライト一覧を使う。[区画別のライト一覧](R4_LIGHT_CULLING.md)
