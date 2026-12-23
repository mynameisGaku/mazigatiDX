# マテリアル

マテリアルは、「見た目の計算」を、ノードのグラフ（または HLSL）で書いたものです。UI・描画・エフェクトのどれにも属さない、汎用の仕組みで（`Library/Framework/Material`）、ブラシ（UI）・メッシュの表面・ポストプロセスのどれにも使えます。グラフを、バックエンドに依らない中間表現にして、そこから HLSL を作ります（今の出力先は DxLib の Direct3D 11）。ほかのバックエンドは、同じ中間表現から自分の言語を出す設計です。

## ドメイン

使える入力と出力は、**ドメイン**で決まります。

|ドメイン|適用先|入力のノード|出力ピン|
|---|---|---|---|
|`UI`|部品のブラシ（矩形）|`TexCoord`・`Size`・`HoverAmount`・`PressAmount`・`Value01`・`Enabled`・`VertexColor`・`Time`|`Color`（Float3）・`Opacity`（Float）|
|`Particle`|エフェクトの粒子（ワールドの四角形）・矩形|`TexCoord`・`VertexColor`（粒子の色）・`Time`・`ParticleLife`・`ParticleAge`・`ParticleRandom`・`ParticleSpeed`|`Color`・`Opacity`（粒子の色が、出力に掛かる）|
|`PostProcess`|画面全体|`TexCoord`・`SceneColor`・`SceneDepth`・`Size`（画面の大きさ）・`Time`|`Color`（つながないと、シーンの色のまま）|
|`Surface`|メッシュの表面|`TexCoord`・`LocalPosition`・`WorldPosition`・`WorldNormal`・`WorldTangent`・`WorldBitangent`・`CameraVector`・`OpaqueThickness`（後ろの不透明な物までの長さ。下の「水・ガラス・霧」）・`VertexColor`・`Time`|陰影で変わる（下）|

Surface の陰影（`EMaterialShading`）: **Unlit**（`Emissive`・`Opacity`）/ **DefaultLit**（`BaseColor`・`Emissive`・`Opacity`・`Roughness`・`Metallic`・`Specular`・`Normal`。標準の光: 拡散 + 鏡面。下の万能モデルの、層 1 つとして計算される）/ **Substrate**（`Surface` 1 つ。`SubstrateSlab` ノードの層。下の「Substrate 風の万能モデル」）。光を計算する 2 つは、場面の光（下の「場面の光」）を受けます。

## グラフ（`FMaterialGraph`）

ノードは 1 つの値を出し、入力（ピン）に、別のノードの出力をつなぎます。つないでいないピンは、そのピンの既定の数（UV のピンは、`TexCoord`）です。

|分類|ノード|
|---|---|
|値|`Constant`・`ScalarParameter`・`VectorParameter`・`ParameterCollectionScalar`・`ParameterCollectionVector`・`TextureSample`・`TextureSampleTiled`|
|入力|`TexCoord`・`Time`・`Size`・`HoverAmount`・`PressAmount`・`Value01`・`Enabled`・`VertexColor`・`LocalPosition`・`LocalNormal`・`WorldPosition`・`WorldNormal`・`WorldTangent`・`WorldBitangent`・`CameraVector`・`OpaqueThickness`・`SceneColor`・`SceneDepth`|
|算術|`Add`・`Subtract`・`Multiply`・`Divide`・`Min`・`Max`・`Power`・`Mod`・`Step`・`Dot`・`Distance`|
|3 つ|`Lerp`・`Clamp`・`SmoothStep`|
|1 つ|`Abs`・`Saturate`・`OneMinus`・`Negate`・`Sin`・`Cos`・`Frac`・`Floor`・`Ceil`・`Sqrt`・`Length`・`Normalize`|
|便利|`Append`・`Mask`（`"xyz"`・`"rgb"`・`"a"`）・`Panner`・`Tiling`・`Noise`・`Noise3D`・`Noise3DNormal`・`TravelingWaves`・`Checker`・`Fresnel`・`NormalMap`（法線マップの色を、ワールドの法線にする）・`LocalNormalToWorld`|
|Substrate|`SubstrateSlab`（`DiffuseColor`・`F0`・`Roughness`・`Metallic`・`Emissive`・`Opacity`・`ClearCoat`・`ClearCoatRoughness`・`Subsurface`・`Anisotropy`・`ThinFilm`・`Normal`）・`SubstrateMix`（2 つの層を、横に並べて混ぜる）・`SubstrateLayer`（2 つの層を、縦に重ねる）|

型: 算術は、同じ型どうし、または Float と、ほかの型（Float が広がる）。成分の数が違うベクトルどうし（Float2 と Float3 など）は、エラーです。ピンに求められる型より大きいベクトルは、切り詰めます（Float4 から Float3 へは、知らせなし。ほかは、注意）。

`LocalPosition` はモデルの配置前の頂点位置です。`Noise3D(Position, Scale)` は連続する3次元の値を返し、`Noise3DNormal(Position, Scale, Strength)` は同じ値の勾配から表面の凹凸を作ってワールド法線を返します。局所位置を接続するとUVの切れ目に依存せず、個体の移動・回転・拡大にも模様が追従します。法線は非一様拡大と鏡映を逆転置で扱います。凹凸は陰影を変えるもので、輪郭や衝突形状は変えません。入力位置が変形前か後かは、描画に渡された頂点の座標に従います。

**ノイズの層（`Octaves`・`Lacunarity`・`Gain`）**: `Noise3D` と `Noise3DNormal` は、細かさの違う層を重ねられます（fBm）。層 i の座標は `Lacunarity^i` 倍、重みは `Gain^i`（既定は 2 と 0.5）。値は重みの和で割るので、0〜1・平均 0.5 のままです。`Octaves` は 1〜8 で、小数なら最後の層をその割合だけ足します（スライダーで動かしても、見た目が跳びません）。画素シェーダーでは、層ごとに、画素より細かい層を平均へ近づけるので、遠くでちらつかず、近づくと細部が出ます（「解像度が荒い」ときは、層を増やす）。`Octaves` をつながず 1 のままなら、これまでと同じ 1 層の命令です。CPU は `NMaterialEval::Noise3DFractal` / `Noise3DFractalGradient`。

`LocalNormal` は配置前の単位法線、`LocalNormalToWorld(Normal)` は局所法線を個体の配置後の単位法線に変換します。非一様拡大と鏡映には逆転置を使い、変換できない場合は面のワールド法線を使います。CPU 評価には `LocalNormal` と `ObjectToWorld` を設定します。

CPU評価時は `FMaterialEvalContext::LocalPosition`、`LocalNormal` と `ObjectToWorld` を対象の頂点に合わせて設定します。`Strength` は法線の傾きの強さであり、物理的な高さではありません。3次元ノイズは1回につき格子点8個を評価するため、重ねる回数と凹凸の強さは見た目とGPU時間を測って選びます。GPUでは画素の覆う範囲に応じて細かなノイズと凹凸を弱めるため、CPUの点評価とは結果が異なる場合があります。この近似は細部を完全に積分するものではなく、ちらつきが残る場合があります。

`TextureSampleTiled` は入力座標を繰り返して画像を読みます。GPU は繰り返し前の座標の変化からミップを選ぶため、境界で突然ぼやけるのを抑えます。画像の両端を線形補間でつなぐには、描画側で `TextureAddress(Wrap)` と `Filter(Bilinear)` を指定します。CPU評価は繰り返し後の座標で点を読み、ミップや画像端の補間は評価側の画像読み取り関数に従います。

法線・粗さ・金属度・マスクなどの線形データ画像は、画像ノードの `TextureMipMode` を `LinearData` にします。エディタでは 「色ではない画像（法線・粗さなど）」 を選びます。省略時は従来どおり色画像として扱います。同名の画像パラメータを複数箇所で使う場合は用途を揃えてください。異なる用途はコンパイルエラーになります。`CustomHlsl` の画像パラメータにも同じ指定ができます。別途画像を読み込んで差し替える場合は `LoadTextureData` を使ってください。詳しい縮小方法と制約は [R7 ミップマップ](R7_MIPMAPS.md) を参照してください。

```cpp
FMaterialDefinition Definition;
Definition.Domain = EMaterialDomain::UI;
FMaterialGraph& G = Definition.Graph;
const int32 Tint = G.AddNode( EMaterialNodeKind::VectorParameter, "Tint", FVector4( 1.0f, 0.5f, 0.0f, 1.0f ) );
const int32 Rgb = G.AddNode( EMaterialNodeKind::Mask, "xyz" );       // Tint の RGB（Float3）
G.Connect( Rgb, 0, Tint );
const int32 White = G.AddNode( EMaterialNodeKind::Constant, FString(), FVector4( 1.0f, 1.0f, 1.0f, 0.0f ) );
G.FindNode( White )->ValueComponents = 3;
const int32 Hover = G.AddNode( EMaterialNodeKind::HoverAmount );
const int32 Lit = G.AddNode( EMaterialNodeKind::Lerp );              // ホバーで、白へ近づく
G.Connect( Lit, 0, Rgb );
G.Connect( Lit, 1, White );
G.Connect( Lit, 2, Hover );
G.SetOutput( "Color", Lit );
```

## 水・ガラス・霧: 後ろの不透明な物までの長さ（`OpaqueThickness`）

面の向こうにある不透明な物までの距離で、色や透明度が変わるマテリアル（水の深さや距離に応じた霧など）は、Surface の入力ノード `OpaqueThickness` を読みます。**この面から、視線の先にある不透明な物までの長さ**（ワールドの長さ。視線に沿った長さ: 視線がカメラの向きと斜めのときは、深度の差を、視線とカメラの向きの cos で割る）です。平面でなくてよく、どんな形の面でも、同じです。

後ろの不透明な物の深度は、**もう一度、不透明な形を、カメラから見た深度の画像（`CMaterialSceneDepth`）へ描いて**用意します（影のマップ `CMaterialShadowMap` と同じ使い方。光でなく、カメラから見る）。深度は、ワールドの位置から、カメラの向きの距離を求めて、Far で割った値で書きます（`SV_Position.w` は、バックエンドで意味が違うので、使いません。DX12 では、仕様の `1 / w` でなく `w` が来ることを測って確かめました）。

```cpp
TSharedPtr<CMaterialSceneDepth> Depth = CMaterialSceneDepth::Create( *Assets, "SceneDepth", 1280, 640 );   // 描く先と同じ大きさ（小さくしてもよい）

FMaterialSceneState Scene;
Scene.SetCamera( Camera, FCameraViewport { 1280, 640 } );      // 行列・位置・Near / Far・向き・射影の種類・描く先の大きさ
Scene.Time = Time;
// ① 不透明な形の深度を、カメラから見た深度の画像へ（場面を描く前に）
if ( Depth->Begin( Draw, Scene ) )
{
    Depth->DrawMesh( Draw, Vertices, NumVertices, Indices, NumIndices, World );   // 不透明な形ごと。水自身は描かない
    Depth->End( Draw );
}
// ② 場面: 不透明な形を描いたあとで、水を、アルファ合成（深度は読むだけ）で描く
Scene.OpaqueDepth = Depth;
Draw.Depth( { true, false } );
Draw.Blend( EDrawBlend::Alpha, 255 );
Water->BeginSurface( Draw, Scene );
Water->DrawSurfaceMesh( Draw, WaterVertices, NumWaterVertices, WaterIndices, NumWaterIndices, FMatrix4x4::Identity );   // 平面でも、球でも、どんな形でも
Water->EndSurface( Draw );
```

- 深度の画像を渡さない（`Scene.OpaqueDepth` が null）と、`OpaqueThickness` は Far（どこも深い）です。深度を読めないバックエンド（`FMaterialCapabilities::bSceneDepthRead` が false）では、コンパイルのとき 1000（深い）の定数になり、Info の診断で知らせます。
- 深度の画像は、場面を描く画素と同じ位置で読みます（大きさが違えば、比で合わせる）。不透明な形を、深度の画像と場面の両方に描き忘れると、水が、その形を無視します。
- 深度の画像は、`Float32` の描画先 1 枚です。固定した材質（`CreateSurfaceSnapshot`）には、まだ対応しません。
- 検査: 平らな底（水面の 2 下）の場面で、長さを灰色で見せるマテリアル（サンプルの `--water-debug-thickness --water-flat`）を撮り、カメラの行列から解析的に求めた `2 / |視線の y|` と、画素で比べます（`RunDX12SampleImageTests.ps1`。DxLib・DX12 とも、最大の差は 0.6 / 255）。シェーダーの 6 つの変異（`water_thickness_mutation_run.ps1`）は、すべて検出します。

### 組み込みの水（`Engine:/Materials/Surface/Water.gxmaterial`）

`OpaqueThickness` を使った、Substrate の層 1 つのマテリアルです（`Tools/GenerateEngineMaterials.ps1` が書き出します）。サンプル `Water`（平面の湖と、宙に浮かぶ水の玉）で、DxLib と DX12 に同じ絵が出ます。

|要素|作り方|
|---|---|
|色と透明度|Beer-Lambert の減衰 `exp( -長さ / 深さ )`。浅いところは明るい色（`ShallowColor`）で透明（`ShoreOpacity`）、深いところは濃い色（`DeepColor`）でほぼ不透明（`DeepOpacity`）。深さの目安は `ColorDepth`・`OpacityDepth`|
|頂点の波|`TravelingWaves` を `WorldPositionOffset` へ（`WaveHeight`・`WaveLength`・`WaveSteepness`・`WaveDirection`・`WaveSpread`・`WaveSpeed`。長さはメートル、角度は度）。格子が粗いときは `MeshSpacing` に頂点の間隔を入れる。平面でない面（水の玉）は、`WaveHeight` を 0 にしたインスタンス|
|細かい波|ワールドの座標の層つき 3 次元ノイズ（`Noise3DNormal`。層の数 `DetailOctaves`）を、別の向き（`FlowA`・`FlowB`）へ流し、2 つの勾配で、動かしたあとの面の法線を傾ける（`WaveScale`・`WaveStrength`）。画素より細かい波は、画素の大きさ（位置の画面上の微分）に応じて消えるので、遠くでちらつかない。面の向きに依らないので、平面でなくてよい（Qiita の海のシェーダーは、水平な平面を仮定して `ddy( length( v.xz ) )` で抑えている）|
|反射|`F0 = 0.02`（水の屈折率 1.33）の Substrate。斜めに見るほどフレネルで強く、空（環境マップか空の色）を映す。波で傾いた法線の反射が、面の下へ潜るときは、見ている側へ折り返す（凹凸のある面すべてに効く。折り返さないと、地面を映して暗い染みになる）|
|水の深さ|視線に沿った長さ `d`（`OpaqueThickness`）と、**水面に垂直な深さ** `h = d * abs( n . v )`（`CameraVector`・`WorldNormal`。底の点が、水面からどれだけ下か）を、使い分ける。色と不透明度は、光が水の中を通る道のり `d` の Beer-Lambert。岸の幅（泡・縁）は、視線の角度で変わらない `h`|
|波打ち際|水の縁が、周期 `SwashPeriod` で、岸の斜面を前後する（放物線の往復。引く深さは `SwashRange`。場所ごとに位相をずらして `SwashSpread`、縁を不ぞろいにする）。縁の深さ `h' = h - SwashRange * 引き具合` が 0 以下の所は、水も泡も透明|
|岸の泡|縁の重み `smoothstep( 0, EdgeSoft, h' )` で、縁では 0 から立ち上がり、縁から離れるほど `exp( -h' / FoamDecay )` で減る（`FoamDepth` で打ち切り）。ノイズ（`FoamScale`）でしきい値をずらして、穴のあいた泡（レース状。荒さは `FoamRagged`）にし、模様は波の法線の傾きで歪ませる（`FoamRipple`。水面に乗って見える）。**接触線（陸との境）で、水も泡も透明になるので、境が段にならない**。泡は発光でなく、光を受ける拡散の面（`FoamColor`・`FoamRoughness`）|

調べた作り方と、式の出どころは [WATER_SURVEY.md](WATER_SURVEY.md)。検査は、`AssetSelfTestMaterial.cpp` の `TestWaterShore`（接触線の透明・深さに沿った変化・視線の角度に依らない・縁の往復）と、変異 9 件（`water_shore_mutation_run.ps1`）。

## Substrate のガラス

DX12 では `Engine:/Materials/Surface/Glass.gxmaterial` を使えます。Substrate の層が表面の鏡面反射を計算し、`GlassTransmission` が不透明シーンの HDR 色から透過光を求めます。例えば IOR 1.52 の垂直な入射では、表面の反射率 F0 は約 4.3% です。斜めの入射では反射の割合が増えます。球は出射する位置と方向を球の半径から求め、板は入力の厚みを持つ平行な二面として扱います。[Unreal Engine 5.7 のガラス材質チュートリアル](https://forums.unrealengine.com/t/community-tutorial-create-realistic-glass-material-in-unreal-engine-5-7-substrate-glass-tutorial/2721576)・[Epic Games の Substrate の説明](https://dev.epicgames.com/documentation/unreal-engine/overview-of-substrate-materials-in-unreal-engine)

|パラメーター|用途|
|---|---|
|`IOR`|反射率 F0 と、界面を通る光の方向を同じ屈折率から求める。|
|`Transmittance` / `ReferenceDistance`|線形 RGB の透過率と、その値を測る長さ。内部の経路長を d、基準を d₀ とすると、各チャンネルの透過率は T^(d/d₀)。|
|`Thickness` / `SphereRadius`|板厚または球の半径。正の半径は描画する球のワールド半径と揃える。板を直接描くときは半径 0。|
|`Roughness`|環境反射と背景の両方を広げる。背景は、深度を参照して手前の物体を混ぜずにぼかす。|
|`MicroNormalScale` / `MicroNormalStrength`|座標に沿う細かな面の凹凸。局所座標の 3D ノイズを使い、細部は画素の大きさに応じて抑える。|
|`Coverage`|材質が画素を覆う割合。色付きガラスの厚みに応じた吸収は `Transmittance` で設定する。|

ワールドに置いたメッシュは、[NWorld::MakeMeshSurface](../Library/Framework/World/Runtime/WorldRender.cpp) で材質の範囲ごとに頂点が同一平面にあるかを調べます。一枚の板には球用の材質を貼っても `Thickness` で屈折を求めます。裏から見ると入口の法線を反転し、深度と色を同じ向きで描きます。[Epic の屈折の解説](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-refraction-in-unreal-engine) にある屈折率は保ち、同じ材質で描く球の `SphereRadius` や保存値は変えません。頂点を動かす材質は読み込み時の形が変わるため、自動判定の対象外です。

大きな板を近くから見る場合は、カメラからの前方距離を頂点で求め、層の抽出と色の両方で同じ `VertexOutput.ForwardDepth` を補間します。ワールド位置を補間してからカメラ位置を引くと、丸めの差で同じ層の画素を落とすためです。裏側では凹凸を求める局所法線も反転します。平行な板の出射光が画面に残る場合は、深度のない空や画面端も板の厚みによる横ずれを含めて同じカメラの色で補います。画面外では引き続き環境の色を使います。

`SurfaceBlend = Translucent` の Substrate 材質で、ノードの出力を `Transmission` につなぎます。先に同じカメラ・同じ寸法で不透明物の色と線形深度を描きます。色は描画先と別の単一サンプル RGBA16F 画像へ `CopyScreen` で複写し、`FMaterialSceneState::OpaqueColor` へ渡します。深度は `OpaqueDepth` へ渡します。主画面のガラスは不透明面で深度テストし、深度を書き込まずに描きます。立体の出口は入口で計算し、背面を除きます。背景色を読むときはバイリニア補間とクランプを使います。描画後に HDR の露出と表示変換を適用します。シーンの色と深度が揃わない場合、材質は描画命令を記録する前に失敗を返します。

`Samples.exe --backend=dx12 --dx12-look=standard --sample=Materials --material-glass` で透明な板、色付きの球、すりガラスを比較できます。`--glass-close-up` で着色球、`--glass-close-up=frost` ですりガラス球を接写します。`--glass-yaw=28` を合わせると斜め28度から見られます。`--glass-roughness=0.08` で右の球の粗さを 0〜1 の範囲で調整できます。`--material-glass=background` は背景のみ、`no-tint` は吸収なし、`polished` は研磨面との比較用です。

### 光の計算と画面内の探索

ガラスの生成シェーダーは、不透明シーンの線形HDRを読むため、常に色を線形で計算します。環境マップや影の有無ごとに一度コンパイルし、通常の描画と HDR のシーン区間で同じバイト列を使います。[HLSL の条件付きコンパイル](https://learn.microsoft.com/windows/win32/direct3dhlsl/dx-graphics-hlsl-appendix-pre-ifdef)

最初に使う環境マップと影の組み合わせが決まっている Surface 材質は、ゲームスレッドで `PrepareSurfaceShaderVariant( Features )` を呼べます。指定した版のピクセルシェーダーと、各版で共有する頂点シェーダーを準備します。ガラス見本では環境マップ付きの版を指定しています。ワーカーで描画を記録する場合は、実際に使う組み合わせを先に準備してください。環境マップも影も読まない予備の版を常に用意する場合は、従来どおり `PrepareShaders( Features )` を使います。再読込では準備済みの版を引き継ぎます。[HLSL をバイトコードにコンパイルする API](https://learn.microsoft.com/windows/win32/api/d3dcompiler/nf-d3dcompiler-d3dcompile)

ガラス見本とワールドの六方向反射で共有する環境マップ付きの版は `EngineContent/Shaders/Material/GlassStudio.ps5.gxshader` に同梱しています。資源の先頭にある生成ソースを、今の材質から生成したソースとバイト単位で照合し、続くDXBCを通常とHDRの描画へ登録します。資源が無い、ソースが違う、または描画先がバイトコードを受け付けない場合は、実行時にコンパイルします。独自の材質や影付きの場面には、その組み合わせの通常の準備が使えます。

同梱版を更新するときは、変更を含むRelease x64の `mazigatiDX.lib` をビルドし、Visual Studio Developer PowerShell をリポジトリのルートで開き、次を実行します。出力の `GlassStudio.ps5.gxshader` を材質・シェーダーの変更と一緒に更新してください。

```powershell
msbuild Tools/BakeGlassShader/BakeGlassShader.vcxproj /p:Configuration=Release /p:Platform=x64
.\Intermediate\Binaries\x64\Release\Tools\BakeGlassShader\BakeGlassShader.exe
```

空気とガラスの屈折方向はスネルの法則で求め、両界面の無偏光フレネル反射率を入射角ごとに計算します。内部を距離 d だけ進んだときに残る割合を A = T₀^(d/d₀) とすると、滑らかな面で直接透過する光の重みは A(1−F₁)(1−F₂) です。出射面で一度反射して次の界面から出る光には A²(1−F₁)F₂(1−F₃) を使います。F₁ から F₃ は光が当たる各界面の反射率です。入射時の反射 F₁ と、直接透過、内部反射を経た透過の重みの和は、A と各 F が 0 から 1 の範囲であれば 1 以下です。グラフで F0 を `((IOR - 1) / (IOR + 1))²` に揃えると、鏡面反射と透過に同じ屈折率が使われます。[PBRT のスネルの法則と誘電体のフレネル式](https://pbr-book.org/4ed/Reflection_Models/Specular_Reflection_and_Transmission)・[OpenPBR の誘電体と内部反射](https://arxiv.org/html/2512.23696v1)

屈折の探索では、光線を画面の四平面で切り、出射先にある不透明物の線形深度を調べます。粗い面は、出射面の見える微細法線を球冠から16方向選び、それぞれの屈折先を求めます。入射側の屈折とガラス内の経路には代表の法線を使います。各方向にはフレネル透過率と Smith の遮蔽項を掛けます。取得できた不透明色は、光線が代表する画素範囲を近い深度の周辺色で補います。画面や深度の範囲から外れた分には同じ方向の環境光を割り当てるので、すりガラスの一部が画面外に出ても、残る方向の光の重みは保たれます。[Walter らの粗い面の透過モデルと実測](https://www.cs.cornell.edu/~srm/publications/EGSR07-btdf.html)・[Dupuy・Benyoub の可視 GGX 法線サンプリング](https://arxiv.org/abs/2306.05044)・[McGuire・Mara の画面空間レイ探索](https://jcgt.org/published/0003/04/04/)

磨いた面では、隣り合う画素の出射位置と方向の差を、背景に光が当たる位置まで投影します。この二方向の変化と材質のぼけを楕円にまとめ、近い深度の背景色を同じ範囲内で平均します。粗さ 0.05〜0.115 では、代表光線と16方向の結果を滑らかに混ぜます。色と透過の重みを同じ割合で混ぜるので、切り替わりで内部反射へ回る光も急に変わりません。代表光線の変化から画素が表す範囲を見積もる手法は Igehy の光線微分を参考にし、画素範囲と材質のぼけを組み合わせる考え方は Tokuyoshi・Kaplanyan の鏡面反射の研究を参考にしています。[Tracing Ray Differentials](https://visionsystems.stanford.edu/papers/trd/)・[Improved Geometric Specular Antialiasing](https://yusuketokuyoshi.com/papers/2019/ImprovedGeometricSpecularAA.pdf)

ガラスの表面で反射した光も、同じ不透明色と深度を使って近くの壁や物を映します。反射光線が画面内の物に当たったとき、取得した色をその割合だけ環境マップの色と入れ替えます。対象が画面端へ近づく、光線が画面に沿う、または粗さのぼけが取得できる範囲を大きく超えるにつれて、環境マップの割合が増えます。フレネル反射率はどちらの色にも共通で、縁で反射が強くなる性質を保ちます。反射方向の画素間での変化と、微細面の傾きによる広がりを背景へ投影し、近い深度の画素から楕円形の範囲を補います。[McGuire・Mara の画面空間レイ探索](https://jcgt.org/published/0003/04/04/)・[Wronski の画面内反射と環境マップの合成](https://bartwronski.com/2014/01/25/the-future-of-screenspace-reflections/)・[Igehy の光線微分](https://graphics.stanford.edu/papers/trd/)

粗いガラスの表面では、視線から見えるGGXの微細面を固定の8標本で選び、反射先をそれぞれ探します。各標本に微細面のフレネル反射率と、Smithの遮蔽の重みを掛けます。色を取得できなかった方向も重みの合計に残すことで、使える色だけで反射が強くなったり、視点の移動で反射色が急に切り替わったりしにくくします。粗さ0.16〜0.32の範囲では、代表光線で計算した反射と滑らかにつなぎます。複数方向の探索は代表光線が画面の奥を向く範囲へ絞り、横向きになるほど環境マップの割合を増やします。正規化した標本は環境光のどこから色を取るかに使い、表面で反射する光の全体の重みには既存の誘電体フレネルを使います。[Dupuy・Benyoub の可視GGX法線サンプリング](https://arxiv.org/abs/2306.05044)・[Heitz のSmith遮蔽項の解説](https://jcgt.org/published/0003/02/03/)・[Stachowiak の粗い面の画面内反射](https://advances.realtimerendering.com/s2015/index.html)

Materials のガラスサンプルでは、表示枠の四方に各192画素を加えた色と深度を用意し、最後に中央を切り出します。出射光が表示枠のすぐ外を通っても、同じシーンの背景を参照できます。ガラスの描画は表示範囲と輪郭補間に要る範囲へ絞ります。

実装の対象は、空気中の球と平行な板です。両界面の微細法線を組み合わせた積分、多段の内部反射、重なったガラスの再屈折、コースティクスは残件です。

## 頂点を動かす（`WorldPositionOffset`）

Surface の出力ピン `WorldPositionOffset` へつなぐと、そのマテリアルで描く面の頂点を、グラフで計算した量（ワールドの長さ。Float3）だけ動かします。陰影（Unlit・DefaultLit・Substrate）に依らず使えます。波・旗のはためき・草のなびき・布の揺れ・地形の変形など、どれも同じ仕組みです。

- **頂点シェーダーで計算します**: つないだマテリアルにだけ、専用の頂点シェーダーを作ります（グラフのうち、オフセットに要る命令だけが入ります）。つながなければ、これまでどおり標準の頂点シェーダーです。
- **頂点シェーダーでの入力**: `WorldPosition` は、**動かす前**の位置です（`LocalPosition`・`WorldNormal`・`LocalNormal`・`Uv`・`VertexColor`・`Time`・パラメーター・数の計算・`Noise3D` も使えます）。画素シェーダーでは、`WorldPosition`・`WorldNormal` は、動かしたあとの値です。
- **使えないノード**（コンパイルのエラー）: 画像（`TextureSample` など）・`OpaqueThickness`・`Noise3DNormal`・`WorldTangent`・`WorldBitangent`。どれも、画素シェーダーにしかない情報（画像・深度の画像・画素の大きさ）を使います。色の側で使うのは、かまいません。
- **`Noise3D`**: 頂点シェーダーには画素の大きさが無いので、細部を弱めない値です（画素シェーダーの `Noise3D` は、画素より細かい模様を平均へ近づけます）。
- **法線は自動**: 動かしたあとの面の法線を、面に沿う 2 つの向きへ、局所の長さ `NMaterialVertexStage::NormalStep`（0.01）だけずらした点も動かして、その差の外積で求めます（中心差分。波の式を知らないグラフでも、陰影が正しくなります）。接線はメッシュの `Tangent` を使い、無ければ法線から作ります。`Uv` を使うオフセットは、ずらした点でも同じ `Uv` として計算します（UV に沿った変化は、法線に入りません）。
- **頂点の細かさ**: 動くのは頂点だけです。細かい波には、細かいメッシュが要ります（頂点の間隔は、いちばん短い波長の 1/4 以下が目安。GPU Gems 1 章）。画素より細かい揺れは、法線（`Noise3DNormal` など）で足します。
- **CPU で同じ計算**: `NMaterialEval::DisplaceVertex( Program, Context, 局所の位置, 局所の法線, 局所の接線, 位置, 法線 )` が、頂点シェーダーと同じ位置と法線を返します（その点の波の高さを調べる・浮かぶ物を置く・検査）。
- **未対応**: 影のマップ（`CMaterialShadowMap`）と、深度の画像（`CMaterialSceneDepth`）のパスは、標準の頂点シェーダーで描きます（動かした形は、影と深度に入りません）。

```cpp
// 高さ = Height * sin( x * Frequency )。上へだけ動かす（WorldPosition は、頂点シェーダーでは、動かす前の位置）
FMaterialGraph& G = Definition.Graph;
const int32 X = G.AddNode( EMaterialNodeKind::Mask, "x" );
G.Connect( X, 0, G.AddNode( EMaterialNodeKind::WorldPosition ) );
const int32 Phase = G.AddNode( EMaterialNodeKind::Multiply );
G.Connect( Phase, 0, X );
G.Connect( Phase, 1, G.AddNode( EMaterialNodeKind::ScalarParameter, "Frequency", FVector4( 0.8f, 0.0f, 0.0f, 0.0f ) ) );
const int32 Wave = G.AddNode( EMaterialNodeKind::Sin );
G.Connect( Wave, 0, Phase );
const int32 Lift = G.AddNode( EMaterialNodeKind::Multiply );
G.Connect( Lift, 0, Wave );
G.Connect( Lift, 1, G.AddNode( EMaterialNodeKind::ScalarParameter, "Height", FVector4( 0.3f, 0.0f, 0.0f, 0.0f ) ) );
const int32 Zero = G.AddNode( EMaterialNodeKind::Constant );
const int32 Offset = G.AddNode( EMaterialNodeKind::Append );
G.Connect( Offset, 0, Zero );
G.Connect( Offset, 1, Lift );
G.Connect( Offset, 2, Zero );
G.SetOutput( "WorldPositionOffset", Offset );   // Float3（ワールドの長さ）
```

検査: `AssetSelfTestMaterial.cpp` の `TestWorldPositionOffset`（ピン・つながないマテリアルは標準のまま・頂点シェーダーにはオフセットの命令だけ・使えないノードのエラー・CPU の位置と法線が、正弦波の解析的な値に一致。拡大・平行移動した個体でも）と、`SubstrateIntegrationMain`（生成した頂点シェーダーが、D3DCompile でコンパイルでき、b4・b5・b6 を読み、DX12 のパイプラインになる。既定の GPU と WARP）。

## 進む波（`TravelingWaves`）

進む波の和（6 本）を、動かす量（Float3。ワールドの長さ）として返すノードです。`WorldPositionOffset` へつなげば、頂点が波で動きます（法線は自動）。色や模様にも使えます。水面に限らず、旗のはためき・草のなびき・布の揺れにも、同じノードを使います（上の向き `Up` を変える）。`Position`・`Time` をつながなければ、面の位置（Surface。ほかのドメインは UV）と時刻を使うので、置いて出力へつなぐだけで、波が立ちます。

|ピン|既定|意味|
|---|---|---|
|`Position`|（面の位置）|波を計算する位置（ワールド。頂点シェーダーでは、動かす前の位置）|
|`Time`|（時刻）|秒|
|`Amplitude`|0.25|いちばん長い波の振幅（メートル）。0 なら、まったく動かない|
|`Wavelength`|10|いちばん長い波の波長（メートル）。波 i は `Wavelength * 0.7^i`、振幅も `0.7^i`（振幅と波長の比は一定。GPU Gems 1 章）|
|`Steepness`|0.5|横の動き。0 は上下だけ（正弦波）、1 は深い水の Gerstner 波（水の粒が、振幅と同じ半径の円を描き、山がとがって谷が広い）。面が折り重ならないよう、`Steepness * Σ k A <= 1` で抑える|
|`Direction`|0|進む向き（度）。`Up` が +Y のとき、0 度は +X、90 度は +Z|
|`Spread`|30|6 本の向きの広がり（度）|
|`Speed`|1|速さの倍率。1 は深い水の分散関係 `ω = sqrt( g k )`（g = 9.81。長さはメートル）。0 で止まる|
|`Spacing`|0|頂点の間隔（0 は使わない）。波長が間隔の 4 倍より短い波を弱め、2 倍以下で消す（粗い格子で、波が乱れない。GPU Gems 1 章）|
|`Up`|（+Y）|上の向き。波は `Up` に垂直な面を進み、高さは `Up` の向き|

式（波 i。`p` は位置を `Up` に垂直な面へ写した 2 次元の座標、`d_i` は向き、`φ_i = k_i d_i・p - ω_i t + 位相_i`）:

- 位置: `p + Σ q A_i d_i cos φ_i`（横）、`Σ A_i sin φ_i`（`Up` の向き）。`q = min( Steepness, 1 / Σ k_i A_i )`
- 折り重ならない理由: 横の写像のヤコビアンの最小の固有値は `1 - q Σ k_i A_i` 以上（各波が、大きさ `q k_i A_i` 以下の 1 次元の縮みしか足さない）
- GPU Gems の `Q_i = Q / ( ω_i A_i 波の数 )` は使わない（振幅を 0 にしても横に揺れる癖がある）。ここでの `Steepness = 1` は、物理の Gerstner 波（円の軌道）
- 法線: GPU Gems の式 12（各波の項の和）は、波が 1 本のときだけ厳密で、複数のときは、交差項を落とした近似（倍精度で測ると、1.4〜31 度ずれた）。頂点の法線は、動かした面の差分の外積（`WorldPositionOffset` の自動の法線）で求める

CPU は `NMaterialEval::TravelingWaves`（ゲームのコードで、波の高さを調べる・浮かぶ物を置くのにも使える。頂点ごとの位置と法線は `NMaterialEval::DisplaceVertex`）。検査: `MathAuditContract`（倍精度の基準と一致・折れ具合 10 でも折り重ならない・抑えを外すと折り重なる・振幅 0 は動かない・`Up` を変えても同じ形）、`AssetSelfTestMaterial.cpp` の `TestTravelingWavesNode`（既定のピン・HLSL の引数の並び・HLSL と C++ の表）、`RunDX12SampleImageTests.ps1`（サンプル `Water` の `--water-debug-waves`。動かした面の高さと法線を、DX12 と DxLib で撮り、同じ式から解析的に求めた値と比べる。最大の差: 高さ 1.2 段・法線 3.6 段（255 段中））。

## パラメーターを調整しやすくする（範囲・見出し・説明と、調整パネル）

パラメーターのノード（`ScalarParameter`・`VectorParameter`）は、調整する人への情報を持てます。

|情報|ノードの欄（.gxmaterial のキー）|使い道|
|---|---|---|
|見出し|`Group`（`"Group"`）|同じ見出しのパラメーターを、まとめて見せる|
|説明|`Description`（`"Description"`）|ツールチップ。単位や目安を書く（例: `Height of the longest wave (m)`）|
|範囲|`Range`（`"Range": [最小, 最大]`）|スライダーの範囲（数のパラメーター。最大が最小より大きいときだけ）|

コンパイルすると、パラメーターの置き場（`FMaterialProgram::Params` の `FMaterialParamSlot`）へ写ります（同じ名前のノードが複数あれば、最初に情報を持つもの）。エンジン組み込みのマテリアルは、`Tools/GenerateEngineMaterials.ps1` の `Set-ParameterInfo 名前 最小 最大 見出し 説明` で付けます。

- **マテリアルエディタ**: 見出しごとに区切って並べ、範囲があればスライダー、説明はツールチップで出します（エディタの使い勝手の改善は、後のタスク: `ROADMAP.md`）。
- **調整パネル（`CUIMaterialParameterPanel`）**: どのマテリアル（インスタンスでよい）にも使える UI の部品です。範囲を持つ数のパラメーターを、見出しごとに「名前と値」の行とスライダーで並べ、スライダーを動かすと、そのマテリアルの値を変えます（`SetScalar`）。並べるものと範囲は、マテリアルの側で決まるので、ゲームの設定画面・デバッグ用のパネル・サンプルで、同じ部品を使えます。

```cpp
TSharedPtr<CUIMaterialParameterPanel> Panel = MakeShared<CUIMaterialParameterPanel>();
const TArray<FString> GroupOrder = { "Vertex waves", "Ripples" };      // 先に出す見出し（任意。残りは、マテリアルで最初に現れた順）
Panel->Build( WaterInstance, Style.Slider, Font, 300.0f, GroupOrder );  // 作り直すときも Build。外から値を変えたら Refresh
ScrollBox->AddChild( Panel );
```

サンプル `Water` は、P で、湖の水のパラメーター（25 個）を、このパネルで動かせます。検査: `AssetSelfTestMaterial.cpp` の `TestParameterPanel`（ファイルの読み書きで残る・コンパイルで写る・範囲のあるものだけが見出しごとに並ぶ・スライダーが値を変えて範囲で止まる・`Refresh`・見出しの順）。

## コンパイルと診断

`NMaterialCompiler::Compile` が、型の検査・ドメインの検査・輪の検出・出力の検査・パラメーターと画像の置き場の割り当てをして、中間表現（`FMaterialProgram`）を作ります。問題は、止まらずにすべて `Diagnostics`（重さ: Info・Warning・Error。問題のあるノードの番号つき。エディタが、そのノードへジャンプできる）に入ります。Error が 1 つでもあれば、`bValid` は false です。

バックエンドの能力は `FMaterialCapabilities`（ピクセルシェーダーの有無・深度を読めるか・Substrate をフルに評価できるか・画像とパラメーターの数の上限）で宣言します。足りない機能は、簡略版へ落とし、Info の診断で知らせます（例: `bFullSubstrate` が false のバックエンドでは、Substrate は拡散・鏡面・発光・クリアコートの近似で、`Subsurface`・`Anisotropy`・`ThinFilm` は無視）。既定（DxLib 相当）は、Substrate をフルに評価します。

## Substrate 風の万能モデル

陰影を `Substrate` にした Surface のマテリアルは、**層（スラブ）**を出力します。層 1 つ（`SubstrateSlab`）が、表面の性質のすべてを持ち、`SubstrateMix` で、2 つの層を横に並べて混ぜ、`SubstrateLayer` で、縦に重ねられます。

|ピン|意味|
|---|---|
|`DiffuseColor`|色（非金属では、拡散の色。金属では、鏡面の色）|
|`F0`|正面から見たときの、鏡面の反射の色（非金属。既定は 4%）|
|`Roughness`・`Metallic`|粗さ（0 = 鏡、1 = つや消し）・金属か（0〜1）|
|`Emissive`・`Opacity`|発光（そのまま足される）・不透明度|
|`ClearCoat`・`ClearCoatRoughness`|上に重ねる、透明な塗膜の強さと、その粗さ|
|`Subsurface`|光が中へ回り込む色（ろう・肌・葉）。影の境目がやわらぎ、逆光で透ける|
|`Anisotropy`|光沢の伸び（-1〜1）。正なら、接線（UV の U）の向きに伸び、負なら、V の向きに伸びる（磨いた金属・髪）|
|`ThinFilm`|薄い膜の干渉の色（0〜1）。見る角度で、色相が変わる（真珠・シャボン玉・油膜）|
|`Normal`|この層の法線（ワールドの向き。`NormalMap` ノードの出力をつなぐ）。つながなければ、面の法線。層ごとに別の法線にできる（でこぼこの下地に、平らな塗膜、など）|

- **フルの評価**（既定。`FMaterialCapabilities::bFullSubstrate`）: 鏡面は GGX のマイクロファセット（フレネル・異方性の分布・遮蔽）。拡散は、鏡面が反射した残り。クリアコートは、もう 1 枚の鏡面で、下の層を、反射した分だけ暗くします。鏡面には、上（+Y）が明るく、下が暗い、ぼんやりした映り込みが入ります（金属が、真っ黒にならない）。
- **層を混ぜる**（`SubstrateMix`）: フルの評価では、値を混ぜずに、**層ごとに陰影を計算してから、重み（`Mix`。0〜1 に収める）で足します**。金属と、さび（非金属）を混ぜても、境目が「半分だけ金属」の、ありえない材質になりません。いちどに計算する層は、4 つまでです（`NMaterialSubstrate::MaxSlabs`）。それより多く混ぜると、その `SubstrateMix` の、それぞれの入力の下を、値を混ぜた 1 つの層にまとめ、Info の診断で知らせます。
- **層を重ねる**（`SubstrateLayer`。`Top`・`Bottom`・`Transmittance`・`Coverage`）: 上の層（`Top`）の下に、下の層（`Bottom`）が透けて見えます。下の層は、**上の層が反射しなかった光**（斜めから見るほど、少ない。金属は、通さない）**に、通り抜ける色（`Transmittance`。白 = 無色透明、色つき = 色ガラス・色つきのニス、黒 = 通さない）を掛けた分**だけ見えます。上の層の中で散らばる光（拡散・サブサーフェス）は、下へ抜ける分だけ減ります（光が増えない）。`Coverage`（0〜1）は、上の層が覆っている割合です（水たまり・はげた塗装・ほこり）。重ねたものを、さらに重ねたり、混ぜたりできます（合わせて 4 層まで。超えたら、その入力の下を 1 つの層にまとめ、Info で知らせます）。
- **法線マップ**（`NormalMap`。`Color`・`Strength`）: 法線マップの色（0〜1。DirectX の形式: 赤は U の向き、緑は V の向き、青は面の外向き）を、ワールドの法線にします。画像なら `TextureSample` の色を、手続きなら、ノイズなどから作った色をつなぎます。OpenGL の形式（緑が逆）の画像は、緑を `OneMinus` で反転してからつなぎます。接線と従接線は、画素ごとに、位置と UV の変化から作るので、メッシュに接線が無くても使えます（`WorldTangent`・`WorldBitangent` ノードでも読めます）。
- **簡略版**（`bFullSubstrate` が false のバックエンド）: 拡散・鏡面（Blinn-Phong 風）・発光・クリアコートの近似。`Subsurface`・`Anisotropy`・`ThinFilm` は無視し、つないでいれば、Info の診断で知らせます。`SubstrateMix` と `SubstrateLayer` は、値を混ぜた 1 つの層になります（透き通った上の層は、クリアコートになる）。光は、平行光の向きだけを使います（色・点光源・環境マップ・影は、無し）。
- **DefaultLit**: フルの評価のバックエンドでは、DefaultLit のマテリアルも、この計算の、層 1 つ（`F0` は `Specular` の 8%）として描きます。光・影・映り込みが、どのマテリアルでも揃います。
- **計算の置き場**: `Library/Framework/Material/MaterialSubstrate.h`。同じ計算を、C++（`NMaterialSubstrate::ShadeSlab`）と、HLSL の関数（`GetHlslFunctions`。`SubstrateShadeSlab`）の両方で持ちます。HLSL の関数は、定数バッファもレジスタも使わない、ただの関数なので、どのバックエンドでも、同じ文字列を使えます。検査が、本物の画面の画素と、C++ の結果を比べています（片方を変えたら、もう片方も変えます）。
- **新しいバックエンドを足すとき**: フルに評価できるなら、`CMaterialSubsystem::SetCapabilities` で `bFullSubstrate` を true のままにし、生成された HLSL（`CMaterial::GetHlsl`。環境マップ・影を読む版は `GetHlsl( Features )`）を、そのまま使います。できないなら false にすると、簡略版の HLSL が生成されます。場面の定数（`cbScene`）の並びは `MaterialSceneConstants.h`、画像を置く段は `NMaterialHlsl::GetEnvironmentRegister`・`GetShadowRegister` です。

```cpp
// CPU で、Substrate のマテリアルの色を計算する（検査や、ピクセルシェーダーの無いバックエンド用）
TArray<FVector4> Values;
Material->EvaluateCpu( Input, Values );
TArray<FSubstrateSlab> Slabs;
NMaterialSubstrate::ReadSlabs( Material->GetProgram(), Values, Slabs );
FSubstrateGeometry Geometry;   // Normal・Tangent・ToLight・ToCamera・Position
const FSubstrateLighting Lighting = Scene.MakeSubstrateLighting();   // 場面の光（FMaterialSceneState）と同じもの。影の中なら、Lighting.Shadow を 0 に
const FVector3 Color = NMaterialSubstrate::Shade( Slabs, Geometry, Material->GetProgram().bFullSubstrate, nullptr, Lighting );
```

## 場面の光（`FMaterialSceneState`）

光を計算する Surface のマテリアル（DefaultLit・Substrate）は、`BeginSurface` に渡す場面の状態から、光を受けます。

|項目|意味|
|---|---|
|`LightDirection`・`LightColor`|平行光（太陽）が進む向きと、色 x 強さ（既定は、白の 0.85）|
|`PointLights`・`NumPointLights`|点光源（4 つまで。`FSubstratePointLight`: 位置・色 x 強さ・半径）。光は、半径で 0 になるように、なめらかに弱まる|
|`SkyColor`・`GroundColor`・`AmbientColor`|環境マップが無いときの環境。鏡面には、上（+Y）が空の色、下が地面の色の、ぼんやりした映り込み。粗い面と拡散は、`AmbientColor`|
|`EnvironmentMap`・`EnvironmentIntensity`|環境マップ（`CMaterialEnvironmentMap`）と、明るさの倍率。あれば、上の 3 つの色の代わりに、これが映り込み、まわりからの光にもなる|
|`ShadowMap`|平行光の影（`CMaterialShadowMap`）。無ければ、影は落ちない|

```cpp
// 読み込みのとき（メインスレッド）
TSharedPtr<CMaterialEnvironmentMap> Environment = CMaterialEnvironmentMap::Load( *Assets, "Engine:/Environments/Sky.png" );
TSharedPtr<CMaterialShadowMap> Shadow = CMaterialShadowMap::Create( *Assets, "SceneShadow", 2048 );
FMaterialHlslFeatures Features;
Features.bEnvironmentMap = true;
Features.bShadowMap = true;
Material->PrepareShaders( Features );   // 環境マップ・影を読む版のシェーダーを、先に作っておく

// 毎フレーム（オブジェクトの Draw の中で）: ① 影を落とす形を、影のマップへ描く
Shadow->SetLight( Scene.LightDirection, Center, Radius );   // 影を落とす範囲（中心と半径）
if ( Shadow->Begin( Draw ) )
{
    Shadow->DrawMesh( Draw, Vertices, NumVertices, Indices, NumIndices, World );
    Shadow->End( Draw );
}
// ② 場面を描く
Scene.EnvironmentMap = Environment;
Scene.ShadowMap = Shadow;
Scene.NumPointLights = 1;
Scene.PointLights[0].Position = FVector3( 0.0f, 3.0f, 0.0f );
Material->BeginSurface( Draw, Scene );
```

- **環境マップ**: 横長の全周の絵（正距円筒図法。幅が高さの 2 倍。上端が真上、絵の中央が +Z の向き）から作ります。作るときに、粗さごとにぼかした絵を用意するので（`FSubstrateEnvironment`。CPU だけで作れる）、粗い面には、ぼけた映り込みが出ます。いちばんぼかした絵は、まわりからの光（拡散）になります。色は 0〜1（8 ビット）で、明るさは `EnvironmentIntensity` で調整します。組み込みの空は `Engine:/Environments/Sky.png` です。
- **影**: 光から見た深度を、画像（影のマップ）に描いておき、マテリアルが、それと比べます。境目は、まわりの画素をならして、ぼかします。影を落とす範囲（中心から半径の球）の外には、影が落ちません。範囲が広いほど、影は粗くなります。面に縞が出るときは `DepthBias`・`NormalOffsetTexels` を大きくします。DxLib の影（`CShadowMap`）とは別の仕組みで、マテリアルのシェーダーだけで完結します。
- **スレッド**: 環境マップ・影を読む版のシェーダーは、メインスレッドでしか作れません。`BeginSurface` は、メインスレッドなら自分で作りますが、ほかのスレッドで記録する描画（描画システムが、オブジェクトの `Draw` を並列に記録するとき）では、作ってあるものだけを使います。先に `PrepareShaders( Features )` を呼んでおいてください（作っていなければ、その画像を使わずに描きます）。
- **制限**: 影は平行光に対応します。環境マップは場面に1つです。

### 切り抜き材質が落とす影

Surfaceグラフで `SurfaceBlend = Masked` を指定した材質は、ゲームスレッドで `Material->PrepareMaskedShadowShader()` を呼んでおくと、`Begin` と `End` の間で `Shadow->DrawMaskedMesh( Draw, *Material, Scene, Vertices, NumVertices, Indices, NumIndices, World, Tint )` を使えます。色パスと同じパラメーター、画像、時刻、カメラ位置、頂点色を渡します。影の描画では光の射影を使い、不透明度が `OpacityCutoff` 以下の画素は色・深度の両方を保ちます。`DrawMesh` では全形状が影を落とします。

影用シェーダーは材質の版ごとに所有し、インスタンスで共有します。記録から再生までは材質・画像・影マップを保持してください。ワーカーで記録する場合は、新しいシェーダーの準備やパラメーターの変更を並行させず、パラメーターコレクションの参照先も読み取りだけで使います。HLSL直指定の材質と、半透明の透過率を使う影は対象外です。

## 動かす（`CMaterial`）

```cpp
TSharedPtr<CMaterial> Material = CMaterial::Create( Definition );     // コンパイルまで行う
if ( !Material->IsValid() ) { /* Material->GetDiagnostics() */ }
Material->SetVector( "Tint", FVector4( 0.0f, 1.0f, 0.0f, 1.0f ) );

// UI・Particle: 矩形に描く
Material->DrawRect( Draw, X, Y, Width, Height, FColor32( 255, 255, 255, 255 ), FrameState );
// Particle: ワールドの四角形（粒子）を描く。先に、メインスレッドで PrepareShaders を呼んでおく
if ( Material->BeginParticles( Draw, FrameState ) )
{
    Material->DrawParticleQuad( Draw, Quad, ParticleState );   // FDrawQuad3DData（位置・大きさ・向き・色）と、粒子ごとの数（FMaterialParticleState。省ける）。何度でも
    Material->EndParticles( Draw );
}
// PostProcess: シーンの絵（と深度）を読んで、矩形に描く
Material->DrawPostProcess( Draw, X, Y, Width, Height, SceneImage, DepthImage, FrameState );
// Surface: 標準の頂点シェーダーで、メッシュ（FShaderVertex3D）を描く。SceneState は、カメラと光（上の「場面の光」）
Material->BeginSurface( Draw, SceneState );
Material->DrawSurfaceMesh( Draw, Vertices, NumVertices, Indices, NumIndices, World, Tint );   // 1 つの命令に収まらない大きなメッシュ（頂点 2,600 個ほど以上）は、分けて描く（NShaderMeshSplit）
Material->EndSurface( Draw );
```

- シェーダーは、最初に描くとき（または `PrepareShaders`）に、実行のときにコンパイルします（メインスレッドだけ）。失敗したら、描かず false を返し、理由が `GetDiagnostics()` に足されます。ピクセルシェーダーを実行できないバックエンド（`bPixelShaders` が false）では、描きません。
- `EvaluateCpu` は、GPU を使わずに、同じ計算を CPU で行います（テストと、エディタのノードのプレビュー用）。
- `Reload( 新しい定義 )` は、同じ名前・型のパラメーターの値を引き継いで作り直します（ホットリロード）。マテリアルを使っているブラシなどは、そのまま使えます。
- **インスタンス**: `CMaterial::CreateInstance( 親 )` は、親のコンパイル結果を共有して、パラメーターだけを上書きします（コンパイルし直さない）。上書きしていない値は、親に従います。`ResetParameter`・`ClearOverrides`・`IsOverridden`。
- **パラメーターコレクション**（`CMaterialParameterCollection`）: 名前つきの値（数・ベクトル・色）を、複数のマテリアルで共有します。`ParameterCollectionScalar` / `ParameterCollectionVector` ノード（コレクションの名前と値の名前）で読み、1 か所を変えると、読んでいるすべてのマテリアルに反映されます（天候・時間帯・ダメージの赤み・UI のテーマ色）。`Material->BindParameterCollection( Collection )`、または `CMaterialSubsystem::GetParameterCollection( "Weather" )`（名前で自動で結ばれる）。MVVM の `TObservable` の `OnChanged` から `SetScalar` を呼べば、ビューモデルで画面の見た目を動かせます。

## ポストプロセスのチェーン（`CPostProcessStack`）

```cpp
CPostProcessStack Stack;
Stack.Add( Vignette );
Stack.Add( Grayscale, 0.6f );     // 強さ: マテリアルに Intensity という数のパラメーターがあれば、その値になる
if ( !Stack.Record( Draw, Assets, Scene, Depth, 640, 360, 0.0f, 0.0f, 640.0f, 360.0f, FrameState ) ) { /* パスが無い: シーンを、そのまま描く */ }
```

順番・有効 / 無効・強さを持ち、途中の結果は、スタックが持つ 2 枚の作業用の描画先に、交互に描きます。適用先は、描画先・画面・UI の RenderTarget の部品の中身など、どこにでも（描く矩形を決める）。

## UI のブラシ

```cpp
Button->SetStyle( ... );                                                // ブラシの Normal などに
FUIBrush Glow = FUIBrush::MakeMaterial( GlowMaterial );                 // UI ドメインのマテリアル。色（Color）は、出力に掛ける
```

マテリアルの入力 `HoverAmount`・`PressAmount`・`Value01`・`Enabled` は、このブラシを描く**部品の状態**です（`CUIWidget::PaintRecursive` が決める。スライダー・プログレスバー・チェックボックスは、自分の値を `Value01` に）。時間は、`CMaterialSubsystem` の時間です。

## 標準見た目の 3D の区間（R7）

生成するピクセルシェーダーは、本体を `MatEvaluatePixel` にまとめ、`main` は `MatSceneOutput( MatEvaluatePixel( i ) )` を返します（切り抜き材質は `MatSceneOutput( MatMaskedOutput( … ) )`）。Surface・Particle の材質は、`CShader::CompileWithSceneLinearVariant` で、`SCENE_LINEAR_OUTPUT` を定義した「区間用の版」も作ります。DX12 の標準見た目（`--dx12-look=standard`）では、その版で 3D の区間（線形の光の HDR。[R7_COLOR_SPACE.md](R7_COLOR_SPACE.md)）へ描き、半透明は線形の光で混ざり、明るい色はトーンマップされます。段階 B2b から、区間用の版は、材質の計算を線形の光で行います: 色の出力（`BaseColor`・`Emissive`・`Subsurface`、粒子の `Color`）・光の色（平行光・点光源・空・地面・環境光）・環境マップ・頂点の色（粒子）を、`MAT_COLOR`（`Helpers.hlsli`）で線形の光へ直してから、陰影を計算します（`F0`・粗さ・金属・不透明度・法線などの値は、そのまま）。グラフの中の計算（色の混ぜ合わせなど）は、sRGB の値のまま行います（色の出力の手前で直す）。`MatSceneOutput` は、計算した色をそのまま書きます。HLSL を直に書いた材質（`CustomHlsl`）・UI・ポスト処理の材質は、版を作らず、従来どおり描きます（3D の区間は、その前で閉じます）。

## HLSL の直指定

グラフを使わずに、ピクセルシェーダーを直に書けます（バックエンド別の出口。移植性は、書いた人の責任）。`CustomHlsl` に、`main` を書きます。cbuffer・入力の構造体・補助関数（`MatNoise`・`MatLinearDepth`・`MatMod`）は、システムが、先頭に置きます（ドメインごとの決まりは `Library/Framework/Material/MaterialHlsl.h`）。パラメーターは、宣言の順に `g_Params[0]`、`g_Params[1]` ...（Float〜Float4 は、どれも 4 つ組 1 つ）、画像は、宣言の順に `t0` から（PostProcess は、`t0` がシーン）です。

## ファイル

|拡張子|内容|
|---|---|
|`.gxmaterial`|マテリアルの定義（JSON。`Format`・`Version`・`Name`・`Domain`・`Shading`・`Nodes`・`Outputs`、または `CustomHlsl` と `Parameters`）|
|`.gxmaterialinstance`|インスタンス（`Parent` のパスと、`Overrides`: 数 = Float / 配列 = Float2〜4 / 文字列 = 画像のパス）|
|`.gxmaterialparametercollection`|パラメーターコレクション（`Name` と `Parameters`: 数か、数の配列）|

`CMaterialSubsystem`（`GetAppSubsystem<CMaterialSubsystem>()`）が、パスで読み込んでキャッシュし（`LoadMaterial`・`LoadParameterCollection`）、時間とコレクションの名前の表を持ちます。**ホットリロード**: 既定で半秒ごとに、読み込んだファイルの中身を調べ、変わっていれば、同じ `CMaterial` を作り直します。壊れた中身へ書き換えられたら、古い見た目のまま（ログに理由）、同じ壊れた中身は、繰り返し試しません。

## エンジン組み込みのマテリアル（`EngineContent/Materials`）

`Tools/GenerateEngineMaterials.ps1` が書き出します（手で書き換えず、スクリプトを直して、書き出し直す）。

|パス（`Engine:/Materials/...`）|内容|
|---|---|
|`UI/GlowButton`|ホバーで光り、ゆっくり脈打ち、押すと暗くなる（`Base`・`Glow`・`PulseSpeed`・`PulseAmount`）|
|`UI/Shimmer`|光の帯が横へ流れる（`Base`・`Highlight`・`Speed`・`Width`）|
|`PostProcess/Vignette`|周りを暗くする（`Strength`・`Intensity`）|
|`PostProcess/Grayscale`|白黒（`Intensity`）|
|`PostProcess/Pixelate`|モザイク（`Blocks`・`Intensity`）|
|`Surface/Checker`|市松模様（DefaultLit。`ColorA`・`ColorB`・`Count`）|
|`Surface/Marble`|ノイズの大理石（DefaultLit。`Light`・`Dark`・`Scale`）|
|`Surface/RimGlow`|縁が光る（Unlit。`Color`・`Exponent`）|
|`Surface/CarPaint`|赤い塗装 + クリアコート（Substrate。`Paint`・`Roughness`・`ClearCoat`・`ClearCoatRoughness`）|
|`Surface/BrushedMetal`|一方向に磨いた金属。光沢が伸びる（Substrate。`Metal`・`Roughness`・`Metallic`・`Anisotropy`）|
|`Surface/Pearl`|真珠。見る角度で色が変わる（Substrate。`Base`・`Roughness`・`ThinFilm`）|
|`Surface/Wax`|ろう。光が回り込む（Substrate。`Base`・`Scatter`・`Roughness`）|
|`Surface/RustedMetal`|さびた金属。局所3次元ノイズで金属と腐食域を混ぜ、腐食域には CC0 素材 Metal041C の色・粗さ・金属度・法線画像を局所座標の三方向から投影する。`RustTextureScale` は画像の密度、`RustBumpStrength` と `RustGrainStrength` は凹凸、`RustEdgeDetailStrength` は腐食境界の細部の強さを調整する（Substrate。`Metal`・`Rust`・`MetalRoughness`・`Scale`・`Amount`）|
|`Surface/CandyPaint`|キャンディ塗装。金属の上に、色のついた透明な層を重ねる（Substrate の `SubstrateLayer`。`Metal`・`MetalRoughness`・`Tint`・`CoatRoughness`・`Coverage`）|
|`Surface/HammeredMetal`|槌目の金属。局所3次元ノイズの勾配から、凹凸の法線を作る（Substrate。`Metal`・`Roughness`・`Scale`・`Strength`）|

## プレビュー用のメッシュ

`NMaterialPreview::MakeSphere` / `MakeCube` / `MakePlane` が、`FShaderVertex3D` とインデックス（`uint16`）のメッシュを返します（半径 1、UV は 0〜1、法線は外向き）。`DrawSurfaceMesh` に渡せます。

## マテリアルエディタ（`Editor.exe` の Material editor）

ノードのグラフを、見ながら作って、保存できます（`Library/DebugUI/Material`。`Editor.exe --tool=material`、`--material=Engine:/Materials/Surface/Marble.gxmaterial` で、開いて始められます）。

- 中央: グラフ。ノードはドラッグで動かし、右の出力のピンから、別のノードの左の入力のピンへドラッグでつなぎます（つないだ入力のピンを押すと、線を外して、つなぎ直せます）。右端の「Result」が、ドメインごとの出力のピン（Surface なら BaseColor・Roughness など）です。右クリック（または左の一覧）でノードを足し（検索つき。使えないドメインのノードは出しません）、Delete で消します。出力のピンから引いた線を空いた所で放すと、つなげるノードの一覧が開き、選んだノードへそのままつながります。左の一覧から足したノードは、選んだノードの右隣の、ほかのノードと重ならない位置に置きます。背景のドラッグでパン、ホイールでズームです。「全体を表示」ボタンか A で全体を、F で選んだノードを表示します（ノードの位置は変えません）。Ctrl+S で、開いているファイルに保存します。
- 複数のノード: Ctrl か Shift を押しながらのクリックで選択に足し引きし、Shift を押しながらの背景のドラッグで囲んで選びます。Ctrl+A ですべて選びます。選んだノードは、まとめて動かす・消す・コピーすることができます。
- 元に戻す: Ctrl+Z で戻し、Ctrl+Y（または Ctrl+Shift+Z）でやり直します。1 回のドラッグや文字の入力は、1 回で戻ります。保存したときと同じ内容まで戻すと、未保存の印も消えます。右の「パラメーター」で変えたプレビューの値は、マテリアルの変更ではないので対象外です。
- コピー: Ctrl+C・Ctrl+X・Ctrl+V・Ctrl+D で、コピー・切り取り・貼り付け・複製をします（ノードの右クリックからも選べます）。別のマテリアルへも貼り付けられます。一緒に選んだノードどうしの線だけを保ちます。名前は変えないので、同じマテリアルに貼り付けたパラメーターは、元と同じ 1 つのパラメーターになります。
- ピンと線の色: 値の型を表します（Float は緑、Float2 は水色、Float3 は黄、Float4 は桃色、Slab は紫。灰色のピンは、数でもベクトルでも受けます）。線を引いている間は、つなげないピンが薄くなり、重ねると理由が出ます。つなげないピンで放しても、線はつながりません。つなげないのは、Slab とほかの型の間、成分が足りないベクトル、輪になる線です。色分けの型の規則（`MaterialLink.cpp`）は、コンパイラーの `MaterialGraphCompilerNodes.cpp` と揃えます。
- ノードの説明: 左の一覧でマウスを重ねるか、ノードを選ぶと、そのノードの説明が出ます。ピンにマウスを重ねると、ピンの意味が出ます。日本語表示では、英語の名前の横に日本語の名前が並び、検索はどちらの名前でもできます。ファイルに保存する名前は英語のままです。
- 画像: 画像ノードの「既定の画像」は、縮小表示つきの一覧から選ぶか、コンテンツブラウザーからドロップします。一覧にはエンジン組み込みの画像も出ます。一覧に無いパスは、一覧の検索欄に書いて使えます。選んだ画像はプレビューに出ます。同じ欄を、エフェクトエディタとワールドエディタの画像でも使います（`Library/DebugUI/Common/TextureField.h`）。
- 左: ノードの一覧。下: 診断の一覧（押すと、そのノードへ移ります。エラーのノードは赤、警告は黄の枠になります）。
- 右: 上から順に、プレビュー（Surface は球・立方体・板をドラッグで回し、UI・Particle は矩形（後ろに市松模様）、PostProcess は決まった場面に掛けます）、選んだノードの設定（名前・値・成分の数・色・つないでいないピンの数）、パラメーター（プレビューの値を変えられます）です。プレビューの位置は、選ぶノードで変わりません。
- 変更するたびに、コンパイルし直して（`CMaterial::Reload`）、診断とプレビューを更新します。Arrange は、つながり方に合わせて、左から右へ並べ直します（位置の無いマテリアルは、開くときに並べます）。
- コンテンツブラウザとドロワーから `.gxmaterial` を作成し、ダブルクリックで編集できます。新規の材質は Surface / DefaultLit です。編集中の変更を残したまま別の材質を開こうとすると、保存を促します。
- 保存先には Assets からの相対パスを指定します。上書きできるのは現在の文書だけです。別名保存には未使用の名前を指定してください。`Engine:/` の組み込み素材は読み取り専用です。書き込みに失敗しても、元のファイルと編集中のグラフを保持します。
- ブラウザで材質を改名すると、`.gxmaterialinstance` の親の参照も更新します。アセットの参照検索では、材質とインスタンスが使う画像も対象になります。

## ワールドのメッシュに使う

[ビューポートと詳細欄へのドロップ](EDITOR_WORKSPACE.md#メッシュにマテリアルを適用する)に対応しています。指定するのは `.gxmaterial` または `.gxmaterialinstance` です。編集メッシュは `Mesh.Materials[i].MaterialAsset`、静的モデルは `Model.MaterialAssets[i]` にパスを保存します。元のファイルは共有し、上書きは対象の配置だけに保存します。複数アクターの選択と、同じアクターの「モデル」と「メッシュ」を詳細で Ctrl＋クリックして選ぶ操作に対応します。同じ番号のスロットに適用し、ビューポートで Shift を押してドロップすると各部品の全スロットに設定します。存在しない番号は追加しません。編集メッシュに材質が未設定の場合は、最初の割り当てで 0 番を作ります。

通常の Surface、不透明、切り抜き、半透明に対応します。半透明は `"SurfaceBlend": "Translucent"` を指定し、`Opacity` に 0（透明）から 1（不透明）までの値を渡します。`OpaqueThickness` や `GlassTransmission` を使う場合は `Translucent` が必須です。ドロップで不適合な素材を指定した場合は、変更前の割り当てと履歴が残ります。

エディターの主画面、カメラの小窓、プレイの各視点に `CMeshSurfacePass` を一つ作り、`RecordTranslucency` で半透明の面と看板を奥から手前へ合成します。距離はスロット内の頂点を囲む箱の中心（看板は基準点）を視線方向に投影して求めます。同じ奥行きでは登録順を保ちます。看板と一般の半透明はこの順で描きます。ガラスと水の重なりには、次の画素ごとの処理を追加します。粒子はこの合成の後に描きます。

DX12 のワールドでは、背景を読む面がある場合に [CSurfaceSceneCapture](../Library/Framework/Render/Scene/SurfaceSceneCapture.h) が入力を用意します。色補正が無効なときでも、ワールドに水やガラスがあれば深度付きの描画先を使います。深度を一度だけ前方距離に変換し、ガラスを描く直前には奥の半透明も含む色を別画像へ写します。ガラスと水が混在するか、ガラス同士が重なる場合、画素ごとに奥からガラスの距離を取り出します。直前の層と次の層の間にある水だけを描き、その結果を次のガラスに透過させます。最後にいちばん手前の水を描きます。深度画像は二枚を交互に使い、水底までの距離は別に保持します。

材質範囲を囲む箱の八隅を投影し、視野外のガラスを除きます。箱を奥端の遠い順に並べ、前方距離の範囲が重なるものを一つの群にまとめます。群どうしの隙間の中央で水の描画範囲を区切り、実際の頂点移動後の距離で画素を振り分けます。これにより、手前の群にガラスが存在しない画素でも水は一度だけ描かれます。

群ごとに画面を 16 × 9 に分け、各区画を覆う材質範囲から必要な層数を見積もります。片面は一層、両面は複数の板を含む場合に備えて二層と数えます。各配置がかかる区画の最大層数まで描いたら、その配置は以降の深度と色の描画から外します。四層を超えても処理を継続します。画像の枚数は増えませんが、多数の板が同じ位置で交差する場合は描画回数が増えます。ガラス内部から出る光は入口の計算に含むため、出口の裏面では二度目の吸収をかけません。

標準表示でガラスを重ねる場合は、表示用の背景を一度だけ線形に戻します。不透明面の深度を共有する RGBA16F の作業画像に水面とガラスを合成し、半透明が覆った画素だけを元の 3D 描画へ返します。層ごとの色の写しにも RGBA16F を使うので、露出やトーンマップが層数に応じて繰り返されません。元の不透明な背景には 8 ビットの表示用画像を経由するため、最初から HDR で描く専用サンプルと明部に差が出ます。互換表示と元から HDR の描画先にはこの作業画像を追加しません。

頂点を移動するガラスはその配置だけを中心距離の順に描きます。追加の画像の準備や命令の記録に失敗した場合も、途中の記録を取り消して中心距離による合成へ戻ります。見積もりを超えて折り重なる同一材質内の三角形や、ガラスと交差する看板・通常の半透明の順序は保証しません。

ガラスの表面では、反射方向を画面内で追跡できる部分を優先します。画面外は [CWorldReflectionCapture](../Library/Framework/Render/Scene/WorldReflectionCapture.h) がガラスの中心から六方向を撮影して補います。各面は 128 × 128 画素です。視点ごとに最大四地点を保持し、各ガラスには最寄りの撮影済み画像を使います。一フレームに一地点まで更新するため、最初の数フレームは画像を共有することがあります。位置や編集内容が変わらなくても 0.2 秒経過した地点から順に撮り直します。

反射方向は毎フレーム計算します。六面の透明度成分には、撮影地点から映り込む面までの実距離を保存します。[局所環境マップの視差補正](https://seblagarde.wordpress.com/2012/09/29/image-based-lighting-approaches-and-parallax-corrected-cubemap/) と [GPU Gems 3 の距離画像を使う反射](https://developer.nvidia.com/gpugems/gpugems3/part-iii-rendering/chapter-17-robust-multiple-specular-reflections-and-refractions) を参考に、実際の反射位置から伸ばした光線が届く点を撮影地点から見直します。カメラの後ろの物体や水面も反射に入ります。

隣接する四画素の実距離を撮影面の正面方向の深度に戻します。四点の深度がほぼ一定なら、撮影面に平行な板と光線の交点を使います。深度の幅が最大深度の 0.1 % から 0.3 % に広がるにつれて、四点それぞれの距離を半径とする球面との交点から求めた方向に戻します。六面の継ぎ目や撮影地点から大きく離れた位置では平面の延長を抑えます。距離がない遠景は元の方向を維持します。

ガラスに別のガラスが映る場合は、反射を二回まで計算します。まず撮影元の中心から 0.01 ワールド単位以内に中心があるガラスを除外します。ほかのガラスが見える方向は、不透明面の色と深度、半透明の描画順を保存します。六方向を撮り終えたところで、ガラスを含まない背景を一枚の画像にまとめて固定します。保存した方向にだけガラスと水面を重ね、映り込んだガラスの反射には固定した背景を使います。色ガラスを通る光の減衰や、不透明な壁による遮りも反射に反映します。

撮影用の色と深度は必要に応じて一面から六面まで増やし、全地点で再利用します。エディターとゲームは、ともに `CMeshSurfacePass::RecordReflections` のコールバックでカメラ、面の幅、撮影用の `CMeshSurfacePass&` を受け取ります。空と形状を記録し、半透明の合成は撮影側に任せます。形状の再走査や、反射の中からの再撮影は行いません。

別のガラスが映る地点は、[Layered Depth Images](https://www.microsoft.com/en-us/research/publication/layered-depth-images/) の一つの視線に複数の色と距離を持たせる考え方を使います。[UE の反射キャプチャ](https://dev.epicgames.com/documentation/en-us/unreal-engine/reflections-captures-in-unreal-engine) と同様に撮影した周囲の像を反射面へ投影します。ここではガラスを通った光とガラスで反射した光の投影方向を個別に補正します。明るさが逆転しても使う距離は切り替わりません。

1. 撮影面の色を合成した後だけ `FMaterialSceneState::bCaptureGlassReflection` を有効にします。透過の寄与を除いた同じ材質を一面分の作業画像に描き、撮影面の深度検査で手前の反射を残します。主画面や水底の深度は変更しません。
2. [WorldReflectionCapture.hlsl](../EngineContent/Shaders/Material/WorldReflectionCapture.hlsl) で、露出の適用前に反射光が合成色に占める割合を RGB ごとに求めます。この比率で表示変換後の色を分けるため、同じ方向で二つの色を足すと元の明るさになります。
3. 上段は透過光と奥の不透明面の距離、中段は反射光と手前のガラスの距離です。下段にはガラスを描く前の背景から透過光を引いた RGB と、ガラスの有無を記録します。ガラスのない方向では中段と下段をゼロにします。
4. [Phenomenological Transparency](https://research.nvidia.com/publication/2017-03_phenomenological-transparency) の色ごとに背景の減衰を扱う考え方を参考に、ここでは反射像の視差で板の縁をまたぐ部分を補正します。手前と奥の二方向で、ガラスが覆う割合を色と同じ範囲で求めます。板から外れた部分は下段の差を戻し、新たに覆われた部分は手前の位置で求めた減衰率を奥の色に掛けます。覆う割合が等しければ元の光量を保ちます。すりガラスではぼかしに使う各方向で距離を求め、反射光と透過光を重ねた後に平均します。中心方向だけで距離を決めると、中心が板の外に出た時点で別の方向に撮影時の輪郭が残るためです。

屈折と反射の交点を求めるときは、採用した画素の座標と深度を対で保持し、周囲の色を集める際の比較にも使います。内部反射で同じ方向の二段を読むときは、面の選択と補間の重みを共有します。距離が記録されていない方向では、六面の境界から十分離れている場合に限り、距離と一緒に取得した四隅の色を再利用します。距離がゼロでも光は残るため、黒に置き換えません。

材質が読む画像は一枚です。通常は 384 × 256、別のガラスが映る地点だけ 384 × 768 の RGBA16F を用意します。下段の追加分は地点ごとに 0.75 MiB です。一面分の作業画像は地点間で共有します。

一方向に保存する距離は手前のガラスと奥の不透明面の二つです。さらにその間にガラスや水面があっても独立した距離は保持しません。大きな屈折や、背景が黒く新たに覆われる部分の減衰率を測れない場合は近似が残ります。専用深度を使えない撮影ではほかのガラスを省きます。撮影地点から見えない物体、三回以上の反射、同じ撮影中心を共有するガラス同士の映り込みは再現しません。

画像検査は `Source/SelfTest/RunEditorViewportSmokeTests.ps1` にあります。`Test-WorldReflectionFilter` は画面外の板を通すと赤だけが弱くなることを調べます。`Test-WorldDoubleReflection` は二枚目の板を左右の片側にだけ置き、黒い壁で下半分を隠します。屈折率 2.5 の正面反射率は約 18.4 % で、二回の反射後は約 3.4 % です。互換表示の赤は 255 段階で約 9、壁の後ろは 0 になります。標準表示はカメラを左右にも動かし、手前の板の虚像の中心と左右端の誤差を画面幅の 0.2 % 以内（最低 2 画素の許容幅）に収めます。`Test-WorldReflectionParallax` では色ガラスの倍の距離にある発光面の両端と移動量を測り、遠景がガラスに貼り付く誤りを検出します。

`Test-WorldMixedReflection` は、同じ画素に重なる赤い反射像と青い透過像の両端を測り、カメラの移動に対して近い板が遠景の二倍動くことを検査します。`Test-WorldReflectionEdge` は逆に一様な青い背景を使い、反射の赤と透過による青の減衰が板の両端で一致し、カメラの移動に合わせて一緒に動くことを調べます。標準表示では sRGB を線形に戻し、板の内外の光量の中間を境界とします。左右とも赤と青の境界の差は 1 画素までです。`Test-WorldFrostedEdge` は粗さを 0.20 に上げ、ぼけの外側にもう一つ輪郭が出ていないか調べます。`Test-WorldGlassWall` は幅 36、高さ 20 の板を表裏から斜めに撮ります。球半径が 0 と 1.15 のときに画像が一致し、板を除いた対照と異なり、奥の八本の縞と空が残ることを確認します。

表面の鏡面反射と、球を通して見える背景の屈折は別の光路です。球の下側は主に下方を反射しますが、屈折した遠景は上下左右が逆になることがあります。反射の上下を一律に反転させると、この区別が崩れます。光路の式は [PBRT の鏡面反射と透過](https://www.pbr-book.org/4ed/Reflection_Models/Specular_Reflection_and_Transmission)、画面外の補完は [UE の反射キャプチャ](https://dev.epicgames.com/documentation/en-us/unreal-engine/reflections-captures-in-unreal-engine)、層ごとの深度比較は [Bavoil と Myers の透明面の合成](https://developer.download.nvidia.com/SDK/10.5/opengl/src/dual_depth_peeling/doc/DualDepthPeeling.pdf) を参照しています。

- `Engine:/Materials/Surface/Glass.gxmaterial` は初期状態では平行な板を想定しています。球に使うときはインスタンスの `SphereRadius` にワールド上の半径を指定します。板では `Thickness` を指定します。
- `Engine:/Materials/Surface/Water.gxmaterial` は不透明な底までの距離で色と透過率が変わります。波で形を変えるには、水面に十分な数の頂点が必要です。
- 読み取り可能な深度や必要な形式の画像を準備できない場合、元のメッシュの描画に戻ります。

## エフェクトの粒子に使う（Particle ドメイン）

`.gxeffect` のエミッターに `"MaterialAsset": "パス.gxmaterial"` と書くと、その四角形の粒子を、Particle ドメインのマテリアルで描きます。

```json
{
  "Name": "Flames",
  "MaterialAsset": "Engine:/Materials/Particle/Flame.gxmaterial",
  "Blend": "Add",
  "Rate": 10,
  "Size": { "Start": [0.7, 1.0], "End": 0.35 },
  "Color": { "Start": "#FFFFFF90", "End": "#FF906000" }
}
```

- 粒子の色（寿命に沿って変わる色と不透明度）は、マテリアルの出力（`Color`・`Opacity`）に掛かります。マテリアルの中で、もう一度掛ける必要はありません（`VertexColor` ノードでも読めます）。
- `TexCoord` は、四角形の左上が (0, 0)、右下が (1, 1) です。`Time` は、再生を始めてからの秒です（ループでも巻き戻りません）。
- 画像は、マテリアルの中のもの（`TextureSample`）を使います。エミッターの `Texture` は使いません。
- 向き（`Camera`・`CameraY`・`Fixed`）・大きさ・回転・ブレンドは、ふつうの粒子と同じです。奥行きの比べ方は、いまの描画の状態に従います。
- 四角形の粒子だけに使えます。帯・雷・メッシュ・コマ送りのエミッターに書くと、警告して無視します。
- マテリアルが読めない・Particle ドメインでない・シェーダーを使えない（ピクセルシェーダーの無いバックエンド）ときは、警告して、従来の描き方（画像の四角形）に戻ります。
- **粒子ごとの入力**（Particle ドメインだけ）: `ParticleLife`（寿命の位置。生まれたときが 0、消えるときが 1）・`ParticleAge`（生まれてからの秒）・`ParticleRandom`（粒子ごとに決まった、0〜1 のばらばらな数。消えるまで変わらない）・`ParticleSpeed`（速さ。ワールドの長さ / 秒。向きは読めません）。模様を粒子ごとにずらす・寿命で溶かす・速い粒子ほど明るくする、などに使います。矩形に描くとき（エディタのプレビュー・`DrawRect`）は、どれも 0 です。
- Effect Editor では、エミッターの **Material** で選びます（アセットのフォルダの `.gxmaterial` の一覧か、パスを直接。組み込みの炎・光の玉は、ボタンで入ります）。
- 組み込み: `Engine:/Materials/Particle/SoftGlow.gxmaterial`（やわらかい光の玉）・`Flame.gxmaterial`（上へ流れるノイズの炎）。見本は、サンプル `Effects` の **Material flame** です。
- 描く命令は `FDrawContext::ShaderQuad3D( 四角形, 4 つの数 )`（`Quad3D` と同じ向きの決め方の四角形を、決めてあるピクセルシェーダーで描く。4 つの数は、ピクセルシェーダーの `float4 : TEXCOORD1` に届く）です。自分のシェーダーでも使えます。

## これから

点光源の影、場所ごとの環境マップ（反射プローブ）、1 を超える明るさを持つ環境マップ（HDR）。

## Surfaceの不変値からの並列記録

CMaterial::CreateSurfaceSnapshotで定数と資源の参照をゲームスレッドで固定し、FMaterialSurfaceSnapshot::AddMeshからジョブごとの描画一覧へ記録できます。Surface定義で `SurfaceBlend` を指定すると、固定材質が不透明・切り抜き・半透明の描画状態と順序を選びます。切り抜きは `OpacityCutoff` を超えた画素を残します。元の材質のパラメーター変更やReloadは、確定済みの記録へ反映されません。詳細は [Surface材質の固定](R2_MATERIAL_SURFACE_SNAPSHOT.md) を参照してください。
