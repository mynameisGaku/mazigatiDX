# シェーダーの管理

製品が使う固定のシェーダーと共通の生成テンプレートは `EngineContent/Shaders` に置きます。PostEffects・Shaders・Deferred の実行時専用シェーダーは `EngineContent/SampleShaders/<サンプル名>/` に置きます。検査専用の HLSL は検査リポジトリ（`Source/SelfTest`）に置きます。材質グラフから命令や値ごとの式を組み立てる部分は、マテリアルコンパイラが担当します。

|場所|担当|
|---|---|
|`DX12/ForwardMesh.hlsl`|共有モデル・編集メッシュ・基本図形の変換、頂点／画素照明、UV、距離／高さフォグ|
|`DX12/LightModel.hlsli`|光の定数（`cbLight`、b6）と光の式（`LightSum`。DxLib と同じ式）。C++ が `ForwardMesh.hlsl` と `BuiltIn.hlsl` の前に置いてコンパイルする（`#line 1` で、エラーの行番号は元のファイルのまま）。標準見た目の 3D の区間の版（`SCENE_LINEAR_OUTPUT`）では、色を線形の光へ直して計算する。[R7 色空間](R7_COLOR_SPACE.md)|
|`DX12/SceneColor.hlsl`|標準見た目の 3D の区間の持ち上げと書き戻し（トーンマップ）。[R7 色空間](R7_COLOR_SPACE.md)|
|`DX12/Fxaa.hlsl`|輪郭補正の式を共有する。`SceneFxaaPS` は DX12 の標準描画で 3D の範囲だけを補正し、`FxaaPS` はサンプルが渡す画像を補正する。|
|`DX12/Geometry.hlsl`|同次座標の図形・画像・マスクと、反転などの合成|
|`DX12/BuiltIn.hlsl`|矩形・四角形、影、画像フィルターと混合、既存の画素照明、材質効果のエントリー|
|`DX12/DepthClear.hlsl`・`ColorClear.hlsl`・`CaptureClear.hlsl`|描画先・撮影先を塗る小さなシェーダー|
|`DxLib/EffectMaterial.hlsl`|DxLib の材質効果|
|`Material/*.hlsli`|材質の共通宣言、ノイズ、深度、表面の頂点、照明、影、Substrate の関数など10個のテンプレート|
|`ModelScene/ModelLighting.hlsli`・`ModelForward.hlsl`・`ModelDeferred.hlsl`|ゲームが記録した固定モデルの拡散・環境光。四方式で同じ照明関数を使い、クラスタ一覧は t4 に置く。|
|`Material/GlassTransmission.hlsli`|Substrate ガラスの透過光。線形 HDR の背景と深度を読み、屈折・吸収・粗さに応じた背景のぼけを計算する。|
|`Deferred/StaticModelInterface.hlsli`・`StaticModelVertex.hlsl`・`StaticModelGBuffer.hlsl`|固定モデルの不透明面と、材質の切り抜き判定を通った画素を G-buffer に書く。切り抜きの式は Forward と共有する。比較用の直接照明は `SampleShaders/Deferred/SampleForwardModel.hlsl`。|
|`Deferred/GBufferWrite.hlsli`・`GBufferRead.hlsli`|G-buffer へ書く（`PackGBuffer`）部品と、読んで深度から世界の位置を求める（`LoadGBuffer`・`ReconstructWorldPosition`）部品。[R3 G-buffer と Deferred 照明](R3_DEFERRED.md)|
|`LightCulling/TileLightBuild.hlsli`|クラスタごとの光の一覧を、GPU（ピクセルシェーダー）で作る部品（`BuildTileLightTexel`。`CTileLightGrid::Build` と同じ判定）。`CTileLightBuilder` が使う。[R4 ライトカリング](R4_LIGHT_CULLING.md)|
|`LightCulling/TileLightList.hlsli`|クラスタ（タイル x 奥行きの層）ごとの光の一覧（`CTileLightGrid::WriteImage` が詰めた 8 ビット RGBA の画像）を読む部品。[R4 ライトカリング](R4_LIGHT_CULLING.md)|

`Build/EngineShaders.targets` は C++ のコンパイル前に `Tools/GenerateEmbeddedShaders.ps1` を呼びます。Native C++ の `CustomBuildStep` に全シェーダーと生成器の入力、生成ヘッダーの出力を登録するため、Visual Studio の変更検出にも反映されます。生成器は構成ごとの `IntDir/EngineShaders/MazigatiEngineShaderSources.generated.h` へ文字列を出力します。同じ内容なら時刻を更新せず、無関係な再コンパイルを避けます。識別子の衝突、NUL、文字列の区切りとして扱えない入力はエラーにし、有効だった出力を途中の内容で置き換えません。

`EngineContent/Shaders` の HLSL は、生成ヘッダーを通じてライブラリが保持し、初期化または初回使用時にコンパイルします。このフォルダーの HLSL を編集したらライブラリと利用側をビルドし直します。

`EngineContent/SampleShaders` はビルド時の組み込み対象の外にあり、各サンプルが開始時に `Engine:/SampleShaders/...` から読み込みます。PostEffects と Shaders の `Scene.hlsl` は頂点と場面の描画用、`Screen.hlsl` は画面への効果用です。シェーダー段と入口を指定して `CShader::CompileFile` で作るため、ファイルを編集したらサンプルを開き直して確認できます。Deferred はステージごとの HLSL と共通の HLSLI をファイルから読み、製品の G-buffer とライトカリングの部品を連ねて `CShader::Compile` で作ります。両フォルダーとも配布時は `PackageGame.ps1` が `EngineContent` の一部としてコピーします。[D3DCompile のファイル名と入口の指定](https://learn.microsoft.com/en-us/windows/win32/api/d3dcompiler/nf-d3dcompiler-d3dcompile)

`Build/mazigatiDX.vcxproj` の `MazigatiSourceRoots` は `EngineContent` を含みます。`GenerateProjectFiles.bat` は HLSL・HLSLI・FX・GLSL・各段の拡張子・Metal・WGSL・USF/USH を `None` 項目として一覧に載せ、フォルダーをフィルターへ反映します。複数のエントリーや断片を持つため、Visual Studio の `FxCompile` による自動コンパイルにはしません。通常の利用側はライブラリのプロジェクト参照を通じて生成が実行されます。DX12 の実装 cpp を直接コンパイルする検査プロジェクトは、同じ `EngineShaders.targets` を取り込みます。

検査は `Source/SelfTest/RunEngineShaderSourceTests.ps1 -FrameworkRoot <ルート>` です。正本の保持、生成名、変更の反映、無変更時の時刻、不正入力、ソリューションの一覧と重複、無関係な項目の保持を調べます。小さな C++ プロジェクトを実際にビルドし、HLSL のみの編集で実行結果が変わること、IDE が参照する tlog に入力が記録されることも検査します。`RunAllChecks.ps1` にも登録しています。新しい言語ファイルを追加・移動したときは、プロジェクト一覧も再生成してください。

参照: [MSBuild の実行順](https://learn.microsoft.com/en-us/visualstudio/msbuild/target-build-order)、[プロジェクト項目](https://learn.microsoft.com/en-us/visualstudio/msbuild/common-msbuild-project-items)、[C++ のカスタムビルド](https://learn.microsoft.com/en-us/cpp/build/how-to-add-a-custom-build-step-to-msbuild-projects?view=msvc-170)。
