# __NAME__

mazigatiDX（DxLib を使う C++ のフレームワーク）で作った、最小のゲームです。タイトル画面で Enter を押すと、矢印キー / WASD で四角形を動かせる画面へ進み、Esc でタイトルへ戻ります。

## 必要なもの

- Visual Studio（MSVC ツールセット v145）、Windows SDK 10.0.26100.0
- DxLib 3.24f。フレームワークのフォルダーの `FetchDxLib.bat` で、公式サイトから `C:\DxLib` へ取得できます。手で置くなら、`C:\DxLib`（と、あれば `C:\DxLib_VC\プロジェクトに追加すべきファイル_VC用`）に置きます。別の場所に置いたときは、環境変数 `MazigatiDxLibDir`（と `MazigatiDxLibVcDir`）にその場所を入れます。
- フレームワーク（mazigatiDX）のフォルダー。`__NAME__.vcxproj` の `MazigatiDXRoot` が、このフォルダーからの相対パスで指しています（`__FRAMEWORK_RELPATH__`）。

## 動かす

1. `__NAME__.sln` を Visual Studio で開きます。
2. x64 の Debug か Release を選んでビルドします。フレームワーク本体の静的ライブラリ（`mazigatiDX`）が先にビルドされます。
3. 実行します。作業フォルダーは、このフォルダーです（`Config` と `Assets` を使います）。

## 実行中にシーンとプレイヤーを変更する

`Source/Scene/TitleScene.cpp`、`Source/Scene/PlayScene.cpp`、`Source/Object/Player.cpp` は登録済みです。プロジェクトのルートで次を実行します。

```powershell
.\x64\Debug\__NAME__.exe --live-coding --live-coding-watch "--live-framework=__FRAMEWORK_RELPATH__"
```

タイトル画面で `TitleScene.cpp` の `OnDraw` にある `"TITLE"` を変更して保存すると、表示が変わります。Enter でゲームに進み、`PlayScene.cpp` の `OnTick` の入力や `OnDraw` の案内、プレイヤーの移動処理や色も試せます。差し替えてもプレイヤーは今の位置に残ります。

手動で再ビルドする場合は Ctrl+Alt+F11 を押します。メンバーやヘッダー、登録するクラス、`SpawnObject` や `AddComponent` で使う型や引数の種類を変えた場合は、ゲームを閉じて本体をビルドし直してください。

物体に付けた ECS のデータも、値を保ったまま `GetData` や `ForEach` で計算を変えられます。型は `Source` 以下のヘッダーに宣言し、最初に登録済みの実装で使って本体をビルドします。型の追加、データの付け外し、回復速度の変更例はフレームワークの `Docs/EDITOR_LIVE_CODING.md` を参照してください。

更新するコンポーネントには `REGISTER_LIVE_GAME_CLASS( CMyComponent )` を使えます。別の `.cpp` にある計算処理も一緒に変更するには、そのファイルで `Library/Framework/LiveCoding/LiveGameSource.h` を読み込み、`REGISTER_LIVE_GAME_SOURCE()` を一度書きます。初回と登録変更時はゲーム本体のビルドが必要です。詳しくはフレームワークの `Docs/EDITOR_LIVE_CODING.md` を参照してください。

## 構成

|場所|役割|
|---|---|
|`Source/main.cpp`|入口。`NGameMain::RunGame<CGameApplication>()` を呼ぶだけです|
|`Source/Application/`|ゲームインスタンス（`CGameApplication`）。シーンを登録して、最初のシーンへ入ります|
|`Source/Scene/`|シーン（`CTitleScene` `CPlayScene`）。画面の単位です|
|`Source/Object/`|オブジェクト（`CPlayer`）。シーンに置いて、毎フレーム Tick / Draw されます|
|`Config/ScreenConfig.json`|窓の大きさ・タイトル・窓の種類|
|`Assets/`|画像・音・モデルなどの置き場|
|`EngineContent.location`|エンジン組み込みの素材（`Engine:/UI/Window.png` のように読む、UI の基本画像・アイコン・マテリアルなど）の場所。フレームワークの `EngineContent` フォルダーを、このフォルダーからの相対パスで指しています。フレームワークを動かしたら、書き直します|

## 次にすること

- **シーンを足す**: `Source/Scene/` に `CScene` を継承したクラスを書き、`CGameApplication::OnInit` で `Scenes.RegisterScene<T>( "名前" )` します。切り替えは、シーンの中から `GetSceneManager()->ChangeScene( "名前" )` です。
- **オブジェクトを足す**: `Source/Object/` に `CGameObject` を継承したクラスを書き、シーンの `OnEnter` で `SpawnObject<T>( ... )` します（`CPlayer` が見本です）。
- **画面に描く**: オブジェクトの `Draw( FDrawContext& CommandList )` に、`CommandList.Box(...)` `CommandList.Text(...)` `CommandList.Image(...)` などで「何を描くか」を足します（DX12 のコマンドリストと同じ方式です。シーンがコマンドリストを渡して、記録されたものを描画順に実行します。`CPlayer` が見本です）。シーンの `OnDraw` では、`FImmediateDraw Screen( GetDrawExecutor() );` と書くと、同じ関数で描けて、関数を抜けるときに画面へ出ます。
- **デバッグ表示を使う**: `CGameApplication` に `CDebugOverlay Overlay;`（`Library/DebugUI/DebugOverlay.h`）を持たせ、`OnInit` / `OnTick` / `OnDraw` / `OnTerm` から `Overlay.Init()` / `Overlay.Tick()` / `Overlay.Draw( *this )` / `Overlay.Term()` を呼びます。F1 で窓（FPS・入力・シーン・ログ）、F2 でプロファイラー、F3 でコンソール（Debug だけ）、F11 でフルスクリーンです。
- **ファイルを足したり消したりしたとき**: `GenerateProjectFiles.bat` を実行して、プロジェクトのファイル一覧を作り直します。
- **画像・音・モデル**: `Assets/` に置いて、アセット管理（`CAssetSubsystem`）から読み込みます。

詳しくは、フレームワークの文書（`Docs/TUTORIAL.md`: このテンプレートから、コインを拾うゲームを作る手引き、`Docs/DEVELOPMENT.md`、`Docs/WRAPPER_GUIDE.md`）を参照してください。

## ライセンス

このテンプレートのコードは MIT ライセンスです。自由に書き換えて使えます。配布するときに必要な、第三者のソフトウェアの表記は、フレームワークの `THIRD_PARTY_NOTICES.md` を参照してください。フレームワークの `Tools\PackageGame.ps1 -ProjectRoot <このフォルダー>` が、Release でビルドした実行ファイル・`Config`・`Assets`・エンジン組み込みの素材・ライセンス文を、配布物のフォルダー（`Packages`）にまとめます。
