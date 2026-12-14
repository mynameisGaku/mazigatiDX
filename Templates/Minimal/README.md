# __NAME__

mazigatiDX（DxLib を使う C++ のフレームワーク）で作った、最小のゲームです。タイトル画面で Enter を押すと、矢印キー / WASD で四角形を動かせる画面へ進み、Esc でタイトルへ戻ります。

## ワールドで動かす

保存済みのワールドは `.\Intermediate\Binaries\x64\Debug\__NAME__.exe --play-world="Worlds/Stage.gxworld"` のように Assets からの相対名で開きます。エディターを使う場合は同じ構成でビルドし、このプロジェクトの Assets を開いて Alt+P を押します。どちらでも `CPlayScene::OnEnter` の `SpawnWorld` から再生します。ワールドのタグをゲームのクラスに結び付けるには、その直前の `Bindings` に登録してください。ワールドを指定しなければ、従来どおりタイトルから始まります。

## 必要なもの

- Visual Studio（MSVC ツールセット v145）、Windows SDK 10.0.26100.0
- DxLib 3.24f。フレームワークのフォルダーの `Setup.bat DxLib` で、公式サイトから `C:\DxLib` へ取得できます。手で置くなら、`C:\DxLib`（と、あれば `C:\DxLib_VC\プロジェクトに追加すべきファイル_VC用`）に置きます。別の場所に置いたときは、環境変数 `MazigatiDxLibDir`（と `MazigatiDxLibVcDir`）にその場所を入れます。
- フレームワーク（mazigatiDX）のフォルダー。`__NAME__.vcxproj` の `MazigatiDXRoot` が、このフォルダーからの相対パスで指しています（`__FRAMEWORK_RELPATH__`）。

## 動かす

1. `__NAME__.sln` を Visual Studio で開きます。
2. x64 の Debug か Release を選んでビルドします。フレームワーク本体の静的ライブラリ（`mazigatiDX`）が先にビルドされます。
3. 実行します。作業フォルダーは、このフォルダーです（`Config` と `Assets` を使います）。

## 実行中にシーンとプレイヤーを変更する

`Source/Scene/TitleScene.cpp`、`Source/Scene/PlayScene.cpp`、`Source/Object/Player.cpp` は登録済みです。Visual Studio から普通にゲームを起動し、実装を保存して **Ctrl+Alt+F11** を押します。エディターから同じゲームに反映する場合は、ゲームを起動したまま右下の金づちを押します。どちらもゲーム側に専用の設定やコードは要りません。

保存のたびに自動で反映する場合だけ、次のように起動します。

```powershell
.\Intermediate\Binaries\x64\Debug\__NAME__.exe --live-coding --live-coding-watch
```

タイトル画面で `TitleScene.cpp` の `OnDraw` にある `"TITLE"` を変更して保存すると、表示が変わります。Enter でゲームに進み、`Source/Gameplay/PlayerMovement.cpp` の `Speed = 320.0f` を `Speed = 480.0f` に変更して保存してみてください。プレイヤーの位置を保ったまま、移動速度が 1.5 倍になります。

手動で再ビルドする場合は Ctrl+Alt+F11 を押します。メンバーや既存のヘッダー、登録するクラス、`SpawnObject` や `AddComponent` で使う型や引数の種類を変えた場合は、ゲームを閉じて本体をビルドし直してください。

物体に付けた ECS のデータも、値を保ったまま `GetData` や `ForEach` で計算を変えられます。型は `Source` 以下のヘッダーに宣言し、最初に登録済みの実装で使って本体をビルドします。型の追加、データの付け外し、回復速度の変更例はフレームワークの `Docs/EDITOR_LIVE_CODING.md` を参照してください。

普通のクラスは `Source` 以下の好きなフォルダーに実装を置き、登録済みの更新・描画から直接呼びます。ビルドする `.cpp` から自動で選ぶので、フォルダーの登録や補助クラスのマクロは不要です。起動処理や自己検査、未登録の物体の生成・破棄は本体側に残します。部品自体の更新を差し替える入口には `REGISTER_LIVE_GAME_CLASS( CMyComponent )` を使います。実行中に補助クラスを増やすには、同じフォルダーに新しい `名前.h` と `名前.cpp` を作り、既存の実装から呼んで **Ctrl+Alt+F11** を押します。フォルダーに直接作った場合は、次の本体ビルドまでに `GenerateProjectFiles.bat` で一覧を更新してください。詳しくはフレームワークの `Docs/EDITOR_LIVE_CODING.md` を参照してください。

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
