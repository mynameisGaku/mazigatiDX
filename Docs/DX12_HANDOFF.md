# DX12開発の引き継ぎ

最終更新: 2026-12-14（日本時間）。この文書は作業中も更新します。実装済み、未接続、検証済みを分け、予定を完了扱いにしません。

**未対応・未確認の事項の一覧は [DX12_KNOWN_GAPS.md](DX12_KNOWN_GAPS.md)。push は ChatGPT（Codex）の `framework-dx12` の作業が行います（Claude は push しません）。**

**Codex への引き継ぎ（最新。最初に読む）: [CODEX_HANDOFF_2026-11-24.md](CODEX_HANDOFF_2026-11-24.md)。** 状態・取り込みと push の手順・次にやること・決まり・落とし穴を、1 つにまとめています。

## ビルドと検査の作業場所

- [中間出力と掃除の手順](DEVELOPMENT.md#一時ファイル不要ファイルを消すcleanbat)を参照。ビルドは `Intermediate/Build`、検査は `Intermediate/SelfTest`、全体ログは `Intermediate/Checks`。実行中の検査が使う場所を掃除しない。画面を伴う検査では、起動元のパスに依存しない専用デスクトップを使う。
- ルートの `project.sln` は `Build` のプロジェクト定義を開く。実行ファイル・DLL は `Intermediate/Binaries/x64/<構成>`。専用 DLL のサンプルは `Samples/Source/LiveCoding` に置き、[LiveCodingSample.cpp](../Samples/Source/Programming/LiveCodingSample.cpp) から呼ぶ。`Clean.bat` は `.vs` と `*.vcxproj.user` も消す。対象の確認には `Clean.bat --dry-run` を使う。
- 以下の過去の検証記録に記載した D・E ドライブの一時ファイルは保管しない。再検証時には `Intermediate` 内で生成する。
- `Source/SelfTest` の追加・削除後は `GenerateProjectFiles.bat` で再生成し、`RunProjectLayoutTests.ps1` でフィルターと出力先を確認する。列挙値の表示名は `GXMETA( DisplayName="表示名" )` で指定する。

## エディターの変更前に

[UE 5.9 との比較手順](EDITOR_UE_PARITY.md) に沿って、画面構成と実際の操作を公式資料・手元の実装・隔離した検証画面で照合する。使用者からの追加画像を前提にしない。選択状態・未保存データ・再起動後の履歴も確認する。操作は [ワークスペース](EDITOR_WORKSPACE.md)、C++ の差し替えは [LiveCoding](EDITOR_LIVE_CODING.md) を参照。

## ワールドの再生

[ワールドの再生](EDITOR_WORKSPACE.md#ワールドの再生)は中央表示と別窓で同じゲームプロセスの起動手順を使う。`CEditorPlaySession` が接続を所有し、`CWorldPlaySubsystem` がワールドの複製を最初のシーンに配置する。未保存の定義と入力は無名の共有メモリで渡し、Live Coding は起動したゲームのプロセス ID で区別する。

- DX12 の中央表示ではゲームの主画面を GPU 上の共有画像 3 枚で受け渡す。`ISharedViewport` が描画側の窓口、`IViewportExchange` が書き込みと表示の順序を管理する。ゲームは GPU の書き込み完了後に公開し、エディターは前の画像の使用完了後に最新画像を取得する。参照は Microsoft の [共有ヒープ](https://learn.microsoft.com/en-us/windows/win32/direct3d12/shared-heaps)、[CreateSharedHandle](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device-createsharedhandle)、[DuplicateHandle](https://learn.microsoft.com/en-us/windows/win32/api/handleapi/nf-handleapi-duplicatehandle)、[OpenSharedHandle](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device-opensharedhandle)。
- [配置カメラ](EDITOR_WORKSPACE.md#カメラを置く)は `NWorld::AttachPlayView` が親ワールドから一台選ぶ。自由カメラは表示時にだけ優先し、F8 で戻ると現在のプレイヤー視点になる。実行中の物体の選択と変更の書き戻しは今後の課題。
- `Source/SelfTest/RunEditorPlayTests.ps1` は画面を開かずにツールバーとゲームの操作を検査する。`-LiveCoding` で Minimal の実行中に更新処理を変更する。`RunSharedViewportTests.ps1` はプロセス間の共有画像を ImGui で表示して画素を照合する。`RunEditorViewportSmokeTests.ps1` は検査専用のデスクトップ上で配置、プレビュー、中央再生と F8 の切り替えを確認する。ゲームの `.play` が 1 のままならゲーム側を再ビルドする。
- [ポストプロセスボリューム](EDITOR_WORKSPACE.md#ポストプロセスボリューム)は新規ワールドに全域用を一つ配置する。エディターは表示ごとに `NWorld::ResolvePostProcess` を呼び、ゲームは `CWorldPostProcess` に領域と優先順を保持し、親を含む現在の姿勢を使う。太陽光や空には元の環境を渡す。`NWorld::GetViewEnvironment` で再生中の補正を取得できる。最上位のワールドに置く箱と全域を対象とし、入れ子のプレハブ内の領域は含めない。参照は [Epic の画面効果](https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-effects-in-unreal-engine) と UE 5.9 の `Runtime/Engine/Private/World.cpp`。

## 配置ごとの C++ メンバー編集（2026-12-14）

- [宣言とエディターを使わない設定例](EDITOR_LIVE_CODING.md#配置ごとに編集できるメンバー)を参照。UE 5.9 の `ObjectMacros.h` と `PropertyHandleImpl.cpp`、[プロパティ指定](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-uproperties) の `EditInstanceOnly` と範囲指定、[アクター生成の順序](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-actor-lifecycle)を確認した。
- [GX リフレクション](GX_REFLECTION.md) に宣言を統一した。`Tools/Reflection` でゲームのヘッダーを読み、`Build/LiveGameClasses.targets` が宣言用の生成ヘッダーと本体専用の型登録コードをコンパイルする。クラス候補と編集欄は `WorldClasses[].Properties`、公開した型は `ReflectionTypes`。ゲームの DLL をエディターにロードする必要はない。
- `NGXReflection` は型名または C++ 型から検索できる。ワールドには表示名を保存せず、構造体は `AxisScale.Vertical` のような名前で扱う。以前の `Speed` などの保存名は保った。メンバーの追加は `GXPROPERTY` と通常の宣言を使う。旧形式の型別マクロは削除した。
- [詳細の編集](../Library/DebugUI/World/WorldEditorClassProperties.cpp) と生成処理は型の検査と範囲制限を共有する。変更した値は配置物の `ClassProperties` に保存し、生成直後に一度だけ代入する。クラスを明示的に交換・削除したときは元の型の値も取り消し履歴に入れる。未登録の型や項目の値は保存したままにする。
- 検査は `world` で微小な値の保存・継承・生成時の反映、`RunEditorPlayTests.ps1` で複数選択・固定・復元と単体起動、同じ検査の `-LiveCoding` で配置スクリプトの状態を保った差し替え、`RunEditorViewportSmokeTests.ps1` で同名の項目を持つカメラと部品への受け渡し、`RunLiveGameClassTests.ps1` で宣言の変更を含む 13 世代を確認する。

## 配置したアクターの C++ クラスとスクリプト（2026-12-14）

- [詳細パネルの使い方](EDITOR_WORKSPACE.md#配置したアクターに-c-を付ける)と[登録例](EDITOR_LIVE_CODING.md#配置したアクターから使うクラス)を参照。[UE のコンポーネント](https://dev.epicgames.com/documentation/en-us/unreal-engine/components-in-unreal-engine)と UE 5.9 の `SSubobjectEditor.cpp`、`ActorComponent.h` を照合した。
- `FWorldObject` の `ActorClass` と `Scripts` を省略すると従来と同じ。配置物の親子関係は `Parent` に保つ。ワールドの保存、複製、エディターの未保存の再生、入れ子のプレハブで同じデータを使う。選択肢はゲーム本体のビルド時に登録から抽出し、エディターが `.live.json` を読み込む。
- `NWorld::Spawn` が [登録表](../Library/Framework/World/Runtime/WorldScriptRegistry.h) を引き、実行クラスの生成、親と位置・定義の設定、標準部品の追加、スクリプトの追加の順に進む。同じ型の部品を二重に付けない。生成や破棄は本体、更新関数の差し替えは既存の Live Coding が扱う。
- `RunSelfTests.ps1 -Suite world` は定義・生成・破棄・カメラの追従、`RunEditorPlayTests.ps1` は一括変更と取り消し、`RunEditorViewportSmokeTests.ps1` は選択したカメラでの更新、`RunLiveGameClassTests.ps1` は登録変更時の拒否と復旧を調べる。

## 明暗別の順応と測光マスク（2026-12-14）

- [カメラとボリュームの操作](EDITOR_WORKSPACE.md#自動露出)と[描画仕様と C++ の例](R7_COLOR_SPACE.md#方向別の順応と測光マスク)を参照。[Epic の自動露出](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine)と手元の UE 5.9 の `PostProcessEyeAdaptation.cpp`、`PostProcessHistogramCommon.ush` を確認した。明順応・暗順応を個別に指定できる。指定しない方向は従来の共通速度を使う。
- `OverrideAutoSpeedUp` と `OverrideAutoSpeedDown` は `AutoSpeedUp` と `AutoSpeedDown` の有効化、`OverrideMeteringMask` は `MeteringMask` の有効化を表す。画像から取り込んだ後はワールドに濃淡を 144 個の整数で保存する。全白なら配列を省略する。
- ゲーム、エディター、描画器を同じ版でビルドする。露出命令は固定部に方向別の速度を追加した。白以外のマスクを使うときだけ `MaskFlag` を立て、重みを 36 語追加する。シェーダーはルート定数を固定の位置から共有メモリへ写す。基本測光はマスクの有無で測る位置を変えない。
- `RunRenderTargetTests.ps1` は幅 1 画素の光、マスクの左右反転、順応の時間分割を実機と WARP で比較する。標準表示で測光を、互換表示で変換前の描画順を検査する。`RunSelfTests.ps1 -Suite assets` は DxLib を明示し、詳細パネルでの一筆の取り消しと画像のドロップも検査する。

## ヒストグラム測光（2026-12-14）

- [詳細パネルの測光モード](EDITOR_WORKSPACE.md#自動露出)に「自動（ヒストグラム）」を追加。ワールドファイルでは `OverrideAutoExposure`、`AutoExposure`、`HistogramExposure` の三つを有効にする。従来の `AutoExposure` だけのデータは基本測光のまま。`AutoLowPercent` と `AutoHighPercent` は個別に上書きできる。指定した片側が既存の範囲を越える場合、もう片側を調整して 0.1 ポイント以上を確保する。
- [描画の仕組みと C++ の使用例](R7_COLOR_SPACE.md#ヒストグラム測光)を参照。UE 5.9 の `PostProcessEyeAdaptation.cpp`、`PostProcessHistogram.usf`、`PostProcessHistogramCommon.ush` で測光範囲と区間の扱いを確認した。既存の固定露出と基本測光は維持。新しいシェーダーは初回のヒストグラム測光時に用意する。
- `FSceneExposure` と描画命令のデータが増えたため、ゲームとエディターを同じ版でビルドする。古いサイズの命令は拒否する。

## カメラとボリュームの自動露出（2026-12-14）

- [自動露出の使い方](EDITOR_WORKSPACE.md#自動露出)と[描画先ごとの履歴](R7_COLOR_SPACE.md#視点別の自動露出)を参照。測光方式は [Epic の基本測光](https://dev.epicgames.com/documentation/en-us/unreal-engine/auto-exposure-in-unreal-engine)、項目の合成順は UE 5.9 の `SceneView.cpp` と `PostProcessEyeAdaptation.cpp` を参照した。
- カメラは `Camera.PostProcess`、領域は `PostProcessVolume` に `AutoExposure`、`AutoMinEv`、`AutoMaxEv`、`AutoKey`、`AutoSpeed` と、それぞれに `Override` を付けた真偽値を持つ。古いワールドは既定のまま読める。領域とカメラを重ねてもゲーム全体の HDR 補正と出力色の露出補正は個別に維持する。
- エディターと再生時は配置カメラの物体番号を履歴の識別に使う。F8 の自由視点と開始視点を区別する。自動露出は標準表示でのみ反映される。UI、空や画面全体の色補正は測光に含めない。

## カメラ別の補正とブルーム（2026-12-14）

- [カメラ](https://dev.epicgames.com/documentation/en-us/unreal-engine/cameras-in-unreal-engine)の設定は UE 5.9 の `CameraComponent.cpp`、`LocalPlayer.cpp` と `SceneView.cpp` の合成順を参照した。共通の `FWorldPostProcessSettings` を使い、領域は従来の形式、カメラは `Camera.PostProcess` に保存する。設定のないカメラは従来通り。独自の描画では領域の計算後に `NWorld::BlendCameraPostProcess` を呼ぶ。F8 の自由視点やカメラを失ったときには適用しない。
- [ブルームの設定](EDITOR_WORKSPACE.md#ポストプロセスボリューム)は単一の RGBA8 描画先に `PushTargetWithBloom` で渡す。DX12 標準表示の既存の 5 段の処理を使い、アプリ全体の設定は変更しない。[起動時の設定](GRAPHICS_API.md#dx12-の見た目)はゲームとエディターで共通。
- `RunRenderTargetTests.ps1` で GPU と WARP の画素、`RunEditorViewportSmokeTests.ps1` でプレビューと F8 往復の明るさ、`RunEditorPlayTests.ps1` で再生時の設定を検査する。エディターの検査には隔離デスクトップを使う。

## ゲームとエディターの C++ の差し替え

[通常のゲームクラスの反映手順](EDITOR_LIVE_CODING.md#別の-cpp-に書いた計算クラスや関数を変更する) を追加。Minimal の `CPlayer::Tick` が直接呼ぶ `CPlayerMovement::Move` は基底クラスも登録マクロも不要。ゲームのビルド対象から `Source` 内の実装を自動選択する。Minimal から `LiveCoding.json` は削除した。既存の明示設定は優先し、自動に移行するときは退避して本体をリビルドする。入口のシーン・物体・部品には従来の登録が必要。本体の仮想関数呼び出しや初期化処理は置き換えない。設定や既存ヘッダーの変更後は本体をリビルドし、再起動する。

[実行中に補助クラスを追加する](EDITOR_LIVE_CODING.md#ゲームを開いたまま補助クラスを追加する) 場合は同名の実装と宣言を新規に作る。`PrepareGameClasses.ps1` でビルド前から存在した対象外の実装を `ExcludedSources` に記録し、監視側と DLL 側で同じ除外を使う。古い本体や明示設定のプロジェクトでは追加を有効にしない。`RunLiveGameComponentTests.ps1` は新しい移動規則の追加、再編集、コンパイル失敗からの復帰、登録処理と既存の読み込み先に干渉する宣言の拒否、追加の取り消しを同一のゲームで検査する。

エディターの有無でゲーム側の記述を変えず、通常起動から **Ctrl+Alt+F11** で反映する。同じプロジェクトをエディターで開いていれば右下の金づちでも要求できる。`ILiveGameSession` はプロジェクト別に要求と返信を仲介する。ゲームでコンパイルし、更新前に成否を返す。エディター専用モジュールはゲームが起動していないときに使う。ゲーム単体のセッション停止は `--no-live-coding`、起動時の即時ビルドは `--live-coding`。

`RunLiveGameSceneTests.ps1` で別プロジェクトと二重要求、前回のログの混入、ゲーム終了、要求に対応する世代番号を検査する。隔離したデスクトップではLive Coding 用の起動引数を省いた開発用ゲームに接続し、コンパイル中にエディターを強制終了してもゲームが第 1 世代を採用した。再接続後に `#error` を挿入すると第 1 世代のままコンソールに今回の `C1189` が表示され、修正後は同じゲームで第 2、第 3 世代を採用した。

`PrepareGameClasses.ps1` は実際のビルド対象から選んだ同じ一覧で本体の公開関数、DLL の入力、保存監視を決める。中間フォルダーの `WatchSources.h` を [MSVC の /FI](https://learn.microsoft.com/en-us/cpp/build/reference/fi-name-forced-include-file?view=msvc-170) で登録クラスの一つだけに読み込ませる。DLL はフォルダーごとに出力先を分け、[並列コンパイル](https://learn.microsoft.com/en-us/cpp/build/reference/mp-build-with-multiple-processes?view=msvc-170) する。ビルドの前後で設定の内容を本体と照合し、途中で実装が変わればその世代を公開しない。

`FLiveGameClass` 第 3 版でシーンの `OnTick` と `OnDraw` を追加。付属ゲームの Game と Title、Minimal の Play と Title が対象。ヘッダーに `friend struct ::FLiveGameClass;`、実装に `REGISTER_LIVE_GAME_CLASS` を置く。生成時に使う関数は登録した実装ファイルを本体でビルドする際に [MSVC の dllexport](https://learn.microsoft.com/en-us/cpp/cpp/dllexport-dllimport?view=msvc-170) で公開し、DLL から呼ぶ。これで差し替え前に生成した物体や部品の仮想関数と解放処理が残る。`FMemory` は登録クラスの DLL からも本体の確保元を使う。更新時に新たな型や引数の種類を使う場合は本体のビルドが必要。`RunLiveGameSceneTests.ps1` はシーンの初期化回数、得点の配列、生成した物体と部品、リンク先、失敗後の復帰、遷移先の初回描画を検査する。

隔離した DX12 の Debug・Release で、同じゲームシーンに 4 回反映し、物理ボールの累計生成数が 6 → 7 → 8 → 9 と続くことを確認。外部 Minimal でも更新中に作った物体と部品が次の世代に残った。使い方は [シーンの更新と描画](EDITOR_LIVE_CODING.md#シーンを開いたまま入力と表示を変更する) を参照。

[ECS の計算の差し替え](EDITOR_LIVE_CODING.md#ゲームを止めずに-ecs-の計算を変える) では本体で型番号を発行し、登録したソースから使う型の番号と保管場所の生成関数を DLL へ公開する。ゲームとライブラリは同じヘッダーで再ビルドする。DLL からの即時走査と値の付け外しに対応。継続的に呼ぶシステムの登録とそのままコピーできないデータの操作は本体だけに残す。データ型は `Source` のヘッダーに宣言し、実装ファイルで同じサイズのまま配置を変えない。

隔離した DX12 の Debug・Release で外部 Minimal に 11 回の変更を適用し、6 回の採用と 5 回の拒否を確認。コンパイルエラー、未公開の型、型のサイズ変更、システム登録、文字列の保管場所への直接アクセスを拒否しても、元の処理が続く。型番号が 64 未満と 64 以上のデータを同じシーンで照合し、生成、付け外し、除外条件付きの走査、シーン遷移まで確認した。手順書の体力の例と、別ファイルの `CPlayer::Tick` から同じデータを更新する例を DX12 の Debug でそれぞれ 1 秒ずつ進め、回復量を 8 から 12 に変更しても同じデータのまま 20 → 28 → 40 になることを確認。

通常のゲームクラスは `Source` 内の実装ファイルで `REGISTER_LIVE_GAME_CLASS` を使う。`COrbitMarker` と新規ゲーム用の `CPlayer` は登録済み。`CLiveGameClassSubsystem` はゲームインスタンスの更新前にクラスの関数表を一括交換する。`Source/SelfTest/RunLiveGameClassTests.ps1` は専用モジュールがない状態で同一の物体・コンポーネント・メンバー値、コンパイルエラー、同サイズの型変更と復旧を確認する。`.live.lib` と `.live.json` を本体と同時に生成するため、最初に本体をビルドする。外部プロジェクトでも本体のビルド記録からフレームワークを特定し、`--live-framework` で上書きできる。

`FLiveGameClass` の第 2 版は `CComponent` と `ITickable` を継承した部品も対象にする。所有者の前後で `GetTickGroup` と `IsTickable` を判定し、同じ世代の `Tick` を呼ぶ。生成と取り外しは本体が行う。別の `.cpp` は `REGISTER_LIVE_GAME_SOURCE()` でも個別に登録できる。`PrepareGameClasses.ps1` で登録ソース間の関数を本体からの公開対象から除き、定義を削ったときに旧関数へ戻るのを防ぐ。

`RunLiveGameComponentTests.ps1` は外部プロジェクトを作り、同じ所有者・部品・入力を保ったまま更新順の変更、補助ファイルだけの変更、定義の削除と復旧、更新停止を確認する。隔離した DX12 の Debug・Release でも実行し、通常クラスの二つのメソッドを別々に変更しても累計値を引き継ぎ、移動速度の変更後は座標 760 から 775 に進んだ。設定の変更と定義の欠落は拒否し、直前の処理を継続した。別途、ビルド中の上書きで古い DLL が公開されないこと、設定だけを変更したビルドで監視対象を外して戻せることも確認した。

`project.exe --backend=dx12 --live-coding --live-coding-watch` で Game シーンに直接入り、`LiveCoding/GameModule.cpp` の保存で反映する。手動は Ctrl+Alt+F11。モジュールの版と状態の移行は `TLiveModuleHost`、ビルドと監視は `CLiveModuleBuild`、OS 固有の処理は `ILiveModule` の Windows 実装が担当する。エディターの関数表は従来の第 1 版を維持した。手順と制約は [C++ の差し替え](EDITOR_LIVE_CODING.md) にまとめた。

隔離した DX12 のゲームで速度の正転から反転、コンパイル失敗、規約不一致、状態の変換を続けて確認した。再検査は `Source/SelfTest/RunGameLiveModuleTests.ps1` と `RunEditorLiveModuleTests.ps1`、準備と解放の順序は assets の `live-module` を使う。実行ファイルに組み込んだ任意のクラスを動的に置き換える機能は未対応。

## エディターと描画 API の選択

[プロジェクト設定](GRAPHICS_API.md) と [エディターの画面](EDITOR_WORKSPACE.md) を追加した。描画 API はエンジン起動前に確定し、ゲームコードを編集せずに選べる。`--backend` は明示的な上書き、`--backend-default` は自動選択時の指定。Visual Studio の個人引数に前者が残っていないか確認する。

UE 5.9 で配置パネルとコンテンツブラウザを開いた状態に合わせ、アクターの配置は左の独立したタブに分離した。タイル・表とワールドの素材は同じファイルのドラッグ形式を使う。シェイプは別の識別子で渡し、配置位置と履歴は既存のセッションを使う。エディターの Debug と Release で F3 と `culture=ja` / `culture=en` を利用できる。制作機能と未実装の範囲は [操作リファレンス](EDITOR_WORKSPACE.md) に記載した。

[移植の状況](BACKEND_PORTABILITY.md) には、ファイル操作、時計、メモリ、数値処理の分離と残る依存を記載した。次の制作環境の作業は [ロードマップ](ROADMAP.md#制作環境とエディター) を参照する。

## R3 計算の作業領域とバックエンドの交換

[計算用バッファの宣言](R3_RENDER_GRAPH.md#計算用バッファの利用期間を自動で求める) を追加した。`RenderGraphBuilderTransient.cpp` はパスの確定順から作業領域の利用期間を求める。同じパスで両方を使う場合は共有しない。描画とコピーをまたがない範囲で計算を 32 件ずつまとめる。画像の利用終了は引き続き明示する。複数キューを導入する際は、前の用途の読み取り完了から次の用途の書き込みまでの同期も必要。

[描画 API と OS の役割分担](BACKEND_PORTABILITY.md) を整理した。環境遮蔽のプログラムを選ぶ `IComputeShaderAssets` と、音声・入力・ウィンドウ操作・動画を選ぶ `GetServices` を追加した。後者は Windows、DxLib、Null の計 24 か所の生成条件が使う。実装を増やす場合は未対応時の動作も検査する。

Debug・Release とも実機と WARP の計算命令検査は各 232 項目が通った。`RunDeferredTests.ps1 -AmbientOcclusionOnly` は両構成で、遮蔽の切り替えにより実機 29,522 画素、WARP 29,589 画素が 1 階調を超えて変わった。自動検査で使う実行ファイルにも通常ビルドと同じ DXC の DLL を添える。

## R3 主ビューの描画方式を差し替える

[共通の順序](../Library/Framework/Render/Scene/SceneRenderer.cpp) は `CSceneRenderer::BuildView` に集めた。`ISceneRenderPasses` で必要な段階を実装する。モデルの直接記録とグラフ記録が同じ順序を使う。既存の方式を拡張するときは [七つの登録先と独自ビューの例](R3_RENDER_GRAPH.md#シーン共通の描画段階) を参照。モデルやオブジェクトがゼロでも `SetSceneViewPass` から描き始められる。撮影用の再描画は対象外。影・空は追加場所を用意した段階。

`DrawDispatchContractMain.cpp` で独自の実装、追加処理との順序、二重登録の拒否、失敗・上限超過時の再生を検査する。`StaticModel` の `replace` は共通の半透明段階から差し替える。描画以外も含む [設計比較](ENGINE_ARCHITECTURE_REVIEW.md) と [拡張性の基準](DEVELOPMENT.md#インターフェースと拡張性の基準) を更新した。

## R3 シーン全体の描画順と画面のコピー

[SceneRenderer.cpp](../Library/Framework/Render/Scene/SceneRenderer.cpp) で、通常のシーンごとに背景などの拡張、オブジェクトと ECS、画面全体の拡張の順に実行する。登録先は [CRenderPassSubsystem](../Library/Framework/Render/Extensions/RenderPassSubsystem.h)。モデルの描画がない場合も `GetPostRenderDelegateEx()` を呼ぶ。シーンの表示を重ねる前に、GPU で画面を画像へ写せる。[登録例と対象範囲](R3_RENDER_GRAPH.md#描画の途中に自分のパスを追加する) を参照。撮影用の再描画は除く。

## R3 モデルビューに利用者の描画パスを追加する

モデル固有の七つの登録先は [ModelSceneRenderPasses.cpp](../Library/Framework/Render/Scene/Model/Passes/ModelSceneRenderPasses.cpp) にまとめた。[登録と解除の例](R3_RENDER_GRAPH.md#モデルビューに自分のパスを追加する) と `StaticModelSceneView.cpp` の `GetPostViewDelegate()` を参照する。アプリ所有の `CModelScenePassSubsystem` がゲームスレッドで登録を管理する。ビュー単位の `SetupGraph` は最終調整用に残した。ワーカーでは共有の登録先に触れない。

`DrawDispatchContractMain.cpp` では標準パスと利用者の実行順、条件付きの段階、通知中の変更、誤ったスレッドからの操作、失敗した場合の中断を確認する。再利用する計算バッファも二つの異なる値を順に転送し、直接実行と命令記録の両方で GPU から読み戻す。

## R3 同じグラフ内の一時領域の再利用

[描画グラフの再利用手順](R3_RENDER_GRAPH.md) を追加した。直接実行でも命令記録でも最後の利用パスまで登録して `EndLifetime` を呼べる。同じ作成元と仕様の画像、または同じ長さの作業バッファが空いていれば再利用する。実際の番号は変わらないので、古い変数を後続パスに渡さない。資源を作るときに初期データを渡したものと外部資源は対象外。

`RenderGraphBuilderOrder.cpp` で登録時の番号と実行順を別々に扱う。世代をまたぐ並べ替えは前の全利用から次の全面書き込みへ依存を張る。パスを差し替えたり、利用者を先に登録してから作成者を追加したりしても、前の世代の内容を暗黙に読み込めない。`RenderGraphBuilderReuse.cpp` が互換性の照合と作業バッファ作成を担う。

`StaticModel` の `temporary` は一時画像を左右で共用する。縮小と表示が一組増え、一時画像の画素数は半分になる。実際のメモリ量や GPU 時間の改善は未測定。`DrawDispatchContractMain.cpp` は二組の描画先と計算出力を二枚で処理し、黄色と白の領域を読み戻して確認する。

次の R3 は複数キューでの実行。現状の `CDX12Device` は描画用の DIRECT キューを計算にも渡している。`CDX12GameSurface::RecordCompute` は先行する描画を提出し、同じ列に計算を並べる。`CDX12ComputeQueue::Initialize` は画像・バッファ・時刻計測が同じキューを使うことを要求する。キューの種類だけを変更しても動かない。

次の実装では [Direct3D 12 の複数エンジン間の同期](https://learn.microsoft.com/en-us/windows/win32/direct3d12/user-mode-heap-synchronization) を参照する。利用者が登録したパスを含め、先のキューの書き込みから別キューの読み取りへ、また最後の読み取りから次世代の上書きへ、完了番号を使って GPU 同士を同期させる。再利用した画像とバッファの実体は両側の利用が終わるまで保持する。全パスからの寿命の自動推定には実体の作成を遅らせる設計も必要になる。

## R3 命令記録用グラフの一時資源

`CRenderGraphBuilder` に `CreateDrawTarget`、`CreateDrawComputeImage`、`CreateDrawBuffer` を追加した。ゲームスレッドで作成し、`Record` に成功したら `FDrawBuffer` にも参照を渡す。グラフを先に破棄でき、入れ子の記録を取り消すと追加した分だけを手放す。シーンのオブジェクト収集と描画一覧はワード列に付く参照も複写する。最後の参照をワーカーで手放したときはゲームスレッドへ返却を依頼する。作成元は返却まで保持する。`FDrawSpan` と `FDrawBuffer` の配置が変わるため、ライブラリと利用側を合わせてビルドする。[利用例と制約](R3_RENDER_GRAPH.md#命令を記録して後から実行する場合)

`StaticModel --model-scene-path=deferred+ --model-scene-refraction=layers --model-scene-graph=temporary` で、合成後に一時描画先へ 256×144 で縮小し、別パスで画面に重ねる。`insert` では一時画像を使わずに縮小する。通常起動での描画経路は変えていない。

Debug・Release とも、描画と計算の契約は実 GPU と WARP で各 123 項目、固定モデルのグラフ画像は各構成 48 項目に合格。縮小表示は表示領域と周囲の 1280×520 画素を比較し、色成分の差が 2 を超えた画素はなかった。Deferred 契約 228 項目、描画順 50 項目と画像 15 項目、描画一覧 131 項目と画像 18 項目に合格した。確定したキャラクターの姿勢は実 GPU、WARP、CPU 変換の三経路で元の姿勢と一致。描画一覧の変異検査は一時資源の複写漏れを含め 7 件すべて検出した。

## R3 直接実行する描画グラフの一時資源

`CRenderGraphBuilder` が色・深度・計算画像と計算バッファを既存の資源管理から作成できる。作成時に登録し、`Reset` または破棄で作成元に返す。`ImportTexture` と `ImportBuffer` で借りたものは返却しない。用途、初期化、既知の形式・寸法の不一致は実行前に検出する。[一時画像の作成例と寿命](R3_RENDER_GRAPH.md#一時画像とバッファをグラフで管理する)

Debug・Release とも実 GPU と WARP で描画と計算の契約が各 92 項目、四方式の画像検査が各構成 40 項目合格。描画→コピー→計算→外部画像へのコピーを提出し、フレーム終了前にグラフをリセットしても正しい画素が残ることを確認した。Release 配布物の検査も合格。

## R3 固定モデルの深度先行描画と依存順の並べ替え（2026-12-13）

四方式の固定モデルビューに `bDepthPrepass` を追加した。既定は無効。通常材質の不透明・切り抜き面を共有 D32 に描き、本描画では深度が一致する面を照らす。個別の Surface と半透明の描画は従来のまま。`StaticModel` の `--model-scene-graph=depth` は名前付きの `Model.DepthPrepass`、`depth-direct` はグラフの拡張なしで試せる。[設定と置換時の条件](R3_RENDER_GRAPH.md#固定モデルの深度を先に描く)

`CRenderGraphBuilder::SortByDependencies` は明示した場合だけ、画像・バッファの読み書きから順序を決める。元から成立する順序と、検査に失敗したときの順序を維持する。名前、外部への副作用や暗黙の描画先は依存関係に含めない。[順序の決め方](R3_RENDER_GRAPH.md#依存関係に従って並べ替える)

Debug・Release とも実 GPU と WARP で `RunDeferredTests.ps1 -DepthPrepassOnly` の各構成 48 比較に合格した。切り抜き、二層ガラス、標準 Surface を含む三場面で、上部の表示を除く 1280×590 画素は先行描画なしと一致した。名前付きパスの画像 40 項目、Deferred 契約 228 項目、描画と計算の連携は各 GPU 68 項目、グラフィックスパイプラインは各 GPU 611 項目、Release 配布物も確認した。

未計測なのは先行描画を含む総時間の増減。不透明描画の既存計測には先行分が入らない。重なりと切り抜きの量を変えて、頂点処理の増加と照明処理の減少を合わせて比較する。

## R3 描画の間に計算パスを登録する（2026-12-13）

`CRenderGraphBuilder` から計算パスを追加・挿入・置換できる。描画面に直接渡す場合は GPU 画像、命令列に記録する場合は所有元で解決したアセット画像について、計算と描画で初期化状態を共有する。バッファも取り込める。既存の同じキューで提出し、画像は先頭ミップ一段を扱う。[使い方と制限](R3_RENDER_GRAPH.md#描画の間に計算パスを挟む)

`RunAllChecks.ps1` に `draw dispatch contracts` を追加した。Debug・Release とも実 GPU と WARP で各 67 項目に合格。直接実行では緑を反転してコピーした紫、命令記録では同じ描画先を赤に更新してから反転した水色をそれぞれ 16×16 画素すべてで確認した。描画先を切り替える検査では、描画面へ描画先パスと転送用メモリを、命令実行側へ描画先の取得元を接続する。既存の Deferred 契約 224 項目、モデルビューの画像 40 項目、計算・描画パイプライン関連の検査、Release 配布物も確認した。

## R3・R4 固定モデルビューの標準パスを拡張する（2026-12-13）

`CScene::SetModelSceneView` の最後の引数に `ModelSceneGraphSetup` を渡すと、四方式の標準パスを組み立てた後に追加・挿入・置換ができる。画像はビューが所有し、グラフはそのフレームの番号を借りる。拡張を省いた場合は従来どおり色の描画先をまとめて使う。[パス名、画像の宣言、記録と再試行の条件](R3_RENDER_GRAPH.md#固定モデルビューの標準パスを拡張する)

`StaticModel` の `--model-scene-graph=insert` は合成済みの画面に縮小表示を追加する。`replace` は半透明パスを空の処理に置き換え、縮小表示にも反映する。HDR の描画先では通常の 2D 図形を描けないため、枠は画面への合成後に描く。置換時は標準 GPU 計測を省く。

Debug・Release とも Deferred 契約 224 項目、実 GPU と WARP のグラフ画像 40 項目、標準材質 58 項目、GPU 計測 27 項目、グラフィックスパイプラインの検査に合格。四方式とも、二枚の屈折ガラスと 25 灯の標準材質をそれぞれ比較し、標準パスの分割前後で比較領域の差は 0 画素。構成・書式など 7 手順、Release の屈折画像 20 項目と配布物も確認した。画像検査は専用デスクトップで行い、検査時だけ DirectInput のジョイスティック列挙を止めた。

## Substrate ガラス（2026-12-11）

既存 Substrate の表面反射に、線形HDR背景の屈折・距離に応じたRGB吸収・粗さによるぼけを接続した。材質は EngineContent/Materials/Surface/Glass.gxmaterial。球の出射面を半径から、板の内部距離を板厚から求める。DX12 の色コピーを RGBA16F に広げ、ガラス用にパス中の不透明色だけを別画像へ複写する。[ガラスの使い方と対象範囲](MATERIAL.md#substrate-のガラス)

板ガラス・着色した球・すりガラスの実機画像を、Debug／Release と DX12 ハードウェア／WARP で確認した。各構成で屈折率1と背景の比較領域3,060画素は許容差内。右の球の測定領域では、すりガラスの赤チャンネルの画素差の二乗和が研磨面の6.8%になった。RGBA16Fの色コピーでは1を超える値とアルファの保持、異なる形式の拒否を確認した。配布フォルダーからガラスのサンプルを起動して撮影した。Debug／Release の全体検査85手順が合格した。

ガラス球の縁で屈折先を取得できないとき、元の背景がそのまま表示されていた。誘電体界面の反射率を入射と出射の両方で求め、画面外は出射方向の環境光で補うようにした。内部で一度反射して出る光も加えた。上端の検査点120箇所で、旧版では105箇所に元の縞が浮き出た。修正版では Debug／Release の実GPU・WARPで0箇所。光の式は入射角と屈折率、吸収を変えた35,000組で、反射と透過の重みの合計が1以下になることを確かめた。配布版の撮影画像は Release の検証画像と一致した。全体検査85手順が合格し、Release のウィンドウと撮影の検査は個別に再実行して確認した。式の出典は[ガラスの光の計算](MATERIAL.md#光の計算と画面内の探索)。

すりガラスの出射を可視GGX法線に沿った16方向で評価し、画面外や遮蔽で欠けた方向をその方向の環境光で補う方式に揃えた。角度ごとに近い深度の画素範囲を再構成し、少数の標本に沿う筋を抑えた。サンプルの不透明色と深度に表示枠の外側の余白を持たせ、斜め28度の接写で、上端の赤チャンネルの画素差の二乗和が研磨面の約1.9%になった。深度を使う画素の再構成が無い試作では8.4%で、縁の輝度の変化も検査で検出した。正面の背景漏れ検査と斜めのぼけを含む22項目がDebug／Releaseの実GPU・WARPで合格した。配布版の撮影画像はReleaseの検証画像と一致した。全体検査85手順が合格し、撮影サービスの検査はDebug／Releaseとも個別に再実行して確認した。[方式と出典](MATERIAL.md#光の計算と画面内の探索)

粗さ 0.075 で変わっていた代表光線と16方向の切り替えを、0.05〜0.115 で滑らかにつなげた。磨いた面は隣の画素の出射位置・方向から背景上の画素範囲を推定し、粗さのぼけをその範囲へ加える。画素の差分には、材質を共通でコンパイルする Shader Model 4.0 でも使える `ddx` と `ddy` を使う。斜め28度で粗さを 0.074 から 0.076 に変えると、RGB のどれかが4階調を超えて変わる縁の測定点は、旧版の 2659/7724 から実GPUで 23/7724、WARPで 25/7724 になった。視点を左右に0.2度ずつ移す検査を含む32項目が Debug／Release の実GPU・WARPで通った。旧シェーダーでは粗さの連続性の検査が失敗した。配布版のスタジオ画像は Release の検証画像と一致した。 全体検査85手順が合格した。Debugの撮影契約は、個別に再実行して既定の待ち時間で合格した。

ガラスの最外周に残っていた灰色の帯は、周囲の実物を反射に使えず、スタジオの環境マップだけを映していた。ガラスの反射光線にも不透明色と深度の探索を使い、粗さと光線の広がりでぼかした色を、取得できた分だけ環境マップと置き換えた。球面から壁への反射を解析的に求め、斜め27.8・28・28.2度の3視点で縞の色を照合した。修正前は各視点で約10%、修正後は約96%の測定点が期待した色の方向と一致した。24〜32度を0.5度刻みで撮った17視点でも、旧版は全視点で照合に失敗し、修正版は全視点で合格した。ガラス画像検査35項目が Debug／Release の実GPUとWARPで合格した。 全体検査85手順と配布版を確認し、配布版の画像は Release の画像と一致した。Debugの撮影契約は個別の再実行で既定の待ち時間のまま合格した。[方式と出典](MATERIAL.md#光の計算と画面内の探索)

粗さの大きいガラスでは、代表光線の周りで拾える画面色が減り、環境マップの色に寄っていた。視線から見えるGGXの微細面を8方向選んで反射を追い、フレネルとSmithの遮蔽で重み付けした。取得できなかった方向も合計の重みに残す。透過をほぼゼロにした比較用材質では、斜め28度の右縁764点で赤−青の平均が旧版の−0.08から7.39へ変わった。通常材質でも27.8・28・28.2度の3視点で壁の色に対応する暖色を確認した。 通常材質の視点を左右へ0.2度動かしたとき、色の変化量の差が8階調を超えたのは右縁764点のうち4点だった。透過を抑えた材質では24〜32度を0.5度刻みで測り、右縁の赤−青の平均は0.5度あたり最大0.38階調変わった。Debug／Releaseの実GPUとWARPでガラスの画像検査41項目、全体検査85手順、配布版を確認した。Debug／Releaseの撮影契約は、並行実行中に時間切れになったため、検証用コピーで待ち時間を延ばして個別に実行し合格した。RTX 4070 SUPERで接写を各1200フレームずつ2回測った。材質の準備完了から終了までの平均は3.318から3.326 ms/フレーム、初回のシーン準備は4.655から6.893秒だった。[反射の計算と出典](MATERIAL.md#光の計算と画面内の探索)

ガラスは生成時に線形色を使うため、同じピクセルシェーダーを通常の描画用とHDRのシーン区間用にコンパイルしていた。環境マップや影の組み合わせごとに一度コンパイルし、両方の描画経路へ同じバイト列を登録するようにした。通常と環境マップ付きの組み合わせを準備するサンプルでは、ガラスのピクセルシェーダーのコンパイルが4回から2回になった。水のように異なる色の計算を持つ材質では、各組み合わせで2回コンパイルすることを検査した。Debug／Releaseの実GPUとWARPでガラス画像を計24枚比較し、修正前とすべて一致した。配布版も同じスタジオ画像になった。 RTX 4070 SUPERで、粗さ0.46の球を斜め28度から見る接写を、各1200フレームずつ2回測った。初回のシーン準備は6.916から3.538秒、準備後の描画ループは3.316から3.319 ms/フレームだった。全体検査85手順が合格し、初回に時間切れになったReleaseの撮影契約は個別に再実行して既定の待ち時間で合格した。

ガラス見本の初回準備を、最初の描画で使う環境マップ付きの版だけに絞った。ピクセルシェーダーのコンパイルは2回から1回になった。再読込では準備済みの版だけを作り直し、後から環境マップなしの版を用意するときも同じ頂点シェーダーを使う。従来の準備 API では、ワーカーで記録する描画のために予備の版も用意できる。RTX 4070 SUPERのReleaseで、すりガラス球を斜め28度から見る1200フレームを変更前後で各2回実行した。初回のシーン準備は3.556秒から2.003秒、準備後の描画は3.324から3.319 ms/フレームだった。Debug／Releaseの実GPUとWARPで変更前と比較した24枚と、Releaseの配布版で撮影した画像はすべて一致した。全体検査85手順が合格し、並行実行で時間切れになったDebugの撮影契約は個別の再実行で既定の待ち時間内に合格した。[準備 API の使い方](MATERIAL.md#substrate-のガラス)

ガラスの背景探索で、光線を画面内に収める四平面の交点をまとめて計算し、最初の探索区間と交差させるようにした。深度の3回の絞り込みと、近い深度の色を集める4点は、それぞれ同じ順番のループとしてコンパイルする。光線が取る標本の位置、数、重みは従来と同じ。平行な面や画面に触れる光線を含む10万組の有限な区間で、従来の計算と採否および通過区間が一致した。環境マップ付きピクセルシェーダーのバイトコードは121,940から96,504バイトになった。RTX 4070 SUPERのReleaseで、すりガラス球を斜め28度から見る1200フレームを変更前後で各2回測定した。初回のシーン準備は1.984秒から1.366秒、GPUタイムスタンプの平均は1.896から1.881 ms/フレーム、準備後のフレーム間隔は3.316から3.323 msだった。Debug／Releaseの実GPUとWARPで比較した24枚と、配布版で撮影した画像は全画素一致した。全体検査85手順が合格した。並行実行中に完了しなかったDebug／Releaseの撮影契約とDebugのWARPウィンドウ契約は、個別の再実行で既定の待ち時間内に合格した。[HLSL のループ属性](https://learn.microsoft.com/windows/win32/direct3dhlsl/dx-graphics-hlsl-for)

ガラス見本が使う環境マップ付きのピクセルシェーダーを事前にコンパイルして同梱した。生成ソースが資源に保存したソースと一致したときだけ、同じDXBCを通常とHDR描画に使う。資源の欠落、材質やシェーダーの編集、登録に失敗した場合は実行時のコンパイルへ戻る。RTX 4070 SUPERのReleaseで、同じ斜め28度のすりガラスを各1200フレーム、変更前後で2回ずつ測定した。初回のシーン準備は1.359秒から0.159秒、GPU時間は1.879から1.901 ms/フレームだった。Debug／Releaseの実GPUとWARPで撮影した24枚と配布版は全画素一致した。資源の欠落、生成ソースの不一致、壊れたバイトコードでの再コンパイルも同じ画像を出した。更新ツールで同梱資源を同じバイト列に再生成できることを確認した。全体検査85手順が合格した。並行実行中に異常終了したDebugのウィンドウ検査は単独で合格した。時間切れになったDebug／Releaseの撮影検査は、検証用コピーの待ち時間を延長して合格した。[同梱版の更新手順](MATERIAL.md#substrate-のガラス)

## R4 標準材質を G-buffer と四方式の照明に接続（2026-12-13）

固定モデルの個体に割り当てた DefaultLit と Unlit の不透明・切り抜き面を、通常モデルと同じ不透明パスで描く。G-buffer は四枚を維持し、地の色・法線・発光の空き成分に金属度・粗さ・鏡面反射を保存する。個体のフェード時は同じグラフから生成した Forward 版で半透明を合成する。ライト一覧を作った後、標準材質の画像で上書きした段は照明の前に戻す。多層材質とガラスは特殊材質のパスで処理する。[使い方と配置](R3_DEFERRED.md#固定モデルの標準-surface-と照明)

Debug・Release でそれぞれ Deferred 契約 215 項目、実 GPU と WARP の標準材質 50 項目、ガラスのスロットとフェード 8 項目、GPU 計測 27 項目が合格した。切り抜いた部分と 25 灯目が影響する部分を各 1,960 画素で確認した。Release はガラスの屈折 20 項目も通り、配布物の ModelSurface.hlsli が原本と一致した。専用デスクトップで撮影し、試験時だけ DirectInput のジョイスティック列挙を無効にした。今回の検証は変更に関連する範囲に絞った。

## R4 固定モデルの個体に Surface 材質を割り当てる（2026-12-13）

`FModelSceneMaterialBinding` で個体・LOD・元の材質番号を選び、通常のモデル描画を収集するときに一致する範囲を特殊材質へ置き換える。形状は準備済みの固定モデルの各段から借り、割り当ては個体の弱参照で識別する。不透明と切り抜きは共有深度へ書き、半透明と個体のフェードは既存の奥行き順で合成する。個体を薄く描くときだけ、`EngineContent/Shaders/Material/ModelSurfaceFade.hlsl` を組み合わせ、生成した画素シェーダーの出力に個体不透明度を掛ける版を用意する。[割り当てと検証の使い方](R3_DEFERRED.md#モデル個体の材質スロットに-surface-材質を割り当てる)

Debug・Release の実 GPU と WARP の四方式で、Gold の置換、同じ個体の Blue と共有形状を使う別個体の表示、個体不透明度 0.5 と 0 を検査した。両構成で Deferred の契約 214 項目と画像 264 項目が合格した。Release の配布物ではフェード用 HLSL の同梱と配布後の起動を確認した。 フェード用 HLSL を分離した最終版は、両構成で四方式と実 GPU・WARP を組み合わせた 8 項目ずつ、およびソース検査 7 手順を再実行して合格した。 Quick は全 85 手順と、Debug・Release の既存サンプル画像 344 項目ずつが合格した。撮影は専用デスクトップで行い、時間切れになった画面撮影検査は別の作業コピーで再実行して合格した。

## R4 特殊材質を分類し、半透明モデルと屈折を合成（2026-12-12）

`CMaterial::ConfigureModelSceneSurface` は登録した材質の分類と必要な入力を gxmaterial から決める。モデルビューは半透明の通常モデルと特殊材質を同じ奥行き順に合成する。材質が要求したときだけ色と深度の画像を準備し、不透明面は D32 から一度だけ前方距離へ変換する。各ガラス面の直前に HDR 色を GPU 内で複写し、先に描いた半透明の色を含める。View やシーンを使うゲーム側は材質と形状を保持し、登録 API を通して範囲を渡す。[使い方と検証](R3_DEFERRED.md#特殊材質の分類と屈折)

Debug・Release とも実 GPU と WARP の四方式で屈折画像の 20 項目が合格。屈折率と透過率を 1 にした面では元画像との差が 0。通常の半透明との前後関係を各方式の 952 画素で確認した。DX12 デバッグレイヤーを有効にした二枚のガラスの描画でも、資源状態の警告と描画拒否は出なかった。Release 配布物に深度変換の HLSL が同梱され、配布後の起動も確認した。両構成で Deferred の契約 212 項目と画像 256 項目、サンプル画像 344 項目が通り、Quick 検査は全 85 手順が合格した。撮影は専用デスクトップを使用し、タイムアウトした検査は作業コピーを分けて再実行した。試験時だけ DirectInput のコントローラー列挙を無効にした。

## R4 不透明な特殊材質の Forward パス（2026-12-12）

固定モデルビューに不透明な Surface 材質や独自のシェーダーを記録する入口を追加した。Deferred の照明後、G-buffer の D32 と同じ深度へ Forward で色と深度を書き、既存の半透明合成がその深度を読む。追加の深度画像や深度の複写は不要。特殊材質が変更したライトの束縛は半透明の前に戻し、クラスタ一覧は作り直さない。StaticModel の錆板を通常の不透明板の手前と奥に置いて確認できる。Debug・Release とも、実 GPU と WARP で四方式の遮蔽・合成を含む20項目が合格した。Deferred の契約211項目と画像236項目、全サンプルの画像344項目も両構成で合格した。従来の描画先命令と共有深度の命令を分け、DxLib・Null の資産検査を両構成の全ワーカー数で再確認した。Quick 検査は85手順、Release 配布物も合格した。初回の並行実行で時間切れになった Debug の撮影検査は、同じ待ち時間のまま個別に再実行して合格した。[指定方法と検証](R3_DEFERRED.md#不透明な特殊材質を-forward-で描く)

## R4 ゲームの既定描画方式（2026-12-12）

ゲーム起動時の `--scene-render-path` から、対応する固定モデルビューの既定方式を指定できるようにした。方式を使うビューは `SetModelSceneView` で登録し、個別の方式も指定できる。共通の `CModelSceneView` が描画先の更新とオブジェクトの命令の取り込みを受け持つ。未対応の命令が混在した場合は元の順序で再生し、オーバーレイをその後へ描く。[設定と対象範囲](R3_DEFERRED.md#ゲームの既定方式)

Debug・Release の実 GPU と WARP で、ゲームの既定方式を変えて四方式を描いた。既定を Deferred+ にし、ビューで Forward を指定した画像は、Forward を既定にしたときの PNG と4条件すべてで一致した。起動引数の値なし・空・未知の値・重複・対応外のバックエンドを明示的に拒否することも両構成で確認した。Deferred の契約209項目と画像216項目、全サンプルの画像344項目は両構成で合格。全体の Quick 検査85手順と Release 配布物も合格した。初回の並行実行でウィンドウ検査は WARP のアクセス違反、撮影検査は時間切れになった。どちらも個別の再実行で、同じ実行ファイルと既定の待ち時間で合格した。

## R4 固定モデルの材質単位の半透明（2026-12-11）

OBJ/MTL と FBX の材質に GXSurfaceBlend Translucent を追加した。不透明・切り抜き・半透明が混ざる選択段を材質ごとに振り分け、ビュー内の半透明面をモデル横断で奥から合成する。個体のフェードと明示した奥行きキーも利用できる。Deferred 系は不透明面の深度と照合して Forward または Forward+ で合成する。[材質の指定・描画順・サンプル](R3_DEFERRED.md#材質ごとの半透明)

画素検査では、同じモデルの前後のガラスに別モデルのガラスを挟んだ。個体の登録順を変えた画像は検査範囲で全画素一致した。銅・格子・濃淡のあるガラスと個体不透明度 1、0.5、0 の合成色を投影と原画から求めた値と照合した。比較用のコピーでガラスの材質の不透明度を変更すると検査が失敗することも確認した。

Debug・Release の各構成で、実機と WARP の四方式を確認した。最終ビルドで Deferred の契約 207 件、モデルの契約 384 件、Release 配布物が合格した。半透明の順序・深度書き込み・キャッシュ用の 3 件を含む Deferred の変異 27 件を検出した。既存のアセット検査は Debug・Release とも再試行で成功した。

材質だけで全範囲が半透明になるビューでは不透明区間の GPU 問い合わせを作らない。ゲームの既定方式とビュー単位の指定は上の節を参照。不透明な特殊材質の明示登録は上の節を参照。

## R4 固定モデルの材質単位の切り抜き（2026-12-11）

OBJ/MTL と FBX の材質に指定した GXOpacityCutoff を、モデルの詳細度と材質範囲ごとに四方式へ渡す。格子の穴は色と深度を通し、前板を半透明にしても穴の位置を保つ。この段階では切り抜き指定のない透過画像を含むビューは元の描画へ戻っていた。[指定方法と再現用の配置](R3_DEFERRED.md#材質ごとの切り抜き)

Debug・Release とも実機と WARP で五つの配置を四方式ずつ撮影した。格子の元画像と投影から予測した穴・桟、奥の壁・ガラス、前板の半透明合成がすべて期待値と一致した。試験用コピーだけで材質の不透明度を 0.70 から 1.00 に変えると、ガラスが見えるはずの穴の誤りを画像検査が検出した。Deferred の変異 24 件をすべて検出した。

Debug・Release のビルドと Quick 85 手順、Release 配布物の検証を完了。各構成でサンプル画像 326 件、Deferred 画像 192 件、モデル取り込み・骨格の契約 372 件を確認した。Debug の既存ウィンドウ検査は、他の画像検査の実行中に WARP ドライバー（d3d10warp.dll）内で 2 回異常終了した。画像検査が終了してから同じ実行ファイルを単独で 2 回実行し、いずれも全項目が成功した。並列実行との因果関係は未確定。

## R4 モデルビューのライト一覧があふれたときの描画（2026-12-11）

`--model-scene-lights=24` と `25` で同じ不透明板と半透明板を四方式で比較できる。Forward+・Deferred+ は実際の GPU 一覧から超過印を読み、画面とログに区画数を出す。診断時だけ同期して読み戻す。板の表裏を OBJ の座標変換に合わせて直し、二灯の見本も拡散光が当たる向きにそろえた。[比較条件・API](R4_LIGHT_CULLING.md#モデルビューのライト一覧があふれる境界)

Debug・Release の実機と WARP で 24 灯は 0、25 灯は 11,960 / 14,720 区画が超過。Forward+・Deferred+ と対応する全灯評価は HUD 下の全画素で一致し、25 灯目で不透明部・半透明部とも色が変化した。Quick 検査 85 手順と Release 配布物を確認済み。

## R4 モデルビューのライト数と区間別 GPU 時間（2026-12-11）

通常のゲームオブジェクト・ECS のモデルビューで四方式の計測が可能。GPU の問い合わせはビューが所有し、区間と灯数を同じ記録から回収する。`StaticModel` の `--model-scene-timings` が使用例。区画別ライト一覧の構築、不透明面、Deferred 照明、半透明合成の各区間を画面とログで確認できる。[計測方法と対象範囲](R4_LIGHT_CULLING.md#モデルビューの-gpu-時間)

Debug・Release とも、実機と WARP で四方式の計測オン・オフを比較し、HUD の下の全画素が一致した。Quick 検査 85 手順と Release 配布物を確認。Debug のウィンドウ検査と Release のアセット検査は初回にタイムアウトし、同じ実行ファイルによる再検査で合格した。初回の原因は未特定。[四方式の GPU 実測値](R4_LIGHT_CULLING.md#実測例2026-12-11)

## R4 固定モデルの半透明を不透明面の深度で合成（2026-12-11）

個体の不透明度を共有形状から独立して取り込み、四方式で不透明面と半透明面を描き分ける。Deferred+ の半透明は照明済みの HDR 色へ Forward+ で重ねる。半透明個体は全オブジェクトの入力をまとめて奥から手前に並べる。画像や頂点が透ける材質、切り抜き、スキニングは対象外。[呼び出し方・描画順・制限](R3_DEFERRED.md#個体の不透明度と描画順)

Debug・Release の実機 DX12 と WARP で、半透明の二枚を重ねた場面は四方式ともゲーム表示領域の RGB 最大差 0。各層を単独で撮った色から求めた合成値とも照合した。手前・背面・同じ深度、登録順の反転、不透明度 0、画像を貼った材質と画像のない材質の混在を検査し、元画像に透明な画素がある場合の通常経路への復帰も確認した。 Debug・Release ともにモデル／G-buffer 契約 166 項目、Deferred 統合画像検査 150 項目、既存 DX12 サンプル画像検査 326 項目が合格。全体の Quick 85 手順と Release 配布物も確認した。

この時点の次の対象だったモデルビューのライト数・GPU 時間の計測は上の節に記録した。材質範囲ごとの切り抜き・透過とゲームの既定方式も上の節に記録した。

## R4 シーンのオブジェクトと ECS 描画をビュー単位で収集（2026-12-11）

`CScene::SetObjectDrawPass` に処理を登録したビューでは、可視オブジェクトと ECS が記録した命令を描画順にまとめる。不透明な固定モデルは `CModelSceneCommands::CaptureSpans` と `CModelSceneRenderer` で四方式に渡せる。入力に未対応の命令や半透明材質があれば、置き換え途中の出力を破棄し、元の範囲を元の順序で再生する。オーバーレイはその後で描き、被写体指定や高解像度の再撮影には元の命令を使う。[使い方と所有期間](R3_DEFERRED.md#ゲームオブジェクトと-ecs-の描画を集める)

Debug・Release ともにモデル描画の契約156項目と実機 DX12／WARP の画像検査30項目が合格。再収集、パスの実行中の差し替え・解除、撮影、容量超過、借用した形状と姿勢の寿命を検査した。半透明材質を混ぜても両方の模型が残り、通常経路に戻した Forward と Deferred+ の画像は一致した。変更前の手組み入力と今回のシーン収集を実機 Debug で比較し、四方式それぞれでゲーム表示領域の全画素が一致した。 全体の Quick 検査85手順が合格。Debug・Release ともに既存の DX12 画像検査326項目、Deferred 統合画像検査108項目が通り、Release 配布物も確認した。

`StaticModel` の方式選択時は、左の模型をゲームオブジェクトの `Draw` が、右の模型を ECS 描画システムが記録する。この時点での次の対象だった不透明モデルと半透明モデルの合成は、上の節に記録した。

## R4 ゲームの固定モデルとライトで四方式を選択（2026-12-11）

`StaticModel` に `--model-scene-path=forward|forward+|deferred|deferred+` を指定すると、同じ `Draw.Model` と `PushLight` を製品側のモデル描画へ渡す。方式のためにゲーム側でシェーダーを書く必要はない。個体行列と全灯を固定し、各ビューで詳細度を決定する。描画先の部分的なクリアや未対応命令の無視を避けるため、取り込みと出力をそれぞれ全体単位で確定する。[API と対象範囲](R3_DEFERRED.md#ゲームのモデルとライトを四方式で描く)

別の Windows デスクトップで、Debug／Release ともにモデルシーン・G-buffer の契約138項目、実機 DX12 と WARP のモデルシーン画像検査計24項目が合格。Forward と Forward+、Deferred と Deferred+ の各組は画素差0、Forward と Deferred の最大差は8ビット色で1。材質を白にしても暖色点光源と寒色スポットの寄与が現れた。深度1の遠平面の面を、同じ深度でクリアされた背景と区別する検査、点光源・スポットライトの中心と到達距離の境界の検査も含む。

この段階では入力をゲームが明示的に組み立てていた。シーンのオブジェクトと ECS からの収集は上の節で対応した。切り抜き・半透明とゲームの既定方式も上の節に記録した。不透明な特殊材質の明示登録も上の節に記録した。方式の自動選択は残る。

## R9 同一フレームの CPU 遮蔽カリングを試験接続（2026-12-09）

Claude の未コミット実装を引き継ぎ、CPU の遮蔽記録を DX12 の描画実行側に接続した。`--occlusion-culling` で試験でき、`--no-occlusion-culling` で無効にできる。通常起動では無効。

- DX12 の描画実行サブシステムが記録を所有して、同じフレームの命令列へ貸す。描画窓口の深度の版を照合する。フレーム開始、描画先切り替え、深度消去、外部の描画などで以前の面を忘れる。
- 遮蔽に使うのは、画像を貼らない三角形が同期経路で記録され、通常の深度比較で書けると確認できた場合。まとめた図形は記録後に覚え、まとめて記録できないときは個別に成功した図形を覚える。GPU Forward に登録しただけの図形を遮蔽の根拠に使わない。モデルとメッシュは境界で遮蔽を判定する対象にできる。骨で変形するモデルの面も遮蔽物には使わない。
- `RunGeometryOcclusionTests.ps1` はウィンドウなしで動き、共有辺、覆われていない隙間、深度の差、近い面での切り取り、描画先・版の変更、画面内の面積の見積もりなどを検査する。重なる斜めの三角形については、画素中心を個別に調べる独立した参照計算と比較し、見える画素を持つ箱が省かれないことも確かめた。`RunAllChecks.ps1` で実行し、Debug／Release の各38項目が合格。`RunForwardMeshTests.ps1` では成功した壁、失敗したバッチ、記録未確定の Forward、深度消去と外部の版更新、深度を上書きして通常の比較へ戻す場合を検査する。両構成で各485項目が合格。
- Release 配布物を別デスクトップで起動し、Geometry3D の実機と WARP、Deferred の実機で、GPU Forward を無効にした条件の遮蔽カリングのオン／オフを比較した。3条件の PNG は同一。ログは `D:/CodexVerification/r9-occlusion-handoff-20261209/OcclusionImages.log`。
- Release の実機で、壁の後ろに小さな立方体144個を並べ、見える図形を手前と壁の外に置いた。GPU Forward は無効、図形のまとめ描きは有効。別デスクトップでオフ・オン・オン・オフの順に各241フレームを実行し、最後の120フレームを集計した。オンの2回とも1命令列で最大144個を省き、オフは0個。4枚の PNG は同一。フレーム間隔は4回とも2.94 ms、CPU のフレーム処理区間 `open` はオフ 0.41／0.42 ms、オン 0.55／0.56 ms で約0.14 ms 長かった。この場面では遮蔽によるフレーム時間の改善が確認できず、通常起動では無効のままとする。ログは `D:/CodexVerification/r9-occlusion-wall-20261209/Wall.log`。
- 同じ壁シーンに `--no-shape-batching` を加え、図形を個別に提出した。オフ・オン・オン・オフの順に各241フレーム。オンは最大144個を省き、オフは0個。PNG は前回のまとめ描きありの結果とも一致した。CPU の `open` はオフ 0.75／0.76 ms、オン 0.62／0.63 ms で約0.13 ms 短かった。フレーム間隔は4回とも2.94 ms。別の4回で GPU 時間も計測し、まとめ描きありはオフ・オンとも0.07 ms、個別提出は0.07→0.06 ms（ログの分解能0.01 ms）。計測の取りこぼしは0。個別提出が多い場面では CPU 時間を減らせるが、この場面のフレーム間隔は変わらない。ログは `D:/CodexVerification/r9-occlusion-unbatched-20261210/Unbatched.log` と `D:/CodexVerification/r9-occlusion-gpu-timing-20261210/Timing.log`。
- 別デスクトップの実機（DX12 Release）で、321×193 の描画先に青い壁を描いて背後の赤い箱を省き、193×129 の描画先へ切り替えると、明示的に深度を消去せず同じ赤い箱が見えた。元の描画先へ戻ると実際の深度は保持されており、青い壁が見えた。オンは最大1件を省き、オフは0件。両方の PNG は同一。検証用の場面とログは `D:/CodexVerification/r9-occlusion-target-switch-20261210/` に置いた。
- `RunRenderThreadTests.ps1` で、同期と待たない描画先切り替えの両方が深度の版を進めることを確認した。3D の描画、クリップの設定と解除、深度消去、外部命令、新しいフレームでも版が進み、通常の2D描画では版を保つ。Debug／Release ともワーカー数 0・1・4・15 の各129項目が合格した。
- 今回の実行検査は変更に関係する契約と撮影に絞った。

## R9 固定モデルの Forward インスタンシング（2026-12-10）

- DX12 では `--forward-mesh-instancing` で、連続する同じ単一材質の固定モデルを最大64個まで1回で描く。対象は画像なし、不透明、通常の深度比較と書き込みが有効な `Draw.Model`。比較には `--no-forward-mesh-instancing`、提出数の採取には `--forward-mesh-instancing-stats` を使う。個別側の数は描画窓口で受け付けた数、インスタンス側の数は同期で記録できた数。
- 命令を実行する側が不変の形状を共有所有し、個体ごとのクリップ・配置・逆転置の行列を値で持つ。光と材質・深度の値はグループで共有する。2D・描画先・深度消去・カメラ・ライト・材質・場面の境界を越えて順序を入れ替えない。視錐台で省ける個体は先に除く。CPU 遮蔽カリングと同時に指定したときは、個別の深度記録を優先する。
- DX12 は既存の頂点・添字とフレームの転送領域を再利用する。シェーダーは `SV_InstanceID` で定数バッファ `b7` の個体行列を読み、`DrawIndexedInstanced` を1回記録する。行列は1個体192バイトで、2〜64個の段階に合わせて最大12 KiBを転送する。グループを断られたら、元の順序で個別 Forward を試し、必要な個体だけ CPU で描く。
- RTX 4070 SUPER の Release で、照明つき128個、立方体と半透明を間に挟む128個、3材質のモデル、標準見た目、1,024個の5条件を別デスクトップで撮影した。有効・無効の PNG は全条件で完全一致。1,024個は1,024回の個別提出から16回のインスタンス描画、標準見た目の128個は128回から2回。3材質は両方とも384回。Debug でも、描画順を変えてはいけない境界を挟むケースと標準見た目で、画像と提出数が一致した。サンプルは分類キー付きの `BeginScene3D` / `EndScene3D` を通し、途中に描画や状態変更があればそこで区切る。
- 同じ実機で、1,024個を描く 1280×720 の場面を互換見た目・垂直同期なしでオフ・オン・オン・オフの順に255フレームずつ動かし、後半120を計測した。オフ2回／オン2回の CPU フレーム処理区間は 2.61・2.50／0.65・0.62 ms、GPU 計測区間は 5.48・5.16／0.10・0.12 ms、フレーム間隔は 8.25・7.83／2.94・2.94 ms。計測の欠落は0で、4枚の PNG は一致。CPU 遮蔽カリングも併用すると、128個の場面は128回の個別提出に戻り、画像は一致した。ログは `D:/CodexVerification/r9-forward-instancing-20261210/`。
- 回帰検査では、色と順序、逆転置の行列、64個の上限、共有形状の版、深度消去、グループを断られた後の個別 Forward と CPU の復帰を確認した。Forward Mesh は Debug／Release 各511項目、描画スレッドは両構成とワーカー数 0・1・4・15 の各131項目が合格。描画スレッドは個体数が待ち行列へのコピーで保たれることも検査する。
- Debug／Release で見本とゲームをビルドし、Release 配布物も検証した。配布物の検査では、すでに同梱されていた CORE-MATH のライセンスを期待一覧に足した。新しい Forward の HLSL は配布物でも作業コピーと一致し、配布したゲームと見本を起動できた。
- `RunAllChecks.ps1 -SkipBuild -Quick` は85手順中84手順が初回で合格した。DX12 のサンプル画像は Debug 268項目、Release 255項目。Release のキャプチャだけ `NativeGameContract` の30秒制限で時間切れになり、別デスクトップでキャプチャ一式を単独再実行して、実機・WARP と UI 有無の全条件が合格した。初回と再試行はそれぞれ `QuickSuite.log` と `CaptureRetry.log` に残した。
- まず同じ固定形状の繰り返しに適用した。画像付き材質の不透明判定、複数材質の順序を保つまとめ方、骨の行列転送の共有、VAT、静的 meshlet と間接描画は R9 の続き。
- 参考にした仕様は、共有できるシェーダーの値と個体値の分け方、描画スレッドへ渡すデータの所有、DX12 の個体数と識別子。 [Epic の Mesh Drawing Pipeline](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine#drawcallmerging)・[Epic の描画スレッド](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)・[Microsoft の DrawIndexedInstanced](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-drawindexedinstanced)

## R9 骨の行列の転送を共有（2026-12-10）

- DX12 の `--shared-skin-palettes` は、不変の骨行列を同一の描画記録区間で1回だけ転送する。材質範囲ごとの描画順を保持し、色と影の描画で同じ行列配置と骨数の段階を使う。比較するときは `--no-shared-skin-palettes`、転送の計測には `--dx12-shared-constant-stats` を使う。
- モデルの姿勢が変わると、既存のモデルストアが別の不変配列を作る。Forward はこの所有権を添えて提出し、描画スレッドの待ち行列も配列を保持する。借用だけの行列は呼び出しの中で複写する。元の行列よりシェーダーの宣言が長いときは、実際の行列だけを読み、転送先の残りをゼロで埋める。
- DX12 は転送予約番号が同じ間だけ GPU アドレスを共有する。描画先を開き直すと新しい予約で転送する。GPU が読む領域の寿命は既存の転送アリーナと完了フェンスが管理する。待ち行列の40 MiB の見積もりも、描画先を切り替えるまで同じ不変定数を一度だけ数える。既に計上したフレーム全体の使用量は描画先を切り替えても持ち越す。
- 実機と WARP で、動く1体、標準見た目の64体、互換見た目の300体を比較した。Debug／Release とも有効・無効の PNG が一致した。79骨・7材質の Faputa で、1体あたりの定数転送は 43,008→15,360 バイト、300体では 12,902,400→4,608,000 バイト。300体の同一姿勢を各6回、計1,800回再利用した。
- Release で1,500体の全材質を描くと、有効時の定数転送は 23,040,000 バイト、1,500個の姿勢を計9,000回再利用し、41,472,000 バイトの転送を省いた。描画拒否やフレーム脱落の警告なしで撮影した。無効時は転送予算に達して CPU の代替経路に入り、フレームを落として45秒の制限内に撮影できなかった。 有効時はサンプル上限の2,000体でも、14,000材質範囲を GPU に提出し、定数転送30,720,000バイト、再利用12,000回、描画拒否と脱落の警告0件で撮影した。
- RTX 4070 SUPER、1280×720、垂直同期・視錐台カリングを無効にして300体をオフ・オン・オン・オフの順に各255フレーム実行し、後半120フレームを比較した。CPU のフレーム処理区間は 6.76・6.94→6.51・6.59 ms、GPU 計測区間は 13.51・13.56→12.49・12.48 ms、フレーム間隔は 20.45・20.68→19.16・19.24 ms。GPU 計測の脱落は0で、4枚の PNG は一致した。
- Forward の回帰検査は Debug／Release 各520項目。描画スレッドは両構成とワーカー数0・1・4・15の各142項目が合格した。描画先の変更、姿勢の変更、ゼロ埋め、借用配列の複写、待ち行列の所有、転送予算を確認した。別デスクトップでの比較記録は `D:/CodexVerification/r9-shared-palettes-20261210/` に置いた。
- Debug／Release のゲームとサンプルをビルドし、`RunAllChecks.ps1 -SkipBuild -Quick` の85手順と Release 配布検査が合格した。サンプル画像検査は Debug 271項目／Release 258項目で、追加した300体の比較では再利用の計測と画像の完全一致を確かめた。
- 参照したのは不変な描画データの所有とアップロード領域の寿命。 [Epic の描画スレッド](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)・[Epic のスキンメッシュ描画](https://dev.epicgames.com/documentation/en-us/unreal-engine/skeletal-mesh-rendering-paths-in-unreal-engine)・[Microsoft のフェンスによる資源管理](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management)

## R9 画像なしの複数材質のインスタンシング（2026-12-10）

- `--forward-mesh-instancing` の対象を、すべての材質範囲が画像なしの不透明な固定モデルへ広げた。モデルを作るときに頂点が材質色を持つため、GPU が使う結び付けは全範囲で共通になる。正しい連続範囲を検査してから全添字をそのまま1つのインスタンス描画へ渡し、個体と三角形の順序を保つ。
- GPU がグループを断ったときや、複数材質の個体が1つだけのときは、元の材質範囲ごとに Forward へ提出する。個別の範囲も断られた場合は、最後に描けた範囲の続きから CPU の経路へ渡す。画像付きの範囲を含むモデルは個別に描く。
- Debug／Release の実機で、3材質範囲を持つ Pyramid を128個描いた。標準・互換表示とも、384回の個別描画から2回のインスタンス描画に減り、両方の PNG は完全一致した。同じ深度で2個体の別材質が重なる場面でも PNG が一致し、後から描く個体の金色が重なり部分に残った（4回から1回）。
- Forward の契約検査は Debug／Release 各530項目が合格し、結合した添字範囲、画像付き範囲の除外、GPU が断った後の材質順、成功済みの範囲の二重描画がないことを確かめた。両構成で既存・追加のインスタンシング画像検査7項目と、ソース書式・互換台帳・DX12 構成の検査も合格。撮影は別デスクトップで行い、記録は `D:/CodexVerification/r9-multi-material-instancing-20261210/`。
- 共有できる結び付けと個体ごとの値を分ける考え方、添字つきインスタンス描画の契約を参照した。 [Epic の Draw Call Merging](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine#drawcallmerging)・[Microsoft の DrawIndexedInstanced](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12graphicscommandlist-drawindexedinstanced)

## R9 同じ不透明テクスチャを使う固定モデルのインスタンシング（2026-12-10）

- `--forward-mesh-instancing` は、すべての材質範囲が同じ不透明な RGBA8 テクスチャを使う固定モデルにも対応する。頂点の色と添字順を保ち、画像付きの個別描画と同じアルファ合成を使う。別の画像を使う材質、画像あり・なしの混在、透明な境界色を使うサンプラー、通常と異なる合成は個別に描く。
- DX12 の画像資源が、CPU から受け取った元の段と縮小段の全画素でアルファが 255 だと確認する。全画素の更新で確認をやり直し、GPU の書き込み先や画像のコピー先では確認を無効にする。描画をまとめるときと記録するときに確認し、条件が変わったときは元の個体・材質順で描く。 [同じシェーダー設定の描画をまとめる構成](https://dev.epicgames.com/documentation/en-us/unreal-engine/mesh-drawing-pipeline-in-unreal-engine#drawcallmerging)・[D3D12 の透明な境界色](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_static_border_color)
- モデルを取り込むとき、別の材質番号が同じ外部の拡散画像ファイルを参照していれば、そのモデル内で読み込みと画像番号を共有する。材質番号と元の描画範囲は保つ。画像はモデルの共有資源が所有し、複製したモデルと借用中の描画ビューがすべて手放した時点で解放する。
- 既定の GPU スキニング形状が元モデルを保持し続ける循環参照を解消した。既定形状を貸すビューは、その形状を所有する元モデルを保持する。非表示などを反映した個体専用の形状では、形状が元モデルを保持する。モデルを削除したあともビューを使え、最後のビューを手放すと画像も解放する。
- ModelRig は Debug／Release の各299項目が合格した。同じ外部ファイル、同名の別ファイル、読み込み失敗、複製モデル、既定と個体専用のスキニング形状で、描画ビューと画像の解放順を検査した。RenderTarget は両構成で実機と WARP 各75項目が合格し、CPU 更新や GPU コピー時の確認結果を読み戻した画素と照合した。ログは `D:/CodexVerification/r9-textured-instancing-20261210/`。
- Forward は Debug／Release の各537項目が合格した。透明な境界色や加算合成の個別描画、まとめたあとで画像の不透明の確認が無効になったときの再提出も検査した。
- RTX 4070 SUPER と WARP を使い、別デスクトップで Debug／Release 各16項目を確認した。標準・互換表示とも、不透明な同じ画像を使う2個体では4回から1回にまとまった。透明部分のある画像と別々の不透明画像は4回のまま描き、どの条件でも有効・無効の画像は完全に一致した。2材質の固定モデル1,024個を実機の Release で描いたときは、1フレーム2,048回の描画を16回にまとめ、比較した4枚の画像がすべて一致した。ログは `PublishedCandidateDebug/Validation.log`、`PublishedCandidateRelease/Validation.log`、`WARP/`、`Performance.log`。
- 全体検査の終了後に、同じ1,024個の場面を 1280×720・互換表示・垂直同期なしで、オフ・オン・オン・オフの順に測り直した。各回の後半120フレームでは、CPU のフレーム処理区間が 4.33〜4.34 ms から 0.60〜0.61 ms、GPU 計測区間が 9.00〜9.07 ms から 0.11〜0.12 ms、フレーム間隔が 13.45〜13.54 ms から 2.94 ms に短縮した。GPU 計測の欠落は0だった。
- Debug／Release とも、ライブラリ、ゲーム、サンプルを警告・エラーなしでビルドした。Release 配布物の起動と同梱内容の検査も合格した（`Package.log`）。
- `RunAllChecks.ps1 -SkipBuild -Quick` の全85手順が合格した。DX12 サンプル画像は Debug 290項目、Release 277項目。ウィンドウを使う検査は別デスクトップで実行した（`QuickSuite.log`）。

## R9 固定モデルの meshlet と DX12 の間接描画（2026-12-10）

- `--meshlet-indirect` で、固定モデルの材質範囲を meshlet（三角形の小さなまとまり）に分け、Forward で元の順にまとめて間接描画する。`--meshlet-frustum-culling` は同じ間接描画を使い、視錐台の外にあるまとまりを GPU で省く。`--no-view-culling` を併用すると可視判定なしの間接描画になる。`--meshlet-indirect-stats` で提出した引数の件数と GPU 判定の有無を確認できる。
- 取り込み時に、元の添字範囲、局所添字、元の頂点番号、材質と詳細度、外へ丸めた境界球を作る。既定は異なる頂点64個・三角形126個まで。片面材質で面の向きが半球に収まる場合は、法線の円錐も保持する。データは複製モデル間で共有し、固定形状のビューと一緒に保持する。変形・非表示で形状を作り直したビューには元の分割を渡さない。資産の予算に入らないときは通常の形状を使う。 [Microsoft DirectXMesh の構成](https://github.com/microsoft/DirectXMesh/wiki/ComputeMeshlets)
- GPU は通常の描画と同じ命令列で、モデルの座標へ移した視錐台の各面と境界球を比べる。見えない範囲の添字数だけを0にし、同じ深度でも元の描画順を保つ。間接描画には既存の頂点・添字と転送領域を使う。範囲の不整合や引数領域・転送予算の超過、パイプラインの準備失敗では、元の添字範囲を一度に描く。
- 対象は2個以上のまとまりがある不透明な Forward 材質範囲。透過、変形、影の深度、CPU 遮蔽カリングを個別に処理し、インスタンシングが成立する場合は既存のまとめ描画を使う。視錐台に続く片面の判定は次節に記載。Hi-Z は後述の単一サンプル D32 に対応する。固定モデルの詳細度の切り替えは後述。Deferred 系への接続は引き続き R9 の対象。 [Direct3D 12 の間接描画と GPU カリング](https://learn.microsoft.com/en-us/windows/win32/direct3d12/indirect-drawing-and-gpu-culling-)
- ModelRig の Debug／Release 各326項目で、元の添字の完全な復元、材質境界、設定と容量の上限、境界球、所有権と変形時の分離を確認した。GraphicsPipeline の実機・WARP 各126項目では GPU が書いた引数を読み戻した。視錐台外の引数だけ添字数が0になり、境界と交差する範囲、極小の法線を持つ平面、反転・非一様拡大で見える範囲を保持した。SDK のデバッグ層は両構成とも有効。
- RTX 4070 SUPER と WARP の Debug／Release 各8項目で、直接描画・間接描画・GPU カリングありの PNG が、標準・互換表示それぞれで完全に一致した。同じ深度で金と青の材質が重なる部分では、後から送った青を保持した。各材質範囲の6件の間接引数と、GPU カリングを記録したことも確認した。ログは `D:/CodexVerification/r9-meshlet-fixture-20261210/`。
- 描画スレッドは Debug／Release とワーカー数0・1・4・15の各144項目が合格した。借用した分割と行列を待ち行列へ残さないことを含む。新しい `MeshletCull.hlsl` は Visual Studio のシェーダー一覧と Release 配布物に含み、配布物の内容と起動の検査も合格した。ライブラリ・ゲーム・サンプルは両構成で警告とエラーなし。ログは `D:/CodexVerification/r9-static-meshlets-20261210/`。
- 同じ形状を直接・間接・視錐台判定ありで各2回描いた。1280×720 の RTX 4070 SUPER で、2材質・計226,272三角形の場面では、各材質の間接引数が1,831件だった。6枚の画像は完全一致。後半120フレームの GPU 計測は各回で直接0.04 ms、視錐台判定あり0.04〜0.07 msだった。この場面では高速化を確認できず、通常起動は直接描画を使う。転送データの GPU 常駐と、元の順序を保つ可視引数の詰め直しは次の計測対象。ログは `Performance/Timing.log` と `Performance/ArgumentCounts.log`。
- `RunAllChecks.ps1 -SkipBuild -Quick` は85手順中84手順が初回合格。Release のサンプル画像は285項目が合格した。Debug のサンプル画像は、Materials の1回の撮影で画像と描画先の作成に失敗し、露出と未対応警告の2項目が失敗した（全298項目）。meshlet の比較は通過。別デスクトップで同じ HDR 検査を単独実行し、露出を含む19項目が合格した。初回のログは `QuickSuite.log`、再実行は `MaterialsExposureReplay/Debug-default/Validation.log`。

### 片面描画での法線コーン判定（2026-12-10）

- `--meshlet-cone-culling` は視錐台判定に加え、全三角形がラスタライザーで捨てる向きになるまとまりを GPU で省く。表面を描く場合と裏面を描く場合の両方に対応する。`--meshlet-indirect-stats` は実際に記録した判定の種類を表示する。`--no-view-culling` を併用すると間接描画だけになる。
- 透視投影・正射影とも、頂点を描くときと同じ行列から投影後の面の向きを求める。片面の材質で法線コーンが有効な場合だけ使う。両面描画の指定、画面端や手前・奥の面での切り取り、細い三角形で画素への丸めが表裏を変えうる場合は GPU の通常描画へ残す。左右反転や軸ごとの拡大率も同じ行列に含む。 [Direct3D の表裏と画素格子への丸め](https://microsoft.github.io/DirectX-Specs/d3d/archive/D3D11_3_FunctionalSpec.htm)
- 取り込み時に、各まとまりの三角形の面積の下限を保存する（形式第2版）。面積の下限は画素上で丸めた後も向きが保たれるかの判定に使う。転送量は視錐台だけなら従来どおり1件24バイト、法線コーンを使う場合は44バイト。 [DirectXMesh の境界球と法線コーン](https://github.com/microsoft/DirectXMesh/wiki/ComputeCullData)
- GPU の引数を直接読み戻し、正射影・透視・反転・せん断を検査する。Near 0.1／Far 1000 で距離10に置いた表裏の面は、捨てる側だけ添字数が0になった。Debug の WARP で、独立したコピーの面の符号を逆にすると25件、画素丸めの誤差を無視すると極細三角形の3件が失敗した。記録は `D:/CodexVerification/r9-meshlet-normal-cone-20261210/Mutations/Results.log`。
- Debug／Release とも、RTX 4070 SUPER と WARP の描画契約は各300項目、CPU は27項目が合格。Forward は通常542項目と起動設定別の各5項目（3設定）、ModelRig は327項目が合格。別デスクトップで、前面のみ・背面のみ・両面それぞれについて通常描画と GPU 判定の画像が完全に一致した。逆の向きで重ねた金色と青色の板は、描く側を変えると重なりの色も切り替わる。記録は `D:/CodexVerification/r9-meshlet-normal-cone-20261210/`。
- 147,456三角形の板を2材質で重ね、直接・視錐台のみ・法線コーン併用の3経路を2回ずつ、同じカメラで計測した。RTX 4070 SUPER、1280×720で6枚の画像は完全一致。後半120フレームの GPU 計測値は直接0.03〜0.04 ms、視錐台のみ0.05 ms、コーン併用0.04 ms。材質ごとの間接引数は2,423件と26件で、これは可視判定前の件数。直接描画に対する短縮は確認できず、通常起動の設定を維持した。記録は `Performance/Timing.log` と `Performance/ArgumentCounts.log`。
- 全体85手順は初回83手順が合格した。Debug の描画先検査は最初の DX12 アプリが45秒でタイムアウトし、サンプル画像検査は Materials が最初のフレームに入れず撮影を中断した。両手順を別デスクトップで最初から単独再実行し、描画先の6起動条件とサンプル画像308項目が合格した。初回の停止原因は未確定。Release のサンプル画像295項目、配布物の起動と `MeshletCull.hlsl` の一致も確認した。初回は `QuickSuite.log`、再実行は `Replay/QuickSuite.log` を参照。

### 同一フレームの Hi-Z 遮蔽判定（2026-12-10）

- 明示した単一サンプルの D32 を先行パスで全面消去し、遮蔽物を描く。同じフレームでその深度を保持して次のパスを開くと、GPU が 2×2 ずつ最遠深度を求め、1×1 まで縮小する。奇数寸法の最後の行・列も含み、不正な値は背景と同じ最遠値にする。パス途中の全面消去も初期化として認識する。フレームごとに最大 1,024 個の深度番号を追跡し、別の描画先や同じキューの完了待ちを挟んでも、戻った先の D32 から階層を作る。
- 固定・不透明モデルの Forward は `--meshlet-hiz-culling` で試せる。利用者のグラフは `FRenderGraphPassDesc::bUseHierarchicalDepth` と `FGraphicsPipelineDraw::bCullMeshletsWithDepth` でパスと対象描画を選ぶ。全画面の通常深度で、候補の境界球の最前面が投影範囲内のすべてのセルより奥にある場合だけ、添字数を 0 にする。同一深度、手前のクリップ面をまたぐ球、非対応の深度比較は描画を残す。[パスの登録例](R3_RENDER_GRAPH.md#dx12-で同じフレームの深度を使って遮蔽を判定する)
- 深度を消去するか、以前より奥の深度を書ける命令を記録すると、そのパス内の後続描画で階層を使わなくなる。次の対象パスでは実際の D32 から作り直す。階層バッファの割当は提出中を含め 64 MiB までとし、再利用は同じキューの GPU 完了後に限る。通常の深度テストは常に維持する。[Microsoft の資源状態と同期](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)
- RTX 4070 SUPER、Release、1280×720、8,192 まとまり、524,288 三角形で間接描画を比較した。各条件を16回暖機し、96回の GPU 時間の中央値を使用した。画面の 31/32 を覆う壁では 8,192 件中 448 件が残り、深度階層の生成を含む区間は 0.074752 ms から 0.053248 ms へ短縮した。壁を外すと全件が残り、0.076800 ms から 0.092160 ms に増えた。どちらも 921,600 画素すべてが一致した。通常起動では無効とする。生の計測は `D:/CodexVerification/r9-meshlet-hiz-20261210/Performance/result.log`。
- GPU 上の深度階層と間接描画引数を読み戻し、奇数寸法と 1 画素幅、同一深度、穴、透視投影、画面端を照合する。実際のパスでも壁を描く深度と空の深度を往復し、GPU の完了待ちとフレームの切り替えを区別する。同じ寸法のバッファを別の D32 に使い回す場合は元画像の実際の値が全段に反映され、予算が 1 バイト足りない場合は割当前の状態が保たれた。
- Debug／Release とも、描画契約は CPU 28 項目、RTX 4070 SUPER と WARP 各 477 項目が合格した。GPU のデバッグレイヤーを有効にして検査し、ウィンドウは使わない。Forward は通常の 542 項目と起動設定 5 種の各 5 項目が合格した。
- 回帰検査では、最遠値を最近値に置き換えた独立コピーで17件、深度を書き換えた後も階層を使うコピーで6件が失敗した。前者は1画素の穴から見える三角形、後者は壁が遠ざかった後に現れる面の欠落を検出した。記録は `D:/CodexVerification/r9-meshlet-hiz-20261210/Mutation/`。
- サンプル画像は Debug 308 項目、Release 295 項目が合格し、Release 配布物の両シェーダーも元ファイルと一致した。検査用ウィンドウは別の Windows デスクトップで起動した。
- 全体検査 85 手順の初回は 83 手順が合格した。ライトの変異検査は Debug ライブラリの再ビルド中にリンクで停止し、ビルド後の単独再実行で 73 件すべてを検出した。Debug のウィンドウ検査は WARP のデバイス喪失を模擬した際に `d3d10warp.dll` 内でアクセス違反が一度発生した。ウィンドウ検査一式の再実行が合格し、同じ条件は追加分を含め9回すべて合格した。初回のドライバー例外の原因は未特定。記録は `D:/CodexVerification/r9-meshlet-hiz-20261210/` の `QuickSuite.log`、`LightReplay/QuickSuite.log`、`WindowReplay/Report.md` にある。

### 主画面の Hi-Z 遮蔽判定（2026-12-10）

- `--meshlet-hiz-culling` は、主画面の単一サンプル D32 でも有効になる。通常の深度テストと同じ画像に遮蔽物を描き、固定・不透明モデルの間接描画を用意できた時点で、最遠深度の階層をフレームにつき最大1回作る。画面を消去しただけの状態や、読み取り専用の描画だけが先行する場合は作らない。`--meshlet-indirect-stats` の `DX12 main hierarchical depth built` は生成回数、`hierarchical depth enabled` はその階層を使った描画を示す。
- 有効時の主画面は `R32_TYPELESS` の画像を、描画時には `D32_FLOAT`、計算時には `R32_FLOAT` として使う。同じ DIRECT 命令列で一時的に書き込みから読み取りへ遷移し、縮小後に書き込みへ戻す。深度のコピーや追加の CPU 待機はない。階層用バッファの上限は主画面に1個／64 MiB。リサイズ後は新しい寸法で作る。通常起動では従来の型付き深度を使う。[Direct3D 12 のリソース状態](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12)
- 深度消去、奥へ深度を書ける描画、主画面の命令列の途中提出で生成済みの階層を失効させる。次フレームまでは再生成せず、以後の候補は通常の深度テストに従う。途中提出が生成前なら、再開後に深度を書いてから初めて生成できる。撮影・利用者定義パスが借りた深度の扱いは前節のとおり。
- RTX 4070 SUPER、Release、1280×720 で、主画面と同じ深度を所有する描画器を用いて 8,192 まとまり／524,288 三角形を測定した。各条件16回暖機・96回測定し、有効／無効の順を交互にした。画面の 31/32 を覆う壁では 448 まとまり／28,672 三角形が残り、消去・壁・階層生成・対象描画を含む GPU 時間の中央値は 0.082944 → 0.061440 ms。先行する壁がなく候補を一度で描く場合は生成0回、両方とも 0.077824 ms だった。
- 互いに隠れない2グループを順に描くと、最初のグループが深度を書き、次のグループのために階層を生成する。全三角形が残る条件では 0.087040 → 0.102400 ms と増えた。各条件とも 921,600 画素すべてが比較元と一致した。通常起動は無効のまま。測定値と再現用のコードは `D:/CodexVerification/r9-main-hiz-20261210/PerformanceNative/`。
- 製品の StaticModel サンプルでも、同じ 147,456 三角形のモデルと2三角形の壁を使い、壁を手前に置く場合と画面外に置く場合を比較した。各場面で有効・無効を2回ずつ走らせ、すべての撮影画像が場面ごとに一致した。後半120フレームの主画面 GPU 平均は壁ありで 0.07 → 0.08 ms、壁を画面外に移すと 0.13 → 0.15 ms（視錐台のみ → Hi-Z 併用）。このシーンではフレームの短縮は得られなかった。計測は `Sample/Timing.log`。
- Debug／Release のウィンドウを使わない描画契約は CPU 28 項目、実機と WARP 各 605 項目が合格。主画面の18条件について、HDR・リサイズ・途中提出・深度消去・不正な meshlet を含め、生成回数、間接描画での利用回数、通常描画との全画素一致を検査した。WARP で「途中提出後も階層を使う」「消去だけで階層を作る」「消去後も古い階層を使う」の3変更を別々に加えると、どれも検査が失敗した。最後の変更では青い面が消えたことを画素比較でも検出した。記録は `D:/CodexVerification/r9-main-hiz-20261210/Mutations/`。
- サンプル画像の検査は Debug 314 項目、Release 301 項目が合格。標準（HDR）と互換表示の両方で、同じ深さに重ねた面を Hi-Z ありで描いても通常描画の PNG と一致し、実際に階層を使った間接描画も記録された。ウィンドウを使う検査は別の Windows デスクトップで実行した。
- ライブラリ・ゲーム・サンプルを Debug／Release でビルドし、全体検査（`RunAllChecks.ps1 -SkipBuild -Quick`）は85手順すべて初回合格。Release 配布物の内容と起動も確認した。全体結果は `D:/CodexVerification/r9-main-hiz-20261210/QuickSuite.log`、配布検査は同じ場所の `Package.log`。

### 固定モデルの画面サイズによる LOD 選択（2026-12-10）

ゲーム側は、同じローカル座標で制作した基準モデルと下位モデルを読み込み、基準の `CModel::SetStaticModelLods` に組を登録してから `CreateInstance()` する。画面上の大きさと手作りの形状を対応づける設計は、Unreal Engine の静的メッシュ LOD を参考にした。[Epic Games の解説](https://dev.epicgames.com/documentation/en-us/unreal-engine/creating-and-using-lods-in-unreal-engine)

- 基準を段0とし、下位の形状を最大7段まで指定する。切り替えの割合は 0 より大きく 1 以下で、入力は厳密な降順とする。空の配列で登録解除。登録失敗時は以前の組を保ち、登録後に作った個体へ不変の組を共有する。既存の個体や記録済みの描画は取得時の組を保持する。
- Framework は基準形状の外接箱の8個の角を表示カメラへ投影し、長辺が画面高さの何割を占めるかを比較する。しきい値と等しい場合は細かい側。近いクリップ面に触れるときや投影・境界が不正なときは段0。下位の登録がない場合はそのまま既存の描画を使う。
- 選んだ段の頂点・添字・材質・分割・境界を一緒に使い、不透明度は描画中の個体の値を使う。影を描くときも表示カメラから段を決めるため、影マップの解像度や縦横比を変えても同じ段を使う。個体の当たり判定は基準モデルで行う。材質番号や頂点範囲を直接指定する部分材質効果、変形形状は対象外。固定形状の G-buffer への接続は次節に記載。下位段は別資産として読み込むため、共有モデルの `Meshlet.LodIndex` は書き換えない。
- 個体を削除しても描画が保持する全段の形状・材質・画像は読み取れる。資産ストアは、生存する各形状を一度だけ登録時の64 MiBの予算へ計上する。最後のビューをワーカーが手放したときは、元の DX12 画像登録表への弱参照をゲームスレッドへ渡して解放する。
- サンプルは `Samples.exe --backend=dx12 --sample=StaticModel --static-model-lod --static-model-distance=7` で近景、距離を `34` にすると遠景。画面高さの22%で四角錐から四面体に切り替える。不透明と半透明の2個体を同じカメラで比較できる。
- RTX 4070 SUPER、1280×720、Release で、1個あたり55,296三角形の基準形状と4三角形の下位形状を2個体ずつ描いた。有効・無効を各2回実行し、後半120フレームの主画面 GPU 時間を比較した。距離34では 0.06 → 0.03 ms、距離7では 0.07〜0.08 → 0.08 ms。両方の距離で、自動選択の PNG は狙った段を直接描いた PNG と完全一致した。計測用の形状・設定・画像・ログは `D:/CodexVerification/r9-static-lod-20261210/Performance/`。
- Debug／Release ともに ModelRig 355 項目、Forward 557 項目と起動設定別の各5項目（5設定）が合格。段の切り替え、異なる縦横比の影と表示カメラ、インスタンシングと CPU 描画、複製・解除・予算・ワーカーでの解放を検査した。選択を変更した3種と、解放済み番号の形状を予算から外す・ワーカーで画像を即時解放する2種の変異をすべて検出した。記録は `D:/CodexVerification/r9-static-lod-20261210/Contracts/` と `Mutations/`。
- 実機のサンプル画像は Debug 326 項目、Release 313 項目が合格。WARP でも近景・遠景それぞれで、GPU 描画と CPU 描画の自動選択・段0・段1を比較した。両構成とも12項目が合格した。Release 配布物に下位モデルを含む59個のサンプルアセットがすべて揃い、起動検査も合格した。ライブラリ・ゲーム・サンプルの両構成のビルドと、全体検査 `RunAllChecks.ps1 -SkipBuild -Quick` の85手順が初回で通った。全体の記録は `D:/CodexVerification/r9-static-lod-20261210/QuickSuite.log`。

### 不透明な固定モデルを Forward+ と Deferred+ に渡す（2026-12-11）

DX12 の `Deferred` サンプルに `--deferred-model=lod` を付けると、広場に金と青のピラミッドが現れる。`2` キーで Deferred+ と Forward+、`4` キーで各方式のライトの絞り込みを切り替えられる。近景・遠景を再現するには `--deferred-time=3.2 --deferred-distance=10` または距離 `52` を指定する。`--deferred-model=base` と `coarse` は各段を単独で描く参照用。

- ゲーム側は固定モデルのビューから `FStaticModelPassMesh` を準備し、各ビューの透視カメラとワールド行列を `CStaticModelGBufferPass::Record` に渡す。段の選択は通常のモデル描画と共通で、四つの描画方式が同じ材質範囲を参照する。頂点色、法線、UV、材質ごとの不透明な拡散画像を引き継ぐ。[API と条件](R3_DEFERRED.md#固定モデルを描く)
- 形状を命令形式に変えるのは準備時。記録時には選んだ段の頂点と添字を命令バッファにコピーする。通常のモデルを大量に描く経路へ広げる際は、このコピーと GPU への転送を別々に計測する。
- Debug／Release の Deferred 契約は各83項目、変異検査は17件すべてを検出。実機と WARP のサンプル画像では、自動選択と各段を直接描いた地の色は近景・遠景とも差 0。近景で金にだけシアンの画像を掛けると、金の4,048標本の赤成分だけが消え、青の7,571標本は元のまま。両経路の地の色の最大差は 1/255 だった。
- RTX 4070 SUPER の Release で、55,296三角形の基準段と4三角形の下位段を用意した。距離52、1280×640、64灯の広場で、後半120フレームの G-buffer 全体の平均 GPU 時間は基準段固定で 1.63〜1.75 ms、自動選択で 0.28〜0.30 ms（各2回）。自動選択の画像は下位段を直接描いたものと完全一致した。初回の遠景・基準段固定ではビルドと並行中に GPU 待機が1回失敗した。通常の表示同期で255フレーム、さらに同じ計測条件で再実行し、全条件が完走した。待機失敗の原因は未特定。画像と計測ログは `D:/CodexVerification/r9-deferred-static-lod-20261211/Performance/` に保存した。
- ライブラリ・サンプル・ゲームを Debug／Release でビルド。Deferred 画像検査は各78項目、全サンプルの DX12 画像検査は Debug 326項目・Release 313項目。Release 配布物のシェーダー照合と起動も合格。全体検査は初回84/85で、旧ライブラリを参照した Deferred 変異検査だけを最終ビルドで再実行し、対照と全17変異が合格した。全体の記録は `D:/CodexVerification/r9-deferred-static-lod-20261211/QuickSuite.log`、再実行の記録は同フォルダーの `DeferredMutationFull/7d9e3218a0564a9681caa0d647c4b3d2/`。
- ゲームの既定方式を通常のシーンの固定モデルへ適用する手順は上の節に記録した。不透明な特殊材質の Forward パスも上の節を参照。骨で変形するモデルの G-buffer 描画は R5 の残件。

## DX12 の整数画像をミップごとに読み書き

`CreateComputeTextureR32UInt` で `R32_UINT` 画像を確保し、`FComputeDispatch::TextureViews` で計算シェーダーに見せる先頭ミップと段数を設定できる。同じ画像の重ならない範囲は同じ dispatch で使え、書き込み前後の遷移は対象の1段に限る。実機と WARP で 7×5・3×2・1×1 の全画素をCPU参照と照合した。CORTAO の次の作業は、サンプラー、R16UInt の3D LUT、R8Unorm 出力の接続。[API と検査](R1_COMPUTE_TEXTURE_RESOURCES.md#整数画像とミップ範囲)

## DX12 の計算パイプラインで DXIL を登録

既存の計算 API に `cs_6_x` のバイト列を渡せるようにした。DXC の資源情報を使い、DXBC と同じスロット照合でレジスター、画像、構造体幅と定数の範囲を検証する。DXC は DXIL 登録時だけ読み込む。Debug／Release ともに実機・WARP で `cs_6_7` の出力を CPU 参照と照合し、実行ファイルの隣に DXC がない構成で登録を拒否することと、配布フォルダーでの実行も確認した。[利用方法と検査](R1_COMPUTE.md#dxil-を使うとき)

CORTAO は、必要な画像資源を使う Deferred パスで可視率を間接光に適用する。

## CORTAO の参照実装を実機と WARP で検証

公式 v1.0.3 の HLSL 6本を DXC でコンパイルし、実機と WARP で prepass・可視率の計算・空間フィルターを実行した。65×49 の平面は全画素255、手前の板の近くでは平均243前後になった。LUT の有無による平均絶対差は約0.27、実機と WARP の差は平均0.031階調。CORTAO の視点空間は −Z 前方なので、既存の +Z 前方のカメラから法線・射影を合わせる必要がある。検査コミットは framework-test の `6c2447c`。[再現方法と接続条件](R7_CORTAO_VALIDATION.md)

## FXAA 本体の GPU 時間を計測

`--dx12-gpu-timings` の `gpu fxaa` 行に描画回数、フレームあたり平均、最長の1回を出す。主画面と RGBA8 描画先の既存のタイムスタンプバッチを使い、補正は親区間の内訳として集計する。描画先パスは最後の 3D の書き戻しを記録してから親計測を閉じる。[設定と描画順](R7_COLOR_SPACE.md#fxaa-による輪郭補正)

RTX 4070 SUPER と Release 配布物で、オフ・オン・オン・オフの順に比較した。オンの各実行で起動直後の区間を除き、120フレームの区間を計8つ集計した。補正本体の1フレームあたり平均は、Geometry3D の主画面（1280 × 720）で 0.0087 ms、Materials の描画先（1280 × 640）で 0.0115 ms。各区間で120回描画し、ログの計測取りこぼしは 0。配布物の比較画像は変更前の5条件と一致した。 Debug・Release の本体と Samples をビルドした。全体検査79手順、各262項目の DX12 画像検査、各9項目の GPU 計測検査が合格した。画面を使う検査は別デスクトップで実行した。検査コミットは framework-test の `8fabb77`。

## 実行中の FXAA 設定を描画へ接続

`IRenderLookSettings::SetSceneFxaaEnabled(bool)` と `IsSceneFxaaEnabled()` を追加した。`--scene-fxaa` は起動時の初期値に使う。DX12 はフレーム開始時に設定を読み、主画面・撮影・RGBA8 描画先で使う値をそろえる。FXAA のパイプラインと表示色の画像は、最初に有効な 3D 区間で準備し、切り替え中も同じ資源を再利用する。[設定と描画順](R7_COLOR_SPACE.md#fxaa-による輪郭補正)

Debug・Release の本体と Samples をビルドした。実機と WARP で同じ撮影先をオフ・オン・オフ・オンと切り替え、3D 輪郭の変化と 2D・アルファの一致を確認した。起動引数による計10枚の画像は変更前と一致し、Release 配布物の起動も確認した。全体検査は79手順中78手順が初回に合格し、制限時間に達した Debug の撮影検査は単独再実行で合格した。画像検査は Debug・Release 各262項目が合格した。画面を使う検査は別デスクトップで実行した。検査コミットは framework-test の `ddbba3c`。

## DX12 の標準描画に FXAA を接続

`--dx12-look=standard --scene-fxaa` で 3D 区間の書き戻しに輪郭補正を追加した。サンプルと同じ補正式を共有し、トーンマップ済みの表示色と HDR に記録した 3D の範囲を使用する。サンプル側で設定や描画コードを加えなくても、既存の DX12 標準描画経路で使用できる。[起動引数と描画順](R7_COLOR_SPACE.md#fxaa-による輪郭補正)

Release の固定フレームで、輪郭近くの隣接する赤成分差の二乗和は Geometry3D で約36%、Materials で約36%減った。比較した見出しと空は画素単位で一致し、Hello の 2D と Lighting の互換見た目は画面全体で一致した。Debug・Release のビルドと Release 配布物での撮影も確認した。 全体検査79手順と Debug・Release 各262項目の DX12 画像検査は別デスクトップで合格した。検査コミットは framework-test の `628e4ed`。

RTX 4070 SUPER・1280 × 720 の Release 配布物で、各サンプルをオフ・オン・オン・オフの順に実行した。起動直後の120フレームを除いた区間で、フレームあたりの GPU 合計時間は、ログの表示精度（0.01 ms）では両設定とも Geometry3D が 0.09 ms、Materials が 0.27 ms だった。補正パス単独の時間は未計測。追加の RGBA8 画像はこの寸法で約 3.52 MiB。

## Deferred の HLSL を EngineContent に移動

Deferred サンプルの8つの HLSL と2つの HLSLI を `EngineContent/SampleShaders/Deferred` にまとめた。Visual Studio のソリューションにすべてを登録し、サンプル開始時に `Engine:/SampleShaders/Deferred/` から読んで既存の G-buffer とライトカリングの部品を組み合わせる。[シェーダーの管理](SHADERS.md)

Debug・Release の Samples をビルドした。DX12 と DxLib の Forward・Deferred・法線表示の計6条件で、移動前後の PNG が一致した。Release 配布物からも同じ6条件を撮影し、配布物に含まれる HLSL・HLSLI の10ファイルと描画結果が一致することを確認した。 全体検査79手順、Debug・Release 各254項目の DX12 画像検査、各48項目の Deferred 画像検査は別デスクトップで合格した。

## PostEffects と Shaders の HLSL を分離

両サンプルが使うシェーダーを `EngineContent/SampleShaders` の各 `Scene.hlsl` と `Screen.hlsl` へ移した。Visual Studio のライブラリプロジェクトから編集できる。サンプルを開くと同じ Shader Model 4.0 の経路でファイルからコンパイルし、エラーにはファイルと入口の名前を出す。[シェーダーの管理](SHADERS.md)

Release で同じフレームを撮影し、PostEffects の DX12（FXAA オン／オフ）と DxLib、Shaders の DX12 と DxLib の全5条件で分離前後の PNG が一致した。作業用の HLSL を編集する検査では、両サンプルが C++ の再ビルドなしに新しい色を描いた。

Debug・Release の Samples をビルドした。Release の配布物にも HLSL 4ファイルが入り、配布物で両サンプルを DX12 で起動してビルド直後と同じ PNG を確認した。 別デスクトップで実行した全体検査は79手順が合格し、DX12 の画像検査は Debug・Release ともに254項目が合格した。

## PostEffects への FXAA の接続

Materials のパスと PostEffects がシェーダーと描画命令を共有する。PostEffects の DX12 では、仕上がり表示で F キーまたは `--post-effects-fxaa` を使う。合成先の RGBA8 を読んで画面へ描き、その後に設定パネルを重ねる。[操作と検査](R7_COLOR_SPACE.md#fxaa-による輪郭補正)

Debug・Release の画像検査は各254項目が合格。PostEffects の隣接画素の赤成分差の二乗和は 1,076,594 から 644,331 に減り、測った空と見出しの画素は一致した。全79手順は Windows の別デスクトップで合格。検査コミットは framework-test の `70649e7`。

## 明示的な HDR パスの FXAA

Materials の HDR モードで、F キーまたは起動引数 `--materials-fxaa` から FXAA を有効にできる。トーンマップ後のシーンを補正し、ポスト処理と UI はその後に描く。シェーダーの入出力は [R7 の色空間](R7_COLOR_SPACE.md#fxaa-による輪郭補正) を参照。

Debug・Release の画像検査は各251項目が合格。市松模様の柱で隣接画素の赤成分差の二乗和が 25,334,686 から 14,008,734 へ減り、測った空と UI は一致した。全体検査79手順は Windows の別デスクトップで合格。検査コミットは framework-test の `eab2149`。

## 明示的な HDR パスの自動露出

Materials で `--materials-hdr --materials-hdr-auto-exposure` を指定するか、HDR モード中に A を押す。HDR のシーン全体を GPU で測り、1 画素の露出を次フレームへ引き継ぐ。自動露出の倍率と EV 補正を bloom と表示変換で共有する。[操作と検査](R7_COLOR_SPACE.md#自動露出と履歴)

Debug・Release の画像検査は各248項目が合格。暗い初回倍率から2フレーム目の39.80階調、40フレーム目の90.10階調へ変化し、自動露出の目標91.60階調に近づいた。全体検査は79手順が合格。実行検査は Windows の別デスクトップで完了した。検査コミットは framework-test の `ca74953`。

## 明示的な HDR パスの bloom

Materials の HDR モードに、従来の3D区間と同じ抽出・縮小・拡大の式を使う5段の bloom を接続した。`FSceneBloom` のしきい値と強度を引き継ぎ、露出を掛けたシーンから抽出して、彩度・トーンマップの前で合成する。B キーと `--no-scene-bloom` で切り替えられる。[詳細と起動手順](R7_COLOR_SPACE.md#hdr-の表示パスと色調整)

Debug・Release の画像検査は各238項目が合格。露出 +1 EV で光源周囲の平均が4.60階調上がり、UI の4,800点は一致した。全体検査79手順が合格。検査コミットは framework-test の `d9a73ce`。

## HDR の表示パスと色調整

Materials の `--materials-hdr` を追加。材質を線形 RGBA16F に描き、`HdrDisplayPS` で露出、彩度、トーンマップ、sRGB 符号化を行い、既存のポスト処理と UI へ渡す。サンプルのキーと撮影指定、再利用時の入力は [R7 の色空間](R7_COLOR_SPACE.md#hdr-の表示パスと色調整) を参照。

Debug・Release の画像検査は各 235 項目が合格。露出 +1 EV で測定領域の平均が 22.87 階調上がり、彩度 0 では測った 10,790 点がすべて無彩色になった。検査のコミットは framework-test の 9107fec。

## RGBA16F への Forward モデルの直接描画

標準見た目で単一の RGBA16F に Forward モデルを描くとき、線形版の頂点・ピクセルシェーダーを使う。通常のアルファ合成で描き、結果の HDR を後段のパスで読める。検査は明るさ 1.5 と色付きの頂点を Forward で描き、線形の値と不透明度 0.25 を読み戻す。[R7 の色空間](R7_COLOR_SPACE.md#単一の浮動小数点描画先への直接描画)

Debug・Release で Forward の契約 385 項目が合格。実 GPU と WARP の読み戻しでは、標準と互換の各 16 画素が参照値に一致した。GPU スキニングの線形版選択は Forward の契約で確認した。

## RGBA16F への材質の直接描画

DX12 の標準見た目では、生成した 3D 材質を単一の RGBA16F パスへ描くと、線形のピクセルシェーダーを使う。RGB と通常のアルファを後続パスへ渡せる。材質から生成したシェーダーを製品のシェーダーサービスで描き、発光色と不透明度を読み戻す契約を追加した。[R7 の色空間](R7_COLOR_SPACE.md#単一の浮動小数点描画先への直接描画)

Debug・Release の実 GPU と WARP で、各 16 画素の線形 RGB と不透明度 0.25 が参照値に一致した。互換見た目の出力、RGBA8 の区間、シェーダー描画の関連契約も合格。

## RGBA16F への組み込み形状の直接描画

固定頂点の形状描画が、単一の RGBA16F 描画先へ直接書けるようになった。CPU から渡した頂点と GPU バッファーの両方で使え、入力画像の高輝度・負の値・アルファを保持できる。通常の RGBA8、標準見た目で一時的に使う HDR、直接描く RGBA16F を、描画状態の保管時に区別する。[R7 の色空間](R7_COLOR_SPACE.md#単一の浮動小数点描画先への直接描画)

Debug・Release の実 GPU と WARP で、RGBA16F の全 16 画素が参照値 (8.25, 0, −2.5, 0.75) に一致した。描画状態・混合 MRT・描画先・撮影の関連契約も両構成で合格。Release の PostEffects と Materials をデバッグ層付きで撮影した。

## 標準見た目の鏡面反射

R7 の続きとして、Substrate の下地とクリアコートで直接光の GGX のピークを保つようにした。互換見た目には従来の上限がある。標準見た目の材質シェーダーは HDR 描画先に書ける半精度の範囲へ RGB を収める。鏡面反射の時間方向のちらつきは今後の計測対象。[詳細](R7_COLOR_SPACE.md)

Debug・Release のサンプルビルドと、全体チェック `RunAllChecks.ps1 -SkipBuild -Quick` の 79 手順が合格。純粋な鏡面反射の解析値は数学検査で、標準見た目の滑らかな金属の画素は実 GPU と WARP の撮影契約で確認した。

追加で Materials のキャンディ塗装を、時刻を固定してカメラの角度だけ変えて測った。粗さ 0.08 の画面上の二階差は最大 3.22 階調、粗さ 0.02 では 9.52 階調。各条件 40,450 点で 12 階調を超えた点はなかった。この範囲では追加の補正は入れていない。再現指定と測定の範囲は [R7 の色空間](R7_COLOR_SPACE.md#カメラの角度を変えた鏡面反射の測定) を参照。

## 標準見た目の点光源（2026-12-02）

R7 の続きとして、Substrate の標準見た目の点光源に、範囲の窓を掛けた距離の逆二乗を追加した。互換見た目は従来の減衰のまま。色と別の線形倍率 `FSubstratePointLight::Intensity` を追加し、CPU 評価も `bInverseSquarePointLights` を指定すれば同じ減衰を使う。光の値は相対値で、SI 単位への校正は未実施。[詳細](R7_COLOR_SPACE.md)。

Debug・Release のサンプルをビルドし、数学検査 69 項目と実 GPU・WARP の撮影契約を両構成で確認した。サンプル画像検査 229 項目も両構成で合格し、`RunAllChecks.ps1 -SkipBuild -Quick` の 79 手順も合格。サンプル集に `--no-scene-bloom` を追加し、bloom の検査は固定の明るさではなく、同じ場面の有効・無効を比較する。

## 水面近くの視点（2026-12-01）

Water サンプルは低い視点を維持し、近い面を 0.5 から 0.05 に変更した。`--water-view=0.55,0.10,8 --water-fixed-time=2` で視点と時刻を再現できる。値は横向き・俯角（ラジアン）・距離で、俯角と距離は操作範囲に収める。`--water-view` と `--water-fixed-time` は独立している。

画像検査で低い視点の水面と時刻・視点の固定を確認した。Debug・Release のサンプルをビルドし、`RunAllChecks.ps1 -SkipBuild -Quick` は 79 手順すべて合格。

水平に近い視点（例: `--water-view=1.2,0.09,10 --water-fixed-time=2`）で、波の縁に三角形のギザギザが出る不具合を直した。DX12 と DxLib のどちらでも同じ画像だったので、バックエンドではなく Water サンプルの描き方が原因だった。湖は深度を書かずにアルファ合成していたため、波が重なる所では三角形が描く順に混ざり、奥の水が手前の水の上に出ていた。サンプルは、先に色を変えずに（`CustomBlend` の係数を Src = 0、Dest = 1）湖の奥行きだけを書き、そのあとアルファ合成するようにした。水の玉は先描きしない。`RunDX12SampleImageTests.ps1` に、波の縁の横に隣り合う画素の色の急変を数える検査を足した（直す前は約690組、直した後は約100組、上限は300組。先描きを無効にした変異で失敗する）。浜の三角形の浅瀬は、砂州が水を通して見える正しい表示で、不具合ではない。

近い面を小さくした分、遠い位置の深度精度は低下し得る。波の設定や視点によってはカメラが水面に交差するため、切れを完全には防げず、水中表現も未実装。影への影響は影用の投影と深度の構成を別途確認する。

## 目的と公開の基点

作業ブランチは`backend-dx12`です。[ロードマップ](ROADMAP.md)のR1基盤を進めています。R1全体、四描画方式、完全互換は未完了です。

- 今回の公開前基点: 本体`a4fca5021e83387c132564fe29c3f8ea841dff9a`、検査`45c2635ce7fd854eec7de99e44f68ad0f69b1451`。
- 描画先・MRT・GPU計測はローカルで実装・コミット済みです。フレーム転送領域とresizeのレビューを含めて検証し、対応する検査コミットを確定してから公開します。
- 最新の公開位置は[本体ブランチ](https://github.com/mynameisGaku/mazigatiDX/tree/backend-dx12)と検査ブランチを確認します。ローカルの作業完了を公開済みとは扱いません。

## この端末の作業コピーと保護対象

|作業コピー|役割と注意|
|---|---|
|framework-dx12|ユーザーの`backend-dx12`。公開後は履歴を前進させるだけで反映する。ユーザーの実行中アプリを停止せず、ここではビルドしない|
|framework-dx12-verify|実装とビルドの作業コピー。明示的にこの作業ディレクトリを指定する。公開済み履歴に揃えつつ既存の未コミット設定を保持する|
|framework-dx12-selftests|別の検査リポジトリ。検証側のSource/SelfTestがこのコピーへ接続されている。検査と本体の対応コミットを文書へ残す|
|framework-dev|開発規約の参照先。ここや他の作業コピーの未コミット変更を上書きしない|

本体側の`Library/Core/Collection/Optional.h`と`project.sln`はユーザーの変更です。検証側の`Samples/Samples.vcxproj`、同filters、`project.sln`、`project.vcxproj`、同filtersも、今回より前からある変更です。検査リポジトリの未追跡`x64/`も対象外です。まとめてstageせず、自分の変更だけを明示します。

現在の保護対象のハッシュと生成物は検証側の`Saved/ComputeTextureResources/`へ保存しています。Savedは共有する実装ではなく、端末ごとの作業記録です。

## 継続する規約と責務

実装前に[開発手順](DEVELOPMENT.md)、[ラッパー規約](WRAPPER_GUIDE.md)、対象機能のローカル設計と公式オンライン文書を確認します。機能を実行・管理する型はC、値・データ・handleはF、templateはT、enumはE、窓口はIです。公開する主要型は1 header、実装は同名cppに分けます。機能別フォルダーを責務の境界とし、既存の所有と終了処理を優先します。

DX12はゲームとUIが使うグラフィックス実装です。GPUデバイス・資源・ゲーム描画へImGuiやFrameworkの依存を加えません。共通の命令記録側もAPIを知りません。[スレッド設計](THREADING.md)に従い、公開のゲーム側サービスと、バックエンドの実行側を使い分けます。

- 並列のCPU準備は既存IJobSystem／CJobPipe、同じ実行スレッドへの固定はCRenderCommandThreadを使います。
- 主画面のGPU記録・資源・compute操作は専用描画側です。Present・外部窓はCPU完了の区切りで排他的に窓側へ貸します。
- FTaskFenceはCPU完了です。GPU資源・descriptor・allocatorの回収は別のGPU fenceで確認します。
- 描画命令ではconst FRenderCommandContext&のCanvas／Geometryだけを実行中に借ります。窓・UI文脈・ゲームの可変状態へ触れません。フレーム外は両方nullptrです。
- 複数フレームの同時進行、複数native command listの並列記録、DXC／SM6は未対応です。

## 現在の作業: R1終了・失敗時安全性検証（2026-11-13）

- 今回の検証基点: 本体`fef199f`、検査`31a61c4`。調査・検証結果は`Saved/ArgonCoordination/r1-lifetime-review.md`へ記録しています。
- 再現・修正した不具合:
  - `CDX12Device`先行解放（`TryShutdown()`や`ResizeBuffers`/`GetBuffer`失敗時の`ReleaseOwnedResources()`）後に`CDX12ImGuiFrameRenderer::TryShutdown()`を呼ぶと、`Device->Wait()`と`Device->IsDeviceRemoved()`がともに`false`を返して`Shutdown()`が無限待機する問題を、`DeviceLifecycleMain.cpp`（`ImGuiFrameLifecycle`）で再現しました。`CDX12Device::IsInitialized() const`を追加し、`CDX12ImGuiFrameRenderer::TryShutdown()`が`Device->IsInitialized()`のときのみ`Wait()`・`IsDeviceRemoved()`を待機するよう修正しました（`PrepareShutdown()`タイムアウト中は`bInitialized == true`のため待機を継続）。
  - `CDX12ImGuiRenderer`が借用する`ID3D12Device`・`ID3D12CommandQueue`・`ID3D12DescriptorHeap`を`ComPtr`（`DeviceRef`/`QueueRef`/`DescriptorHeapRef`）で保持し、`ImGui_ImplDX12_Shutdown()`（外部窓破棄を含む）完了後に解放するよう修正しました。`ViewportContractMain.cpp`の`CheckExternalViewportOwnedShutdown`で実際に外部窓を作成し、`CDX12Device::TryShutdown`先行解放後および`ID3D12Device5::RemoveDevice()`後の`Renderer.TryShutdown`を既定GPU・WARPで検証しました。
- タイムアウト時の強制解放（リトライ上限での破棄）はGPU使用中資源のUAFを招くため採用せず、GPU完了またはデバイス喪失までの参照保持を維持しています。この時点では`Signal`/`SetEventOnCompletion`の非喪失失敗を未検証としましたが、後の故障注入検査と修正は本書末尾を参照してください。`ResizeBuffers`単体失敗は引き続き未検証です。
- 検査: Debug／Release各4プロジェクトのビルド（エラー0・警告0）、両構成の`RunDX12WindowTests.ps1`（`ImGuiFrameLifecycle`・実外部窓`ViewportContract`含む全件、既定GPU／WARP／`RemoveDevice`）、`Tools/RunAllChecks.ps1 -SkipBuild -Quick`が成功しました。 全体回帰は42項目で、Quickではサンプル集・テンプレートの全検査を省略しています。検査側の公開コミットは[8d56109](https://github.com/mynameisGaku/framework-test/commit/8d561098e212a6dabb0a76755e66120682ec8484)です。

## 先行の作業: Phase B `RGBA16F`と画像コピー・readback（2026-11-13）

- 今回の実装基点: 本体`f7c4eef`、検査`725b8be`。設計調査は`Saved/ArgonCoordination/phase-b-design-review.md`に記録しています。
- 既存の`IRenderTextureResources`、`CDX12TextureStore`、`CDX12ComputePipelineStore`、`CDX12ComputeQueue`、`CDX12GraphicsPipelineStore`、`CDX12RenderTargetPass`、`CDX12GeometryRenderer`、`CDX12GameRenderer`、`CDX12PlatformSubsystem`を拡張し、`CreateComputeTextureRGBA16F`、`CreateRenderTargetRGBA16F`、`CopyTexture`、`ReadTextureRGBA8`、`ReadTextureRGBA16F`、および`RGBA16F`＋`RGBA8`混合MRTを接続しました。
- `CDX12PlatformSubsystem::CopyTexture`／`ReadTextureRGBA8`／`ReadTextureRGBA16F`は`ExecuteRender`内で`NativeSurface->SubmitPendingMainCommands()`を呼び、主画面の未提出描画を確定してから同一`DIRECT`キューへコピー／readbackを積みます。撮影中・描画先パス中・未閉鎖`BeginGpuTimestamp`・非フレーム中・不正寸法・非有限値・異形式・自己コピー・デバイス喪失・非ゲームスレッドでは出力引数（`OutPixels`/`OutWidth`/`OutHeight`等）を変更せず`false`/無効ハンドルを返します。固定2D/3DのSDR経路は非`RGBA8`ターゲットへの描画を拒否し、`ColorClearPipeline16F`で`RGBA16F`クリアに対応します。
- 検査: Debug／Release各4プロジェクトのビルドと、両構成の`RunHdrTextureCopyTests.ps1 -Platform`（CPU 8・既定GPU 65・WARP 65・デバイス喪失3条件、アプリ6モード、主画面の更新前後の画素と撮影／パス／未閉鎖timestampでの拒否を含む）が成功しました。`Tools/RunAllChecks.ps1 -SkipBuild -Quick`も全42項目成功。Quickはサンプル集・テンプレートの全検査を含まず、複数GPUベンダーでは未検証です。検査側の公開コミットは[31a61c4](https://github.com/mynameisGaku/framework-test/commit/31a61c4a27e5a96b0e3ae54a86954a9a3f43a41f)です。

## 先行の作業: フレーム転送領域とresize（2026-11-13）

`CDX12UploadArena`を既存デバイスへ所有させ、主画面・描画先パス・撮影の一時頂点を共有ページへ書き込みます。記録中の予約とGPUフェンス完了まで先頭を再利用せず、主画面の途中提出後に失敗した場合も未提出として取り消しません。窓の寸法変更はCPU命令を完了させて窓側へ排他的に貸し、GPU完了後に交換先を更新してから描画側で深度を再作成します。詳細は[転送領域と寸法変更](R1_FRAME_UPLOAD_RESIZE.md)を参照します。

レビューで、最大64MiB要求へ整列余裕を余分に足して拒否する不具合を再現・修正しました。GPU待機の失敗後に別パス資源を回収する順序も修正しました。修正後のDebug／Release各4プロジェクトは警告・エラー0件。両構成でCPU615・既定GPU1306・WARP1306・デバイス喪失6と通常アプリ6モードが成功し、全40項目の回帰も通過しました。記録はSaved/ArgonCoordination/codex-r1-upload-resize-all-checks.log（詳細ログmazigati_checks_20261113_083017）です。-Quick指定によりサンプル集とテンプレートの全検査は含みません。

現在の編集・検証・公開担当はCodexです。Antigravity側は引き継ぎを受領し、既存ログの報告を終えて待機しています。古いtask-2808のRUNNING表示や11月11日のクレジット不足記録を、現在のソース所有の根拠にはしません。Saved/ArgonCoordination/codex-status.jsonとstatus.jsonを照合し、同じソースの編集と同じ構成のビルドを競合させません。

今回の転送領域・resize検査の対応コミット: `725b8be50b6fc45f2e28ffb77190b13812708d4f`（`codex/dx12-windows-validation`）。

## 先行の作業: R1のGPUタイムスタンプ計測契約（2026-11-12）

選定理由: [ロードマップ](ROADMAP.md) R1 GPU基盤の `timestamp` 項目およびR4/R9のGPU時間計測基礎として、API非依存のGPUタイムスタンプ能力照会・計測ハンドル作成・遅延スロット回収（`IGpuTimestampResources`）、主画面および `BeginRenderTargetPass`〜`EndRenderTargetPass` 内の範囲計測（`IRenderSurface::BeginGpuTimestamp`／`EndGpuTimestamp`）、ならびに `IComputeQueue::SubmitComputeWithTimestamp` を追加し、同一 `DIRECT` キュー上のGraphics→Compute→Readback区間のGPU計測と未完了スロット保護を成立させました。詳細は [GPUタイムスタンプ計測契約](R1_GPU_TIMESTAMPS.md) を参照してください。

|項目|現在の状態|
|---|---|
|タイムスタンプ共通値・窓口|`FGpuTimestampHandle`・`FGpuTimestampCapabilities`・`FGpuTimestampResult`・`IGpuTimestampResources` を追加し、`IRenderSurface`（`BeginGpuTimestamp`／`EndGpuTimestamp`）と `IComputeQueue`（`SubmitComputeWithTimestamp`、既存 `FComputeDispatch` 初期化を保持）を `CThreadedRenderSurface`・`CDX12PlatformSubsystem` へ接続済み|
|DX12実装・同期・寿命|`CDX12TimestampStore`（`D3D12_QUERY_HEAP_TYPE_TIMESTAMP` 512スロット = 256ペア、`D3D12_HEAP_TYPE_READBACK` 4KiB、専用 `ID3D12Fence`、`RetiredSlots` によるGPU完了後物理スロット回収）を `CDX12Device`・`CDX12ComputeQueue`・`CDX12RenderTargetPass`・`CDX12GameSurface` へ接続し、主画面・パス中未閉じスコープ・撮影中・別スレッド・デバイス喪失を安全に制御済み|
|検査と互換台帳|Debug／Release x64 `project.sln` ビルド（警告・エラー0件）、`RunTimestampTests.ps1 -Platform`（CPU 11・既定GPU 34・WARP 34・デバイス喪失 5、通常アプリ6起動 `dx12`/`warp`/`dx12-no-ui`/`warp-no-ui`/`dxlib`/`null`）および `Tools/RunAllChecks.ps1 -SkipBuild -Quick` 全38ステップ合格（`Saved/ArgonCoordination/run_all_checks_r1_timestamps.log`）。互換台帳は481項目（API 337、Draw 100、Sample 33、Editor 11；Implemented 195、Verified 0）|

検査側の対応コミット: `803133630f3e69f64ddc682dcbe03c9524f51069`（tree `a85bd573d9feaf4b39e94a7c4a768bc847f58dae`、対応する公開済み検査）。
残る範囲（R1後続・R2以降）: `RGBA16F`／HDR形式・MSAA・`SV_Depth`・swapchain `resize` と終了/フレーム別領域・DXC／SM6・Copyキュー専用／Pipeline Statistics／`CProfilerSubsystem`連携・全R1横断のデバイス喪失復旧・R2共有メッシュ／材質／Forward・R3フレームグラフ／Deferred。

## 先行の作業: R1のカスタムグラフィックスパイプライン契約とMRT複数描画先（2026-11-12）

選定理由: 先行の単一描画先・D32深度に続き、API非依存のカスタムグラフィックスパイプライン作成・所有・遅延解放（`IGraphicsPipelineResources`）、複数描画先（MRT：1〜8枚 `RGBA8` ＋ 任意 `D32` 深度）へのパス記録と同一 `DIRECT` キュー提出、汎用入力を伴う `IRenderGeometry3D::DrawGraphicsPipeline`、ならびにMRT色＋`R32Float` 深度の合成描画・compute・撮影・主画面連携を接続し、R1の汎用描画契約とR2の共有メッシュ／材質・ForwardおよびR3のDeferred基礎を成立させました。詳細は [カスタムグラフィックスパイプラインとMRTの記録](R1_GRAPHICS_PIPELINE_MRT.md) および先行の [オフスクリーン描画先と深度の記録](R1_RENDER_TARGET_RESOURCES.md) を参照してください。

|項目|現在の状態|
|---|---|
|パイプライン・MRT共通値|`FGraphicsPipelineHandle`、`FGraphicsPipelineDesc`、`FGraphicsPipelineDraw`、`ERenderTargetColorFormat`、`FRenderTargetColorAttachment`、`EGraphicsBufferLayout`／`EGraphicsVertexAttributeFormat`、および `FRenderTargetCapabilities::MaxColorTargets`・`FRenderTargetPassDesc::ColorTargets` を追加・実装済み（`ERenderTargetColorFormat` は `Framework` 側 `ERenderTargetFormat` との衝突回避のため分離）|
|既存・新規窓口|`IGraphicsPipelineResources`（`CreateGraphicsPipeline`／`ReleaseGraphicsPipeline`）と `IRenderGeometry3D::DrawGraphicsPipeline`（既定実装 `false`）を追加し、`CThreadedRenderSurface`・`CDX12Device`・`CDX12PlatformSubsystem` へ接続済み|
|reflection・MRT実装|`CDX12GraphicsPipelineStore`（DXBC SM5.0／5.1、VS入力・PS `SV_Target0..N-1`・`Constant`/`Raw`/`Structured`・`RGBA8`/`R32Float` reflection照合、遅延破棄 `Retired`）、`CDX12RenderTargetPass`（1〜8枚MRT、任意色クリアPSO、未完了寿命保持）、`CDX12GeometryRenderer::DrawGraphicsPipeline`、`CDX12GameRenderer::BeginFrame`（MRT時の `Clip` 初期化）を実装済み|
|検査と互換台帳|Debug／Release x64 `project.sln` ビルド（警告・エラー0件）、`RunGraphicsPipelineTests.ps1 -Platform`（CPU 3・既定GPU 66・WARP 66、通常アプリ6起動 `dx12`/`warp`/`dx12-no-ui`/`warp-no-ui`/`dxlib`/`null`）、および `Tools/RunAllChecks.ps1 -SkipBuild -Quick` 全36ステップ合格。互換台帳は472項目（API 328、Draw 100、Sample 33、Editor 11；Implemented 186、Verified 0）|

検査側の対応コミット: `3d9de630583479533a8eb109fd0b0b41db8a9ef4`（tree `00dc9638fbf05eabc9baf37af8253a8c93f9d42e`、対応する公開済み検査）。
残る範囲（R1後続・R2以降）: `RGBA16F`／HDR形式・MSAA・`SV_Depth`・読み取り専用DSV同時参照・DXC／SM6・timestamp計測・全R1横断のデバイス喪失復旧・R2共有メッシュ／材質／Forward・R3フレームグラフ／Deferred。

## 先行の作業: R1のオフスクリーン描画先資源と読み取れる深度・compute連携

選定理由: R1のcompute画像に続き、オフスクリーン色描画先（RGBA8 RTV＋SRV）と読み取れる深度（D32 DSV＋R32_FLOAT SRV）の能力照会・資源所有、共通窓口からのオフスクリーン描画と同一 `DIRECT` キューへの実GPU提出、色とスカラー深度を同時に読むcompute、通常描画と撮影への受け渡しを完結させ、R2の共有メッシュ／材質・ForwardおよびR3のフレームグラフ・Deferredの基礎を整えます。新しい資源番号体系や別インターフェースは増やさず、既存の `IRenderTextureResources`・`IRenderSurface`・`CDX12TextureStore`・`CDX12ComputePipelineStore`・`CDX12ComputeQueue` を拡張して接続しました。詳細は [オフスクリーン描画先と深度の記録](R1_RENDER_TARGET_RESOURCES.md) および先行の [compute画像の記録](R1_COMPUTE_TEXTURE_RESOURCES.md) を参照してください。

|項目|現在の状態|
|---|---|
|共通の形式・能力・パス値|`EComputeTextureFormat`（`RGBA8`、`R32Float`）、`FComputeTextureCapabilities::bR32FloatRead`、`FComputeTextureSlot::Format`、`FRenderTargetCapabilities`、`FRenderTargetPassDesc` を追加・実装済み|
|既存窓口の追加操作|`IRenderTextureResources` へ描画先能力照会・RGBA8描画先作成・D32深度作成、`IRenderSurface` へ `BeginRenderTargetPass`／`EndRenderTargetPass` を追加・実装済み。既定実装は未対応で、他の提供元を壊さない|
|GPU実体とオフスクリーン提出|`CDX12RenderTargetPass` を追加し、`CDX12TextureStore`（`R32_TYPELESS`／`D32_FLOAT`／`R32_FLOAT`、パス中ハザード拒否）・`CDX12GameRenderer`・`CDX12Device`・`CDX12GameSurface`・`CThreadedRenderSurface`・`CDX12PlatformSubsystem` へ接続済み。`EndRenderTargetPass` で同一 `DIRECT` キューへ実GPU提出を行う|
|スカラー深度compute|`CDX12ComputePipelineStore` で `Texture2D<float>`（1成分）と `Texture2D<float4>`（4成分）をreflectionで識別し、`CDX12ComputeQueue` で `DXGI_FORMAT_R32_FLOAT` のSRV束縛を実装済み|
|検査と互換台帳|Debug／Release各4プロジェクトのビルド（警告・エラー0件）、`RunRenderTargetTests.ps1 -Platform`、および `RunAllChecks.ps1 -SkipBuild -Quick` 全34項目を検証。互換台帳は469項目（Implemented 183、Verified 0）|

実装・確認した接続は以下です。

1. `CDX12TextureStore` で `CreateRenderTargetRGBA8`（RTV＋SRV）と `CreateDepthTextureD32`（`R32_TYPELESS` 資源、`D32_FLOAT` DSV、`R32_FLOAT` SRV）を所有し、作成時に初期クリア値でクリアして定常SRV状態へ遷移する。深度に対する `GetTextureResourceView`／`UpdateTextureRGBA8`／UAV要求を拒否する。
2. `CDX12RenderTargetPass` でオフスクリーン用のRTV／DSV記述子とパス状態を管理し、`BeginRenderTargetPass` で描画先と深度の所有・種別・寸法一致・パス中ハザード（自己参照描画・更新・compute競合・二重開始・撮影中開始）を検査する。
3. `EndRenderTargetPass` で描画バッチを記録してSRV定常状態へ戻した後、コマンドリストを閉じて主画面・computeと共有する同じ `DIRECT` キューへ直ちに `ExecuteCommandLists` で提出し、完了まで提出記録へ参照を保持して、後続の `SubmitCompute` が描画結果を確実に読めるようにする。
4. `CDX12ComputePipelineStore` と `CDX12ComputeQueue` で `EComputeTextureFormat::R32Float`（`Texture2D<float>` 読み取り専用）を検査・束縛し、色（`Texture2D<float4>`）とスカラー深度の同時読み取り・可視化画像生成を通す。
5. 描画した色ターゲットの通常画面／撮影への直接描画、深度のcompute可視化経由の描画、提出直後の `ReleaseTexture` と別寸法再作成をCPU参照実装・既定GPU・WARP・通常アプリ6起動で確認した。

検査側の対応コミット: `5c4020649ada15663a19202282359b0f964e9a95`（対応する公開済み検査）。

参照した公式文書（2026-11-11確認）:

- [Typed UAV loads](https://learn.microsoft.com/en-us/windows/win32/direct3d12/typed-unordered-access-view-loads): 追加形式群と個別形式の能力を照会する。
- [形式のサポート1](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_format_support1) / [サポート2](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/ne-d3d12-d3d12_format_support2): RTV・DSV・SRV sample／load・typed UAV load／storeの能力を照合する。
- [DXGI_FORMAT](https://learn.microsoft.com/en-us/windows/win32/api/dxgiformat/ne-dxgiformat-dxgi_format): 同一深度資源でDSVとSRVを共存させるための `DXGI_FORMAT_R32_TYPELESS`・`DXGI_FORMAT_D32_FLOAT`・`DXGI_FORMAT_R32_FLOAT` の対応。
- [資源状態の同期](https://learn.microsoft.com/en-us/windows/win32/direct3d12/using-resource-barriers-to-synchronize-resource-states-in-direct3d-12) / [コマンドリストの実行と同期](https://learn.microsoft.com/en-us/windows/win32/direct3d12/executing-command-lists): 同一 `DIRECT` キューでの描画先遷移・提出順序と資源寿命を管理する。
- [reflectionの入力flags](https://learn.microsoft.com/en-us/windows/win32/api/d3dcommon/ne-d3dcommon-d3d_shader_input_flags): `D3D_SIF_TEXTURE_COMPONENTS` により `Texture2D<float>` と `Texture2D<float4>` の成分数を検査する。

## 検査、書式、公開

C++とPowerShellはUTF-8 BOM＋CRLF、vcxproj／filtersはBOMなしCRLFです。既存Markdownの改行を一括変換しません。Tools/GameRendering.clang-formatを明示適用し、ラムダを引数に直接書いて括弧内が複数行になる場合は、名前付きの関数値に分けます。source format、依存境界の負例、互換台帳の確認を行います。

ソースを追加・移動したらGenerateProjectFilesを実行します。検証側の既存5設定は事前のバイト列とハッシュで保全し、生成結果のうち自分の登録だけを残します。ビルドは検証側でx64 Debug／Releaseの4プロジェクトを/m:1で行い、完了した生成物を固定してからRunAllChecks -SkipBuild -Quickを実行します。同じ構成のビルドと実行検査を競合させません。

MSVC v145では、型の変更後のRelease増分リンクでLNK1103、Debugの生成物でLNK1236を観測しました。前回はソースの最適化設定を変えず、検証側の該当obj、またはproject／Samples／Editorのx64/Releaseのiobj・ipdbをSavedへ退避して再生成すると通りました。再発時も対象が検証側の配下であることを絶対パスで確認し、必要な生成物だけを扱います。ユーザーの作業コピーを再帰削除しません。

commitはfeat:／fix:／refactor:／other:に日本語の説明を続けます。検査を先に対応する専用ブランチへ公開し、その実コミットを本体の文書へ記録します。本体はbackend-dx12へ履歴を前進させて公開し、GitHub上のtreeと検証したtreeが一致すること、ユーザーの既存変更が保持されることを確認します。


## 継続と現在の担当

R1の残件は、失敗・終了の横断検査などロードマップの未完了項目です。RGBA16F資源・画像コピーとreadbackの今回の対応範囲は上の作業欄を参照してください。現在の担当と最新検証結果は上の作業欄とSaved/ArgonCoordination/codex-status.jsonに記録します。MRT・タイムスタンプの成功だけでR1完了とは扱いません。

### Codexレビューで追加した回帰確認

撮影の検査用接続を製品の描画先パスから除去し、検査側の組み合わせへ移しました。省略した内部深度の初回Loadと保持、最初のパスが失敗した場合の未提出消去値も検査します。通常画面へ既に記録した画像の読み取りが、後続の描画先更新・compute書き込みより後に実行される不具合を画素で再現し、Deviceの主画面命令を同じDIRECTキューへ区切って提出する接続へ修正しました。区切りではallocator・色・深度・クリップを初期化せず、追加のCPU側GPU待機も行いません。ゲーム用接続では描画先パス・撮影を閉じてからcomputeを提出します。

Debug／Releaseの生成物と検査はSaved/ArgonCoordination/codex-status.jsonに最新結果を残します。全34項目の回帰と公開前の保全確認が終わるまでは、この節だけで公開済みとは扱いません。

---

## 外部ビューポート同期失敗の故障注入と所有境界修正（2026-11-13）

- **背景と設計記録**: 詳細は `Saved/ArgonCoordination/viewport-sync-failure-design.md` §6 を参照。
- **変更概要**:
  - `VendorModules/ImGui/imgui_impl_dx12.h/.cpp`: 故障注入専用の公開APIを追加せず、`MAZIGATI_IMGUI_DX12_SYNC_HOOK` による内部同期境界と、終了可否を表す連携用API `ImGui_ImplDX12_TryShutdown(bool bGpuConfirmedIdleOrRemoved)` を導入。提出後 `Signal` 失敗時の描画・テクスチャ更新・破棄停止、`DestroyWindow` 失敗時の `RetiredViewports` 退避、`SetEventOnCompletion` 失敗時のポーリング待機、`MainViewport` (`vd->CommandQueue == nullptr`) の `bd->pCommandQueue` フォールバックを実装。
  - `Library/Platform/DX12/ImGui/Render/DX12ImGuiRenderer.h/.cpp`: `CDX12QueueCompletion` による自前キュー待機 `WaitQueue` と `Shutdown()` の完了・喪失まで待機ループを追加。
  - `Library/Platform/DX12/ImGui/Frame/DX12ImGuiFrameRenderer.cpp`: `Device->IsInitialized() && Device->GetNativeQueue() == ImGuiRenderer.GetQueue()` 一致時のみ `Device->Wait()` を採用し、それ以外は `ImGuiRenderer.WaitQueue()` へフォールバック。
  - 検査側（`framework-dx12-selftests`）: `ViewportContract.vcxproj` で `imgui_impl_dx12.cpp` を `MAZIGATI_IMGUI_DX12_SYNC_HOOK=1` 付きで独立ビルドし、`ViewportContractMain.cpp` にて非喪失時の `Signal` / `SetEventOnCompletion` 故障注入、`RetiredViewports` 保持、`Device::Wait` 回復、`RemoveDevice()` 後解放を実GPU・WARP で検証。 Debug／Releaseのウィンドウ検査と全42項目のクイック回帰が成功。Quickはサンプル集・テンプレートの全検査を含まない。検査側の公開コミットは[a28343b](https://github.com/mynameisGaku/framework-test/commit/a28343bebaba6b560682127e0a64cecae85940f4)。

---

## Substrate並行開発（`framework-stl` `19e7170`）との統合引き継ぎメモ（時点限定）

- **調査対象（2026-11-13時点）**: `C:/Users/g0190/.claude/worktrees/framework-stl`（`Asset` ブランチ、当時のHEAD `19e7170`）。後の公開・追加コミットと検証状況は本書末尾を参照する。Claude側は作業中のため、統合時にローカルの状態を再確認する。
- **ローカル進行中の内容（2026-11-13確認）**: `MaterialCompiler`・`MaterialEval`・`MaterialGraph`・`MaterialHlsl`・`MaterialProgram`・`MaterialSubstrate`に未コミット変更があり、`MaterialEnvironmentMap`・`MaterialShadowMap`・`MaterialSceneConstants`に未追跡ファイルがある。シーン定数、環境画像、影用描画先・深度の契約も統合時に確認する。これらの変更やClaude側の`project.sln`を編集・破棄しない。
- **能力・バックエンド前提の差異（要注意）**:
  - Claude 側の `Docs/MATERIAL.md` では `FMaterialCapabilities` の既定値が DxLib 相当で `bFullSubstrate = true` となっており、生成 HLSL も現時点で DxLib / D3D11 向けである。
  - **DX12 バックエンドが同等に評価できると仮定して能力フラグ（`bFullSubstrate = true` 等）を宣言してはならない。** 既存 DX12 側は DXBC SM5 グラフィックスパイプライン・専用描画スレッド・GPU 完了までの資源保持を提供するが、共通マテリアルの DX12 描画接続は未検証である。
- **マージ競合の時点確認結果（`git merge-tree` による作業ツリーを変更しない比較：`backend-dx12 016a605` vs `Asset 19e7170`）**:
  - merge-base `c1d214` 以降、双方で `DrawCommand.h`、`DxLibDrawExecutorSubsystem.cpp`、`mazigatiDX.vcxproj` / `.filters`、`project.vcxproj` / `.filters`、`Docs/DEVELOPMENT.md` などが重複変更されている。
  - 時点限定の `git merge-tree` では実際の内容競合は **`mazigatiDX.vcxproj`** と **`mazigatiDX.vcxproj.filters`** の 2 件であり、`DrawCommand.h` / `DxLibDrawExecutorSubsystem.cpp` / `project.vcxproj` 等はテキスト上は自動統合される（ただし Claude 側は進行中であり、上記は時点限定の結果）。
- **統合時の必須検証課題**:
  1. 自動統合される `DrawCommand.h` / `DxLibDrawExecutorSubsystem.cpp` 等について、双方の変更意図（DxLib 実行系と DX12 描画スレッド・コマンド境界）の意味的整合性を確認すること。
  2. Surface の頂点・定数・画像バインドの DX12 側対応を実装・確認すること。
  3. 能力診断（`FMaterialCapabilities` の DX12 用定義とフォールバック診断）を未対応のまま `true` にしないこと。
  4. マテリアル／シェーダーのホットリロード時の GPU 資源寿命（使用中パイプライン・定数バッファ・テクスチャの GPU 完了後解放）を確認すること。
  5. CPU / GPU 比較および描画スレッド境界（専用描画スレッド契約）を回帰検査で確認すること。

---

## Substrate 互換縦の経路の調査・検証結果（2026-11-13）

- **調査・検査記録**: 詳細は `Saved/ArgonCoordination/substrate-dx12-integration.md` を参照。
- **実測で判明した事実**:
  - `FShaderVertex3D`（`Library/Framework/Render/Types/ShaderVertex.h`）は `alignas(16)` の `FVector3`/`FVector4` を持つため **`sizeof == 112`、`alignof == 16`**（`Position 0 / SubPosition 16 / Normal 32 / Tangent 48 / Binormal 64 / Diffuse 80 / Specular 84 / U 88 / SubU 96`）であり、Claude 側 `DrawCommand.h` のパック済み `FDrawShaderVertex3D`（`sizeof == 88`）とはレイアウトが異なる。
  - `D3DCompile` (`vs_5_0`) の DXBC 反射では `VertexInput` 内の未使用属性が落ちず全 9 属性が `VsDesc.InputParameters` に残るため、`CDX12GraphicsPipelineStore::ValidateVertexInputs` には 9 要素すべてを渡す必要がある（`ps_5_0` の未使用 `cbObject : b5` は `PsDesc.BoundResources` から除去されるが、VS 側で参照されるため `b4`/`b5`/`b6` 宣言は通る）。
  - `MaterialShadowMap.cpp` は `ERenderTargetFormat::Float32`・`Channels = 1` のカラー描画先＋`bDepth = true` で深度を色へ出力しており、`NumRenderTargets == 0` 必須とは読めない。この調査時点では DX12 の `R32Float` カラー描画先は未対応だったが、後述の対応を実装した。`Texture2D g_ShadowMap` のグラフィックス読み取りも後述のとおり対応したが、材質全体の統合は未完了。
- **検証結果**:
  - この調査時点の検査側公開コミットは[a2ec253](https://github.com/mynameisGaku/framework-test/commit/a2ec25380653e44f62bea15909fa24b7f203b9b4)。Claude側の自動生成HLSLそのもの、88Bの描画命令用頂点によるGPU描画、影用R32単一成分カラー描画先はこの時点では未検証。後者のDX12基盤については後述の検査を参照。
  - `framework-dx12-verify` の製品コードおよび保護 7 ファイルは変更なし（共通 `Library/Framework/Material` も DX12/ImGui 非依存のまま）。
  - `framework-dx12-selftests/GraphicsPipelineContractMain.cpp` に実型 `FShaderVertex3D`（112B）を用いた Substrate Surface 互換の縦経路検査（検証用 HLSL、`b4`/`b5`/`b6`、`t0`/`t1`/`s0`、`RGBA16F` + `D32Float`、HDR readback）を追加し、`RunGraphicsPipelineTests.ps1` の Debug / Release 双方で `--cpu`（3 checks, 0 failures）・`--default`（71 checks, 0 failures）・`--warp`（71 checks, 0 failures）が全件成功した。

---

## R32Float カラー描画先の設計・検証結果と後続課題（2026-11-13）

- **設計と実装（DX12 / Core 側）**:
  - `ERenderTargetColorFormat::R32Float`、`FRenderTargetCapabilities`（`bR32FloatRenderTarget` / `bR32FloatBlendable`）、`IRenderTextureResources::CreateRenderTargetR32Float` / `ReadTextureR32Float` を追加。
  - `CDX12TextureFormat` で `DXGI_FORMAT_R32_FLOAT` の `TEXTURE2D | RENDER_TARGET | SHADER_LOAD | SHADER_SAMPLE` および任意の `BLENDABLE` を照会し、`bAlphaBlend` 指定時のみ `bR32FloatBlendable` を要求。
  - `CDX12TextureStore` に `ETextureKind::RenderTargetR32Float` を追加し、`DepthD32`（深度専用・DSV）とは厳格に分離（`CopyTexture` は `R32Float` 同士のみ許可、`GetTextureResourceView` / 固定2D/3D SDR経路は拒否、MRT ターゲット順の形式照合を実施）。
  - `CDX12RenderTargetPass::PrepareColorClearPipeline(ERenderTargetColorFormat)` は要求された形式のクリア PSO のみを遅延生成し、非対応デバイスで既存の `RGBA8` / `RGBA16F` クリアが連鎖失敗しないように分離（`ComPtr` のアドレス取得には `std::addressof` を使用）。
  - `CDX12PlatformSubsystem` のゲームスレッド転送窓口（`CreateRenderTargetR32Float` / `ReadTextureR32Float` 等）において、`ReadTexture*` 前に `SubmitPendingMainCommands()` を実行し、`Device->GetTextureResources()` の `nullptr` 返却時（未初期化・終了中・リサイズ失敗等）に出力引数を保持して安全に `false` / 無効ハンドルを返すようにした。
- **検査上の任意能力分岐と未実測範囲**:
  - 検査側の公開コミットは[ecf628a](https://github.com/mynameisGaku/framework-test/commit/ecf628a327179b260f351b8261328a15f523b097)。Debug の Quick 検査は全項目成功、Release は容量不足を解消後に再実行した Quick 検査 24 項目が全て成功。両構成の GraphicsPipeline 検査は CPU 3・既定 GPU 102・WARP 102 件成功した。Quick はサンプル集・テンプレートの全検査を省略しており、複数 GPU ベンダーでは未検証。
  - `GraphicsPipelineContractMain.cpp` および `HdrTextureCopyPlatformSelfTest.cpp` は `FRenderTargetCapabilities::bR32FloatRenderTarget` に応じて分岐し、`true` の場合は `R32Float` 検査を実施、`false` の場合は `CreateRenderTargetR32Float` の拒否を確認したうえで既存の `RGBA8` / `RGBA16F` 検査を継続し、未対応スキップであることを明示表示する。
  - **未実施**: 手元の実機 GPU / WARP 環境ではいずれも `bR32FloatRenderTarget == true` であるため、`bR32FloatRenderTarget == false` 環境および偽能力による実機・製品経路の未対応分岐検証は未実施（テスト専用 API は製品側へ追加しない方針を維持）。
- **Claude 側 `MaterialShadowMap` / `Texture2D g_ShadowMap` との互換性（未統合）**:
  - この時点の DX12 側 Graphics / Compute 読み取りはスカラー `Texture2D<float>` のみ許可し、Claude 側の `Texture2D g_ShadowMap` を拒否していた。後述の変更で Graphics 側の浮動小数点ベクトル読み取りを許可した。Compute 側は従来どおりスカラーのみ。
- **後続課題（急ぎではない・今スコープ外）: 埋め込みシェーダーの `.hlsl` 外部化／単位分割**:
  - 現在 `DX12RenderTargetPass.cpp` やテスト等に文字列埋め込みされているシェーダーについて、将来的に `.hlsl` ファイル外部化またはシェーダー単位のソース分割を検討する。
  - 検討時は **ビルド統合・配布同梱・作業ディレクトリ非依存の探索経路・実行時更新／キャッシュ・ImGui/DX12 の責務分離・既存の `ShaderCompile` 仕組みとの整合** を考慮すること。

## GPU待機期限切れ時のサイズ変更（2026-11-13）

- R1の失敗・再試行検査として、既存の `UploadResizeContractMain.cpp` に、DIRECTキューをフェンスで止めた状態で `CDX12Device::Resize` を呼ぶ検査を追加した。既定の待機期限切れで `false` を返し、寸法・初期化状態・バッファを保持すること、待機解除後にバッファ内容が変わらず、サイズ変更を再試行して描画を再開できることを確認した。
- Debug / Release とも CPU 615、既定GPU 1314、WARP 1314、デバイス喪失 6 条件が成功。SDK debug layer は有効。検査側の公開コミットは[16203c5](https://github.com/mynameisGaku/framework-test/commit/16203c5e354c2ae6437dc4f3c2548bdd6578ca84)。
- この検査は `ResizeBuffers` 呼び出し前のGPU待機期限切れを対象とする。`ResizeBuffers` 自体や `GetBuffer` の単独失敗、および複数GPUベンダーでの実測は引き続き未検証。Quick全体やアプリ6起動の再実行は今回行っていない。
- 参考: [MicrosoftのResizeBuffers契約](https://learn.microsoft.com/en-us/windows/win32/api/dxgi/nf-dxgi-idxgiswapchain-resizebuffers)（旧バッファへの参照を解放してからサイズ変更）、[Unreal Engineの描画スレッド](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)（スレッド間の所有と完了同期）。

## R32Floatのグラフィックス読み取りと材質統合の準備（2026-11-14）

- Claude側のローカル作業では、影画像を `Texture2D g_ShadowMap` として宣言し、`Load(...).r` を使っている。DX12のグラフィックスパイプラインの照合を拡張し、`R32Float` の単一成分カラーまたはD32深度を、浮動小数点のスカラーだけでなく `Texture2D<float4>` 等でも読めるようにした。整数型やRGBA資源のスカラー宣言は従来どおり拒否する。Compute側の契約は変更していない。
- Direct3Dでは欠けた成分はG/Bが0、Aが1となる。[MicrosoftのTexture Object仕様](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-to-type)を参照。資源とシェーダーの所有・提出・寿命は既存の仕組みを使用し、[Unreal Engineの描画スレッドの説明](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)も参照した。
- Debug / Releaseのソリューションビルド、および両構成のGraphicsPipeline検査が成功。CPU各3、既定GPU・WARP各107条件で、R32FloatカラーとD32深度の `Load` / `SampleLevel` を実画素で確認し、整数型の拒否と既存のスカラー経路も検査した。SDK debug layer は有効。アプリの `dx12` / `warp` / 各no-ui / `dxlib` / `null` も両構成で成功した。検査側コミットは[e25fb91](https://github.com/mynameisGaku/framework-test/commit/e25fb9123b1a56f68c60b26461ca224a2e402db1)。
- `Tools/RunAllChecks.ps1 -SkipBuild -Quick` はDebug / Release合計42項目すべて成功。Quickではサンプル集とテンプレートの全検査を省略する。
- これは影画像の読み取り基盤までの対応であり、Claude側の生成HLSL全体、影パス、材質のDX12統合や複数GPUベンダーでの検証は完了していない。

## 実材質の生成HLSLと一時統合の検査（2026-11-14）

- 固定した比較対象はDX12 `a39ebfc`、Claude側ローカル `d0433ab`（`19e7170`からの追加は材質拡張 `1f53c58` と配布スクリプト `d0433ab`）。検査中にClaude側へ権利表記の文書コミット `ece4df6` が追加されたため、統合時には最新のローカル状態を再確認する。この検査は両ブランチを実際にマージ・公開したことを意味しない。
- この時点の `git merge-tree` の内容競合は `mazigatiDX.vcxproj` / `.filters` の2件。別の一時作業コピーでDX12側の一覧を基に `Tools/GenerateProjectFiles.ps1 -Root .` を実行し、Claude側の材質とDX12側の描画・スレッド関連の両方を含めた。自動統合された他のファイルについても、テキスト上の競合がないことだけでは動作互換を保証しない。
- 一時統合コピーのライブラリはDebug / Releaseでビルド成功。検査側の[363fc4a](https://github.com/mynameisGaku/framework-test/commit/363fc4aba976a79656695167aa3e8affdbc19210)に `RunSubstrateIntegrationTests.ps1 -FrameworkRoot <統合コピー> -Configuration Debug|Release` を追加した。実際のCandyPaint / HammeredMetal材質からフル評価用HLSLを生成し、環境・影の4組合せを、両構成・既定GPU / WARPでコンパイルしDX12パイプライン作成まで確認した。両GPUでSDKデバッグ層は有効だった。必要な材質またはDX12のファイルがない場合は不足を表示してスキップする。
- ここでの `bFullSubstrate = true` は検査用設定であり、DX12製品の能力宣言ではない。実描画画素、影・照明の正しさ、88バイト描画命令頂点との接続、材質や画像の更新・解放寿命は未検証。検査は現在 `RunAllChecks.ps1` に自動登録していない。
- Claude側 `d0433ab` のDebugソリューションビルドと `PackageGame.ps1` による配布フォルダー・ZIP生成、Nullバックエンド30フレーム起動も別途成功。Gitの対話なし認証ではClaude側の追加履歴をpushできず、GitHubの `dev` はこの確認時点で `19e7170` のまま。元のコミット履歴とClaude側作業を維持するため、別の履歴を作って置き換えていない。
- 実材質のHLSL変換は [Microsoftのコンパイラ関数](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-d3dcompiler-reference-functions)、材質の層と能力の考え方は [Unreal EngineのSubstrate概要](https://dev.epicgames.com/documentation/en-us/unreal-engine/overview-of-substrate-materials-in-unreal-engine) を参照した。

## DX12初期化失敗の回復と終了状態（2026-11-14）

- `CDX12Device::InitializeOnQueue` はGPU資源の確保後に失敗すると途中の `Device` / `Queue` 等が残り、明示的な終了を挟まなければ再初期化できなかった。同じ窓で2個目のフリップ方式交換先を作る実DXGI失敗で再現。初期化中はこの所有者からGPU命令を提出しないため、失敗時は新規資源を戻し、同じキューを使う別の所有者のGPU処理を待たずに再試行できるようにした。入力拒否や、既存の初期化済み所有者に対する二重初期化では既存状態を保つ。
- `ReleaseOwnedResources` では未提出・完了済み・デバイス喪失のいずれかを前提として資源を戻し、撮影要求・コピー済み・提出済みの状態も消去する。修正前は終了後の再初期化直後に旧撮影要求が無関係なGPU処理を待ち得たことを、キュー待機を使う検査で再現した。失敗時の呼出側の画素配列も保持する。
- 前回追加した `SubstrateIntegrationMain.cpp` が通常アプリのワイルドカードに含まれ、検査専用の `main` と文字コードにより通常ビルドを壊した問題も修正した。専用マクロとBOM / CRLFで分離し、専用マクロを有効にした検査コードのDebug / Releaseコンパイルも確認。検査側の対応コミットは[4954a6b](https://github.com/mynameisGaku/framework-test/commit/4954a6b6a3f5429d5cf9eeea1352c6dcdae52f95)。
- 他のVisual Studio作業と分離したクリーンな作業コピーでDebug / Releaseソリューションをビルドし、`RunDX12WindowTests.ps1 -Platform` と `RunCaptureTests.ps1 -Platform` が両構成で成功。新しいデバイス所有者の正常系は既定GPU / WARP各41条件。`CheckSourceFormat.ps1`、DX12構成・依存の静的検査、コミット書式も成功した。全42項目のQuick回帰は今回実行していない。
- **未解決の診断**: Debugのデバイス喪失検査で、待機中のcompute提出のdescriptor heap / PSO / root signature / resourceについてSDKメッセージ921（実行前に解放済み）が断続的に発生した。新実装の喪失検査でも発生し、修正前の `DX12Device.cpp` を同じ残りのライブラリにリンクした比較でも60回中2回発生した。別の比較30回では新実装1回・修正前0回。原因は未確定で、警告を抑制していない。喪失検査を繰り返し、完了通知と資源・キューの寿命を調べること。[D3D12コマンドリストの資源寿命](https://learn.microsoft.com/en-us/windows/win32/direct3d12/recording-command-lists-and-bundles) と [RemoveDevice時のfence](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12device5-removedevice) を参照。
- **未解決の検査タイムアウト**: Debugの撮影スイートは `NativeGameContract --default` で30秒のタイムアウトが2回発生。その後の単独起動とスイート再実行は成功したが、原因は特定できていない。Releaseの撮影スイートは成功。ユーザーが起動しているVisual Studio / アプリを停止せず、別の作業コピーで検査した。

## Claude側との最新比較と文書の整合（2026-11-14）

- Claude側のローカル `Asset` は確認時点で `c82402e` まで進み、未コミットの `project.sln` を保持していた。DX12 `9ed4ad6` との作業ツリーを変更しない `git merge-tree` では、従来の `mazigatiDX.vcxproj` と `.filters` に加えて `README.md` も内容競合となった。この結果は両HEADが進むと変わる。マージ・編集は行っていない。
- computeと描画先の文書に残っていた画像形式・スレッド・後続機能の古い記述を、現在の実装と当時の検査記録を区別して更新した。製品コードや動作は変更していない。
- デバイス喪失時、共有キュー上の提出資源をいつ解放できるかは引き続き未解決。Microsoftの[デバイス喪失サンプル](https://github.com/microsoft/DirectX-Graphics-Samples/blob/master/Samples/Desktop/D3D12xGPU/src/D3D12xGPU.cpp)は待機を試みた後に資源を解放・再作成するが、外部所有者が保持する共有キュー上の未完了提出について警告921を解消する解放順序を保証するものではない。[破棄通知](https://learn.microsoft.com/en-us/windows/win32/api/d3dcommon/nn-d3dcommon-id3ddestructionotifier)も破棄対象へのコールバック中のアクセスを禁じており、これだけで安全なGPU完了を証明できない。

## デバイス喪失と撮影の追加調査（2026-11-14）

- `RemoveDevice` は待機用fenceを `UINT64_MAX` にする。検査側の[3e871f9](https://github.com/mynameisGaku/framework-test/commit/3e871f98e5936d87007fd1bc21faa50052f823f4)で、実際に待機していたfenceの最大値と、未完了computeの `GetComputeCompletion` / `WaitCompute` が喪失を完了と誤認せず、出力も保持することを追加検査した。Debug / Releaseの既定GPU / WARPでDeviceLifecycleおよびImGuiFrameLifecycle、ViewportContractが成功し、SDKデバッグ層も有効だった。
- SDKメッセージ921の原因を切り分けるため、別の一時コピーだけで提出記録の資源参照をプロセス終了まで追加保持し、通常版と比較した。直列80回と同時起動80回の各160回は両方とも警告なし。喪失で待機fenceが最大値になることは確認できたが、警告は前回から低頻度であり、この結果だけで追加保持の有効性や原因を証明できない。追加保持や検査用のアクセス変更は製品に入れておらず、メッセージ921は未解決のまま。通常の完了番号と喪失値の区別については [Microsoftのfence仕様](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12fence-getcompletedvalue) を参照。
- 以前30秒タイムアウトしたDebugの `NativeGameContract --default` について、新しい実行先で30回反復し全件成功。前回の停止ログは異なる検査箇所で途切れており、原因の特定には至っていない。タイムアウトを延長したり失敗を無視したりしていない。


## 喪失時のSDK診断の観測点（2026-11-14）

- 検査側の[b933cbb](https://github.com/mynameisGaku/framework-test/commit/b933cbbba3363572b2cc010498fbc17900c6544d)は、DeviceLifecycle／ImGuiFrameLifecycleでSDKの警告以上を最初に観測した確認点を表示する。`RemoveDevice` の前後、完了照会後、終了後、所有者破棄後を区別する。SDKによる非同期の記録時刻を示すもので、警告の原因となった命令の実行時刻を証明するものではない。警告921などの扱いを緩めていない。
- 別の一時検査で、各確認点の直前に意図的な警告を1件ずつ追加すると、それぞれ期待した確認点で表示され、検査自体は5件の警告により意図どおり失敗した。製品・公開検査へ人工的な警告は入れていない。
- Debug／Release、既定GPU／WARP、GPU単独／ImGui利用者の組合せで通常終了とデバイス喪失の計16起動が成功し、SDKデバッグ層も有効だった。両検査のReleaseリンクを既存の他検査と同じLTCG・増分リンク無効に揃え、警告なくリビルドした。`CheckSourceFormat.ps1` は1831ファイル成功。
- 別の一時比較では、通常版と提出記録をプロセス終了まで追加保持する版を2プロセスで交互の起動順に実行し、既定GPU各200回・WARP各100回は両版とも警告なし。比較中に上記の検査ビルドも行っており、実行条件は完全には一定でない。警告が再現しなかったため、追加保持の効果や根本原因は判断できず、SDK警告921は未解決のまま。
- 資源保持と喪失通知は [Microsoftのコマンドリスト仕様](https://learn.microsoft.com/en-us/windows/win32/direct3d12/recording-command-lists-and-bundles) と [fence仕様](https://learn.microsoft.com/en-us/windows/win32/api/d3d12/nf-d3d12-id3d12fence-getcompletedvalue)、CPU側の所有と完了は [Unreal Engineの描画スレッド](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)を参照した。


## R0 モデル取り込みの数値と採取量（2026-11-15）

- `FImportMatrix::NearlyEquals` はNaNを含む行列を同じ姿勢と誤認し、アニメーションのtrackを落とし得た。非有限な行列や許容値は一致しないとし、有限floatの差はfloat64で比較する。`NImportedScene::Validate` はノード行列、スキンのオフセット、アニメーションキーとフレームレートの非有限値も診断する。ModelExporterは従来どおりこの検証に失敗すると書き出し前に中断する。全ての値・変形方式の検証を実装したわけではない。
- `FImportOptions::AnimFps` が非有限の場合、および全クリップ・全ノードの見積もりが1048576行列を超える場合は採取前に失敗理由を返す。1未満の有限値は従来どおり1 fpsとして扱い、アニメーションを取り込まない場合は頻度を参照しない。静止ノードも見積もりに含むため、実際に保持するtrackが少ないモデルでも上限を超える場合がある。詳細は[開発手順](DEVELOPMENT.md#モデル変換での変形データの診断)を参照する。
- 検査側[726d2e2](https://github.com/mynameisGaku/framework-test/commit/726d2e2d53afdc80d4cfc53e2e84b94859a85a2a)で有限値・NaN・無限大・不正な許容値・過大なサンプリング・無効な出力と正常FBXの維持を検査。分離した作業コピーでDebug／Releaseソリューションをビルドし、アセット検査はDebugのワーカー0本で9960条件・4省略、Releaseのワーカー4本で9961条件・4省略が成功した。`StaticModel` OBJサンプルは両構成のDX12既定GPU／WARPで30フレーム正常終了、取り込みエラーなし。画素比較や全形式の検査ではない。
- `CheckSourceFormat.ps1` は1831ファイル成功し、`UpdateBackendCompatibility.ps1 -Check` は488項目で成功。参考: [Microsoftの有限値判定](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/finite-finitef?view=msvc-170)、[Unreal Engineの描画スレッドと所有](https://dev.epicgames.com/documentation/en-us/unreal-engine/threaded-rendering-in-unreal-engine)。

## Claude側との統合と、サンプルを描ける範囲の拡大（2026-11-15）

- **統合**: `framework-stl`（`C:/Users/g0190/.claude/worktrees/framework-stl`）の新しいブランチ`Dx12`で、`Asset`（Claude側の作業）へ`backend-dx12`を取り込んだ（コミット`d057f7e`）。競合は`README.md`・`mazigatiDX.vcxproj`・`.filters`だけで、`GenerateProjectFiles.bat`で作り直した。検査リポジトリ（`framework-test`）にも同じ名前のブランチ`Dx12`を作り、`codex/dx12-windows-validation`を取り込んだ（`6a25382`）。どちらも**未push**。`Asset`と`backend-dx12`は元のまま。
- **方針**: ロードマップのR2へ進み、「既存のサンプルがDX12でも同じ絵になること」を目標にする。確認は、`Docs/AI_WORKFLOW/tools/shot_dx12.ps1`（サンプルをDX12で動かして絵と未対応の報告を集める。`-Backend dxlib`で比べる絵も撮れる）と`contact_sheet.py`（並べて見る）で行う。
- **描けるようになったもの**（共通の実行側`Platform/Render`に実装。DxLibと同じ式・同じ意味）:
  - 未対応の命令で、残りを丸ごと飛ばさず、その命令だけを飛ばす（描画先・シャドウマップへ描く範囲は、対になる終わりまで飛ばす）。
  - ライティング（`CVertexLighting`。頂点ごとにCPUで計算。ライト6つ・既定のライト・環境光・材質・光の計算の仕方）。`Cone3D`・`Pixel3D`、法線つきの`Cube3D`。
  - 2D: `Oval`・`RoundBox`・`Sprite`・`SpriteRect`・`SpritePivot`・`Transform2D`・幅0の`Box`（線）、合成（Add・Subtract・Multiply・Pma系。PSOの混ぜ方）。
  - 文字: フォント指定（`CWindowsGdiText`・`CWindowsFontStore`・`IFontDrawSource`。縁取り・字間・行の高さ・太さ・斜体・位置揃え・`TextStyled`の拡大・回転・基準点）。`IFontBackend`の全関数。
  - 描画先（`PushTarget`/`PopTarget`。8ビットRGBA＋深度。`CreateRenderTarget`・`ReadRenderTargetPixels`・`SaveRenderTarget`）。
  - 距離フォグ（頂点ごとのCPU計算。画像つきの図形には掛からない）。
  - TGAの画像（`NTgaDecoder`。WICはTGAを読めない。エフェクトの組み込みの丸などが使う）。
- **まだ描けない・未実装**（サンプルで確認済み）: 影（`BeginShadowMap`/`UseShadowMap`。固定の光は頂点ごとのCPU計算なので、影を受けるには、画素ごとの光と影のパイプラインが要る）、`CopyScreen`・`ImageFilter`・`ImageBlend`、`Tile`・`CircleGauge`、高さフォグ・異方性・`TextureTransform`、`AddColor`・`AlphaTest`・マスク、アニメーションつきのモデル（`Model3D`の`AnimIndex`）、音声・動画。`Shadows`のサンプルは、見出しだけで3Dが出ない。
- **シェーダー・浮動小数点の描画先・MRTを実装した**（同じ日の後半）: `CDX12ShaderService`（`Platform/DX12/Pipeline/Shader`。登録・5_0でのコンパイル・DXBCの調査・パイプラインの作成と使い回し・頂点／添字／定数のGPUバッファを、描くたびに作って、すぐ手放す）、共通側の`CShaderCommandExecutor`（`Platform/Render/Shader`。`UseShader`・`ShaderConstants`・`ShaderTexture`・`ShaderOutputTarget`・`PrimitiveShader3D`・`ShaderRect`・`ShaderQuad3D`）、窓口`IShaderDrawSource`。描画先は、8ビットRGBA・RGBA16F・R32Floatで、`ShaderOutputTarget`で出力を置くと、描くときにMRTのパスへ開き直す（`CCanvasDrawExecutor`の`PrepareTargets`）。2Dを描けない描画先は、何も描かないキャンバスで受ける。`Shaders`・`PostEffects`・`Materials`のサンプルが、DxLibとほぼ同じ絵になった（`Materials`は、影も材質のシェーダーで出る）。つまずき: 浮動小数点の描画先は、資源のviewを借りられないので、大きさを`CTextureAssetStore`が持つ。定数バッファは、読む段（頂点が読む番号は頂点側、読まない番号はピクセル側）の中身を使う。
- **固定の光の影を実装した**: 影の絵は、R32Floatの描画先（`MakeShadowMap`）へ、光から見た深度を書く（`NShadowMapMath`。範囲の箱を囲む平行投影）。影を受ける三角形は、頂点ごとに「影の外の色」と「影の中で消える色」（影を受けるライトの分）を計算し、組み込みのシェーダー（`ShadowLit`。3x3の比較）で、画素ごとに混ぜる。`Shadows`サンプルが、DxLibとほぼ同じ絵になった。制限: 受けるのは、使っているスロットのうち最小の1つ。画像つき・半透明（アルファ250未満）の図形は、影を落とさない。影を受ける図形には、フォグが掛からない。`PreviewShadowMap`は未対応。
- **一時データの描画**: `CreateBuffer`は、1回ごとにGPUの完了を待ち、保持数も256までなので、シェーダー描画には使えない。`IRenderGeometry3D::DrawGraphicsPipelineTransient`（`FGraphicsPipelineTransientDraw`）で、頂点・添字・定数を、フレームの転送領域（アリーナ）へ載せて描く（1フレーム1024回まで）。
- **次の作業**: `CopyScreen`・`ImageFilter`・`ImageBlend`（Filtersサンプル）→ `Tile`・`CircleGauge`・`AddColor`・`AlphaTest`・マスク → アニメーションつきのモデル（スキニング）。性能: シェーダーの描画は、描くたびにGPUバッファを作る（同期）ので、多数のシェーダー描画（粒子など）は、遅くなる可能性がある。実測して、必要なら、定数・頂点を転送領域（`CDX12UploadArena`）へ載せる。
- **検査**: Debug／Release各4プロジェクトの警告・エラー0、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功、`CheckSourceFormat.ps1`成功、互換台帳496項目で成功。サンプル集とテンプレートの全検査（`RunSamplesTest.ps1`）は、統合後まだ回していない。互換台帳は、実装した項目を`Partial`にした（DxLibとの画素比較が済んだものは無いので`Verified`は0のまま）。
- **確認の道具（追加）**: `--dx12-debug-layer=true`でSDKのデバッグレイヤーを有効にし、警告以上のメッセージを`LogDX12`へ出す（`DX12Device.cpp`）。`Docs/AI_WORKFLOW/tools/dx12_layer_check.ps1`（Claude側の私的な道具。サンプルを、このオプションつきで動かして、メッセージを集める）で、`Hello`・`Shaders`・`PostEffects`・`Shadows`・`Island`・`UI`・`Text`・`RenderTarget`・`Materials`・`Effects`を確認し、メッセージは0件だった（有効なことは、ログの1行で確かめた）。
- **速度**（Release、300フレーム、窓あり）: `Island` 76 fps・`Shaders` 217 fps・`PostEffects` 151 fps・`Effects` 213 fps・`Shadows` 219 fps（DX12）。一時データの描画へ替える前は、`CreateBuffer`の同期と保持数の上限（256）で、`Island`が描けなかった。
- **検査**: 影・一時データ・デバッグレイヤーの追加後も、Debug／Releaseのビルド警告0、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功、サンプル集の検査（`RunSamplesTest.ps1`）は、影の前の時点で成功（影の後は未実施）。

## 2026-11-15 追記: Ribbon3D と、シェーダー描画の合成
- **`Ribbon3D`**: 帯の展開（miter・端の補助点・UV）を、DxLib専用の`NDxLibRibbonMesh`から、共通の`NDrawRibbonMesh`（`Library/Framework/Render/Draw/DrawRibbonMesh.{h,cpp}`。`FDrawVertex3D`と`uint16`の番号）へ切り出した。DxLib側（`DxLibRibbonMesh.cpp`）は、DxLibのカメラの値を渡して、結果を`VERTEX3D`へ写すだけ（材質の帯・自己テストの呼び出しは、そのまま）。DX12は、`CGeometryCommandExecutor`の`Ribbon3D`で、同じ展開を使い、ワールド行列なし・両面・光の計算ありで描く（DxLibの`DrawPolygonIndexed3D`と同じ）。`MaterialRibbon3D`・`DistortedMaterialRibbon3D`は未対応。
- **合成**: 利用者のシェーダー（カスタムパイプライン）は、通常のアルファ合成しか持たず、`Add`などを黙って無視していた（炎の芯が暗かった）。`FGraphicsPipelineDesc::Blend`を足し、`DX12BlendState.h`の表（組み込みの図形と共通）で、PSOへ写す。パイプラインの保管キーにも、混ぜ方を入れた。
- **確認**: Effectsの`Material flame`の芯が、DxLibと同じ白黄色になった。帯は、頭の明るさ・白青の芯・細くなる尾が、DxLibと同じ（位相は、実時間の差で違う）。Debug／Releaseの警告0、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功（ワールドの自己テストの帯の実描画テストを含む）。
- **撮影の注意**: Effectsは実時間で動く。DX12は速い（約200 fps）ので、DxLib（60 fps）の`--capture-frame=90`と同じ時間は、DX12の約330フレーム。
- **次の作業**: `Tile`・`CircleGauge`・`AddColor`・`AlphaTest`・マスク→`CopyScreen`・`ImageFilter`・`ImageBlend`→高さフォグ・異方性・`TextureTransform`→`MaterialRibbon3D`→アニメーションつきのモデル。

## 2026-11-15 追記: Tile / CircleGauge / AddColor / AlphaTest / CustomBlend
- **`Tile`**: 角度なしだけ。DxLibのDrawTileと同じ並べ方（拡大した画像の中心を、矩形の中心から整数のずれ分動かす）で、矩形で切った画像（UVを切る）を並べて描く。角度つき・4096枚を超える並びは、飛ばして報告する。
- **`CircleGauge`**: キャンバスに`IRenderCanvas2D::ImagePolygon`（凸な多角形へ画像を貼る。頂点はx, y, u, v）を足し、真上から時計回りの扇を、画像の縁までの多角形で貼る。描き始め・描く量・100を超える回り込みはDxLibと同じ解釈。反転の指定は飛ばす。DxLibは縁が1画素ほど長い。
- **`AddColor`**: 平らな図形（箱・線・円・三角形・四角形・多角形・点）だけ。明るさのあとで、色を足す。画像・文字・3Dには効かない（初めて描くときに報告する）。
- **`AlphaTest`**: 平らな図形は、アルファが1つに決まるので、通らなければ丸ごと飛ばす（`Never`は何も描かない）。画像・文字は、0〜いまの不透明度のどれも通らないときだけ飛ばす（画素ごとの比べは、まだ無い）。3Dには効かない。
- **`CustomBlend`**: `EGeometryBlend::Custom`と`FGeometryCustomBlend`（色・アルファの係数と演算。`FGeometryDrawState::CustomBlend`）を足し、`DX12BlendState.h`でD3D12のブレンドへそのまま写す（2D・3D・利用者のシェーダー）。アルファの係数に色の係数を使うときは、同じ種類のアルファへ読み替える。幾何パイプラインの保管の見出しは、`FGeometryPipelineKey`（状態＋カスタムの係数）になった。Villageの灯り（スクリーン合成）が、DxLibと同じになった。`Invert`・`MultiplyAlpha`・`PmaInvert`は、まだ通常の合成で描く（送る色を変える必要があり、固定のブレンドでは表せない）。
- **確認**: Images・DrawState・Villageを、DxLibと並べて確認した。Debug／Releaseの警告0、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **気づいた差（未対応）**: Villageの会話の文字が、DxLibは太く、DX12は細い（文字の太さ・スタイルの扱い）。
- **次の作業**: マスク（`PushMask`/`PopMask`）→`CopyScreen`・`ImageFilter`・`ImageBlend`→高さフォグ・異方性・`TextureTransform`→`MaterialRibbon3D`→アニメーションつきのモデル→文字の太さ。

## 2026-11-15 追記: CopyScreen・高さフォグ・TextureTransform・画像つきのフォグ
- **`CopyScreen`**: `IRenderSurface::CopyColorRegion( X0, Y0, X1, Y1, 描き先 )`を足した（既定は`false`＝未対応）。主画面と描画先パスの両方で、いまの色の矩形を、同じ大きさのRGBA8の描画先画像へ写す。`DX12TextureCopy.{h,cpp}`の`RecordRegionCopy`が、コマンドリストへ、バリア（描画先↔コピー元、画像↔コピー先）つきの箱のコピーを記録し、`DX12Device::RecordFrameColorCopy`が主画面の画像を渡す。コピー先の画像は、`TexturePins`（上限256）へ載せて、描き終わるまで解放されないようにする。主画面の区間は、描画先パスより先に順に出るので、記録したコピーの順序は保たれる。大きさが違うと、DxLibと同じく何もしない。HDR・R32Floatの描画先は、失敗として報告する。
- **経路の落とし穴**: `CDX12PlatformSubsystem`も`IRenderSurface`なので、`CopyColorRegion`を`ThreadedSurface`へ転送しないと、ログに何も出ないまま「失敗」になる（転送を足して直した）。
- **高さフォグ（`HeightFog`）**: `GeometryCommandExecutor`の状態へ持ち、頂点ごとのCPU計算で、距離フォグのあとに混ぜる（`GetHeightFogVisibility`。Start より下を、低いほど濃く）。DxLibの式との細かい差は、未確認。
- **`TextureTransform`**: 頂点のUVへ、中心を軸にした拡大・回転と移動を掛ける（CPU）。移動だけの使い方で、DxLibと一致を確認。
- **画像つきの三角形のフォグ**: 組み込みのピクセルシェーダー`EBuiltInPixelShader::FogTextured`を足した（`DX12ShaderService`。頂点の`Specular`のrgb＝いまのフォグの色、a＝残る割合で、`lerp`する）。画像のない図形は、従来どおり頂点ごと。画像つきの線・点と、影を受ける面には、フォグを掛けない。
- **未対応のまま**: 異方性（`Anisotropy`）は、報告して飛ばす。台帳（504項目）は、`CopyScreen`・`HeightFog`・`TextureTransform`・`Fog`・`Anisotropy`を`Partial`に分類し、`API.IRenderSurface.CopyColorRegion`を足した。
- **確認**: RenderTarget（`CopyScreen`）・RenderState（フォグ・水）・Islandを、DxLibと並べて確認し、見た目はほぼ同じ。デバッグレイヤーは、RenderTarget・RenderState・Images・DrawStateで、警告・エラー0件。Debug／Releaseの警告0、`CheckSourceFormat.ps1`成功、台帳の整合の検査成功（504項目）、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **次の作業**: マスク（`PushMask`/`PopMask`）→`ImageFilter`・`ImageBlend`（Filtersサンプルの全項目が空白）→異方性→`MaterialRibbon3D`→アニメーションつきのモデル→文字の太さ・縦書き→`Invert`系の合成。

## 2026-11-15 追記: マスク・画像フィルター・画像の混ぜ合わせ
- **画像フィルター・混ぜ合わせ（`ImageFilter` / `ImageBlend`）**: 組み込みのピクセルシェーダー（`EBuiltInPixelShader::ImageFilter` / `ImageBlend`。HLSLは`DX12ShaderService.cpp`の組み込みの文字列）で、変換先（RGBA8の描画先）の矩形へ、全面の四角形を描く。`CCanvasDrawExecutor`の`RunImageOperation`が、変換先のパスを開き（`PushTarget`と同じ手順）、定数（b5）・画像（t0 = 元、t2 = 混ぜる画像・グラデーションマップ）を渡して描き、元の描画先へ戻る。元の画像は、画素の座標で（`Load`）読む。定数の並びは、`cbImageOp`（`g_Op`・`g_Where`・`g_ArgsA`・`g_ArgsB`）。
- **対応**: フィルターは`Mono`・`Gauss`・`DownScale`・`BrightClip`・`BrightScale`・`Hsb`・`Invert`・`Level`・`TwoColor`・`GradientMap`・`Replacement`・`PremulAlpha`・`InterpAlpha`・`BicubicScale`・`Lanczos3Scale`・`FloatColorScale`（矩形つき・変換先に重ねる指定・乗算済みアルファ版を含む）。混ぜ合わせは全18種。**その場の変換**（元と先が同じ画像）と、RGBA8でない変換先は、飛ばして報告する（読みながら同じ画像へ書けないため。元を複写する一時の画像が要る）。
- **DxLibとの比較**（`Filters`サンプル）: `Mono`・`Invert`・`Level`・`TwoColor`・`GradientMap`・乗算・加算（160）・スクリーン・差は、画素が一致（最大差0〜2）。`GradientMap`は、補間せず、明るさから1色を選ぶ（`floor( 明るさ × 幅 )`）。**`Gauss`**: DxLibの画素から核を実測した。重みは、中心の画素が`2 × G( 0 )`、そこから2画素ずつ（1と2、3と4…）が同じ重み`G( 2j - 0.5 )`（`G`はガウス分布）、範囲は`PixelWidth / 2`、標準偏差は強さ`S`に対して`0.1436 × S^0.544`（6つの時刻で当てはめ、残差は画素値で約0.4。DX12の出力は、この式と最大0.5の差）。幅8・16の標準偏差は、32と同じ式（未比較）。
- **マスク（`PushMask` / `PopMask`）**: 2Dの描画（図形・画像・文字）が、マスクの画像の値で画素ごとに薄まる。`IRenderCanvas2D::SetMask`（描画スレッドへ順序どおり積む）→`CGeometryCanvas2D`→`FGeometryDrawState::Mask`→`CDX12GeometryRenderer`（マスクつきのピクセルシェーダー2種・ルートシグネチャのt1とb0）。マスクの値は、描画先の画素の座標で読み（画像の外は薄めない）、アルファに掛ける。成分（アルファ・赤・緑・青）と反転に対応。実行側（`CCanvasDrawExecutor`）が、入れ子（内側が替わる）・描画先を替えたときの退避と復元を持つ。**3D・シェーダー描画には効かない**。`Filters`のスポットライトは、DxLibも、DX12も、画像の生成式から求めた期待値と一致（平均誤差0.06、最大0.5）。
- **確認**: Debug／Releaseの警告0、全サンプル（33個）の未対応の報告は、`DrawState`（反転系の合成）・`RenderState`（異方性）・`Text`（縦書き）の3つだけ、デバッグレイヤーは`Filters`・`Images`・`Text`・`PostEffects`で警告・エラー0件、台帳は505項目で整合、`CheckSourceFormat.ps1`成功、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **確認の道具（追加）**: `Docs/AI_WORKFLOW/tools/png_compare.py`（2枚のPNGの矩形ごとの差・矩形の色の数え上げ）。時間で動く絵（ぼかし・色相）は、`Hsb`のタイルの色相（`int( 時間 × 60 )`度）から時刻を逆算して、強さ・位置を決める。
- **次の作業**: 異方性→`MaterialRibbon3D`→アニメーションつきのモデル→文字の太さ・縦書き→`Invert`系の合成→その場のフィルター（一時の画像の確保）。

## 2026-11-16 追記: 派生画像（SplitTexture）・文字の太さとなめらかさ
- **全サンプルの並べた比較**（DxLib と DX12 を、33個ぜんぶ撮って、並べた）で、時間で動く絵（物理・エフェクトなど）を除いた本物の差を洗い出した。直したのは、`Pixels`の分割画像（`SplitTexture`）と、文字の太さ。残るのは、`Lighting`の画素ごとの光、`Text`のアイコン入りの文字・縦書き、異方性、反転系の合成。
- **派生画像（`CreateTextureRegion` / `GetTextureUvBounds`）**: `SplitTexture`・エフェクトの連番画像が使う、元の画像の矩形を共有する画像を、DX12のアセットが作れず、空の画像だった。`CTextureAssetStore::CreateRegion`で、GPU資源を持たない登録（元の番号と矩形）として作る。`FTextureDrawView`に`UvRect`（元の画像の中の矩形。ふつうの画像は0, 0, 1, 1）を足し、2Dの描画（`DrawImage` / `DrawImagePolygon`）が、画像の中のUVを元の画像のUVへ写す。3Dは、`GetTextureUvBounds`（半texel内側）を呼ぶ側が使う。シェーダー・画像フィルターの入力には使えない（空の画像）。
- **文字の太さ**: DxLibの標準の太さ（6）は、太さ×100（600）で、OSの太字になる（2階調の文字は、線が2画素）。DX12は、6以下を普通にしていて、細かった。2階調（`EFontAntialias::None`）は、太さ×100にして、Textサンプルの文字のインク量がDxLibと一致した。なめらかな文字（標準・4／8／16）は、OSの太字にするとDxLibより約1画素太いので、太さを4までに収めた。
- **文字のなめらかさ**（`WindowsGdiText.cpp`）: 標準は、OSの描き方（`TextOutW`のなめらか）が、DxLibより重かった（+11%〜）ので、`GetGlyphOutlineW( GGO_GRAY8_BITMAP )`の65階調の被覆率をそのまま使う（DxLibの画素の値247・175が、65階調の62・44に当たることから）。4／8／16は、その倍の大きさ（2階調）で文字ごとに描いて、倍×倍の平均へ縮める。`FRenderTextFont::bAntialias`は、`Antialias`（0 = なし、1 = 標準、4／8／16）になった。
- **確認**（Textサンプルの、行ごとのインク量。DxLib → DX12）: 標準 936 → 886、なし 651 → 651、16x16 860 → 860、斜体の太字 903 → 868、縁取り 923 → 947。字形の細かい差と、`AddCharImage`（文字の代わりに画像を入れる）は、未対応のまま。Debug／Releaseの警告0、デバッグレイヤーは`Pixels`・`Text`・`Village`・`Effects`・`UI`で警告・エラー0件、台帳は505項目で整合、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **確認の道具（追加）**: `Docs/AI_WORKFLOW/tools/png_crop.py`（矩形を切り出して、整数倍に拡大する）。画素の行の比較は、`png_compare.py`と、作業用の`png_row.py`相当を、その場で書く。
- **次の作業**: `Lighting`の画素ごとの光（DxLibは画素ごと、DX12は頂点ごと）→ 反転系の合成 → 異方性 → `Text`のアイコン入りの文字・縦書き → `MaterialRibbon3D` → アニメーションつきのモデル。

## 2026-11-16 追記: 画素ごとの光・反転の合成
- **画素ごとの光（`LightingOptions`の`PixelLighting`）**: 頂点ごとのCPU計算（`CVertexLighting`）と同じ式を、組み込みのシェーダーで画素ごとに計算する。`EBuiltInVertexShader::PixelLit`（世界の位置`Position`・世界の法線`Normal`・色・画像の座標を渡す）と、`EBuiltInPixelShader::PixelLit` / `PixelLitTextured`（HLSLは`DX12ShaderService.cpp`の組み込みの文字列。`PixelLightColor`）。定数b6は、カメラ・材質・光の一覧（先頭7つのfloat4 + ライトごとに7つ。`cbPixelLight`）。実行側（`CGeometryCommandExecutor::Submit`）が、`bPixelLighting`・光の計算が有効・フォグと影を受ける描画でない・三角形のときに、この経路で描く（そうでなければ、これまでどおり頂点ごと）。`CVertexLighting`に`GetOptions` / `GetAmbient` / `CollectActiveLights`（効くライトを、最初からあるライトが先の順に取り出す）を足した。
- **確認**: `Lighting`サンプルで、奥の壁のスポットライトの円・床のランプの光だまり・球のハイライトが、DxLibと同じ形で出る（ランプなどは時間で動くので、位置の厳密な比較はしていない）。デバッグレイヤーは`Lighting`・`Island`・`Shadows`で警告・エラー0件。
- **反転の合成（`Invert`）**: 平らな図形だけ、明るさと`AddColor`のあとの色を反転して、アルファブレンドする（`DrawState`サンプルの円の色がDxLibと一致）。画像・文字・3Dは通常の合成で描いて、報告する。`MultiplyAlpha`・`PmaInvert`は、通常の合成のまま。
- **確認**: Debug／Releaseの警告0、台帳は505項目で整合、`CheckSourceFormat.ps1`成功、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **次の作業**: 異方性→`Text`のアイコン入りの文字・縦書き→`MaterialRibbon3D`→アニメーションつきのモデル→その場のフィルター。

## 2026-11-16 追記: 縦書き・字の送り
- **縦書き（`TextStyled`の`Vertical`）**: DxLibの縦書きは、実測すると、横書きを時計回りに90度回した見た目（字形も横倒し。1行目が右の列で、行が進むと左の列）だった。DX12も、横書きを`Angle + π/2`で描く（`CCanvasDrawExecutor`の`bVertical`）。基準点は、縦書きの割合（`AnchorY`が読む向き、`AnchorX`が列の並ぶ向き）を、回す前の横書きの割合へ入れ替え、拡大率も、画面の横が`ScaleX`・縦が`ScaleY`のままになるよう入れ替える（`DxLibDrawExecutorSubsystem`と同じ解釈）。
- **字の送り**: DxLibは、標準のなめらかさの文字を、普通の太さの送りに、大きさに応じた分を足して並べる（実測: 大きさ16で+0、22で+1、32で+3 ≒ 0.19 × ( 大きさ − 16 ) 画素 / 文字。`Text`サンプルの横幅・見出しの幅・縦書きの間隔で確かめた）。DX12は、標準のとき、普通の太さのフォントで送りを測り、この分を足す（`GetBoldAdvance`）。2階調（太さ6 = 600の太字）は、OSの太字の送りが、DxLibと合う（大きさ22で確認）ので、足さない。4／8／16は、普通の太さの送りのまま。見出し・行の幅は、DxLibと±1画素（標準の行 412 = 412、太字斜体 414 / 417）。
- **確認**: Debug／Releaseの警告0、台帳は505項目で整合、書式検査成功、デバッグレイヤーは`Text`・`UI`・`Village`で警告・エラー0件、`RunAllChecks.ps1 -SkipBuild -Quick`の42項目すべて成功。
- **次の作業**: 異方性（画像の縮小の段（mip）が要るため、まず、DxLibの画像にmipがあるかの確認）→`Text`のアイコン入りの文字（`AddFontCharImage`）→`MaterialRibbon3D`・アニメーションつきのモデル（どのサンプルも使わない）→その場のフィルター。

## 2026-11-16 追記: アイコン入りの文字・その場のフィルター・異方性・画素の回帰検査
- **文字へのアイコンの差し込み（`AddFontCharImage`）**: `FRenderTextFont::CharImages`（文字のコードポイント・画像の番号・ずれ・次の文字までの幅）をフォントの値に持たせた（比較・キャッシュの鍵に含む）。`CWindowsGdiText::Arrange`は、その文字の幅を`Advance`にして、文字は描かない（`NumUnits = 0`）。画像は、`IFontDrawSource::GetFontImagePlacements`（文字ごとの位置。`CWindowsFontStore`が、レイアウトの位置 + 縁取り + ずれで返す）で取り、`CCanvasDrawExecutor`が、文字と同じ拡大・回転・移動で`DrawImage`する。`Text`サンプルの「Icon in text」が、DxLibと同じ位置で出る。
- **その場のフィルター・混ぜ合わせ**: 元（か混ぜる画像）が変換先と同じなら、`IRenderTargetDrawSource::AcquireScratchTarget`（大きさごとに1つの、RGBA8の一時の描画先。`CTextureAssetStore`が、8種類まで持ち続ける）へ処理してから、種類99（そのまま写す）で変換先へ写す（`RunImageOperationBuffered`）。矩形つきも同じ。DxLibと同じく、その場の処理は、変換先を置き換える。`Filters`を一時的に書き換えて、Invertを2回掛けると、元の画像の色に戻ることを確かめた（書き換えは戻した）。
- **異方性**: `FGeometryDrawState::MaxAnisotropy`（1〜16）を足し、`Filter`が異方性のとき、`Anisotropy`の強さを入れる（`CGeometryCommandExecutor`）。`CDX12GeometryRenderer`のサンプラーの表を160個（32 x 5段）にして、異方性のサンプラーを選ぶ。DX12の画像には縮小の段（mip）が無いので、見た目は、線形補間とほぼ同じ（遠くの地面で、DxLibと差が見えなかった）。mipを作ると効くが、画像の更新（`UpdateTexture`）でmipを作り直す必要があり、まだ。
- **画素の回帰検査（新）**: 検査用リポジトリの`RunDX12SampleImageTests.ps1`（`RunAllChecks.ps1`の「DX12 sample images」。Debug／Release）。`Filters`の、時間に依らないタイル（Mono・Invert・Level・TwoColor・GradientMap・乗算・加算・スクリーン・差）を、画像の生成式から求めた期待値と、4点ずつ比べ、マスクの絵（光から離れた角が暗い部屋の色、光の中が明るい）、`Pixels`の分割した画像、`Text`の縦書き（2列）とアイコン（赤い画素）、どのサンプルも「未対応」を出さないこと、を確かめる（45項目）。
- **確認**: Debug／Releaseの警告0（Release初回は、Editorのコンパイラ内部エラーC1001で失敗し、再実行で成功。他の検査を並行して回していたため）、台帳は507項目で整合、書式検査成功、`RunAllChecks.ps1 -SkipBuild -Quick`は、新しい検査を含めて成功。
- **次の作業**: `MaterialRibbon3D`・`DistortedMaterialRibbon3D`・アニメーションつきのモデル（どのサンプルも使わない）→画像のmip（異方性が効く）→`Invert`系の合成（画像・文字・3D）。

## 2026-11-16 追記: エディタ（Editor.exe）を DX12 で動かす
- **全 11 ツール**（assets・audio・sprite・sound・model・world・effect・material・ai・aieditor・project）を、`--backend=dx12 --capture-ui` で動かし、DxLib と並べて絵を見比べた。「未対応」の報告は 0。Debug レイヤー付きの Debug でも、レイヤーのエラーは 0。
- **直した不具合 1: UI が真っ黒（3D のプレビューを持つツール全部）**: `CDX12ImGuiFrameRenderer::Render` は、ImGui を描く前に、描画先を画面へ戻していなかった。画像（描画先）へ描いたあと、最後に結ばれていた描画先が、そのプレビューの画像のままで、UI が、そこへ描かれていた。`Device->GetFrameColorView()` で、画面（バックバッファ）へ必ず結び直す。
- **直した不具合 2: ImGui に画像が出ない**: DX12 は、`NDebugUI::SetImGuiTextureCallbacks` を差し込んでいなかった（DxLib だけ）。`CDX12AssetBackendSubsystem` が、画像の番号 → GPU 記述子（`FTextureDrawView::Binding`。ImGui の描画と同じ heap）を返す `GetTexture` を差し込む（終了時に外す）。無効な番号は 0 を返し、`imgui_impl_dx12.cpp`（取り込んだ公式実装。変更はこの 2 行だけ）は、0 の画像の描画を、飛ばす（以前は、レイヤーが「記述子が無い」と報告）。
- **足したログ**: DX12 がフレームを捨てたとき、`DX12 frame dropped: game commands ok/failed, renderer ..., UI ...` を警告で出す（以前は、無言で真っ黒になった）。
- **足した情報**: `GetMemoryInfo` に、このプロセスの物理メモリ（Assets ツールの「Process memory」）。ビデオメモリは、まだ 0（DX12 の資源の窓口にアダプターの問い合わせが無い）。
- **検査**: `RunDX12SampleImageTests.ps1` に、Editor の material / model / world / effect を足した（UI の灰色の面が、画面の 2 割以上、material の球が描かれている、フレームを捨てない、未対応を出さない。58 項目）。描画先を戻す 1 行を消す変異で、5 項目が失敗することを確かめた。
- **見た目の差**: DxLib の撮影は、何も描かない場所が透明で、`flatten_png.py` が暗い青で埋めるだけ（実際の窓は、どちらも黒）。material の球は、時間（`DeltaTime` で回る）で見た目が変わるため、フレーム番号が同じでも、2 つのバックエンドで揃わない（どちらも、明るい／半分暗い／地平線の帯、の見た目を巡る）。
- **次の作業**: ビデオメモリの実測 → `MaterialRibbon3D`・アニメーションつきのモデル（どのサンプルも使わない）→ 画像の mip → `Invert` 系の合成。

## 2026-11-16 追記: DX12 の文字入力・クリップボード・カーソル（Windows の入力層）
- **目的**: DX12 では、UI の入力欄（`UITextBox`）が使う `ITextInput`・`IClipboard`・`ICursorControl` の実装が無く、文字を打てなかった。描画 API を知らない Windows の層（`Library/Platform/Windows/Input`）に、役割ごとのクラスで足した（DxLib の入力は、DxLib の層のまま）。
- **窓のメッセージ**: `INativeWindow` に `AddMessageObserver` / `RemoveMessageObserver` と、受け取り手 `INativeWindowMessageObserver::OnNativeWindowMessage`（OS の値だけ。Core は windows.h を読まない）を足した。`CDX12PlatformSubsystem` のウィンドウ手続きが、ImGui より前に、足した順に渡す。true を返すと、OS の既定の処理（と ImGui）へ進まない。
- **`CWindowsTextInputSubsystem`（`ITextInput`）**: `SetTextInputActive( true )` の間だけ受ける（false の間は、すべて素通し。ゲーム操作に変換が割り込まない）。`WM_CHAR` → 文字（UTF-16 → UTF-8、サロゲートペアは 2 つで 1 文字、制御文字と前半の無い後半は捨てる。ImGui にも渡す）。`WM_KEYDOWN` → 編集の操作（Backspace / Delete / Enter / Tab / Escape / 矢印・Home・End・PageUp / PageDown、Shift で範囲を広げる、Ctrl + C / X / V / A。AltGr は文字を打つ操作なので除く。キーの自動反復は、`WM_KEYDOWN` がそのまま繰り返し届く）。IME は、`WM_IME_SETCONTEXT` で OS の変換の窓・候補の窓を出さず、`WM_IME_COMPOSITION`（確定した文字 / 途中の文字列とカーソル）と `WM_IME_NOTIFY`（候補。窓が見せている 1 ページぶんと、選んでいる番号）を、`FImeComposition` にする。`Tick`（PreUpdate）で、このフレームの入力に確定する（メッセージは、`BeginFrame` で処理済み）。
- **`CWindowsClipboardSubsystem`（`IClipboard`）**: `CF_UNICODETEXT`。別のアプリが開いている間は、少し待って開き直す。文字列でない中身は false。
- **`CWindowsCursorControlSubsystem`（`ICursorControl`）**: 表示は `IPlatform`（窓の `WM_SETCURSOR`）、位置は論理座標 → クライアント座標 → `SetCursorPos`（窓がフォーカスを持たない間は false。他のアプリのカーソルを動かさない）。
- **検査**: 検査用リポジトリの `RunWindowsInputTests.ps1`（独立した実行ファイル `WindowsInputContract`。`RunAllChecks` の「Windows input contracts」。Debug／Release）。窓なしで、合成したメッセージを渡す 40 項目（受けていない間の素通し・文字の順序・全角・サロゲートペア・制御文字・13 種類のキー・自動反復・IME のメッセージ・切り替えでの破棄・クリップボードの往復（ユーザーのクリップボードが文字列か空のときだけ行い、元に戻す）・カーソル）。制御文字の除外とサロゲートの除外を外す変異で、失敗することを確かめた。
- **未確認（実機）**: Microsoft IME の変換中の見た目（途中の文字列・候補の位置は、UI が描く）、モダンな IME が `ISC_SHOWUI*` を守るか。マウスを使う入力欄の操作は、このツールからは動かせない（DX12 の入力は OS の実カーソルを読むため、PostMessage では動かない）。`IDisplayInfo`・`IWindowControl`・`ITouchInput` は、まだ無い。
- **確認**: Debug／Release の警告 0、台帳は 510 項目（新しい 3 項目を分類）で整合、書式検査成功、`RunAllChecks -SkipBuild -Quick` は 46 ステップ成功。UI サンプルを DX12 で起動すると、3 つのサブシステムが生成される。
- **次の作業**: `IDisplayInfo`・`IWindowControl`（ウィンドウモード・解像度・タイトル）→ ビデオメモリの実測 → `MaterialRibbon3D`・アニメーションつきのモデル → 画像の mip → `Invert` 系の合成。

## 2026-11-16 追記: DX12 のディスプレイ情報と窓の操作（R8）
- ロードマップ（`Docs/ROADMAP.md` の R8「非描画の完全互換」: 音声・動画・ゲームパッド・文字入力／IME・タッチ・クリップボード・窓制御・モニター・フルスクリーン）の続き。`Library/Platform/Windows/Window` に、描画 API も DxLib も知らない 2 クラスを足した。
- **`CWindowsDisplayInfoSubsystem`（`IDisplayInfo`）**: `EnumDisplayMonitors` / `EnumDisplaySettings` / `GetDpiForMonitor`（Shcore を実行時に読む）/ `GetDpiForWindow`。解像度の一覧は、色数違いの重複を 1 つにする。ゲームの窓は `INativeWindow` から借りる。
- **`CWindowsWindowControlSubsystem`（`IWindowControl`）**: 位置は `GetWindowRect` / `SetWindowPos`。倍率は、クライアント領域の幅 / ゲーム画面（論理解像度）の幅。倍率を変えるときは、枠を足した大きさへ（左上は動かさない）。ディスプレイの中央へは、`FDisplayLayout`（DxLib 版と同じ計算）。通常の窓（Windowed）以外では、位置・倍率・移動は false。
- 両クラスは `Bind(...)` で、窓・プラットフォーム・ディスプレイの情報を借りる（`Initialize` が呼ぶ。検査が、自分で作った窓と偽のプラットフォームを渡すのにも使う）。
- **検査**: `WindowsInputContract`（`RunWindowsInputTests.ps1`）に 25 項目を足し、65 項目に。見せない本物の窓で、位置・倍率 2.0 でクライアント 640x480・中央への移動・範囲外の番号・通常の窓以外・窓なし、を確かめる。倍率の計算の取り違えと、通常の窓の条件を外す変異で、別々の項目が失敗することを確かめた。
- **未確認（実機）**: 拡大率の違う複数ディスプレイの間の移動。台帳は `IDisplayInfo` 6 項目・`IWindowControl` 6 項目を Partial に。
- **R8 の残り**: 音声・PCM・ミキサー（`IAudioBackend` / `ISoundBackend` / `IPcmStreamBackend`）、動画（`IMovieBackend`）、タッチ（`ITouchInput`）、全画面（排他的フルスクリーンは、Borderless で代替の報告）。

## 2026-11-16 追記: DX12 の音（R8）
- DX12 は、これまで音のバックエンドが無く、全部無音だった（`CAudioSubsystem` が「バックエンドなし」）。`Library/Platform/Windows/Audio` に、描画 API も DxLib も知らない 5 つを足した。起動すると `Audio ready (max 48 voice(s), 6 bus(es))`、`XAudio2 ready (2 output channel(s), 48000 Hz)`。
  - **`CWindowsAudioDeviceSubsystem`**: XAudio2 のエンジンと出力先（マスタリングボイス）を 1 つだけ持つ。出力の機器が無ければ作れず（`IsAvailable()` が false）、借りる側は失敗を返す。
  - **`CWindowsSoundStoreSubsystem`（`ISoundBackend`）**: 音のハンドル ↔ デコード済みの音（`FPcmBuffer`）。WAV は `NWavFile`、mp3 / m4a / aac / wma / flac は Media Foundation（`NWindowsMediaDecoder`）。同期で読み、Stream も全部メモリに展開。3 チャンネル以上はステレオに。`DuplicateSound` はデータを共有。`CDX12AssetBackendSubsystem` の音の窓口は、これへ渡す。ogg は未対応。
  - **`CWindowsAudioBackendSubsystem`（`IAudioBackend`）**: ボイスの番号 = 音のハンドル。再生のとき、音のデータをコピーせず XAudio2 のソースボイスへ渡す。音量・パン（反対側を弱める）・ピッチ（`SetFrequencyRatio`、0.001〜16 に収める）を覚えておき、反映する。位置は、ソースボイスの再生済みサンプル数から計算する（止めると覚える）。ループ区間は、最初の区間（今の位置から終わりまで）+ 無限ループの区間の 2 つの積み方。`Tick` で、音が消えたボイスを片づける。
  - **`CWindowsPcmStreamBackendSubsystem`（`IPcmStreamBackend`）**: ストリームごとにソースボイス。積んだ波形（-1..1 に切り、数でない値は無音）の、鳴らし終わったぶんを引いて、残りのフレーム数を出す。`Reset` はソースボイスを作り直す。
- **検査**: `WindowsInputContract`（`RunWindowsInputTests.ps1`）に 46 項目を足し、111 項目に。音量 0 の実再生（再生・停止・再開・位置・ループ・ループ区間・ピッチ・範囲外の値・削除）、PCM ストリーム、音の登録、Media Foundation と `NWavFile` で同じ WAV を読んで一致、を確かめる。機器が無い環境では、再生の項目は SKIP し、「失敗を返す」だけを確かめる。位置・ピッチ・積んだ数の取り違えの変異で、別々の項目が失敗することを確かめた。
- **未確認（耳）**: パンの法則・ピッチの音質。実際の音の出方（DxLib との聞き比べ）。ogg。
- **R8 の残り**: 動画（`IMovieBackend`）、タッチ（`ITouchInput`）、排他的フルスクリーン。

## 2026-11-16 追記: DX12 の動画・タッチ・ビデオメモリ（R8 の仕上げ）
- **動画 `CWindowsMovieBackendSubsystem`（`IMovieBackend`、`Library/Platform/Windows/Video`）**: ムービーごとに `IMFSourceReader`（映像を RGB32 に変換させる）。映像は、画像（`ITextureBackend::CreateTextureFromPixels` で作り、`UpdateTexturePixels` で更新）。音声は float で先読み（0.5 秒）して XAudio2 のソースボイスへ積む（機器が無ければ映像だけ）。時計は `Tick` の `DeltaTime` x 速さ（止めれば止まる。音声の機器の時計には合わせていない）。1 回の `Tick` で読むコマは 8 まで。シークは、手前のキーフレームから読み直されるので、位置に追いつくまで（最大 600 コマ）読む。終わりまで来ると止まり、位置は長さ。終わった動画の `PlayMovie` は頭から。`SetMovieSpeed` 対応（音声は周波数比）。`ITextureBackend` と音声の出力は `Bind` で借りる。
- **タッチ `CWindowsTouchInputSubsystem`（`ITouchInput`）**: `RegisterTouchWindow` + `WM_TOUCH`（窓のメッセージの受け取り手）。画面座標 → クライアント → 論理座標。1 フレームの中で触れて離した指も、1 フレームは見える。`FTouchTracker` で、離された ID を出す。
- **ビデオメモリ `IGpuMemoryInfo`（新しい窓口、Core/Interfaces/Render）**: `CDX12PlatformSubsystem` が実装（`CDX12Device::QueryVideoMemory` = LUID から `IDXGIAdapter3::QueryVideoMemoryInfo`）。`CDX12AssetBackendSubsystem::GetMemoryInfo` が、`VideoMemoryUsed` / `VideoMemoryTotal`（予算）に入れる。Editor の Assets ツールに「Video memory 31.39 MB / 10.97 GB」と出ることを、DX12 で確認した。
- **検査**: `WindowsInputContract` に 28 項目を足し、139 項目に。動画は、Media Foundation で H.264 + AAC の mp4（128x96・30 コマ・1 秒。前半赤・後半青）を書いて、情報・画像の更新・RGBA の並び・一時停止・シーク・速さ・終わり・ループ・閉じるを確かめる（この機械が H.264 を書けなければ SKIP）。タッチは、指の動きの取り込み（`AddContact`）を確かめる（`WM_TOUCH` の読み取りは、タッチ機器が必要で未確認）。色の並び・シークの追いつき・離した指の報告を壊す変異で、失敗することを確かめた。
- **未確認**: 動画と音声の同期のずれ、大きな映像（1080p など）のデコードの重さ（今は、主スレッドで読む）、タッチ機器での `WM_TOUCH`、複数 GPU のビデオメモリ。
- **R8 の残り**: 排他的フルスクリーン（Borderless で代替の報告のまま）。非描画の窓口は、ひととおり DX12 にできた。次は R6 の残り（`MaterialRibbon3D`・アニメーションつきのモデル・`Invert` 系の合成・画像の mip）。

## 2026-11-16 追記: 動いているバックエンドを調べる・マクロで分ける
- `NBackendInfo`（`Library/Framework/Engine/BackendInfo.h`）: `Get()` / `GetName()` / `Is()` / `IsDX12()` / `IsDxLib()` / `IsNull()` / `TryParse()`。起動の直後から使える。起動のログに `Backend: DX12 (...)`、コンソールに `backend` コマンド。
- マクロ（`Library/Core/Types/BackendMacros.h`）: `MAZIGATI_BACKEND`（0 = 実行時に選ぶ・1 = DxLib・2 = DX12・3 = Null）、`MAZIGATI_BACKEND_IS_FIXED` / `_IS_DXLIB` / `_IS_DX12` / `_IS_NULL`（固定したビルドだけ 1）、`MAZIGATI_HAS_BACKEND_*`（組み込まれているか）。ビルドの設定は `Build/mazigatiDX.props` の `/p:MazigatiBackend=dxlib|dx12|null`、`/p:MazigatiWithoutDxLib=true`、`/p:MazigatiWithoutDX12=true`（`MAZIGATI_WITHOUT_*` も渡す）。固定したビルドでは `--backend` を無視する。固定したビルドで、ライブラリとゲームを同じ設定でビルドすること（props を共有していればそろう）。
- 検査: `WindowsInputContract` に、`NBackendInfo` と `NBackendSelection` の確認、固定した 5 通り（固定なし・DX12 なし・DxLib・DX12・Null）のマクロを `static_assert` と `#if` で確かめる翻訳単位（`BackendMacros*Check.cpp`）を足した。props の対応は `msbuild -getProperty:MazigatiBackendDefines` で確認した。固定したビルドの全体のビルドは、まだ通していない。
- 分けるのは、窓口で埋められない違いに限る。能力の確認は、名前より先に、能力の窓口（`IDrawExecutor::Supports...`）を使う。

## 2026-11-16 追記: アニメーションつきモデル（R5。CPU スキニング）
- **骨組み `ModelRig`（`Library/Platform/Render/Model/ModelRig.*`）**: 取り込んだ（左手系にした）`FImportedScene` から、骨の階層（親が先に来る並び）・メッシュの基準の姿とスキンの重み・クリップを持つ不変の `FModelRig` を作る。個体ごとの `FModelPose`（付けたアニメーション＝時間・割合・骨ごとの割合、骨の上書き、骨・メッシュの表示）。規約は DxLib（行ベクトル・時間は 30 = 1 秒）。クリップは名前で骨に結びつけるので、別のモデル（アニメーションだけの FBX）のクリップも付けられる。混ぜ方: 付けたアニメーションごとの割合（骨ごとに上書き可）を重みに、移動・拡大を線形、回転を向きを揃えた正規化つき線形補間。重みの合計が 1 未満の骨は元の姿へ寄せ、1 を超えたら割る。骨の上書きは、その骨の「親から見た行列」を置き換える。
- **ストア `CStaticModelStore`**: 個体ごとに `FInstanceRig`。動かない個体（スキン・アニメーション・上書き・非表示なし）は共有した頂点をそのまま貸す。動く個体は、ポーズの版が変わったときだけ CPU で頂点（位置・法線）を変形し、非表示のメッシュ・骨（祖先も）の範囲を除いた index・範囲を作る。すべて排他（`FMutex`）。`bAllowRig=false`（従来）は、骨組みなしの静的モデルのまま。`Duplicate` は上書きと表示を引き継ぎ、付けたアニメーションは引き継がない（DxLib の複製と同じ）。
- **取り込み**: `FStaticModelBuilder::Build` に `bAllowRig`（スキンつきのメッシュは基準の姿の頂点のまま・アニメーションのトラック・メッシュの無い（アニメーションだけの）シーンを許す）と、頂点ごとの元のメッシュ・頂点の番号（`FModelVertexSource`）の出力を足した。ブレンドシェイプ・頂点キャッシュ・線形でないスキンは、従来どおり拒否。DX12 の `LoadModel` は `bRequireStatic=false`・`bImportAnimations=true`。
- **描画命令**: `IStaticModelSource` に `SetStaticModelPlacement` / `SetStaticModelAnimTime` / `SetStaticModelAnimRate` / `SetStaticModelAnimFrameRate`（既定は false）。`Model3D` は、アニメーションの時間と配置を設定してから描く（以前は、アニメーションつきを拒否）。形が無い・すべて非表示のモデルは、何も描かず成功。`ModelAnim` / `ModelAnimFrame` は、状態を設定する（以前は、無視して報告）。
- **バックエンド窓口（`CDX12AssetBackendSubsystem`）**: `GetModelAnimCount` / `Name` / `Length` / `UnitsPerSecond`（30）、`AttachModelAnim` / `DetachModelAnim`、`SampleModelAnimFrameLocalMatrix`、`GetModelFramePosition`（描いた配置を掛けたワールド位置）、`GetModelFrameMatrix`（Local / World。以前は Local の基準値だけ）、骨の上書き（Get / Set / Clear）、骨・メッシュの表示（Get / Set）。
- **検査**: 検査用リポジトリの `RunModelRigTests.ps1`（独立した実行ファイル `ModelRigContract`。窓・描画なし）65 項目。骨 3 本 + スキンの帯 + 90 度に曲げるクリップを合成して、基準の姿・曲げ（剛体のまま・関節が動かない・2 本の骨の頂点）・補間・割合・2 つ付ける・骨ごとの割合（子も含める）・外す・上書き・複製・表示（祖先も）・配置を掛けた位置・別のモデルのクリップ・不正なシーン・混ぜ方を確かめる。スキンの掛け順・割合の元の姿への寄せ・祖先の非表示・子へ広げる割合・配置を壊す変異で、別々の項目が失敗することを確かめた。回転の向きを揃える処理は、`FromBasis` が符号をそろえるため、行列からは検査できない（防御）。
- **未確認**: 実素材（アニメーションつき FBX）での描画と DxLib との比較、割合の混ぜ方（DxLib の `MV1SetAttachAnimBlendRate` の仮定）、`ModelFramePose3D`・`ModelMaterial3D`・当たり判定・材質色・モーフ。

## 2026-11-16 追記: モデルの当たり判定と材質の色
- **当たり判定（`CStaticModelStore`）**: `PrepareCollision` で、いまのポーズの形（変形した頂点。非表示のメッシュも含む。モデルの手元の座標）を三角形の一覧に写し、`Raycast`（線分と三角形の交差。両面。最初に当たるもの）・`OverlapSphere`（三角形のいちばん近い点までの距離が半径以内のすべて。AABB で先に絞る）が、その形に問い合わせる。準備していなければ最初の問い合わせで準備し、準備し直すまで形は変わらない（DxLib と同じ）。当たった三角形の表の向きは、頂点の法線の側。`Frame` / `Material`（材質未指定は -1）/ フレームの中での三角形の番号を返す。
- **材質の色**: `SetMaterialColors` / `GetMaterialColors`（個体ごとの上書き）。描画に反映するのは拡散色だけ（頂点は範囲ごとに専用なので、その材質の範囲の頂点の色を変える）。骨組みの無い（従来の）モデルは拒否。
- **検査**: `ModelRigContract` を 90 項目に。四角形のモデルで、線の当たり・向き（巻き順が逆でも）・外れ・短い線分・球（半径が限界）・準備し直し・ポーズに追従・非表示に当たる、色の上書き（描いた頂点の色・別の個体は不変・不正な値）を確かめる。線分の端・法線の向き・球の半径・色の反映を壊す変異で、別々の項目が失敗することを確かめた。

## 2026-11-16 追記: ModelFramePose3D と、命令から頂点までの検査
- **`ModelFramePose3D`（描くときだけ骨を上書き）**: `CGeometryCommandExecutor` が、検証済みの命令（`NDrawModelFramePose`）から上書きを読み、`FModelFrameOverrideScope` で一時的に適用して、`DrawModel` で描き、元の上書き（あれば）へ戻す。`FModelFrameOverrideScope` は `IAssetBackend` でなく `IModelBackend` を取る形にした（DxLib 版は、そのまま使える）。`IStaticModelSource::GetStaticModelBackend` が、DX12 では `CDX12AssetBackendSubsystem` 自身を返す。`CDX12DrawExecutorSubsystem::SupportsModelFrameOverrides` は true。
- **`Model3D` の整理**: 本体を `CGeometryCommandExecutor::DrawModel` に切り出した（`Model3D` と `ModelFramePose3D` が共有）。`ModelAnim` / `ModelAnimFrame` の処理は、`CCanvasDrawExecutor` から `CGeometryCommandExecutor` へ移した（モデルの命令を 1 か所に）。
- **不具合の修正**: `CDX12AssetBackendSubsystem` が、`IStaticModelSource` の新しい窓口（配置・アニメーションの時間・割合・骨ごとの割合）を、ストアへ中継していなかった（基底の既定値 false のまま）。実行時にアニメーションが効かない状態だった。中継を足した。
- **検査**: `ModelRigContract` を 101 項目に。偽の 3D 実行先（頂点を記録）と、ストアへ中継する偽のモデルの窓口で、`FDrawContext` が記録した命令（`PushCamera`・`Model`・`ModelAnimLayer`・`ModelAnimFrameRate`・`ModelWithFrameOverrides`）を、`CGeometryCommandExecutor` に流して、描かれた頂点を確かめる: 基準の姿・アニメーションの時間と割合・割合 0・骨ごとの割合（子も含める）・骨の一時的な上書き（90 度のクリップと同じ姿・描いたあとに消える・元からある上書きは元の値へ戻る）・不正なモデルは拒否して続きを描く・すべて非表示は何も描かず成功・配置の記憶。割合を設定する処理を壊す変異で失敗することを確かめた。
- **未確認**: 実素材（アニメーションつき FBX）での、GPU を通した描画と DxLib との比較。

## 2026-11-16 追記: Invert を、混ぜ方として、全部の描画に
- **`EGeometryBlend::Invert`**（新）: 描く色を反転（1 - 色。アルファはそのまま）して、通常のアルファ合成で描く。`CCanvasDrawExecutor` が `EDrawBlend::Invert` をこれに写す。以前は、平らな図形だけ、CPU で色を反転していた（`bInvertBlend`。削除）。いまは、画像・文字・3D・図形のすべてが、同じ経路。
- **DX12**: `CDX12GeometryPipelineStore` が、ピクセルシェーダーを `INVERT` マクロつきでもう一度コンパイルした 4 つ（平ら・画像つき・マスクつき・マスク + 画像つき）を持ち、`Blend` が `Invert` のときに使う（`Blend` は PSO の鍵に入っているので、PSO も分かれる）。ブレンドの設定は、アルファと同じ。
- **確認**: DrawState の Invert の絵が、変更の前後で同じ（円は、時間でわずかに動くだけ）。一時的にサンプルへ「Invert Text」を足して、DxLib と並べた: 白い文字が黒く反転するところは一致（DX12 は、文字の縁のなめらかさが違う）。サンプルは元に戻した。
- **検査**: `RunDX12SampleImageTests.ps1` に、DrawState の Invert の円の中心（円の色 (230, 90, 60) の反転 (25, 165, 195)）の画素と、Multiply が反転でないことを足した（61 項目）。反転のシェーダーを使わない変異で失敗することを確かめた。画像の反転の画素は、サンプルが使わないので、検査していない（文字で確認）。

## 2026-11-16 追記: MultiplyAlpha と PmaInvert
- **DxLib の式を実測した**: 一時的に DrawState の 4 つの絵を `MultiplyAlpha`（128・255）と `PmaInvert`（128・255）に替え、円（230, 90, 60）を下地（230, 170, 60）に重ねた画素を読んだ（DxLib の撮影は、アルファが残るので、暗い地に合成した値から逆算）。`MultiplyAlpha` = 描画先 x (1 + (描く色 - 1) x アルファ)（アルファ 255 は Multiply と同じ）。`PmaInvert` は、描く色を乗算済みとして扱わず、通常の `Invert` と同じ結果。
- **実装**: `EGeometryBlend::MultiplyAlpha`（新）。ブレンドの設定は Multiply と同じで、ピクセルシェーダーの色を `lerp(1, 色, アルファ)` にする（`MULA` マクロでコンパイルした 4 つの版）。`PmaInvert` は `Invert` に写す。
- **確認**: DX12 で、同じ 4 つの絵の画素が、DxLib の式の値と 1 以内で一致（(218,115,37) / (207,60,14) / (127,167,128) / (25,165,195)）。確認のあと、サンプルは元に戻した。サンプルがこれらを使わないので、常設の画素検査は無い。

## 2026-11-16 追記: 材質付きの 3D 四角形・帯
- **新しい実行側**: `CMaterialEffectCommandExecutor`（`Library/Platform/Render/Shader/`）が、`MaterialQuad3D` / `DistortedMaterialQuad3D` / `MaterialRibbon3D` / `DistortedMaterialRibbon3D` を解釈する。四角形は `CGeometryCommandExecutor::BuildShaderQuad`（ShaderQuad3D と同じ向きの決め方）、帯は共通の展開（`NDrawRibbonMesh::Build`、画像の U はつなげたまま）でクリップ座標つきの頂点にして、組み込みのシェーダー（`EBuiltInVertexShader::EffectMaterial` / `EBuiltInPixelShader::EffectMaterial`）へ渡す。`CanvasDrawExecutor` が、シェーダーの命令と同じ並びで振り分ける。
- **頂点の詰め方**: `Diffuse` = 色（四角形は色、帯は点の色）、`Normal` = ( 消失, 発光, ゆがみの強さ )、`Tangent.xy` = 画像の移動、`Binormal.xy` = ゆがみ画像の移動。設定は、ピクセル側の定数 b7（80 バイト）。画像は、t0 = 表示、t1 = マスク（`g_ShadowMap` の名前を流用）、t2 = ゆがみ（`g_Aux`）。
- **シェーダー**: DxLib の `EffectMaterialRenderer`（HLSL）を、そのまま移した（組み込みの消失模様・消失の境界・ゆがみ・半テクセルの内側への制限）。DX12 は、画像ごとに別の資源なので、画像の矩形は全体（派生画像は未対応）。深度は、深度を比べない設定でも「いつも通す」で、書くだけにできる。両面描画、線形補間は固定。
- **合成**: Alpha と Add だけ（DxLib と同じ）。それ以外と、合成なし（Opaque）は、`ReportUnsupported` して、その命令だけ飛ばす。`DrawBuiltIn`（`CShaderCommandExecutor`）は、利用者のシェーダー・定数を使わず、描く前の準備（描画先のパス）は行う。
- **対応フラグ**: `CDX12DrawExecutorSubsystem` が `SupportsEffectMaterials` / `MaterialRibbons` / `UVDistortion` / `RibbonUVDistortion` を true にした（エディタの材質パネルが有効になる）。`MaterialMesh3D` / `ModelMaterial3D` は、まだ（`DX12_KNOWN_GAPS.md`）。
- **確認**: 一時的に Geometry3D サンプルへ、消失 0 / 0.25 / 0.5 / 0.75 の四角形、ゆがみ付き、4 点の帯を足して、DxLib と並べた。消失の模様・縁・ゆがみ・帯の継ぎ目が一致（四角形の中の平均差は 0.5〜2）。サンプルは元に戻した。
- **検査**: `Source/SelfTest/RunMaterialEffectTests.ps1`（`MaterialEffectContract`、42 項目）。偽のシェーダー実行先で、要求の中身（組み込みの種類・頂点・定数・画像の段・深度・合成）と、壊れた命令（記録のあとで書き換えた値）の拒否を調べる。変異で確かめた（`Saved` 下のログは消した）。

## 2026-11-16 追記: 材質付きメッシュ・モデル材質効果・メッシュデータ
- **MaterialMesh3D**: `CMaterialEffectCommandExecutor::DrawMesh`（命令の頂点を index 順に展開し、クリップ座標つきの頂点にして、組み込みの材質シェーダーへ）。World 行列を渡すと（モデル材質効果が使う）、頂点へ掛けて描く。`bTwoSided` が 0 のときは、いまの表裏の設定を使う。ゆがみは、強さが 0 のとき画像を使わない（DxLib と同じ）。Geometry3D サンプルへ一時的に足して、DxLib と並べた（消失・ゆがみ・半透明が一致）。
- **ModelMaterial3D**: 選んだ材質の形状（`FModelMaterialGeometry`。`NModelMaterialGeometry::Build` に、DxLib のバックエンドの作り方をそのまま出した。DxLib 側も、これを使うようにした）を、DX12 のバックエンドが番号で持つ（`CreateModelMaterialGeometry` / `DeleteModelMaterialGeometry` / `IStaticModelSource::FindStaticModelMaterialGeometry`）。描くときは、選んだメッシュを `SetModelMeshVisible` で隠して、残りを `CGeometryCommandExecutor::DrawModel` で描き、戻してから、選んだ面（フレームまで含めて「いま描かれる」メッシュだけ。`GetStaticModelMeshDrawn`）を命令の混ぜ方（Alpha / Add）・配置・不透明度で描く。骨組みの無いモデル（メッシュを隠せない）や、形状が無いときは、モデルだけを通常に描く。World サンプルの mesh_surface_showcase は、DxLib が最初の描画までシェーダーを作らない（`SupportsEffectMaterialMesh` が、生成時に false になる）ので、DxLib 側が描かず、比べられなかった。
- **GetModelMeshData**: `CStaticModelStore::GetMeshData`。三角形ごとに展開された頂点は、中身と変形元が同じものを共有に戻す。`DominantFrame` は、スキンの影響の重みが最大の骨（同じなら先のもの）。`bCurrentPose` は、いまの姿勢（アニメーション・骨の上書き）。モーフは含まない（取り込みが形状を読まない: `FImportedScene::bHasBlendShapes` だけ）。
- **検査**: `RunMaterialEffectTests.ps1` を 80 項目へ（メッシュ・モデル材質効果。偽のモデル窓口で、隠す・戻す・描かれないメッシュ・形状なし・隠せない・混ぜ方の復元・命令長・壊れた値）、`RunModelRigTests.ps1` を 115 項目へ（メッシュデータ）。変異で確かめた（生き残ったのは、等価な変異だけ）。

## 2026-11-16 追記: 固定バックエンドのビルド
- ライブラリ（`mazigatiDX.vcxproj`、Debug）を、実装を固定して、別の出力先（`/p:OutDir` / `/p:IntDir`）で、それぞれ作った: `MazigatiBackend=dx12` + `MazigatiWithoutDxLib=true`、`MazigatiBackend=dxlib` + `MazigatiWithoutDX12=true`、`MazigatiBackend=null` + 両方なし。3 通りとも、エラー 0・警告 0（`MAZIGATI_BACKEND` のマクロで、実装を切り分けたコードも通る）。
- DxLib を外した DX12 のライブラリへ、`MaterialEffectContract`（80 項目）と `ModelRigContract`（115 項目）をリンクして実行し、どちらも合格（DX12 だけで、リンクもできる）。確かめ方: 一時のルートに、`Library` と `x64\Debug`（外したライブラリの場所）への junction を作り、`-FrameworkRoot` へ渡す（終わったら、junction は `rmdir` で外す）。
- **Samples / Editor も、`MazigatiBackend=dx12` + `MazigatiWithoutDxLib=true` で作れた**（エラー 0）。作業コピーの外で確かめた: ソース（`Library` / `Build` / `Samples`（`x64` と `Assets` を除く）/ `Editor` / `Source`（`SelfTest` を除く）/ `Tools` / `VendorModules` / `EngineContent` とプロジェクトファイル）を、別のフォルダへ複写して、そこでビルドする（出力が重ならず、通常のビルドを壊さない。約 37 MB の複写 + ビルドで数 GB。ディスクの空きに注意）。`Samples.exe` は、`x64\Debug` へ置き直して `shot_dx12.ps1 -Root <複写先>` で撮影できる。
- **起動も確かめた**: DxLib を含まない `Samples.exe` が、Shapes / Geometry3D / StaticModel（FBX・OBJ の取り込みも通る）を、DX12 で正しく描いた。DxLib のみ・Null の固定は、ライブラリのビルドまで（実行ファイルは未確認）。

## 2026-11-16 追記: PreviewShadowMap と、PMX のモデル（Character サンプル）
- **PreviewShadowMap**: `CShaderCommandExecutor::DrawShadowPreview`（`ShaderRect` の矩形の処理を `DrawRect` に共通化して使う）で、組み込みのピクセルシェーダー `EBuiltInPixelShader::ShadowPreview`（t1 の影の絵の深度を、赤の濃さにする。最近傍）を、画面の矩形へ貼る。`CanvasDrawExecutor` が `PreviewShadowMap` を振り分ける。Shadows サンプルの確認表示（一時的に既定をオンにして）を DxLib と並べて、一致した（赤の平均差 2.3）。契約検査は `MaterialEffectContract` の `TestShadowPreview`（88 項目）。
- **PMX の取り込み**（ユーザーがモデル `Downloads\Faputa`（PMX 2.0）を指定した）: `NModelImport::ImportPmx`（`Library/Framework/Asset/Model/Import/PmxImporter.*`）。頂点（BDEF1 / BDEF2 / BDEF4 / SDEF / QDEF）・面・画像・材質・骨を読み、骨（親から見た移動だけ）とスキン（骨ごとのクラスター、移動だけのバインド）の `FImportedScene` にする。**PMX は左手系**なので、`FImportedScene::bLeftHanded` を true にして、`ConvertToLeftHanded` は何もしない（座標・向き・面の順は、そのまま）。`ImportFromMemory` が拡張子 `.pmx` で振り分け、DX12 のバックエンドは `.pmx` を取り込んで読む（DxLib は、PMX を直接読む）。読まないもの: モーフ・表示枠・剛体・IK・付与・VMD（モーションは別ファイル）。
- **Character サンプル**（`Samples/Source/Character`）: `Assets/Models/Faputa/Faputa.pmx` を読み、骨を**コードで**動かす（`CModelInstance::SetFrameLocalMatrixOverride`。基準の姿を `GetFrameMatrix( Local )` で読んで、回転を掛ける）。頭・首・体の呼吸・右腕（手を振る）・左腕・耳・しっぽ。骨は名前（`センター` / `頭` / `右腕` ...）で探すので、DxLib と DX12 で番号が違っても動く。**モデルは、リポジトリに入れない**（`.gitignore` の `/Samples/Assets/Models/`。無ければ、置き場所を画面に出す）。
- **確認**: 同じ姿勢（時計を固定）で、DxLib（PMX を直接読む）と DX12（取り込み）を並べた。形・色・画像・手を振る腕・頭の向き・耳・しっぽが一致。差: DxLib には口の歯が出て、DX12 には出ない（重ね材質の扱いか、モーフ。未確認）。
- **検査**: `ModelRigContract` に `TestPmxImport`（小さな PMX をメモリの上で作る。骨・頂点・重み 4 種・材質・画像・左手系・壊れたファイルの拒否・骨組みとして曲がること）。144 項目。変異で確かめた。

## 2026-11-16 追記: R2 の最初の縦の経路 — GPU が変換と光を計算する Forward（共有メッシュ）
- **目的**（ロードマップ R2: 「GPU の永続頂点／index、変換と逆転置法線、材質・ライトのバッファ」）: 共有モデル（`Model3D`）を、CPU で射影・照明して毎回頂点を送る代わりに、頂点と添字を **GPU に 1 度だけ置いて**（`MeshKey`）、個体ごとの行列・光・不透明度（定数）だけを替えて描く。同じメッシュの複数の個体は、バッファを共有する。
- **型**: `Core/Render/ForwardMeshDraw.h`（`FForwardMeshDraw`）、`IShaderDrawSource::DrawForwardMesh`（DxLib / Null は false）、`IRenderGeometry3D::GetColorFormat`（パイプラインを、描画先の形式に合わせる）、`FStaticModelDrawView::MeshKey / MeshVersion`（`CStaticModelStore` が、共有の形状の識別（`FResource::Id`、再利用しない）と版を渡す。**変形するモデル（スキン・骨の上書き・非表示）は、鍵 0 = CPU の経路**）、`FGraphicsPipelineDraw::Constants`（登録した頂点・添字のまま、描くたびに変わる定数だけを、転送領域から渡す。DX12 の `DrawGraphicsPipeline` を拡張）。
- **DX12**: `CDX12ForwardMeshRenderer`（`Platform/DX12/Pipeline/Forward/`）が、メッシュのキャッシュ（鍵と版。版が変わったら置き直す。使われない（8192 描画）か、512 MB を超えたら古いものから手放す）と、組み込みの HLSL（`ForwardVS`: クリップ座標への変換と、頂点ごとの光（画素ごとの光と同じ式。法線は、ワールドの逆行列の転置）、`ForwardPS` / `ForwardTexturedPS`）、状態（深度・表裏・合成・画像の外側・線形補間・描画先の形式）ごとのパイプラインを持つ。b0 = 個体（クリップ・ワールド・法線の行列と、光るか・不透明度）、b6 = 光・材質・カメラ（画素ごとの光と同じ並び）。
- **実行側**: `CGeometryCommandExecutor::DrawModel` が、`CanDrawForward`（影の絵への描画・影を受ける・フォグ・画像の変換・画素ごとの光・頂点が 65536 超・鍵なしは、不可）なら、材質の範囲ごとに `DrawForwardMesh` を呼ぶ。GPU が受け取らなかった範囲から先は、従来の CPU の経路で描く（二重に描かない）。光の定数は、`FillLightConstants`（画素ごとの光の経路と共通）。`--no-gpu-forward` で、従来の経路に切り替えられる（比べるため）。
- **GPU の経路で表せない状態**（`false` → CPU の経路）: マスク・異方性・深度の偏り・縦横で違う画像の外側・反転 / 乗算アルファの合成。
- **確認**: StaticModel を、時計を固定して（新しい `--model-time=<秒>`、`--model-lit`）、光なし・光ありで、GPU と CPU の経路で撮って比べた: 光なしは完全に一致（差 0）、光ありは最大 1（バイトの丸め）。Character（PMX・スキン）は、変形するので、CPU の経路のまま。
- **検査**: 契約 `ForwardMeshContract`（`RunForwardMeshTests.ps1`、64 項目: 実行側の振り分け・行列・光・不透明度・画面のずれ・フォールバック、レンダラーのキャッシュ・パイプライン・拒否・上限・定数の中身）。画像 `RunDX12SampleImageTests.ps1` に、GPU と CPU の経路の比較（光なし・光あり）を足した（67 項目）。変異（実行側 19、レンダラー 22）で確かめた。GPU の光の式を壊すと、画像の比較が失敗することも確かめた。
- **まだ（R2 の残り）**: （変形するモデルは、下の追記で対応した）基本図形・画像つき四角形・`Mesh3D` の GPU 経路、影・フォグ・画素ごとの光・画像の変換の GPU 経路、材質・ライトのバッファ（定数でなくバッファ）、不透明 / 切り抜き / 半透明の分類と透明の並べ替え（Span の順序を保つ契約の中で）、PBR（Unlit / DefaultLit のあと）。

## 2026-11-16 追記: 変形するモデルも GPU の Forward へ（頂点の溶接つき）
- **頂点の溶接**（`FStaticModelBuilder`）: 材質ごとに色を含める段で、これまで、三角形の角ごとに頂点を複製していた（Faputa: 245k 頂点）。いまは、（元の頂点, 材質）が同じものを 1 つにまとめる（同じ材質の三角形が共有する頂点は共有、材質が違えば、色が違うので別）。頂点数は、元のメッシュの数 + 材質をまたぐぶんだけになり、GPU の頂点の上限（65536）に収まる。`GetStaticModelDrawView` の頂点の並びは、元の頂点の並びになる（検査の期待値を直した）。
- **鍵と版**: 変形するモデル（スキン・骨の上書き・非表示）は、個体ごとの鍵（上位ビット + 個体の番号）と、ポーズの版（変わるたびに増える）を渡す。GPU は、版が変わったときだけ、頂点を置き直す（`CreateBuffer` は同期なので、動いている間は、毎フレーム 1 回の同期の転送がかかる。頂点は 55k 個ほど = 2.6 MB）。ポーズが変わらないあいだは、置いたものを使い回す。実行側の `CanDrawForward` から、全体の添字数の上限（196608）を外した（描く範囲ごとの上限は残る）。
- **確認**: Character サンプル（PMX・スキン・手を振る骨）を、時計を固定して（`--model-time`）、光あり・なしで、GPU と CPU の経路で撮って比べた: 平均差 0、8 を超える画素 0%（最大 66 の画素がごく少数: 重ねた材質の縁）。`RunDX12SampleImageTests` に、この比較を足した（モデルがあるときだけ）。
- **検査**: `ModelRigContract`（157 項目）に、溶接（同じ材質は共有、材質が違えば別・色）と、鍵・版（静的は共有の鍵で版が固定、変形は個体ごとの鍵で、ポーズが変われば版が変わる）。変異 11 件で確かめた。
- **まだ**: 毎フレームの同期の転送を避ける経路（転送領域から、頂点を、登録せずに渡す + 材質の範囲ごとに使い回す）。GPU スキニング（R5）。基本図形・`Mesh3D` の GPU 経路、影・フォグ・画素ごとの光・画像の変換、透明の並べ替え、PBR。

## 2026-11-16 追記: Forward キャッシュとシーン収集の前提
- **修正**: Forward のメッシュキャッシュは、期限切れを解放する前の使用量で 512 MiB の超過を判定していた。そのため、期限切れを解放するだけで収まる場合も、最近使った別のメッシュを余分に解放していた。期限切れを先に解放し、残りの使用量に対して上限を適用する。GPU 完了前の実資源の寿命管理は既存のバッファ資源側が担当する。
- **検査**: `ForwardMeshContract` に、期限切れと容量超過が同時に起こる場合を追加。修正前は最近使ったメッシュの保持と再利用が失敗し、修正後は Debug / Release とも 66 項目に合格した。
- **R2 の次の前提**: 既存の `FDrawSpan` は状態変更、描画先、2D と 3D を記録順に実行する。透明物の並べ替えは、明示的に並べ替え可能とされたシーン内に限り、状態・カメラ・描画先・Clear の境界を越えない設計が必要。状態の取り込み、同じ深度の安定順、範囲が不正な場合の挙動、DxLib / Null の意味も決めてから公開する。現在はシーン範囲も透明ソートも未実装。
- **並行実行で要確認**: `GetStaticModelDrawView` はロックを解放して借用ポインターを返し、実行側が後から読む。契約上は登録・更新・解放前に消費する必要があるため、ゲーム側が同時にモデルを変更・削除し得る場合の寿命は、このロックだけでは保証できない。シーンをフレームへ固定する前に、所有するスナップショットまたは完了までの寿命保証を設計し、更新・削除との競合を検査する。
- **参照**: [Unreal Engine の Threaded Rendering](https://dev.epicgames.com/documentation/unreal-engine/threaded-rendering-in-unreal-engine) の描画側への値のコピーと寿命、[Microsoft の Fence-Based Resource Management](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management) の GPU 完了後の再利用。

## 2026-11-17 追記: モデル描画ビューの寿命
- `FStaticModelDrawView::VertexOwner` は既存の `TSharedPtr` の別名参照。静的形状は元の資源、変形形状はポーズごとの不変コピーを保持する。ビューのコピーも所有を共有し、更新・Delete・Reset の後でも頂点・添字・材質範囲を保持する。元の資源も保持するので、モデル所有画像はビューの解放まで残る。バックエンド（画像の解放先）は全ビューより長く生存させる。
- 変形コピーは同じポーズでは共有し、再構築時に一度だけ作る。古いビューを保持した分だけ旧ポーズのメモリも残るため、消費後はビューを手放す。従来の変形用配列に加えて公開用コピーを持つ分、メモリとコピーの費用が増える。
- モデル契約検査は 160 項目。旧ビューを保持して次のポーズを構築し、全登録を削除してから旧形状を参照する場合を追加。Debug / Release のモデル・Forward・材質効果の契約検査で確認する。
- これは取得した形状の寿命保証。配置・アニメーション設定・ビュー取得を一括のフレーム状態として固定する処理、明示的シーン範囲と透明ソートは引き続き R2 の未完了項目。

## 2026-11-17 追記: 変形形状の二重保持を解消
- 前項の実装は変形用配列から公開用配列へコピーしていた。公開前のスナップショットへ直接頂点の変形・非表示の除外・材質色の設定を行い、完成後に共有する方式へ変更した。個体の作業用の頂点・添字・材質範囲を廃止し、公開時の追加コピーと二重保持を除いた。旧ビューが保持する旧ポーズは引き続き変更しない。
- 再構築の要否はポーズの版とスナップショットの有無で判定する。同じポーズを再取得したとき、頂点・添字・材質範囲の配列を共有する検査を追加（モデル契約 161 項目）。旧ポーズの保持・削除後の寿命も継続して検査する。
- 基準姿勢の頂点をコピーして変形する処理と、旧ビューを保持した場合の旧ポーズのメモリは残る。GPU 転送、シーン範囲、透明ソートの挙動は変更していない。所有と公開の設計は前項の Unreal Engine 公式資料と `THREADING.md` に従う。

## 2026-11-17 追記: Mesh3D の GPU Forward
- `Mesh3D` もモデルと同じ Forward 実行先へ接続した。登録したローカル頂点と添字を GPU に置き、指定した添字範囲・配置・逆転置法線・頂点照明を渡す。GPU へ渡せる場合は添字ごとの CPU 頂点展開を省略する。モデルと異なり、画像や頂点アルファを理由に合成を自動で有効にせず、従来の Mesh3D の合成指定を保つ。
- `IGeometryBufferSource::GetMeshCacheIdentity` は未対応なら false。共通の `CGeometryBufferStore` は頂点と添字の組の鍵を発行し、成功した書き込みのたびに所有者全体の版を増やす（他メッシュも保守的に再登録される）。鍵はプロセスで再利用しない番号に bit62 を付け、静的モデル（bit62 未満）・変形モデル（bit63）と区別する。組の表は 4096 個までで、新しい組を登録できない場合は CPU へ戻る。版の枯渇後は書き込みを拒否する。
- 影・フォグ・画素照明・画像変換などの制限、`--no-gpu-forward`、GPU 拒否時の CPU 経路を共有する。既存の借用契約どおり、バッファの登録・書き込み・削除と描画中の借用は並行させない。GPU バッファ解放は既存のフェンス管理を使う（参照: [Microsoft 公式資料](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management)）。
- Forward 契約は 81 項目。Mesh3D の振り分け・部分範囲・非一様拡大・合成・更新版・所有者間の鍵・不正入力・CPU へ一度だけ戻る動作を追加。Geometry3D に `--geometry-time=<秒>` を追加し、サンプル画像検査で GPU / CPU を同じ時刻で比較する。
- R2 のシーン範囲・透明ソート・PBR、他の基本図形の GPU 変換は未完了。
- **確認結果**: Debug / Release のライブラリと Samples のビルド成功。Forward 81 項目、モデル 161 項目、バッファ描画は実 GPU / WARP で各 188 項目、サンプル画像は各構成 74 項目（Geometry3D の固定時刻の GPU / CPU 比較を含む）に合格。互換台帳は 522 項目で整合し、書式検査も合格。性能の時間計測、完全なシーン収集、透明ソートの確認を完了したという意味ではない。

## 2026-11-17 追記: 基本図形のフレーム転送 Forward
- `FForwardMeshDraw::bTransient` で共有メッシュの登録を省き、既存の `DrawGraphicsPipelineTransient` からフレームの転送領域へ頂点・添字・定数を渡す。添字なしの連続した三角形にも対応した。GPU の完了と転送領域の再利用は既存基盤が担当する（[Microsoft のフェンス管理](https://learn.microsoft.com/en-us/windows/win32/direct3d12/fence-based-resource-management)）。メッシュキャッシュの登録・同期転送を基本図形の描画ごとに行わない。
- 共通実行側の三角形をこの経路へ接続した。塗りつぶした箱・球・円錐・カプセル・三角形、画像付き四角形や三角形の列などが対象。ワールド・カメラ・逆転置法線・明るさ・合成を同じ命令位置で渡す。線・点、影・フォグ・画素照明など未対応状態は既存経路。GPU が受け取らなかった場合も CPU で一度だけ描く。モデル・Mesh3D の既存キャッシュ経路が失敗した際に、さらにこの経路へ再提出することはしない。
- 補助関数を用途に合わせて `DrawMeshForward` へ改名した。CPU の図形生成は残っており、GPU で形状を生成する実装ではない。変形モデルの材質間で転送領域を共有する最適化、シーン範囲・透明ソート・PBR は未完了。
- Forward 契約は 89 項目。登録なし・添字あり／なし・拒否、箱の GPU 選択、明るさ・合成、CPU へ一度だけ戻る動作を追加。Debug は契約とサンプル画像 74 項目が合格。Release の Samples は通常リンクで LNK1103（Forward モジュールのデバッグ情報が破損）を再現し、再コンパイルだけでは解消しなかった。
- **最終確認**: Release はビルドする PowerShell の `$env:_LINK_ = '/LTCG /INCREMENTAL:NO'` で完全リンクを指定すると成功した。増分情報が原因かどうかは未確定で、プロジェクトの恒久設定は変更していない。Debug / Release とも Forward 89、モデル 161、材質効果 88、画像 74 項目、実 GPU / WARP のバッファ描画各 188 項目が合格。書式と互換台帳 522 項目も整合。Release のリンク再発時はこの復旧手順と [LNK1103 の公式説明](https://learn.microsoft.com/en-us/cpp/error-messages/tool-errors/linker-tools-error-lnk1103?view=msvc-170) を参照する。

## 2026-11-17 追記: Forward の UV 変換
- UV の移動・非一様拡大・中心付き回転を、既存の CPU 経路と同じ順序で頂点シェーダーへ接続した。`FForwardMeshDraw::UvTransform` に拡大・中心・移動・回転の sin/cos を格納する。無効時は恒等変換を毎回初期化し、前の描画へ状態を漏らさない。値は形状ではなく個体定数へ置くので、UV を変えてもメッシュのバッファを再登録しない。登録メッシュ・モデルと、基本図形のフレーム転送経路で共通に使う。
- 個体定数 b0 は 208 から 240 バイト（転送時の 256 バイト整合は同じ）になった。非有限な UV 定数は GPU の登録・描画前に拒否する。影・フォグ・画素照明など、他の未対応状態における CPU 経路は維持する。シーン範囲・透明ソート・PBR は引き続き未完了。
- `Geometry3D --geometry-time=1.7 --geometry-uv` で、Mesh3D と汎用バッファの三角形に同じ UV 変換を掛け、後続の描画前に解除する。画像検査では CPU / GPU を比べ、無変換の画像から模様が変わることも検査する。Debug / Release の Samples ビルド、Forward 93 項目、材質効果 88 項目、画像 78 項目、書式と台帳の確認が合格した。Release は前項の完全リンク指定で確認した。
- 参照: [Unreal Engine の UV 座標・Panner・Rotator](https://dev.epicgames.com/documentation/en-us/unreal-engine/coordinates-material-expressions-in-unreal-engine)、[HLSL のベクトル・行列演算](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-mul)。変換順と回転の意味は既存のプロジェクトの契約を優先する。

## 2026-11-17 追記: 画素照明・距離／高さフォグとシェーダーの正本
- Forward の共有モデル・編集メッシュ・基本図形へ、画素照明と距離／高さフォグ（線形・指数・指数二乗）をまとめて接続した。世界の位置と法線を補間して画素照明を行う。フォグは既存の頂点評価と合成順を保ち、無画像は頂点色へ、画像つきは係数を補間して画像のサンプル後に混ぜる。UV 変換も併用できる。画素照明とフォグを同時に指定したときは、従来と同じく頂点照明を使うが、GPU Forward は維持する。影など未対応状態と GPU 拒否時は既存経路。
- 個体定数 b0 は 320 バイト（転送時は 512 バイト整合）になった。光の b6 は従来と同じ。距離の計算にカメラの奥行きを渡し、距離・高さの設定と色を描画ごとに固定する。非有限値や範囲外のフォグ方式は GPU の記録前に拒否する。
- シェーダーの正本は `EngineContent/Shaders` に集約した。DX12 の Forward・図形・組み込み・クリア／撮影、DxLib の材質効果、共通の材質／Substrate テンプレートの計17個。`Build/EngineShaders.targets` で構成別の中間ヘッダーへ取り込み、実行時のファイル検索は増やさない。生成したヘッダーはコミットしない。以前の Forward 専用 cpp への分離は、今回の HLSL への移動で置き換えた。
- ソリューションは HLSL/HLSLI などを `None` 項目とフォルダーフィルターで表示する。生成器・ビルドへの接続・配布対象と17個の配置は [シェーダーの管理](SHADERS.md) を参照する。素材用の `EngineContent` にバックエンド専用シェーダーを置く方針を README に反映した。
- Forward 契約は105項目。フォグ各方式、解除後の画素照明への復帰、定数、拒否を追加。画像検査は126項目で、共有モデルと Geometry3D の各8条件（画素照明、距離3方式、高さ3方式、両フォグ＋画素照明指定）を、時刻を固定して GPU/CPU で比較する。Geometry3D は UV 変換とも併用する。`--forward-case=pixel|distance-linear|distance-exp|distance-exp2|height-linear|height-exp|height-exp2|combined` で再現できる。
- **確認結果**: Debug/Release のライブラリと Samples のビルドは警告・エラー0。移動後も画像126項目と Forward105項目が両構成で合格。描画先・撮影の実GPU/WARP/UIなし経路と、DxLib/Null の描画先検査も合格。シェーダー生成・一覧の検査36項目は Windows PowerShell でも合格し、全体検査へ追加した。HLSL だけを編集した再ビルドで実行結果が変わり、IDE が参照する tlog に入力が記録されることも確認した。assets は Debug 10,384 件／Release 10,381 件がワーカー0／1／4／15で一致して合格。配布物検査も合格し、17個すべてのシェーダーが元ファイルと同じハッシュで含まれることを確認した。Release は既存の完全リンク指定で確認した。
- `GraphBuilder.AddPass` 型の API と資源の読み書きから依存を検査するフレームグラフは、ロードマップ R3 の未実装項目。R2 のシーン範囲・透明ソート・共通 PBR も未完了であり、この変更では完了扱いにしない。

## 2026-11-17 追記: 明示的な3Dシーンの分類と透明順序
- BeginScene3D / EndScene3Dと、直後の描画に分類・有限な奥行きを付けるSceneDrawKey3Dを追加した。共通側で、不透明・切り抜きは各分類の記録順、半透明は奥から手前、同じ深度は元の順序に並べる。状態変更・2D・キーのない描画・未対応描画を越えない。DX12 / DxLib / Nullへ同じ順序処理を接続し、既存の命令番号は保った。
- 入れ子・範囲不正・不正キー・複製領域や項目数の上限超過では、Span全体を元の順序で処理する。順序処理はローカル出力だけを所有し、GPU・ImGui・subsystemに依存しない。モデルの姿勢を書き換える命令は境界に残す。
- 設計、利用方法、所有と並行実行、検査と未対応範囲は [3Dシーンと描画順](R2_SCENE_DRAW_ORDER.md) を参照する。フレーム固定のシーン収集・材質からの自動分類・共通PBRは残っており、R2全体やR3を完了とはしない。
- **確認結果**: Debug / Releaseの契約50項目と、実GPU・WARP・UIなし・CPU変換・DxLibの画像15項目が合格。通常順と逆順は手動基準との差0、誤順の比較は15,625点の差を検出。順序・境界・不正範囲・モデル姿勢を壊した6変異もすべて検出した。両構成の既存Forward105項目と描画先CPU45・実GPU/WARP各55項目も合格。Releaseの通常出力はCの容量不足（LNK1180）で失敗したため、完全リンク指定を維持しD:/CodexVerification/framework-scene-order/Releaseへ出力して成功した。画像検査のコピーは一組を使い回す方式へ修正した。
- **回帰確認**: 既存サンプル画像126項目もDebug / Releaseで合格。互換台帳525項目・DX12の役割54型・ソース書式2005ファイルが整合した。全体検査の一括実行を完了したという意味ではなく、今回に関係する検査を個別に実行した。検査用コピーの削除は自動審査で拒否されたためC側の初回画像検査コピーは残り、以後の画像と一時領域はDへ分けた。

## 2026-11-17 追記: 独立した3D描画一覧の所有と合流
- `CSceneDrawList` と不変の `FSceneDrawSnapshot` を追加した。カメラと項目ごとの状態・固定長3D命令を値で所有し、分類・固定ビュー方向の奥行き・同深度の合流順を保つ。各項目を独立したExecuteとして再生するので、合成や深度やライトの違いを含めて並べられる。従来Spanの途中を暗黙に並べ替えない。
- 各ジョブが別の一覧を確定し、所有者が決めた順でAppendする。同じ可変一覧を共有しない。元の記録バッファやカメラを変更・破棄しても確定済みの値は変わらず、KeepAliveは既存の共有所有を確定値の寿命まで保持する。新しいsubsystem・常駐スレッド・アセット管理は作っていない。
- Geometry3Dに `--scene-snapshot=reference|sorted|reverse|mutated` を追加し、既存IJobSystem::ParallelForで記録する。手動の正しい順を基準に、逆順と元データの変更を比較する。設計・上限・破棄スレッド・GPU完了との区別は [描画一覧の収集と確定](R2_SCENE_DRAW_SNAPSHOT.md) を参照する。
- モデルの姿勢や更新可能な資源の内容まで版として固定する仕組みではない。資源の更新・番号変更・解放に関する既存の借用契約は維持する。自動分類、共通PBR、R2全体とR3のフレームグラフは引き続き未完了。

- **最終確認**: Debug / ReleaseのライブラリとSamplesの最終ビルドは警告・エラー0。契約50項目、実GPU / WARP / UIなし / CPU変換 / DxLibの画像15項目が両構成で合格し、手動基準との差は0。ワーカー数は0 / 1 / 4 / 15で確認した。無変更の対照が合格し、6種類の所有・コピー・ビュー・順序の変異を検査の失敗としてすべて検出。従来のシーン順序50、Forward105、既存サンプル画像126項目も両構成で合格。互換台帳525項目、DX12の役割54型、ソース書式2014ファイルが整合した。全体検査の一括実行は行っていない。Releaseの出力と画像検査の一時領域は、容量を確保したD:/CodexVerification/framework-scene-snapshotへ分けた。

## 2026-11-17 追記: 材質を固定したSurface記録
- CMaterial::CreateSurfaceSnapshotと不変のFMaterialSurfaceSnapshotを追加した。準備と資源の固定はゲームスレッド、公開後のメッシュ記録は不変値だけを読む。定数・画像・完成済みシェーダーを保持し、元の材質の変更・画像差し替え・Reload・解放から独立させた。既存FMaterialProgramとUnlit / DefaultLit / Substrateの実装を再利用する。
- CSceneDrawListへ所有付きの原子的なAddを追加し、定数・画像・可変長シェーダー頂点列を検査して受け付ける。描画先・消去等の境界は保つ。材質のAddMeshは通常の不透明または半透明の深度と合成を選び、切り抜きは未対応として拒否する。
- Materialsに固定・逆順・元の変更とReload・固定しない変更後の比較を追加した。利用方法、資源内容の更新との区別、検査と残件は [Surface材質の固定](R2_MATERIAL_SURFACE_SNAPSHOT.md)。共有GPUメッシュ・自動分類・切り抜き・R2全体とR3のフレームグラフは未完了。

- **確認結果**: Debug / Releaseの契約93項目と、実GPU / WARP / UIなし / CPU変換指定 / DxLibの材質画像20項目が合格。固定経路は手動基準に対し各成分1を超える差のある画素0、固定しない変更後は12,628点の差を検出。ワーカー数0 / 1 / 4 / 15、元のパラメーター・画像の差し替えとReload、元の材質の解放を含む。長さ・頂点有限値・添字の4変異、所有・合流の6変異を、無変更の対照が合格する状態で検査の失敗として検出した。既存サンプル画像126項目も両構成で合格。最終ビルドは警告・エラー0、互換台帳525項目・役割54型・書式2023ファイルが整合した。全体検査の一括実行は行っていない。

## 2026-11-20 追記: シェーダー描画のGPUバッファ共有

- DX12で同じ頂点・添字が繰り返し使われる三角形は、二度目から既存のGPU頂点・添字バッファを共有する。個体ごとの行列、色、材質定数、画像は毎回設定する。初回、登録失敗、共有描画の拒否時はフレーム転送で描く。
- キャッシュはDX12シェーダーサービスが所有し、最大32件・32 MiB。比較用ハッシュの候補は全バイトで照合し、解放は既存のGPU完了管理に委ねる。キャッシュを外して比較するときは `--no-shader-mesh-cache` を使う。
- 記録側では引き続き頂点・添字をコピーする。記録を小さくする資源ID参照、材質からの自動分類、切り抜きはR2の残件。利用条件と検査は [Surface材質の固定](R2_MATERIAL_SURFACE_SNAPSHOT.md) に記載した。
- Debug / ReleaseともSamplesのビルド、形状共有57項目、描画一覧93項目、材質画像20項目が合格した。画像はキャッシュ無効の基準に対し、固定材質では許容差を超える画素が0だった。Releaseの既存サンプル画像113項目、互換台帳525項目、役割55型、ソース書式2028ファイルも確認した。

## 2026-11-21 追記: 描画記録の頂点・添字の共有

- `FShaderMeshSnapshot::Create` で既存頂点形式の添字付き三角形を一度検査して所有する。`FMaterialSurfaceSnapshot::AddMesh` に渡すと、一覧の各項目には1 wordの参照命令と材質・個体の設定が入り、形状のバイト列を共有する。合流・確定後は元の形状と材質を手放せる。
- DX12とDxLibは参照を既存のシェーダー描画へ解決し、Nullは参照を検査する。DX12では前項のGPUキャッシュも使う。1つの実行範囲が持てる形状は1個で、従来の頂点・添字の命令上限を適用する。自動分類、切り抜き、上限を超える形状はR2の残件。手順は [Surface材質の固定](R2_MATERIAL_SURFACE_SNAPSHOT.md) を参照する。
- Debug / ReleaseともSamplesビルド、描画一覧105項目、材質画像20項目が合格。実GPU・WARP・UIなし・CPU変換指定・DxLibの固定材質は基準に対する許容差超えが0画素。Debugの既存シーン順序50項目とGPUキャッシュ57項目、ソース書式2030ファイル、互換台帳526項目も確認した。

## 2026-11-21 追記: Surface材質の分類と切り抜き

- `.gxmaterial` の `SurfaceBlend` を固定材質に保持し、分類省略のAddMeshで順序・深度・合成を設定する。省略時の定義はManualで、従来の不透明・半透明の明示指定を受け付ける。定義と異なる明示指定は拒否する。
- MaskedのSurfaceグラフは `OpacityCutoff` を超える画素だけを色・深度へ書く。グラフの陰影を使い回し、切り抜き処理はEngineContentのSurface用HLSLで共通化した。HLSL直指定のMaskedと、独立した影生成パスでの切り抜きは未対応。詳細は [Surface材質の固定](R2_MATERIAL_SURFACE_SNAPSHOT.md)。
- Debug / ReleaseのSamplesビルド、描画一覧115項目、材質画像25項目、材質効果88項目が合格。実GPU・WARP・UIなし・CPU変換指定・DxLibで、しきい値と同値の画素では奥の赤が見え、しきい値を超えた画素では手前の緑が奥を遮った。互換台帳526項目とソース書式2031ファイルも確認した。

## R3の入口: 名前付きの描画パス

- `CRenderGraphBuilder` は既存画像の初期状態、パスの読み取り、色・深度の描画先を受け取る。全件を検査してから既存の描画先パスへ登録順で渡す。名前を指定してパスを前後に追加したり、同じ位置で差し替えたりできる。
- GPU検査ではMRTと深度の生成、挿入した追加描画、差し替えた合成パスを実行し、色と深度を読み戻す。使用法と次の接続先は [R3 描画パスの登録と依存検査](R3_RENDER_GRAPH.md)。
- Debug / ReleaseともCPU契約19項目、実GPU・WARP各107項目が合格。公開描画先を使うアプリ検査は実GPU・WARPのUIあり／なしで合格し、DxLib・Nullでは未対応の描画先を使わない既存経路も確認した。R2は未完了で、影の切り抜き・大きな形状・材質互換とフレーム固定の残作業を継続する。

## R2: Surfaceの切り抜きを影生成へ接続

- `PrepareMaskedShadowShader` と `CMaterialShadowMap::DrawMaskedMesh` を追加した。色と影が同じSurfaceグラフの不透明度と共通のしきい値判定を使う。影側の入口はEngineContentの既存深度用HLSLに置き、R3のパスからも再利用できるようにした。
- 色と同じ入力を呼び出し側が渡し、影の記録から再生まで材質・画像を保持する。従来の全形状の影も同じ影マップ内で使える。使用法は [Surfaceの影](MATERIAL.md)。
- Debug / ReleaseのSamplesビルド、描画一覧116項目、材質画像30項目が合格。実GPU・WARP・UIなし・CPU変換指定・DxLibで、同値と透明画像の穴は奥の深度0.7、残った手前の形状は深度0.5となった。

## R2: 一命令の上限を超えるSurface共有形状

- `FShaderMeshSnapshot::Create` に32bitの添字入力を追加し、最大262,144頂点・786,432添字に対応した。三角形の順序を保って一命令に収まる単位へ分け、各部分の頂点を16bitの添字へ置き直す。
- DX12とDxLibは材質状態を保って順に全部分を描く。ソートと所有は形状全体で、描画一覧の参照は1 wordのまま。先頭と末尾に可視三角形を持つ67,842頂点のサンプルを従来の球と画像比較する。
- Debug / ReleaseともSamplesビルド、契約検査120項目、材質画像35項目が合格。分割をまたいで元の全添字を復元し、末尾の不正な添字では形状全体を拒否した。実GPU・WARP・UIなし・CPU変換指定・DxLibで、大きい形状と従来の基準画像の許容差超えは0画素。

## R2: 評価済みモデル姿勢の捕捉と再生

- `FModelPoseSnapshot::Capture` でDX12の個体が持つ所有付きモデルビューを捕捉し、`CSceneDrawList::AddModel` で配置とともに記録する。合流・確定後は個体の更新や解放から独立する。再生は既存のGPU ForwardとCPU変換の経路を使う。
- ゲームスレッドで反映済みの骨・アニメーションと個体不透明度が対象。画像の内容や未実行のアニメーション命令までは固定しない。DxLibネイティブモデルでの捕捉は未対応。手順は [描画一覧](R2_SCENE_DRAW_SNAPSHOT.md)。
- Debug / ReleaseともSamplesビルド、モデル契約170項目、描画一覧120項目、Forward105項目、画像18項目が合格。実GPU・WARP・CPU変換で、元の個体を移動・解放した後に固定姿勢と変更前の基準を比較し、許容差超えは0画素。移動を反映した対照では17,143点の差を検出した。

## R2: CPUから登録した動的画像の固定

- `CDynamicTexture::CaptureCpuImageVersion` は作成・更新に成功したCPU画素を独立画像として保持する。同じ版は生存中だけ共有し、GPUの読み戻しは行わない。更新後も元のハンドルは維持する。
- `CMaterial::CreateSurfaceSnapshotWithCpuImageVersions` を選ぶと、固定材質は束縛する動的画像のCPU版を保持する。通常の固定材質は画像を共有参照し、描画先・フィルター・computeの結果を扱える。[固定材質と画像の版](R2_MATERIAL_SURFACE_SNAPSHOT.md)
- Debug / ReleaseともSamplesビルド、固定記録の契約128項目、材質画像45項目が合格。実GPU・WARP・UIなし・CPU変換指定・DxLibで、元画像を同じハンドルのまま更新した後も固定版の許容差超えは0画素。通常の参照方式で更新を反映した対照は12,628点に差が出た。

## R2: GPUで書いた描画先の色の固定

- `CRenderTarget::CaptureGpuColorVersion` はゲームスレッドでパス終了後に呼ぶ。既存のGPUコピーを使い、RGBA8、RGBA16F、対応GPUのR32Floatカラーを、元と同じ形式・寸法の独立画像へ複写する。材質や描画一覧は通常の画像参照と同じ所有方法で保持できる。
- コピーは完了待ちを伴う。深度・マルチサンプル・描画先以外のGPU更新資源、は今後の課題。描画グラフ上のコピー予約は次の「R3: 描画パス間の画像コピー」に記録した。[固定材質と画像の版](R2_MATERIAL_SURFACE_SNAPSHOT.md)
- Debug / Releaseでアプリをビルドし、描画先・描画グラフの検査を実GPU・WARPのUIあり／なしとDxLib・Nullで確認した。描画先の独立検査はCPU 45項目・実GPUとWARP各55項目、描画一覧の契約は128項目が合格。アプリ検査ではRGBA8の二つの版、HDRの範囲外の値、対応GPUのR32Float値、パスが開いている間の拒否を確認した。

## R3: 描画パス間の画像コピー

- `CRenderGraphBuilder::AddTextureCopyPass` / `InsertTextureCopyPassAfter` で、同じ寸法・色形式の画像全体を複写する名前付きのパスを登録できる。検査はコピー元が初期化済みか取り込み済みであること、コピー先が取り込み済みであることで、コピー後のコピー先は後続が読める。元と先が同じ、無効な画像、存在しない対象の名前、描画パスの処理の差し替えは拒否する。[描画グラフ](R3_RENDER_GRAPH.md)
- `IRenderSurface::RecordTextureCopy` を追加した。DX12では `CThreadedRenderSurface` が描画スレッドの先行する命令の後に記録し、`CDX12GameSurface` が `CDX12TextureStore::RecordTextureCopy` を通じて主画面と同じコマンド列へ積む。パスの外側（主画面や描画先パスの記録中を除く）で、パス間の定常状態（シェーダー資源）から複写し、定常状態へ戻す。GPUの完了は待たない。DxLibとNullは既定どおり未対応でfalse。
- `CDX12TextureStore::CopyTexture`（完了待ちあり）と共通の `FindTextureCopyPair` で、記録中の画像・寸法・色形式（深度は除外）を検査する。コピーの記録は `NDX12TextureCopy::RecordRegionCopy` に集約した。記録後に利用者が画像を解放しても、Storeの遅延解放がフレーム完了まで保持する。
- 失敗した場合はグラフがコピーの名前を付けて失敗を返し、後続のパスは実行しない。深度のコピー、マルチサンプル、描画先以外のGPU更新資源は今後の課題。
- 検査は、描画グラフの契約（CPU 27項目）に、コピーの元と先の向き・設定付きの差し替えの拒否・失敗後に後続を実行しないことを加え、アプリ経路（実GPU・WARP・UIなし）で、MRTの色をコピーして元を上書きしても合成が退避した色を読むこと、記録できない組（形式違い・同じ画像・無効な画像）がfalseになることを確かめる。深度同士のコピーの拒否は、HDRコピーの契約で確かめる。
- 変異検査は17件を実施した。生き残ったのは2件で、どちらも同じ結果になる変異だった（元と先が同じ資源・形式の違いは、`NDX12TextureCopy::RecordRegionCopy` も自分で拒否するため、`FindTextureCopyPair` の同じ条件を外しても観測できない）。残りは、検査を足して検出した。注意点として、契約の実行ファイルはソースではなく `x64/<構成>/mazigatiDX.lib` にリンクするので、変異ごとにライブラリを作り直さないと、変異が反映されずにすべて生き残ったように見える。
- 検査の落とし穴が2つあった。(1) シーン描画一覧・材質の画像検査は `Samples/x64/<構成>/Samples.exe` を読むが、`project.sln` 経由のビルドは `x64/<構成>/Samples.exe` へ出力する。前者は古いまま残るので、`Samples/Samples.vcxproj` を直接ビルドしてから走らせる（Releaseは `_LINK_=/LTCG /INCREMENTAL:NO` を付ける）。古い実行ファイルのままだと、Releaseだけ「元の基準と違う」と失敗し、差の数値が毎回変わる。(2) `ComputeContract.vcxproj` はDX12のソースを直接コンパイルするので、`DX12TextureStore.cpp` が新しい `DX12TextureCopy.cpp` を参照した時点で、一覧へ追加が必要だった。
- `RunAllChecks.ps1 -SkipBuild -Quick` は64ステップすべて合格（Debug / Release）。

## R3: G-buffer と Deferred 照明（2026-11-21）

- **何を作ったか**: `Library/Framework/Render/Deferred`（`CGBuffer`・`FGBufferView`・`NDeferredShaders`）、`EngineContent/Shaders/Deferred`（`GBufferWrite.hlsli`・`GBufferRead.hlsli`。製品の部品だけ）、サンプル `Deferred`（現在の実行時シェーダーは `EngineContent/SampleShaders/Deferred`）。公開のシェーダー窓口（複数出力・浮動小数点の描画先・`ShaderTexture`）だけで作ったので、DxLib・DX12 で同じコード・同じ HLSL が動く。詳細は [R3 G-buffer と Deferred 照明](R3_DEFERRED.md)。
- **深度の取り決め**: 「カメラからの距離 / Far」ではなく「カメラの前向きの奥行き / Far」を、32 ビット浮動小数点の 1 チャンネルへ書く。距離だと Far の面の隅で 1 を超え（広角で Far の 4 倍）、何も描かれていない印（1）と区別できない。奥行きなら、再構成も `CameraPosition + (Far の面の点までのベクトル) * 深度` の正規化なしの一次式。頂点シェーダーがクリップ座標の w（= 奥行き）を渡して補間すれば、画素ごとの値になる。
- **位置の基準 `FGBufferView::Make` は、`FCamera::ScreenToWorld`（逆行列）を使わない**: Far が大きい広角（Near 0.2・Far 1000）で、奥行き 0.999 付近の点が 0.2 ずれた（float の逆行列の精度）。射影行列と同じ規則（縦横比 ÷ 横の拡大、レンズのずらし）から、Far の面の画面の端を直接求める。検査の基準も、逆行列を使わない `WorldToScreen` で点を画面へ進めて戻す形にした（距離に対する割合の誤差が 5e-8〜4e-7）。
- **検査**: `RunDeferredTests.ps1`（契約 63 項目 + `-Platform` で Forward と Deferred の画像比べ。半透明のガラスを含む）、`RunDeferredMutationTests.ps1`（C++ 側 14 件）。HLSL の計算は、WARP の D3D11 コンピュートシェーダーで実際に走らせて、C++ の再構成と `PackGBuffer` の 4 つの出力と比べる（`FGBufferView` のメモリをそのまま定数にするので、構造体の並びの取り違えも見つかる）。画像比べは、DX12・WARP・DxLib の 3 つで、見せるもの 6 種類ずつ、差が 3 を超える画素が 0（実測の最大差は 1）。手元の変異検査は、契約 37 件と、画像でだけ見える HLSL の 12 件（DX12 のみ。半透明 5 件を含む）のすべてを検出。`RunAllChecks.ps1` に 2 つの手順（変異と契約）を足した。
- **落とし穴**: (1) HLSL を C++ の文字列でなくファイルにする方針（[シェーダーの管理](SHADERS.md)）なので、テスト専用の HLSL も `Source/SelfTest/DeferredContract.hlsl` のファイルにして、実行ファイルへパスを引数で渡す。サンプルのシェーダーを最初は EngineContent に置いたが、EngineContent は製品に同梱されライブラリへ埋め込まれるため、サンプル専用のものが製品に混ざる。サンプルの素材へ移して、実行時に読む形にした。ファイルをそのまま読むと先頭に UTF-8 の BOM が付き、HLSL に連ねると `Illegal character` になる（生成器は BOM を外して埋め込む）。(2) サンプルの画像検査は `x64/<構成>/Samples.exe` を使う（`project.sln` の `Samples` ターゲットの出力）。(3) 契約が `mazigatiDX.lib` にリンクするので、HLSL・ライブラリの変異は、変異ごとにライブラリを作り直す。(4) 撮影の部屋は `%TEMP%` に作る（`move_windows_off_main.ps1` が移すのは `%TEMP%` のプロセスだけ）。
- **半透明（Forward 透明合成）**: 不透明の物だけ G-buffer へ書き、光を当てた場面の色へ、半透明の物を、奥から手前の順（物の中心で並べる簡単な方法）にアルファ合成で重ねる。Forward 経路はハードウェアの奥行きの比べ、Deferred 経路は G-buffer の深度をシェーダーで読んで `clip`（場面の色の描き先は、不透明の物の奥行きバッファを持たないため）。並べ替えの正しさは、両経路が同じ順を使うので、画像の比べでは確かめられない。
- **残り**: 標準の材質（Surface）の G-buffer 出力、深度だけのパス、描画グラフの名前付きパスとしての接続、半透明の `BeginScene3D` 分類との接続、マルチサンプル、光のカリング（R4）。
- **push はしていない**（Codex の利用上限が戻ったあと、または指示があったときに行う）。

## R4: タイルごとのライトカリング（2026-11-21）

- **何を作ったか**: `Library/Framework/Render/LightCulling`（`CTileLightGrid`・`NLightCullingShaders`）、`EngineContent/Shaders/LightCulling/TileLightList.hlsli`（製品の部品）、サンプル `Deferred` の動く光 64 個を、タイルごとの一覧で絞って足す（Forward+ / Deferred+）。詳細は [R4 ライトカリング](R4_LIGHT_CULLING.md)。一覧は CPU が作り、8 ビット RGBA の動的な画像（`CDynamicTexture::Update`）で毎フレーム渡す。DX12 の compute 版は、まだ（この実装が基準になる）。
- **欠落させない取り決め**: タイルは、カメラから Far の面まで伸びる四角錐。光の球と 4 つの側面・Near/Far を比べる保守的な判定で、触れるタイルには必ず入る。一覧は光の番号の昇順（足し算の順が同じ）で、光は半径の端で 0 になるので、絞った絵が全部の光の絵と**ビットまで一致**する（Forward+・Deferred+ とも差 0）。上限を超えたタイルは先頭の画素の R を 255 にして、シェーダーが全部の光を評価する。
- **検査**: `RunLightCullingTests.ps1`（契約。見落とし 0・近遠面・溢れ・画像の詰め方・作れない入力・WARP の D3D11 で HLSL の読み出しを C++ と比べる）、`RunLightCullingMutationTests.ps1`（C++ 側 12 件）、`RunDeferredTests.ps1 -Platform`（一覧を使った絵と全部の光の絵を、3 つの実行先で全画素比べる。溢れを起こす上限 3 の実行も）。`RunAllChecks.ps1` に 2 手順を足した。
- **落とし穴**: (1) 画面の文字（統計）が、一覧を使う / 使わないで変わると、絵の比べに文字の違いが混ざる（最初の失敗の原因）。統計をログへ出す `--deferred-tile-stats` のときは、画面の文字を描かない。(2) 動的な画像は、同じ大きさでしか `Update` できない。一覧の上限は起動のときに決める（`--deferred-tile-capacity`）。(3) DxLib は、シェーダーが宣言した画像の段が t0 から連続している必要があるので、Forward のシェーダーは一覧を t0、G-buffer を読むシェーダーは G-buffer を t0〜t3、一覧を t4 に置く（段は、シェーダーの先頭の `#define TILE_LIGHTS_REGISTER` で決める）。(4) 契約の見落としの検査は、タイルの中の点（4 隅と中心）と奥行きで当てるので、変異を足すときは、半径 0 の光のような端を、Near の判定で先に落ちない位置に置く（最初の変異検査で、半径 0 を受け入れる変異が生き残った）。
- **残り**: GPU の compute による一覧作成と交差判定、奥行き方向のクラスタ分割、スポットライト、Deferred の光の体積、GPU 時間の表示。
- **push はしていない**。

## R4: 奥行きの層（クラスタ）と、メニューの落下の修正（2026-11-21）

- **奥行きの層**: `CTileLightGrid` が、タイルに加えて奥行きの層（`NumDepthSlices`、既定 1、上限 64）を持つ。クラスタ = タイル x 層。層の始まりは `Near x (Far / Near)^(k / 層の数)`、光は球の奥行き（中心 ± 半径）が重なる層にだけ入る。画素の層は `GetSliceOfDepth`（HLSL は `SliceOfDepth`、同じ式）。層の範囲は前後に 0.1%（`SliceMargin`）広げて、GPU の対数の丸めで隣の層に入っても欠落しないようにした。画像の行 = 層 x タイルの行の数 + タイルの行。HLSL の部品は、`IsTileOverflowed` / `LoadTileTexel` を `IsClusterOverflowed` / `LoadClusterTexel` に改め、`SliceOfDepth` と `ClusterOfPixel` を足した。サンプルは `--deferred-slices=<1〜64>`（既定 16）、上限の既定は 48 から 24 に下げた（16 層で溢れは 0、画像は 320 x 320）。詳細は [R4 ライトカリング](R4_LIGHT_CULLING.md)。
- **検査**: `RunLightCullingTests.ps1`（147 件。層の式・見落とし 0・端・溢れ・画像の行・HLSL の層の式と対応を WARP で）、`RunLightCullingMutationTests.ps1`（C++ 21 件）、HLSL の変異（部品 12 件・サンプル 6 件。変異ごとにライブラリを作り直す手元の検査）、`RunDeferredTests.ps1 -Platform`（16 層・1 層・上限 3 の溢れを、全部の光の絵と全画素比べる）。
- **メニューの落下（修正済み）**: サンプルのメニューで、カーソルを説明文の長いサンプル（Shapes3D・PostEffects・Island・Deferred。約 500 文字より長い）に動かすだけで、DX12 のアプリが終了していた。原因は、メニューが説明文を 1 行の `Text` で描いていて、DX12 の文字の画像は 1 辺 4096 ピクセルまでなので（`CWindowsTextRasterizer::RasterizeText` が false を返す）、`CGeometryCanvas2D::Text` が `bFailed` を立て、そのフレームが捨てられ（`DX12 frame dropped: ... renderer failed`）、続いて `DX12 present failed` で `bExit` になるため。DxLib は、はみ出す分を切って描くので落ちない。直し方は、メニューが説明文を 130 文字で折り返して最大 5 行で描くこと。**DX12 の「描けない文字が 1 つでも、アプリが終了する」作りと、4096 ピクセルの上限そのものは、残っている**（[DX12 の未対応の事項](DX12_KNOWN_GAPS.md)）。メニューの検査: `RunSampleBrowserTests.ps1`（起動オプション `--browser-select=<サンプル名>` で、全サンプルを選んだ状態を DX12 で描き、フレームが捨てられないことを確かめる。折り返しを壊すと、4 件で失敗する）。キー入力は `GetAsyncKeyState` を読むので、PostMessage ではメニューを操作できない（起動オプションで選んだ状態を作る）。
- **push はしていない**。

## R4: スポットライト（2026-11-21）

- **何を作ったか**: `FCullLight`（カリングに使う光）に `Direction`・`ConeHalfAngle` を足した（半角 π 以上は点の光。`IsSpot` / `CanReach` / `FromLight( FLight )`）。光が届く範囲は、点の光は球、スポットライトは球を円錐で切り取った扇形。`CTileLightGrid::Build` の、タイルの 4 つの側面との比べと、奥行きの範囲は、球の半径の代わりに `GetExtent`（範囲が、面の法線の向きへ、光の位置からどこまで広がるか）を使う。点の光は、どの向きも半径なので、球のときと同じ結果（既存の検査と、一覧の画像の比べは、変わらず通る）。サンプル `Deferred` は、外側の輪の 18 個を、高い所（高さ 6）から内側の地面の動く点を照らすスポットライトにした（半径 22・外側の角 0.28 ラジアン・内側 0.15）。
- **サンプルの光の式**: `SampleCommon.hlsli` の `EvaluateLight`（旧 `PointLight`）。`g_LightSpots[k].w`（外側の角の cos。-1 以下なら点の光）が -1 より大きい光は、`smoothstep( cos 外側, cos 内側, cos 光から画素への角 )` で円錐の縁へ滑らかに 0 になる。**円錐の縁で 0 になることが、ライトカリングの前提**（円錐の外のクラスタの一覧から外しても、結果が同じ）。内側の角の cos は `g_LightColors[k].w`。スポットライトは遠くまで届くので、距離の減衰の係数を点の光（0.3）より小さく（0.02）した。
- **上限の既定を 24 から 36 にした**: スポットライトの円錐は長く伸びて、多くのクラスタを通るので、16 層で 150 クラスタが 24 で溢れた（36 なら、時間を変えても 0）。画像は 480 x 320（毎フレーム約 600KB）。`RunDeferredTests.ps1` も 36（層 1 は 48）。
- **検査**: `RunLightCullingTests.ps1`（226 件。スポットライトの `CanReach`・見落とし 0（6 種類のカメラ x 1 層・12 層）・横向き / 奥向き / カメラ向き / カメラの後ろ・向きの長さ・半角の単調さ・π 以上・0 以下・不正な入力・`FromLight` と `FLight::GetIntensityAt` の一致）、`RunLightCullingMutationTests.ps1`、`RunDeferredTests.ps1 -Platform`（スポットライトを含む絵で、一覧あり・なし、16 層・1 層・溢れの全画素一致、差 0。さらに、`--deferred-no-spots` の絵と約 21 万ピクセル違うこと = スポットライトが効いていること。向きを反転すると一覧の比べは通ってしまうので、この検査が必要）。
- **落とし穴**: (1) 円錐を球で包むと簡単だが絞れない。面の法線の向きへの広がりを式で出す（`半径 x cos( 軸との角 - 半角 )`、負なら 0）と、過不足がなく、点の光とも同じ式で扱える。(2) `FLight` の `OuterAngle` / `InnerAngle` は**全角**。`FCullLight::ConeHalfAngle` は半角。(3) サンプルの上限を決めるときは、時間を変えて溢れを見る（`--deferred-time=<秒>` は、先に書いた引数が勝つ）。
- **残り**: GPU の compute による一覧作成（公開の compute の窓口が必要）、Deferred の光の体積、GPU 時間の表示（描画命令に、タイムスタンプの窓口がまだない）、標準の材質（Surface）の G-buffer 出力。
- **push はしていない**。

## R4: GPU での光の一覧作成（2026-11-21）

- **方針**: 新しい compute の窓口は作らず（描画命令の中で compute を呼ぶ窓口は大きな作業で、R9 の GPU カリングなどと一緒に設計したい）、CPU の `CTileLightGrid::Build` と同じ判定を、**ピクセルシェーダー**で、一覧の画像の画素ごとに行う（`CTileLightBuilder`。`EngineContent/Shaders/LightCulling/TileLightBuild.hlsli` の `BuildTileLightTexel`）。公開のシェーダー窓口（`ShaderRect`・`ShaderConstants`・描画先）だけで動くので、DxLib でも DX12 でも同じコード。GPU の一覧は、CPU の一覧と同じか、境目で少し多い（足りなくならない）。サンプル `Deferred` の既定を GPU にした（`--deferred-cpu-lights` で CPU の経路）。詳細は [R4 ライトカリング](R4_LIGHT_CULLING.md)。
- **定数**: 1 つの定数バッファは 4096 バイトまで（`NDrawShader::MaxConstantBytes`）なので、3 つに分けた（b4: カメラ・クラスタ、b5: 光の位置と半径 254 個、b6: スポットライトの軸と半角の cos）。HLSL の cbuffer と C++ の `FTileLightBuildData` は同じ並びで、WARP の検査が構造体のメモリをそのまま定数にして確かめる。
- **落とし穴（実際に起きた）**: (1) 最初の `Record` は、描画先の中で `Depth( 深度の判定なし )` などを呼んで、戻さなかった。続く場面の描画の深度判定が切れて、光る玉が柱の手前に見えた。**GPU の一覧の絵と、基準（一覧なし）の絵は、同じ誤りで一致してしまった**。Forward と Deferred の比べと、CPU の経路（`--deferred-cpu-lights`）との比べで見つかった。`FDrawContext` の状態は、スコープで戻らないので、描画を記録する部品は、状態を変えないこと（`ShaderRect` は深度を使わず、画像を読まず、アルファ 1 なら、呼び出し側の状態のままで書ける）。(2) 端のタイルの範囲を、画面の端までに切る処理（`min( ( tileX + 1 ) * tileSize, width )`）を外す変異は、最初の検査（ランダムな光）では生き残った。画面の端のすぐ外の光を入れ、端が割り切れない画面（1000 x 600）を足して検出した。(3) CPU と GPU の一覧が、ほとんど一致するだけの検査では、一部の誤りが隠れる。基準の実行は、変異検査で、壊した HLSL を 2 つ目の引数で渡して、ライブラリを作り直さずに試す。
- **検査**: `RunLightCullingTests.ps1`（346 件。`BuildMain` を WARP で走らせ、4 種類の画面 x 5 通りの設定で、GPU の一覧が CPU と同じ）、`RunLightCullingMutationTests.ps1`（C++ 50 件と、GPU の HLSL 23 件。すべて検出）、`RunDeferredTests.ps1 -Platform`（GPU で作った一覧・CPU で作った一覧・全部の光の 3 つの絵が一致。`gpu=1/0` をログの統計で確かめる）。
- **残り**: compute シェーダー版（公開の compute の窓口が要る。光が数百以上、またはクラスタが非常に多い場面で、画素ごとの全部の光の判定が重くなる場合）、GPU 時間の表示、Deferred の光の体積。
- **push はしていない**。

## 文字の画像の大きさの上限と、1 フレームの数の上限（2026-11-22）

- **直したこと**: 描けない長さの 1 行（画像にして 4096 ピクセル超。既定の文字で約 450〜500 文字）や、行が多い文字列（4096 ピクセル・4M 画素超）が、**失敗でなく、はみ出す右・下を切った画像**になる（DxLib が画面の端で切るのと同じ。API の振る舞いの互換）。`CWindowsTextRasterizer::RasterizeText`（既定の文字）と `CWindowsGdiText::Rasterize`（フォントを指定した文字）。文字を描く処理は、画像の外の画素を書かない（境界を調べる）ので、画像を小さくするだけで済む。以前は、メニューで説明文の長いサンプルにカーソルを合わせるだけで、フレームが落ちてアプリが終了した（メニューの折り返しは、見た目のために残してある）。
- **既定の `Text` も画像のキャッシュを使う**: 以前は、1 フレームに 128 個を超える `Text`（既定の文字）があると、フレームごと失敗してアプリが終了した。フォントを指定した文字と同じ表（`TextCache`。鍵の先頭の 0x01 で区別）で、同じ文字列は画像を使い回し（使わなくなって 120 フレームで捨てる）、1 フレームに新しく作れる数は 512 個・合計 32MiB まで（フォント指定の文字と同じ）。毎フレームの画像の作成と GPU への転送が減る。
- **検査**: `CaptureContractMain.cpp`（`CheckTextRasterizer`: 600 文字の 1 行は幅 4096 で切れて、先頭と右端の両方に文字がある・5000 行は高さ 4096・長い行 100 行は 4096 x 1024。撮影の中で、違う文字列 200 個と 600 文字の行を描く）。旧い動作（上限で失敗）に戻すと、4 件失敗する（変異の検出）。
- **残り**: 1 フレームに新しく作る文字が 512 個・32MiB を超えると、そのフレームが失敗する（[未対応の台帳](DX12_KNOWN_GAPS.md)）。
- **落とし穴**: Bash のヒアドキュメントの中の Python は、バックスラッシュが半分になる。C++ の `"\n"` や `"\x01"` を書くと、本物の改行・制御文字がソースに入って、コンパイルが通らない（今回、テストのソースで起きた）。Python の補助スクリプトは、Write ツールでファイルにして書く。
- **push はしていない**。

## 見た目の水準と、画像のミップマップ（2026-11-22）

- **方針（ユーザーの指示）**: DX12 は、DxLib と同じ見た目にしない。バックエンドを替えるだけで、全体が格段に綺麗になるのが価値。ただし、公開 API の互換（形・意味・順序・状態・寿命）は保つ。そのために、見た目の水準を 2 つに分けた（`ERenderLook`: `Compat`・`Standard`。`Library/Core/Render/RenderLook.h`）。互換見た目は DxLib の式のまま（画素比較の検査の水準）、標準見た目は綺麗にする。**いまの既定は Compat**。DX12 の起動オプション `--dx12-look=compat|standard`。既定を Standard に替えるのは、機能が揃って、画素比較の検査が compat を明示して通るようになってから（R7b）。ロードマップの R7b は、この「撮る → 評価する → 直す」を繰り返す段階。
- **最初の機能: 画像のミップマップ**: [R7 ミップマップ](R7_MIPMAPS.md)。`NTextureMips`（CPU で、線形の光・アルファの重み・奇数の辺の面積で段を作る）、`IRenderTextureResources::CreateTextureRGBA8Mipped`（既定は通常の作成と同じ）、`CDX12TextureStore`（標準見た目のときだけ、全部の段を転送し、SRV に段の数）、`CTextureAssetStore::Create( ..., bMipmaps )`・`CDX12AssetBackendSubsystem`（画像のファイルから読んだ画像だけ段を持つ）。既存のサンプラー（160 通り）は、`MaxLOD` が最大で、段があれば三線形・異方性として効くので、サンプラーは変えていない。
- **検査**: 契約 `RunTextureMipsTests.ps1`（34 件）、変異 `RunTextureMipsMutationTests.ps1`（26 件）、GPU の絵 `CaptureContractMain.cpp` の `CheckMipmaps`（段なし = 縞が抜けて平均 0、段つき = 一様な 99。DX12・WARP）。全体検査に 3 手順を足した。
- **落とし穴**: (1) 透明な画素の割り戻しを守るガードを外す変異は、NaN が 0 に丸められて結果が同じになる（等価）。(2) 変異検査で、無限ループ・クラッシュになる変異は、「検査が終わらない・落ちる」ことで検出として数える（`FAIL:` の行が出ないため）。(3) 画像の縮小の見た目は、ほとんどのサンプルでは差が出ない（画像を縮小して描く場面が少ない）。見た目の変化は、専用の検査と、これから足す標準見た目の機能で見せる。
- **残り**: 動的な画像・生成した画像・描画先を縮小して描くときのミップ生成（GPU）。サンプルでの異方性の見た目の確認。標準見た目の機能（HDR の場面・トーンマップ・影・環境光・アンチエイリアス・ポスト処理）。
- **push はしていない**。

## 2026-11-22 追記: 影を受ける描画も GPU の Forward へ（Island 9.5 ms → 3.8 ms）
- **測定**: `--profile-frames=240` で測ると、Island の時間の約 6 割は、影を受ける 164 回の描画を CPU で頂点ごとに計算する `Geometry.SubmitMain`（6.1 ms）だった。影を受ける描画は、`CanDrawForward` が「影の絵への描画・影を受ける…は不可」としていたため、すべて CPU の経路だった。
- **変更**: 影を受ける光る描画も、`FForwardMeshDraw` に影の情報（`ShadowMap`・`ShadowMask`・`LightViewProjection`・`ShadowParams` = 影の絵の幅・高さ・補正の深さ）を載せて、GPU の Forward で描く。`ForwardMesh.hlsl`: 影を受けるライト（ライトの `ShadowMapSlots` が、受けるスロットの印と重なる。b6 のスポット角の組の y に、`ShadowMapSlots` を足した）の分は、頂点で `Shadowed` へ別に足し、画素で影の絵（t1。3x3 の平均）と比べた割合を掛けて足す（`ForwardShadowPS` / `ForwardShadowTexturedPS`。式は `BuiltIn.hlsl` の `ShadowFactor` と同じ）。CPU の経路と同じく、影を受ける描画は、画素ごとの光と距離・高さのフォグを使わない。影を受ける描画だけ、パイプラインを別にする（鍵に足した）。影の絵が使えない（`GetShadowPass` が false）スロットは、CPU の経路と同じく、影なしで描く。
- **注意**: 影用のシェーダーは、影の絵（t1）を使わないと、パイプラインの作成が断られ、CPU の経路へ落ちる。シェーダーを変異させて確かめるときは、t1 を使い続ける変異にすること（定数の色を返す変異は、何も検出できない）。
- **検査**: 契約 `ForwardMeshContract`（影を受ける描画が Forward のまま・影の情報が渡る・影の絵として使えない番号は受けない・光なしは受けない・フォグなし・オブジェクト定数 400 バイト）。画像 `RunDX12SampleImageTests.ps1` に、Island（`--island-fixed`: 時計・昼夜・歩き・カメラを止める）の GPU と CPU の経路の比較を足した（40 画素まで許す）。シェーダーの変異 5 種（影の反転・補正の深さなし・上下の反転・影を受けるライトの印を無視・3x3 を 1 行に）で、1.6 万〜19 万画素が違うことを確かめた。
- **残り**: 影を落とす描画（`Geometry.ShadowCaster` 1.2 ms / 99 回）は、まだ CPU の経路。

## 2026-11-22 追記: 影を落とす描画も GPU の Forward へ（Island 3.9 ms → 3.1 ms）
- **測定**: 影を受ける描画を GPU へ移したあと、Island で最も重かったのは、影の絵へ深度を書く 99 回の描画（`Geometry.ShadowCaster` 1.3 ms）だった。頂点を CPU で光のクリップ座標へ変換し、毎回、組み込みのシェーダー（`Quad3D` + `ShadowDepth`）を同期で呼んでいた。
- **変更**: `FForwardMeshDraw::bDepthOnly` を足した。true の描画は、`ClipMatrix`（= ワールド × 光の射影。画面のずれは掛けない）だけを使い、深度だけを書く（`ForwardMesh.hlsl` の `ForwardDepthVS` / `ForwardDepthPS`。`ShadowDepthMain` と同じ式）。パイプラインは、鍵の先頭を 2 にして別にする。b0（個体の定数）だけを使うので、パイプラインの枠も b0 の 1 つだけにする（宣言した枠は、すべて使われている必要がある）。深度だけの描画は、描画先が R32Float のときだけ受け付ける。`CGeometryForwardMesh::DrawShadowDepth` が、共有のモデルの範囲ごとに呼ぶ。画像つきの範囲・半透明（不透明度 250 未満）は、従来どおり、影を落とさない（何も描かず、描けた数に数える）。`CGeometryVertexSubmitter::SubmitShadowCaster` は、一度だけ描く三角形（地形・木など）も、GPU が受け取れば、フレームの転送領域から描く。断られたら、従来の CPU の経路。
- **不具合の修正**: 描画スレッドを使う面（`CThreadedRenderSurface`）は、`GetColorFormat()` を実装しておらず、いつも RGBA8 を返していた。そのため、Forward は、R32Float（影の絵）や RGBA16F（HDR）の描画先でも、RGBA8 のパイプラインを選び、断られて CPU の経路へ落ちていた。描画先のパスを始めるときに、描画スレッド側の実際の形式を覚えるようにした。
- **検査**: 契約 `ForwardMeshContract`（影を落とす描画が深度だけで GPU の経路・クリップ行列・状態・画像つきの範囲は落とさない・半透明は落とさない・GPU が断ったら CPU の経路）。Island の GPU と CPU の画像の比較（影を落とす側の変換が違えば、影の位置が変わる）。C++ の変異 3 種（光の行列なし・深度の書き込みなし・比較を反転）で確かめた。

## 2026-11-22 追記: 描画先パスの始まり・終わりを待たずに積む（Deferred 6.8 ms → 4.0 ms、PostEffects 4.2 ms → 3.5 ms）
- **測定**: Island 以外の Deferred（6.8 ms）・PostEffects（4.2 ms）は、描画スレッドの忙しさ（約 3 ms）に、ゲームスレッドの仕事（約 3 ms）が足されていた。`--dx12-frame-timings` に、**同期呼び出しの呼び出し元の名前ごとの集計**を足した（`ExecuteRender` と `CThreadedRenderSurface::Execute` が、`__builtin_FUNCTION()` で呼び出し元の関数名を渡す。`CRenderCommandThread::NotifyFrameEnd` が、待った時間の長い順に 8 件を出す）。Deferred は、毎フレーム 28 回の同期呼び出しで 3.1 ms 止まっていて、`BeginRenderTargetPass` が 9 回で 2.2 ms、`EndRenderTargetPass` が 9 回で 0.4 ms だった。`Begin` が重いのは、描画スレッドが、そのパスの準備（コマンドリスト・バリア・クリア）を、ゲームスレッドの待つ間にやっていたため。
- **変更（ゲームスレッドが待たない）**:
  1. `BeginRenderTargetPass`: 同期で成功した組み合わせ（描画先・深度の画像・倍率・深度の消去値）の「確かめ済み」（実寸・形式・窓口）を覚え（`FPassProof`）、同じ組み合わせの繰り返しは、待たずに積む（実寸・形式は、確かめたときの値）。実行先が断ったときは、描画スレッド側の印（`bRejectedPass`）で、**終わりまでの描画をすべて捨てる**（主画面へ流さない。`GetTargetCanvas` / `GetTargetGeometry` が nullptr を返し、`ExecuteBatch` と積んだ描画は何もしない）。断った回数は `GetNumRejectedPasses()`、ログは警告（回数が 2 の冪乗の回だけ）。
  2. `EndRenderTargetPass`: 待たずに積む（窓口は、フレームの始まりに調べた値へ戻す）。実行先で失敗したら、ログと `GetNumFailedPassEnds()`（フレームは落とさない。以前の同期の失敗も、フレームは落とさなかった）。**ただし**、パスの中で、同期の描画・コピー・GPU タイムスタンプの呼び出しが false を返した、または GPU タイムスタンプが閉じていないとき（`bPassTainted` / `NumOpenPassTimestamps`）は、終わりが失敗しうる（自己参照の競合など）ので、従来どおり、同期で実行して、本当の結果を返す（`graphics-pipeline-mrt` の自己参照のパスが、終わりの false を確かめている）。**注意**: 待たずに積んだ終わりの戻り値は、常に true。ゲームスレッドから分からない失敗（文字の描画の失敗・デバイスの異常）は、`CRenderGraphBuilder::Execute` の `end render target pass failed` ではなく、描画スレッドのログになる。`SetQueuedDrawsEnabled( false )` のときは、従来どおり、すべて同期で、本当の結果を返す。
  3. `SetTextureFilter`: 補間設定への対応の答えを、描画先ごとに覚える（`FFilterProof`）。以前は、パスが変わるたびの最初の 1 回が同期で、Deferred では 1 回に 2 ms の待ちが集まっていた（ほかの待ちを消すと、この待ちが、描画スレッドの遅れ全部を受けるため）。
  4. `CDX12PlatformSubsystem::BeginFrame / EndFrame` が、毎フレーム、待たずに積む描画の「確かめ済み」を捨てていた（`ExecuteRender` の既定が、捨てる）。フレームの境目は、資源の作成・解放ではない（番号が使い回される前には、必ず作成・解放の呼び出しがあり、そこで捨てる）ので、`bMayChangeTextureViews = false` で呼ぶ。これで、描画の「確かめ済み」（`CAsyncDrawGate`）も、設計どおり、フレームをまたいで使える（以前は、毎フレーム、最初の描画が同期だった。契約 `TestQueuedDraws` の「proofs survive into the next frame」は、フレームの境目だけを試していて、本番の経路が捨てていた）。
- **Deferred サンプル**: GPU で一覧を作る設定でも、CPU の一覧（統計の画面表示のため）を毎フレーム作っていた（`CTileLightGrid::Build` 1.05 ms + `WriteImage` 0.68 ms）。GPU の経路では、30 フレームに 1 回だけ作る（検査のログを出すとき・CPU の経路・まだ作っていないときは、従来どおり毎フレーム）。`LightCulling.GridBuild` / `LightCulling.GridWriteImage` の計測の範囲を足した。
- **残り**: Deferred の `Platform.EndFrame` の 2 ms は、描画スレッドの遅れ（忙しさ 2.9 ms）。次の候補は、`GetTextureResourceView`（UI で 46 回/フレーム・Village で 11 回。`TextureViews` を、フレームの境目・パスの終わりで捨てているが、成功した答えは、描画先のパスの始まり・資源の変更でしか変わらない）。
- **検査**: 契約 `RenderThreadContract` の `TestQueuedPasses`（始まり・補間設定・終わりが、実行を止めていても受け付けられる／順序／複数指定の描画先の複写／断られたパスの描画を捨てる・終わりを実行先へ渡さない／終わりの失敗の計数／倍率の違い・資源の変更・待たない設定は同期）。失敗した同期の描画・閉じていないタイムスタンプで、終わりが同期になること。C++ の変異 11 種（断られたパスの描画を捨てない・倍率を見ない・資源の変更で捨てない・計数 2 種・補間設定の描画先を見ない・複数指定の複写なし・寸法をフレームから取る・断られたパスの終わりを実行先へ渡す・失敗を印にしない・タイムスタンプを数えない）が、すべて検出された。全検査の 75 手順のうち、`graphics pipeline contracts`（`graphics-pipeline-mrt` が、自己参照のパスの終わりの false を期待）が、最初の版で落ちたので、上の「ただし」を足した。**注意**: この契約の実行ファイルは、ビルド済みの `mazigatiDX.lib` にリンクするので、変異のたびに `build_cfg.ps1 -Target mazigatiDX` が要る（再ビルドしないと、変異が効かず、通ってしまう）。

## 2026-11-22 追記: GPU 時間の自動計測（`--dx12-gpu-timings`）と、「GPU は空いている」という測定結果
- **目的**: R4 の「GPU 時間の表示」と、R2 から求められている「CPU / GPU の各パスの測定」。これまで、GPU が何ミリ秒働いているかは、フレームの間隔（と GPU の完了待ち）からの推測だった。
- **作り**: `CDX12GpuSegmentTimer`（`Library/Platform/DX12/Resource/Timestamp`）。既存の `CDX12TimestampStore`（R1 のタイムスタンプ）を借りて、**公開の窓口（`IRenderSurface::BeginGpuTimestamp` など）を通さず、描画スレッドの中で**、(1) 主画面の区間（フレームの始まり、または描画先パスの始まりで区切られた、次の区間。`CDX12Device::BeginFrameForBuffer` / `SubmitFrameSegment` / `SubmitFrame`）と、(2) 描画先パスごと（`CDX12RenderTargetPass::Begin` の最後 / `End` の最初）を、自動で測る。ゲームスレッドの同期呼び出しを増やさないので、前の節の「待たずに積む」を崩さない（公開の窓口の `BeginGpuTimestamp` は、閉じていないと終わりが同期になる）。付けないとき（既定）は、問い合わせも作らず、何もしない。
- **出力**: 120 フレームごとに、ログへ「合計（平均 / 最大）・主画面・パスごと（寸法・色の枚数・深度の有無）」。毎フレームの合計は、プロファイラーのカウンター `Gpu.Frame` / `Gpu.Main` / `Gpu.Passes`（ミリ秒）へ出す（プロファイラーのウィンドウの Counters タブ、Chrome トレース、`--profile-frames` の要約の最後の `counter Gpu.*: average ...` に出る。`ProfilerSubsystem::LogCounterSummary`。ほかのカウンターは数が多いので要約には出さない）。結果は、GPU の完了後に、数フレーム遅れて届く（`Pending` と 16 フレームの輪で、全部の区間がそろったフレームの合計を確定する。8 フレーム待っても届かない区間は捨てる）。パスは、そのフレームでの順番（0 から）で並ぶ。
- **測定**（Release・実 GPU・定常の 120 フレーム。`--dx12-frame-timings` と一緒に出した。GPU = 区間ごとの時間の合計 / フレームの間隔）:

|サンプル|GPU（主画面 + パス）|フレームの間隔|内訳|
|---|---|---|---|
|Deferred|0.50 ms（0.01 + 0.49）|3.6 ms|G-buffer（1280x640・4 色 + 深度）0.27、480x320 のパス 0.11、1 色のパス 0.05 と 0.03、ほかは 0.01 前後|
|Island|0.23 ms（0.18 + 0.04）|3.1 ms|影の絵（2048x2048）0.04、主画面 0.18|
|PostEffects|0.14 ms（0.02 + 0.12）|3.2 ms|2 色のパス 0.06、640x320 のパス 7 つが 0.01 ずつ|
|Village|0.07 ms|3.1 ms||
|UI|0.03 ms|3.1 ms||

- **読み取り**: GPU が働いている時間は、どのサンプルでも、フレームの 1〜14%（0.03〜0.5 ms）。残りは、CPU の記録（ゲームスレッドと描画スレッド）と、フレームの上限。つまり、**いまのサンプルの規模では、GPU の最適化（ライトカリングの compute 版・命令の並列記録など）は費用に見合わない**。効率の仕事は、CPU 側（前の節の「待たずに積む」・ゲームスレッドの仕事）を続ける。GPU 側の測定は、重い場面（多数のライト・大きな解像度・R7 の効果）を足したときに、ここで測り直す。
- **注意**: 合計は、区間ごとに測った時間の足し算で、区間のあいだの空き・バリアの遷移・表示は含まない（「GPU が何ミリ秒働いたか」）。compute の提出（`SubmitComputeWithTimestamp`）と、撮影のための描画は、測らない。区間の始まりは、パスの準備（色・深度のクリア）の後。
- **検査**: `RunGpuTimingsTests.ps1`（全体検査の `gpu pass timings`。Deferred を `--dx12-gpu-timings` で動かし、ログに合計・主画面・3 つ以上のパス・G-buffer のパス（4 色）が出ること、問い合わせの取りこぼしが 0 であること、`Gpu.Frame` / `Gpu.Passes` の平均が要約に出ること、付けないと何も出ないことを確かめる）。計測器の変異 5 種（パスを測らない・問い合わせを解放しない・`Gpu.Passes` を出さない・付けなくても有効・色の枚数の誤り）は、すべて検出された（問い合わせを解放しない変異は、256 件の上限で取りこぼしが出る）。
- **残り**: サンプルの画面への表示（Deferred の画面に、方式ごとの GPU 時間を重ねる）は、まだ。いまは、プロファイラーのウィンドウとログで見る。compute と撮影の区間の計測、パスの名前（いまは順番と寸法・色の枚数）も、必要になったら。

## 2026-11-22 追記: 画像の view の覚えを、フレームの境目・パスの終わりで捨てない（UI の同期呼び出し 49 → 4 回/フレーム）
- **測定**: `--dx12-frame-timings` の同期呼び出しの内訳で、UI は `GetTextureResourceView` が 45〜46 回/フレーム、Village は 8〜11 回/フレーム。ゲームスレッドの覚え（`CTextureViewCache`）が、毎フレーム、空になってから、同じ画像を全部、描画スレッドへ聞き直していた。
- **原因**: 覚えを捨てる場所が、`CDX12PlatformSubsystem` の `BeginFrame`・`EndFrame` の**2 か所**・`BeginRenderTargetPass`・`EndRenderTargetPass`・撮影の始まりと終わりにあった。前の節でフレームの境目の「確かめ済み」（`CAsyncDrawGate`）は捨てなくしたが、画像の view の覚えは、`BeginFrame` と、`EndFrame` の先頭（`ThreadedSurface->EndFrame()` の前。開いたままの描画先パスを閉じる所）で、まだ捨てていた。最初に 1 か所だけ直したときは、効果がほとんどなかった（UI 46 → 45）。一時のログ（`CTextureViewCache::Invalidate` に、中身の数を出す）で、もう 1 か所を見つけた。
- **view の答えが変わる条件**: `CDX12TextureStore::GetTextureResourceView` の答えは、(1) その画像の登録（作成・更新・解放。ゲームスレッドの窓口の呼び出しで、`ExecuteRender` の既定が全部捨てる）と、(2) 「いま書き込み中の描画先か」（`IsActiveTarget`）でしか変わらない。成功した答えだけを覚えるので、書き込み中の「ない」は覚えない。したがって、(a) フレームの境目と、(b) 描画先パスの終わりでは、何も捨てなくてよい。(c) パスの始まりでは、そのパスが書く描画先・深度（`Desc.ColorTarget`・`Desc.ColorTargets`・`Desc.DepthTarget`）の覚えだけを捨てる（`CTextureViewCache::Remove`、`ForgetPassTargetViews`）。ほかの画像の答えは、パスで変わらない。撮影の始まり・終わりは、全部捨てるまま。
- **結果**（Release・実 GPU）: 同期呼び出し（1 フレーム）は、UI 49 → 4（`GetTextureResourceView` 46 → 1）、Village 14 → 4（11 → 1）。残りの 1 回は、パスの描画先が、パスのあとで読まれるときの、最初の問い合わせ。次の候補は、パスの始まりで「隠す」だけにして、終わりで戻す（値は変わらない）こと。
- **注意（測り方）**: フレームの間隔は、UI・Village・Island で、いつも約 3.1 ms で、この変更で動かなかった（ゲームスレッドの `open` は UI で 1.43 → 0.79 ms に減ったのに）。最大 FPS は 0（無制限）で、人工の上限ではない。原因は VSync と環境の上限だった（次の節）。UI の `BeginFrame` の GPU 完了待ち 1.5〜1.7 ms は、前のフレームの表示の待ち。**CPU 側の効率の効果は、間隔ではなく、`open`・描画スレッドの忙しさ・同期呼び出しの回数で見る**。また、測定の途中で OBS が動いていて（GPU の取り込み）、Deferred・PostEffects の間隔が 3.2 → 4.4 ms、描画スレッドの忙しさが 2.7 → 3.9 ms に見かけ上悪化した（view を使わないサンプルなので、この変更の影響ではない）。測り比べは、外部の負荷（OBS・録画・ブラウザ）が無いときに行う。
- **検査**: 契約 `RenderTargetPlatformSelfTest`（パスの前に覚えさせた描画先の view が、パスの間は返らない・同じパスの間に、ほかの画像の view は同じものが返る・パスの終わりで、前と同じ view が返る）と、`GraphicsPipelinePlatformSelfTest`（複数指定の描画先の 2 枚とも、パスの間は返らない）。C++ の変異 3 種（パスの始まりで捨てない・複数指定の描画先を捨てない・単一の描画先を捨てない）は、すべて検出された。**注意**: `-Platform` の検査は、事前にビルドした `x64\<構成>\project.exe`（検査のソースを含むアプリ）を動かす。`build_cfg.ps1 -Target Samples` / `mazigatiDX` では、`project.exe` も、検査の変更も、反映されない（最初の変異の実行は、古い `project.exe` を使って、3 種とも「通った」）。変異のたびに `-Target Build` で作り直す（`RunAllChecks.ps1` は、`-SkipBuild` なしなら作り直す）。フレームの境目で捨てない効果は、結果が同じ（速度だけ）なので、契約では確かめられない（同期呼び出しの回数で測る）。

## 2026-11-23 追記: フレームの間隔 約 3.1 ms の正体（VSync と、環境の上限。DX12 の実装ではない）
- **疑問**: UI・Village・Island のフレームの間隔が、いつも約 3.1 ms で、CPU 側の改善（同期呼び出し 49 → 4、`open` 1.43 → 0.79 ms）で動かなかった。UI は GPU の仕事が 0.03 ms なのに、`BeginFrame` の GPU 完了待ちが 1.5〜2 ms あった。
- **1 つめの答え（VSync）**: Samples は VSync オン（`FWindowSettings::bVSync` の既定が `true`。起動ログに `vsync on`）。この機械の NVIDIA のディスプレイは 319 Hz（1 周期 3.13 ms）で、DX12 の `Present( 1, 0 )` が、その周期に揃える。前のフレームの表示の待ちが、次の `BeginFrame` の GPU 完了待ちに見えていた（UI で 2.0 ms）。
- **2 つめの答え（環境の上限）**: 起動オプション `--no-vsync`（`GameMain`。`bVSync` を切る。DxLib・DX12 の両方に効く）を足して測ると、VSync を切っても、間隔は動かない。UI は 2.94 ms（最大 3.0〜3.1。`Present` が 1.9 ms 止まり、`open` 0.78 + GPU 完了待ち 0.25 + `Present` 1.9 = 間隔）。同じ UI を DxLib（D3D11）で `--no-vsync` にしても、**2.93 ms（341 FPS。最小 2.83・最大 3.09）**。API の違う、DX12 を通らない経路でも同じ値なので、約 3 ms の下限は、DX12 の実装の外側（ディスプレイ・ドライバー・OS のどれか。原因の特定はしていない）にある。
- **効かなかった実験**（どれも間隔と `Present` の待ちが変わらず、戻した）: ティアリングを許す（`DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING` と `DXGI_PRESENT_ALLOW_TEARING`。対応は確認済みで、有効だった）、交換用画面を 2 枚 → 3 枚、窓を表示する（今までの測定は `-WindowStyle Hidden`）、枠なし全画面（`Viewport.WindowMode: Borderless`）。
- **測定の表**（Release・実 GPU・OBS が動いたまま。`--no-vsync`。ミリ秒）: UI 2.94（`open` 0.78）、Village 3.05（1.83）、Island 3.00（2.22）、Deferred 3.6〜3.7（3.3）、PostEffects 3.3〜3.5（3.25）。VSync オンは、UI 3.13・Village 3.12・Island 3.22・Deferred 3.9・PostEffects 3.3。
- **読み方（今後の測定の約束）**: (1) 間隔が約 3 ms のサンプル（UI・Village・Island）は、ゲームスレッドと描画スレッドの仕事が、間隔より短い（下限に隠れている）。CPU 側の効果は、間隔ではなく、`open`・描画スレッドの忙しさ・同期呼び出しの回数で見る。(2) 間隔が 3.3 ms を超えるサンプル（Deferred・PostEffects。`open` が 3.1〜3.4 ms）は、ゲームスレッドの仕事が間隔を決めている。ここは、CPU 側の改善が、間隔に出る。(3) 下限が約 3 ms なので、3 ms より速いフレームは、間隔では比べられない。
- **検査**: `RunGpuTimingsTests.ps1` が、`--no-vsync` を付けた起動で `vsync off`、付けない起動で `vsync on` が、起動ログに出ることを確かめる。

## 2026-11-23 追記: 描画先パスの開始を軽くする（描画スレッドの忙しさ 2.9 → 0.7 ms）
- **測定**: `--dx12-frame-timings` に、描画スレッドで**実行した仕事の名前ごとの時間**（`render task <名前>: N tasks/frame, ran X ms/frame`）を足した（`CRenderCommandThread::MakeTimed` が、仕事の名前と実行時間を集計する。同期呼び出しは、呼び出し元の関数名）。PostEffects は、描画スレッドの忙しさ 2.9 ms のうち、`Render.PassBegin` が 11 回/フレームで **2.2 ms（1 回あたり約 200 µs）**、Deferred は 9 回で 1.9 ms だった（GPU の仕事は 0.14〜0.5 ms なので、CPU の記録の側が重い）。
- **内訳**（一時の段ごとの計測。`CDX12RenderTargetPass::Begin` 1 回あたり）: 内部深度の用意（`PrepareFallbackDepth`）約 93 µs、検証・ストア・完了済みの提出レコードの破棄（`CollectCompleted`）約 60 µs、コマンドアロケーター + コマンドリストの作成 約 50〜65 µs、ほかは合わせて約 6 µs。
- **原因 1**: 内部深度（深度を指定しないパスが使う D32）を**1 枚だけ**持ち、パスの寸法が前のパスと違うと、毎回作り直していた（`CreateDescriptorHeap` + `CreateCommittedResource`）。PostEffects・Deferred は、寸法の違うパスを毎フレーム 9〜11 回繰り返す。**直し**: 寸法ごとに覚えて（`FallbackDepths`。数 32・合計 128 MB まで。古い順に手放す）、寸法が変わったら、覚えた深度へ切り替える。切り替えた直後は、作り直したときと同じく、`bClearDepth` が false でも、一度初期化する（内容が不定なため。`bFallbackInitialized = false`）。同じ寸法の続きでは、今までどおり、Load で深度が保たれる。
- **原因 2**: パスごとに、コマンドアロケーターとコマンドリストを作り、GPU 完了後に捨てていた（毎フレームの `CollectAfterGPUIdle` で、全部まとめて破棄）。**直し**: 完了した提出レコードから取り出して、置き場（`FreeRecordings`。16 組まで）へ移し、次のパスで、`Reset` して再利用する（デバイスの `BeginFrame` と同じ作り。`RecycleRecordings`・`AcquireRecording`）。完了の確認（フェンス）を通ったものだけを渡す。
- **結果**（Release・実 GPU・OBS が動いたまま。`--no-vsync`）: `Render.PassBegin` は 1 回あたり約 200 → 13 µs。描画スレッドの忙しさは、PostEffects 2.9 → 0.7 ms、Deferred 2.85 → 0.95 ms。ゲームスレッドの `open`（フレームを開いてから提出まで。描画スレッドの完了待ちを含む）は、PostEffects 3.1 → 0.75 ms、Deferred 3.3 → 1.35 ms。フレームの間隔は、両方とも、環境の下限（約 2.95 ms。前の節）に届いた（PostEffects 3.3 → 2.94、Deferred 3.5 → 2.96〜3.0）。Deferred の最初の 120 フレームの窓だけ、最大が約 570 ms になるのは、起動時の 1 回で、変更前のコードでも同じように出る（この変更の影響ではない）。
- **検査**: 契約 `RenderTargetPlatformSelfTest` に `CheckFallbackDepthSwitch`（8x8 で手前の面を描く → 4x4 のパスをはさむ → 8x8 へ戻って、Load の指定で奥の面を描くと見える（深度を持ち越さない）→ 同じ寸法の続きで、さらに奥の面は隠れる（Load で深度が保たれる））。この検査は、変更前のコードでも通る（今までの意味を守る）。C++ の変異 3 種（切り替えで初期化しない・同じ寸法の続きで初期化する・コマンドリストを Reset しない）が、すべて検出されることを確かめた（切り替えで初期化しない変異は、この検査が `after return 9,8,7 (expected 10,200,10)` で捉える。同じ寸法の続きで初期化する変異は、既存の契約の `implicit depth Load preserves prior near geometry` も捉える）。コマンドリストを、GPU 完了前に再利用する誤りは、この機械では速すぎて起きないので、検査では捉えられない（Debug のレイヤーで警告になる）。

## 2026-11-23 追記: 画像の更新を、完了を待たずに積む（PixelEffects の間隔 18.2 → 3.0 ms）
- **測定**: 全 36 サンプルを `--no-vsync` で測ると（`measure_all` 相当。間隔・`open`・描画スレッドの忙しさ）、ほとんどが環境の下限（約 2.94 ms）に張り付き、下限を超えたのは PixelEffects（**18.2 ms**・描画スレッドの忙しさ 15.9 ms）、Character（5.1）、Pixels（5.0）、Camera（4.2）、RenderTarget（3.2）だった。PixelEffects は、描画スレッドの仕事の名前ごとの時間で、`UpdateTextureRGBA8` が 20.3 回/フレームで **13.1 ms**（1 回あたり 0.64 ms）。ピクセル効果が、毎フレーム、CPU で作った画像を全部更新する。
- **内訳**（一時の段ごとの計測。1 回あたり）: テクスチャの committed resource の作成 約 215 µs、アップロード用の committed resource の作成 + Map 約 177 µs、画素のコピー 1.3 µs、命令の記録 15 µs、提出 + **GPU 完了待ち** 約 150 µs。GPU の仕事は、ほぼゼロで、資源の作成 2 回と完了待ちが、ほぼ全部。
- **直し**: 新しい役割のクラス `CDX12TextureUpdater`（`Resource/Texture/`）が、読み取り用の段なし RGBA8 画像の更新を、完了を待たずに積む。(1) 更新で外れた旧版（資源と記述子）を、GPU 完了後（フレームの境目の `CollectAfterGPUIdle`）に預かり（`Adopt`。128 枚・64 MB まで）、次の更新で寸法が同じものを再利用する（読み取り → 転送先 → 読み取りのバリアを記録）。なければ `CDX12TextureCreator::CreateEmptyRGBA8` で作る。(2) 転送領域（UPLOAD バッファ）は、開いたままマップして使い回す（128 個・64 MB まで）。(3) コピーは、専用のコマンドリスト（これも使い回す）に記録して、すぐ同じキューへ提出し、**待たない**。同じキューなので、そのあとに積む描画より先に実行される。提出済みの転送領域・命令列は、次の GPU 完了後に戻す。(4) 1 フレームの更新が 512 個・128 MB を超えたら、今までの、完了を待つ経路へ戻す（結果は同じ）。ミップマップつき・compute 画像は、今までの経路のまま。
- **更新の意味は変わらない**: 更新の前に記録した描画は、更新前の版を参照し続ける（旧版は、GPU 完了後にしか再利用しない）。`CDX12TextureStore` は、更新で外れた旧版を `RetiredVersions`（登録解除した画像の `Retired` とは別）に入れ、GPU 完了後に、再利用できなければ破棄する。
- **結果**（Release・実 GPU・OBS が動いたまま。`--no-vsync`）: PixelEffects の間隔 **18.2 → 2.97 ms**（約 6 倍。環境の下限）、描画スレッドの忙しさ 15.9 → 0.73 ms、`UpdateTextureRGBA8` 13.1 → 0.52 ms/フレーム（1 回約 26 µs）。Pixels は 5.0 → 4.1 ms（残りは `Render.CanvasBatch` 2.8 ms）。PixelEffects の `open` は 2.77 ms で、次は、ゲームスレッドの効果の計算（CPU）が支配する。
- **検査**: 契約 `RenderTargetPlatformSelfTest` に、更新を繰り返す画像（4x4 と、寸法の違う 8x2）の検査を足した。毎フレーム、描画 → 更新 → 描画 → 更新 → 描画と積み、各場所に、描いたときの版の色が出ること（更新の前に記録した描画は更新前の色。前のフレームから持ち越した版を含む）、2 フレーム目には 600 回の更新（予算超過の経路）を行って、結果が同じことを確かめる。`RunRenderTargetTests.ps1` の DX12 のモードに `--dx12-debug-layer=true` を足し、デバッグレイヤーの警告・エラーが 1 件でもあれば失敗にした（資源の状態の誤りを捉える。今までは、プラットフォームの検査でレイヤーを使っていなかった）。変異の確認（Release）: 常に完了を待つ経路（通る＝検査は経路に依存しない）、同じフレームでの旧版の再利用・コピーの省略・行のピッチの無視・読み取りの状態へ戻さない・転送先の状態へ移さない、の 5 種が、すべて検出された（最後の 2 種は、デバッグレイヤーの追加で初めて検出された）。
- **残り**: Pixels（`Render.CanvasBatch` 3 回で 2.8 ms）、Character（5.1 ms。描画スレッド 2.7 ms・23 タスク）、Camera（4.2 ms。408 タスクで 2.8 ms）、RenderTarget（3.2 ms。2.4 ms）。

## 2026-11-23 追記（夜）: Debug の速さ・シェーダー描画・文字・バッファ作成（Debug の Deferred 11.3 → 3.1 ms。残りの重いサンプルも下限へ）
- **きっかけ**: 利用者が「Deferred が、とても重かった」と記憶していた。VS の F5 で動かす **Debug 構成**を測ると、Deferred の間隔が 11.3 ms、ゲームスレッドの `open` が 11.1 ms（Release は 3.0 ms の下限）。全 36 サンプルを Release で測り直すと、下限を超えていたのは Character（5.1）・Pixels（4.1）・Camera（4.2）・RenderTarget（3.2）・Island（3.2）。
- **サンプリング・プロファイラ**（私用の道具。リポジトリには入れていない）: 別プロセスから、ゲームスレッドと描画スレッドのコールスタックを一定間隔で取り、PDB の関数名で集計する（`sampler.exe`。CPU を使っているスレッドだけを止める）。以降の調査は、これで関数ごとの割合を見て決めた。
- **1. Debug の設定**（`Build/mazigatiDX.props` の Debug）: `/JMC`（Just My Code）を切り（`SupportJustMyCode=false`）、`/Ob1`（`InlineFunctionExpansion=OnlyExplicitInline`）にした。Debug の Deferred のゲームスレッドの 23.8% が `__CheckForDebuggerJustMyCode`（全関数の入口の呼び出し）で、`/Od` のままだと `FORCEINLINE` も展開されず、`TArray` の添字・`IsFinite` などの小さな関数が、呼び出しのまま残っていた。**Debug の Deferred 11.27 → 5.02 ms、Island 8.67 → 6.16 ms**。ブレークポイントと変数の確認は、今までどおり使える。
- **2. シェーダー描画の CPU 処理**（`Platform | Scene3D` 285 回/フレーム。Debug で 1 回 28 µs）: (a) `CShaderCommandExecutor::Execute` の頂点・添字のループを、1 回の走査にした（有限判定は、浮動小数点の指数部のビット検査。添字は `Order` へ直接書き、`Expanded = MoveTemp( Order )` で複写しない）。(b) `CDX12ShaderService::DrawShader` が、物体ごとの定数（Deferred は光 64 個分で数 KB）を、1 バイトずつ `TArray` の添字で複写し、`TArray<TArray<uint8>>` を毎回確保していたのを、1 つの作業領域（`ConstantScratch`）へ並べて 1 回で複写するようにした。(c) `GetPipeline` が、描画のたびに、14 個の整数を `printf` で文字列にして鍵を作っていたのを、直前の描画と入力が同じなら前回の答えを返す覚え（`FPipelineInputs`）にした（シェーダーの削除・終了で捨てる）。**Debug の Deferred 5.02 → 3.11 ms（下限）**。
- **3. 文字**（Pixels。描画スレッドの 31% が GDI の `GetGlyphOutlineW`）: 毎フレーム内容が変わる文字列（`Canvas.Get( 64, 64 ) = ( R .., G .. )` のような値の表示）は、文字列全体のキャッシュに当たらず、毎フレーム、全文字を GDI でラスタライズし直していた。`CWindowsGdiText` に、**フォントごと・文字ごとのグリフキャッシュ**（被覆率と送り幅。16384 文字・32 MB まで）を足した。また、OS に描かせる文字が無いとき（標準のなめらかさで、UTF-16 で 2 つの文字が無い）は、`CreateDIBSection` と `GdiFlush` をしない（`NeedsSystemDraw`・`DrawSystemGlyphs`）。**Pixels 4.14 → 2.94 ms**。
- **4. バッファの作成**（Character。描画スレッドの 35% が `CDX12BufferStore::CreateBuffer`。CPU スキニングで毎フレーム変わる頂点を、毎フレーム新しい GPU バッファに作り直し、資源の作成 + 転送 + GPU 完了待ちをしていた）: 転送領域（UPLOAD バッファ）と命令列の使い回しと、完了を待たない提出を、共通のクラス `CDX12CopyStaging`（`Resource/Upload/`）に切り出し、テクスチャの更新（`CDX12TextureUpdater`）に続いて、バッファの作成（`CDX12BufferStore::CreateQueued`。用途なし・16 MB 以下）が使う。登録解除したバッファは、GPU 完了後に預かり、次の作成で、同じ大きさのものを使い回す（64 個・64 MB まで）。**Character 5.12 → 2.95 ms、Camera 4.15 → 3.02 ms**。
- **約束の確認**: `CollectAfterGPUIdle()` は、**GPU が空のときにだけ**呼ぶ（使い回しが、この約束に頼る）。`BufferGeometryContract` は、フレームの途中で呼んでいたので、回収の前に、小さなバッファの読み戻し（キューの完了待ち）を入れた。また、回収した資源の使い回しで「別々の資源」でなくなるため、ピンの数の検査は、小さなバッファの大きさを少しずつ変えるようにした。
- **全サンプルの実測**（Release・`--no-vsync`。間隔 ms。変更前 → 後）: PixelEffects 18.2 → 2.97、Character 5.1 → 2.95、Pixels 5.0 → 2.94、Camera 4.2 → 3.02、RenderTarget 3.2 → 2.97、Island 3.2 → 2.95、Deferred 3.5 → 2.94。ほかのサンプルは、もともと下限（2.94）。Debug は、Deferred 11.3 → 3.1、Island 8.7 → 6.2。
- **検査**: 契約 `BufferGeometryPlatformSelfTest` に、CPU で作る（完了を待たずに積まれる）頂点バッファを、同じフレームの中で「作る → 描く → 解放 → 同じ大きさで作る → 描く」と繰り返し、先に記録した描画が、後から作ったバッファの内容に化けないことを、画素で確かめる検査を足した。`RunBufferGeometryTests.ps1` の DX12 のモードにも、デバッグレイヤー（`--dx12-debug-layer=true`）を足した。変異（Release）: 解放した資源を同じフレームで再利用・コピーの省略・提出した命令列を完了前に戻す（デバッグレイヤーが「アロケーターのリセット」で捉える）の 3 種が検出された。転送後に COMMON へ戻すバリアの省略は、検出できなかった（バッファは、D3D12 の規則で暗黙に COMMON へ戻るため。同期の経路と同じ作りなので、バリアは残す）。
- **残り**: Character の CPU スキニング（`NModelRig::Deform`）、RenderTarget の描画スレッド（1.98 ms）、Island のテッセレーション（形状を毎フレーム CPU で作る）、Camera の 409 タスク。

## 2026-11-23 追記（夜、続き）: スキニングの並列化・転送描画のパイプラインの鍵・画像の新規作成（Debug の全サンプルを測り直した）
- **Debug の全サンプル**（`--no-vsync`。間隔 ms）: 下限（2.94）を超えたのは、Character 8.8・Adventure 8.7・Camera 7.5・PixelEffects 7.1・Island 6.0・World 5.1・Shapes3D 5.1・Platformer3D 4.2・Effects 3.8・RenderTarget 3.8。以降、サンプリングして、上から直した。
- **1. スキニングの並列化**（Character。Debug のゲームスレッドの 43% が `NModelRig::Deform`）: `NModelRig::Deform` に、任意の `IJobSystem*` を足した。頂点が 4096 個を超えるとき、頂点を範囲に分けて、`ParallelForRange` で並列に変形する（各頂点は自分の出力だけを書くので、結果は、ワーカーの数によらず、1 ビットも違わない）。`CStaticModelStore::SetJobSystem` を、`CDX12AssetBackendSubsystem::Initialize` が、`InitializeDependency<IJobSystem>()` で渡す。あわせて、`BuildDeformed` が、形の添字を 1 つずつ足していたのを、まとめて複写するようにした。**Character の Debug 8.76 → 4.36 ms、Release の `open` 2.76 → 1.87 ms**。
- **2. 転送描画のパイプラインの鍵**（Adventure。Debug のゲームスレッドの 34.6% が `CDX12ForwardMeshRenderer::GetPipeline` の `FString::Printf`）: 描画のたびに、18 個の整数を文字列にして鍵を作っていた。入力の値を覚え、直前の描画と同じなら、前回の答えを返す（シェーダー描画の `GetPipeline` と同じ作り）。**Adventure の Debug 8.70 → 6.17 ms、World 5.08 → 3.55 ms、Platformer3D 4.21 → 3.59 ms、Island 5.97 → 5.05 ms**。
- **3. 画像の新規作成**（Camera。描画スレッドの 25% が、毎フレーム新しい文字列の画像を作る `CDX12TextureStore::CreateTextureRGBA8` の、資源の作成 + 完了待ち）: 画像の更新（`CDX12TextureUpdater`）の、完了を待たずに積む作成を、新規作成（読み取り用・段なし）にも使い、解放した画像（`ReleaseTexture`）も、GPU 完了後に、次の作成・更新の使い回しへ預ける。**Camera（Release）の描画スレッド 1.24 → 0.67 ms、`open` 2.35 → 1.76 ms。Pixels の `open` 1.82 → 1.16 ms**。
- **検査**: 契約 `ModelRigContract` に `TestParallelDeform`（9000 頂点の骨組みを、本物のスレッドへ範囲を分ける検査用のジョブシステムで変形し、順番に変形した結果と 1 ビットも違わないこと、全頂点が独立に計算した位置・法線と合うこと、小さなモデルは呼んだスレッドだけで変形すること）。`RenderTargetPlatformSelfTest` の画像の更新の検査に、新規作成 → 描く → 解放 → 同じ大きさで作る → 描く（場所 5・6）を足した。変異（Release）: 範囲の最後の頂点を取りこぼす・解放した画像を同じフレームで再利用する、の 2 種が検出された。
- **残り（Debug）**: Camera・Island・Shapes3D は、形状（球・円錐など）を毎フレーム CPU でテッセレーションする（`CGeometryShapeBuilder`。`MakeVertex`・`cosf`）。形状ごとの結果の使い回しが次の候補。PixelEffects は、ピクセル効果の CPU 計算そのもの。

## 2026-11-23 追記（夜、その 3）: 球・円錐の頂点を 1 回ずつ作る・スレッド間の往復を眠らずに受ける（Debug の Camera 5.9 → 3.0 ms）
- **測り直し**（Debug、`--no-vsync`）: Camera は、間隔 5.89 ms のうち、同期呼び出し（描画スレッドへの往復）の待ちが 1.8 ms（1 フレーム 176 回。1 回約 10 µs。描画スレッドが実際に動くのは 1 回 2 µs ほど）、残りの約 4 ms は、ゲームスレッドの CPU。PixelEffects は、7.0 ms のうち待ちが 1.5 ms（55 回）で、残りは、ピクセル効果の合成そのもの（ゲームスレッドの CPU）。サンプラーは、待ちの多いスレッドで、待ちの割合を大きく見せる（止めて調べるため）ので、割合は、フレームの計測（`caller blocked in sync calls`）で確かめた。
- **1. 球・カプセル・円錐の頂点**（Camera のゲームスレッドの CPU の約 半分が `MakeVertex`・`cosf`・`BuildRounded`）: 球・カプセルは、面（四角形）ごとに 4 頂点を、三角関数つきで作り直していた（隣の面と同じ頂点を、4 回）。円錐も、分割の両端の向きを、隣と重ねて 2 回ずつ作っていた。円周の向きを境目ごとに 1 回、頂点を円ごと・境目ごとに 1 回だけ作って、面から共有する（出力の数も先に数えて、1 回で確保する）。**出力は、1 ビットも変わらない**（旧実装を残した検査用の比較で、乱数の入力（有限でない値・桁あふれ・軸が平行・半径 0・分割数の範囲外を含む）30 万ケース、約 15 億頂点が、Release 相当と Debug 相当の両方で、一致した）。**Camera の Debug 5.89 → 4.80 ms**。
- **2. 眠る前に短く待つ（`NSpinWait`、50 µs）**: 同期呼び出し 1 回の往復は、実行側の仕事が数 µs でも、スレッドを眠らせて起こす（2 回）ぶんが 10 µs ほどかかる。`COrderedTaskQueue::ExecuteOne(bWait)`（描画スレッドが次の仕事を待つ）と `FTaskFence::Wait`（ゲームスレッドが完了を待つ）が、眠る前に、最大 50 µs だけ、ロックなしの写し（`FTaskFenceState::IssuedHint` / `CompletedHint`）を見て待つ。写しは目安だけで、決めるのは、いつも、ロックの下の値（待ちの打ち切り・実行不能・自分の実行列の待ちの判定は、変えていない）。待ち時間 0 の `Wait( 0 )` は、眠らずに待たない。**Debug: Camera 4.80 → 3.04、Shapes3D 4.74 → 3.04、Adventure 6.17 → 5.63、World 3.55 → 3.29、Character 4.36 → 4.10、PixelEffects 6.9 → 6.5 ms。Release の `open`: Camera 1.76 → 1.29、PixelEffects 2.75 → 2.13 ms**（どれも間隔は下限 2.94 ms）。
- **検査**: `ThreadExecutionContract` に、`TestSpinWait`（条件が最初から真なら 1 回で返る・上限を過ぎるまで諦めない・ほかのスレッドが書いた値を受け取る）と、`TestRoundTrips`（結果を待って続けて積む往復を 2 万回、実行側が眠った後の往復を 20 回。起こし忘れ・書いた値の見え方）を足した。全体の `RunAllChecks -Quick` は、Release の `LNK1103`（`CommandThread.obj` のデバッグ情報。ファイルに触れて作り直すと通る既知のもの）を除いて、全部通った。
- **残り**: Island（Debug 4.6 ms。描画スレッドが 1 フレーム約 2 ms 動く）・Adventure（描画スレッド約 3 ms、1 フレーム約 1360 件）は、描画スレッド側の記録の CPU が次の候補。PixelEffects は、ピクセル効果の合成そのもの（Debug の最適化なしのコード）。

## 2026-11-23 追記（夜、その 4）: 登録したバッファの三角形を、共有のメッシュのまま描く・積む描画の入れ物を使い回す（Island の Release 2.06 → 1.15 ms、Debug 4.6 → 2.9 ms）
- **測り直し**（Island、サンプラー）: Release のゲームスレッドの CPU のうち、`FQueuedGraphicsDraw::Copy` と `SubmitPrimitive`（どちらも、約 2 割）が上位で、描画スレッドも、積んだ描画の破棄（`NtFreeVirtualMemory` を含む）と、転送領域への複写（`memcpy`）が上位だった。原因は、**地形（頂点バッファ + インデックスバッファ。約 3.8 万頂点）を、毎フレーム 2 回（影の絵と画面）、添字を解決して頂点を展開（1.8 MB）→ 全頂点の有限検査 → 積む描画へ複写（1.8 MB）→ 転送領域へ複写（1.8 MB）していたこと**。`Mesh3D` は、頂点とインデックスの組を、GPU の共有メッシュとして置き、使い回していたが、`PrimitiveBuffer3D` / `PrimitiveIndexedBuffer3D` は、使っていなかった。
- **1. 登録したバッファの三角形を、共有のメッシュのまま描く**（`CGeometryVertexSubmitter::SubmitCachedMesh`）: `PrimitiveBuffer3D` のうち、**三角形のリスト・インデックスあり・基準頂点なし・添字 512 個以上**のものは、`GetStableMeshCacheIdentity` で得た鍵と版で、`Mesh3D` と同じ共有メッシュの経路（`DrawMeshForward`、メッシュを置かない転送ではない方）へ渡す。登録のときに、全頂点の有限を検査済みなので、描くたびの検査は要らない。**描けなかったとき（画像が使えない・GPU が受け取らない・添字が範囲外・頂点が 65536 個を超える）は、何も描かずに戻り、これまでと同じ展開の経路で描く**（結果は同じ）。512 個未満は、頂点を展開して送るほうが、同じか速いので、これまでどおり（Shapes3D の木 1 本は、約 100 頂点）。
- **2. 同じ版を 8 回描いてから、共有メッシュへ置く**（`GetStableMeshCacheIdentity`）: 描くたびに頂点を書き換えるバッファ（Shapes3D の池の水面）を共有メッシュへ置くと、毎フレーム、GPU のバッファを作り直すことになり、これまでより遅い（Shapes3D 1.29 → 1.51 ms を実測）。組ごとに、同じ版を描いた回数を数え、8 回を超えてから使う。毎フレーム書き換えるものは、いつまでも、これまでの経路。書き換えない、地形・木のような静的なものは、数フレームで切り替わる。`IGeometryBufferSource` に追加し、既定は false（`CDX12AssetBackendSubsystem` は、共通の所有者へ転送する）。
- **3. 版を、バッファごとにする**: `CGeometryBufferStore` の版は、書き込みのたびに、全メッシュで 1 つ増える、全体の通し番号だった（どれか 1 つへ書くと、全部の共有メッシュを置き直す）。頂点バッファ・インデックスバッファごとに、最後に書いたときの通し番号を持ち、組の版は、その大きいほう（どちらかへ書くと、必ず変わる）にした。池の水面を毎フレーム書いても、木のメッシュは置き直さない。
- **4. 積む描画の入れ物を使い回す**（`FQueuedGraphicsDraw`）: 積む描画は、頂点・添字・定数・画像・バッファの配列を、別々の確保で持ち（1 回に 4〜6 回）、確保するゲームスレッドと、解放する描画スレッドが別で、解放のたびに、ヒープが大きなブロックを OS へ返していた。**1 つの入れ物（`FQueuedDrawStorage`）の 1 つの領域へ、全部の配列を並べて置き、使い終わった入れ物は、置き場（上限 1024 個。64 KB を超えた領域は手放す）へ返して、次の描画で使い回す**。持つのは、入れ物へのポインターだけ（8 バイト）なので、積む仕事（`TCallable`、24 バイトまでは、中に置く）も、確保しない。実行のときの定数の見え方は、8 個までスタックへ置く。置き場は、プロセスの終わりに、先に消えても、あとから返された入れ物を、そのまま解放する（`bPoolAlive`）。
- **5. そのほか**: `Cube3D`・`Line3D` などの頂点配列、`SubmitPrimitive` の帯・扇の展開は、足しながら広げず、先に数えて 1 回で確保する。`BuildCone` は、`AddUninitialized` で、1 回で確保して、直接書く（`Add` は、頂点ごとに、容量の確かめと、再確保が入る）。出力は同じ。
- **実測**（Release の `open`、ゲームスレッドの 1 フレーム）: **Island 2.06 → 1.15 ms**。そのほか（Camera 1.30、Shapes3D 1.29、Deferred 1.25、Adventure 2.15、World 1.49、Character 1.71、PixelEffects 2.60、Village 1.57）は、変わらない。Debug（`--no-vsync`、間隔）: **Island 4.6 → 2.94（下限）、Adventure 5.63 → 4.66、World 3.29 → 2.95**、Camera 3.02・Shapes3D 3.03・Character 4.14 は、変わらない。
- **検査**: `RenderThreadContract` に `TestQueuedDrawStorageReuse` を足した（形の違う 7 種類 — 頂点 6〜6000 個（96 KB で、取っておく上限を超える）・添字あり／なし・定数 0〜10 個（スタックの上限を超える）・画像 0〜2 枚 — の描画を、実行を止めて溜めてから流す、走らせたまま積む、の 2 通りで 8 フレーム、約 1000 回。実行時点の頂点・添字・定数・画像の要約が、積んだときと一致するか。積んだあとの元データは壊す）。

## 2026-11-23 追記（夜、その 5）: モデルのモーフ（形状。`SetModelShapeRate` / `GetModelShapeRate`）を DX12 で動かす
- **ロードマップの順（R5）**: 互換台帳で R5 に Missing として残っていたのは、この 2 つだけだった（`SetModelShapeRate` / `GetModelShapeRate`）。DxLib は、PMX の**頂点モーフだけ**を形状にする（Faputa は、モーフ 55 個のうち、頂点 47 個。材質 7 個・骨 1 個は形状にならない）。形状の番号と名前は、ファイルの並びのまま、DX12 も同じにした（47 個の名前と順番が、DxLib の `MV1GetShapeName` と一致）。
- **取り込み**（`PmxImporter`）: 骨の次のモーフの節を読み、頂点のモーフを `FImportedShape`（名前と、メッシュごとの「頂点の番号と位置のずれ」）にする。ほかの種類（グループ・骨・UV・材質、2.1 のフリップ・インパルス）は、読み飛ばす（番号の大きさ `MorphIndexSize` / `RigidIndexSize` も、検査する）。壊れた節（頂点の番号が範囲の外・知らない種類・途中で終わる）は、取り込みの失敗。`ConvertToLeftHanded` は、右手系から変換するとき、位置のずれの Z も反転する。
- **骨組みと変形**（`ModelRig`）: `FModelRig::Shapes`（疎なずれ）、`FModelPose::ShapeRate`（個体ごとの割合）。`NModelRig::EvaluateShapes` が、割合が 0 でない形状に触られるメッシュだけ、基準の位置へ「割合 × ずれ」を足した位置を作り（形状の番号の順。同じ頂点を 2 つの形状が動かすと、足し合わせる）、`NModelRig::Deform` が、その位置から骨で変形する。**形状は骨の変形の前に足す**（形状で動いた頂点が、骨と一緒に動く）。法線は基準のまま（PMX の頂点モーフは、位置のずれだけを持つ。DxLib が法線も変えるかは、確かめていない。サンプルは光なしで描くので、画像には出ない）。
- **ストア**（`CStaticModelStore`）: `GetShapeRate` / `SetShapeRate`。**同じ割合を設定し直しても、ポーズの版を上げない**（毎フレーム同じ値を設定しても、頂点を作り直さない・GPU のメッシュを置き直さない）。複製は、割合を引き継ぎ、あとからは別々。骨組みの無いモデル・範囲の外の番号・NaN は false（値は変えない）。
- **割合の範囲は、DxLib に合わせた**: 実測（Character サンプルを、DxLib と DX12 で、割合 -1・0.5・1・1.5・2・4・100 にして、変化した画素の範囲を比べた）で、DxLib は、**負の割合を 0 にし、1 を超える割合は、位置のずれを延ばして足す**（上限なし。100 では、形が画面いっぱいに壊れる）。DX12 も同じ（負は 0、1 超は延長）にして、安全のために、**上限は 100**（`CStaticModelStore::MaxShapeRate`。非有限の頂点を作らない）。
- **実素材での一致**（Character サンプルに、表情を足した: まばたきと、にこり。時刻で動かす。`--character-expression=<0 から 1>` で固定できる）: DxLib と DX12 で、「表情なし」と「表情あり」の画像の差（変化した画素）の範囲が、重なる。割合 1: 516 / 511 画素、重なり 509、**IoU 0.983**。割合 0.5: 0.963、1.5: 0.959、2: 0.964、4: 0.915、-1: 変化なし（両方）。骨の違う時刻 2.3 秒: 0.974、4.7 秒: 0.958。割合 0.5 で表情を付けても、DxLib との全体の差の画素数は増えない（6430 → 6369）。
- **検査**: `ModelRigContract`（Release / Debug とも 211 項目）に、PMX の取り込み（頂点のモーフだけが形状になる・並び・位置のずれ・2.1 のフリップ／インパルスを読み飛ばす・壊れたモーフの拒否）と、形状（割合に比例・クランプ・NaN・2 つの形状の足し合わせ・骨の変形と合わせる・同じ割合の再設定で版が変わらない・複製・スキンの無いメッシュ・0 に戻すと共有の形に戻る・壊れた形状の拒否・右手系の変換）を足した。**変異で確かめた**: 割合を無視する変更と、剛体のメッシュで変形を飛ばす変更を入れると、期待した 3 項目だけが失敗した。
- **未対応（残り）**: FBX のブレンドシェイプ（`bHasBlendShapes` の FBX は、これまでどおり、骨組みとして断る）、PMX のグループ・骨・UV・材質のモーフ（DxLib も形状にしない）。形状の動きに合わせた、法線の再計算はしない（DxLib が法線を変えるかは、光ありの画像で、確かめていない）。

## 2026-11-24 追記: モデルのスキニングを GPU へ（R5。Forward の `Draw.Model`。第 1 段）
- **なぜ**: Character（PMX の Faputa）のゲームスレッドの約 70% が、頂点のデータの移動だった（CPU で毎フレーム全頂点を変形し、GPU のメッシュを置き直す）。頂点は変形の前の姿で 1 回だけ置き、変形は頂点シェーダーに任せる。骨が動いても、頂点のバッファは作り直さない（メッシュの版は、骨の動きでは上がらない）。
- **GPU へ渡すもの**: ① 変形の前の頂点（共有のメッシュ。鍵は、リソースごと `(3<<62)|(Resource.Id<<1)`、個体ごと `(3<<62)|(Handle<<1)|1`）、② 頂点ごとの骨と重み（`FStaticModelSkinVertex` 24 バイト = 骨 4 つ（16 ビット）+ 重み 4 つ。構造化バッファ `t2`。頂点の入力は float32 しか持てないので、整数の骨の番号は入力の並びに入れず、`SV_VertexID` で読む）、③ 骨の行列（描画ごとの一時的な定数 `b1`。`float4 g_Bones[3 * 256]` = 12288 バイト。行列 1 つ = 3 つの float4（列 0〜2）。`x = dot(float4(p, 1), col0)`、行ベクトルの規約）。骨の行列は、メッシュごとに「クラスターごとの行列（`ClusterOffset * Globals[骨]`）+ メッシュの節（ノード）の行列 1 つ」。
- **パイプライン**: 頂点シェーダーは `ForwardMesh.hlsl` に `#ifdef SKINNED`（`ForwardVS` / `ForwardDepthVS`。`D3DCompile` のマクロで 2 種類ずつ）。スキニングの有無で、パイプラインの鍵が分かれる（`NumPipelineInputs` 19）。枠の並びは、定数が先（個体 b0 → 光 b6（深度だけの描画は無し）→ 骨 b1）、そのあとに登録したバッファ（`t2`）。宣言した枠は、シェーダーがすべて使う。定数は、反射した最小サイズ以上を渡す（骨の行列は、常に 256 個ぶんに、0 で埋めて渡す）。
- **ストア**（`CStaticModelStore::GetStaticModelSkinnedDrawView`）: 骨組みのある個体だけ。次の個体は false（呼び側が、これまでの CPU で変形した頂点で描く）: 頂点に骨の影響が 5 つ以上、骨の行列が 256 個を超えるメッシュ、材質の色を上書きした個体（頂点の色を作り直すため）。重みは、合計 1 に正規化する（`Deform` と同じく、合計で割る）。何も影響しない頂点は、メッシュの節の行列に付ける。初期状態（形状・非表示なし）の個体は、同じリソースのメッシュを共有する（`Resource.DefaultSkinGeometry`。大量の同じモデルが、1 つの GPU メッシュで済む）。形状の割合が変わると、メッシュだけ作り直す（`ShapeVersion` / `GeometryVersion`）。骨だけが動くときは、行列だけを毎フレーム渡す。
- **実行側**（`CGeometryModelCommands::DrawModel`）: Forward が使えるとき、まず GPU スキニングのビューを頼む（`DrawSkinnedView`）。範囲ごとに GPU へ渡し、GPU が受け取らなかった範囲から先は、変形済みのビュー（`GetStaticModelDrawView`）で、CPU の経路が描く（同じ範囲を 2 回描かない）。骨の行列が有限でない・範囲が不正なら、何も描かない（誤ったポーズに落とさない）。影の絵（深度だけ）も、同じ経路。
- **まだ CPU で変形するもの（第 2 段）**: 場面の描画の並び・スナップショット（`FModelPoseSnapshot`）・Deferred の G-buffer。`--no-gpu-forward`。65,536 頂点を超えるメッシュ。
- **確認**: Character を、GPU スキニングと `--no-gpu-forward`（CPU の変形）で、同じ時刻に撮った画像は、差が 6/255 を超える画素が 0（Release / Debug）。Character の間隔と `open`（描画命令を開く時間）: Release は `open` 1.71 → 0.54 ms、間隔 3.12 ms（下限）。Debug は間隔 3.75〜4.14 → 3.12 ms（下限）、`open` 1.71 ms。`--no-gpu-forward` の CPU の経路は、間隔 10.2 ms（Release）/ 33.9 ms（Debug）で、比較の基準だけに使う。
- **検査**: `ModelRigContract`（Release / Debug とも 229 項目）に `TestGpuSkin`（シェーダーと同じ式を CPU で行い、`Deform` と頂点ごとに一致: 基準の姿・骨を動かした姿・アニメーション中・形状つき。骨が動いても版が変わらない・非表示・個体間の共有・材質の色の上書き / 骨 5 つ以上 / 未知の個体で false）。`ForwardMeshContract`（162 項目）に `TestSkinnedRenderer`（3 つのバッファ・定数 3 つの並びと大きさ・パイプラインの枠・骨の行列だけが変わるときは置き直さない・版が変わると 3 つとも置き直す・範囲外の骨の番号 / 有限でない重みと行列 / 骨が 0 個または 256 個より多い / 一時的な描画は断って何も置かない・解放）と `TestSkinnedForward`（GPU が全範囲を描くと変形済みの頂点を頼まない・断った個体・範囲の不正・有限でない骨・途中で GPU が断ると、残りを CPU が描く（2 回描かない）・影の絵・シェーダーの実行先が無いと頼まない）。変異テスト（1 件ごとにライブラリを作り直して、検査が落ちることを確認。契約検査は、作ってあるライブラリにリンクするので、ライブラリを作り直さないと、変異が検査に届かない）: 12 件（重みの正規化を外す・クラスター行列の順序・行列の転置・メッシュの節の行列・骨番号の範囲・光の定数の抜け・スキニング用バッファの解放漏れ・保持バイト数・再利用の条件・CPU への引き継ぎで全範囲を描き直す・変形済みの頂点を常に取る・有限でない骨の行列）すべて検査が落ちる。最初は 3 件（重みの正規化・節の行列・再利用の条件）が生き残ったので、検査を足した（重みの合計が 1 でない頂点、骨の影響が無い小物のメッシュ、同じ鍵と版で骨の数やスキニングの有無が変わる描画）。`ModelRigContract` は 233 項目、`ForwardMeshContract` は 164 項目（Release / Debug）。
- **検査が見つけた不具合**: 骨の影響が無いメッシュ（FBX の小物など）で、GPU へ渡す「変形前の頂点」が、ビルダーが作った頂点（節の行列が、すでにかかっている）だったため、GPU で節の行列が二重にかかった。`RestVertices` を、骨組みの元の位置と法線（`Deform` と同じ入力）から作るように直した（`CStaticModelStore::Create`）。全頂点に骨がある PMX の Character では、元の位置と基準の姿が一致するので、表に出ていなかった。
- **互換台帳**: `API.IStaticModelSource.GetStaticModelSkinnedDrawView`（Implemented, R5）を足し、`Draw.Model3D` の注記を更新した。`DX12_KNOWN_GAPS.md` のアニメーションつきモデルの行も更新した。
- **次**: 第 2 段（スナップショット・場面の描画の並び・Deferred の G-buffer も GPU でスキニング）。そのあと、R5 の残り（FBX のブレンドシェイプ、PMX の頂点以外のモーフ）。

## 2026-11-24 追記（続き）: 固定した姿勢を GPU スキニングのまま保持する・文字の上限で落とさない
- **全体チェック**（`RunAllChecks.ps1 -SkipBuild -Quick`）: SDL の差し替え・GPU スキニング（第 1 段）の入ったあとで、**77 ステップすべて通った**（約 55 分。変異テスト・Debug / Release の契約・サンプル画像）。
- **固定した姿勢（`FModelPoseSnapshot`）**: GPU でスキニングできる個体は、変形済みの頂点のコピーではなく、基準の頂点（共有）・骨と重み（共有）・骨の行列（その姿勢のぶん。最大 12 KB）を保持する（`Capture` が、`GetStaticModelSkinnedDrawView` を先に頼み、断られたら、これまでの変形済みのビュー）。元の個体を削除しても、ビューが持つ所有（`VertexOwner` が資源を、`SkinOwner` が骨の行列を保持）で、そのまま描ける。
- **描画**（`CGeometryModelCommands::DrawModelView`）: ビューに `SkinVertices` があれば `DrawSkinnedView( View, -1, ... )`。GPU の経路（Forward）が使えれば、骨の行列つきで GPU が描く。GPU が使えない（実行先が無い・`--no-gpu-forward`・65536 頂点超・GPU が途中で断る）ときは、**ビュー自身の骨と重みから、CPU で変形して**（`CGeometryModelCommands::SkinViewOnCpu`。シェーダーと同じ式、重みが 0 の枠は飛ばし、法線は正規化）、続きを CPU の経路が描く（同じ範囲を 2 回描かない）。個体を引ける呼び出し（`Handle >= 0`。`Draw.Model` の経路）は、これまでどおり、個体の変形済みの頂点で続きを描く。
- **Deferred の G-buffer**: 固定モデルは後続の R9 で接続した。骨で変形するモデルを G-buffer へ描くときは、`SKINNED=1` の頂点シェーダーを使う。第 2 段は、これで完了とする。
- **検査**: `ModelRigContract`（246 項目）: `TestPoseSnapshot` を、骨と重みのビューを貸さない源と、貸す源の両方で実行（アニメーションの途中で捕捉 → 個体を動かして削除 → 保存した姿勢で再生した頂点が、捕捉したときの頂点と一致・不透明度の保持・所有元の違う源は拒否・Null の実行側が受ける）。`SkinViewOnCpu` が、変形済みのビュー（`Deform`）と、位置・法線・色・UV の全頂点で一致（骨を動かした姿）。`ForwardMeshContract`（176 項目）: 固定した GPU スキニングの姿勢を、GPU が全範囲描く（個体も変形済みの頂点も頼まない）／途中で GPU が断ると、残りをビューから CPU が描く（2 回描かない・個体を引かない）／GPU の経路が無いと CPU が描く。変異テスト（ライブラリを作り直して試す）: `SkinViewOnCpu` の重み・行の取り違え・法線の正規化・移動の欠け、固定した姿勢でスキニングしない分岐、スナップショットが骨と重みを持たない、CPU の引き継ぎで全範囲を描き直す、の 7 件を検出。最初、「スキニングしない分岐」が生き残ったので、基準の姿ではなく、アニメーションの途中で捕捉するようにした。
- **文字の上限で、アプリが終了しない**（`CGeometryCanvas2D`。`Text` / `TextFont`）: 1 フレームに新しく画像にできる文字列は 512 個・合計 32 MiB まで。**超えたら、フレームを失敗にして（アプリが終了していた）、ではなく、そのフレームは描かずに飛ばす**。作った画像は、キャッシュに残るので、同じ文字列を描き続ければ、次のフレームで続きを作る（600 個の新しい文字列は、2 フレームで全部出る）。飛ばした数を、120 フレームに 1 回、`LogRender` の警告に出す。検査（`ForwardMeshContract` の `TestTextLimits`、偽の画像の所有先とラスタライザー）: 600 個で 512 個を描いてフレームは成功／次のフレームで 600 個全部／`TextFont` も同じ／4 MiB の画像は 8 個まで（32 MiB の上限）で成功。変異（上限を失敗に戻す・バイトの上限を失敗に戻す・数の境目を 1 つずらす）の 3 件を検出。`DX12_KNOWN_GAPS.md` の「文字の数の上限」を更新した。
- **次**: R5 の残り（FBX のブレンドシェイプは、DxLib の形状の番号の付け方が分からず、手がかりになる実素材も無いので、保留）。

## 2026-11-24 追記（続き 2）: 描画の内容が失敗したフレームで、アプリを終了させない
- **問題**: `CDX12PlatformSubsystem::EndFrame` は、ゲームの描画命令・描画の実行・UI のどれか 1 つでも失敗すると、`DX12 frame dropped` の警告のあと、そのフレームを提出せずに、表示の失敗（`DX12 present failed`）と同じ扱いで、**アプリを終了していた**（`bExit = true`）。内容の失敗（画像を作れない・入力が不正）と、デバイスの失敗（提出・表示）を、区別していなかった。DxLib は、描画の問題でアプリを終了しない。
- **変更**: 内容の失敗は、**記録した命令を提出して（資源の予約を確定し、記述子・画像の寿命は、通常のフレームと同じ）、表示だけをしない**（`CDX12Device::DiscardPendingPresent`。前の絵が残る。戻す色の遷移は、提出した命令の中で済んでいるので、次のフレームは、そのまま始まる）。連続して 120 フレーム失敗したときだけ、`DX12 frames keep failing` のエラーを出して終了する（一時的な超過ではなく、描画の誤り）。提出・表示の失敗は、これまでどおり、すぐ終了。以前は、提出しないフレームが、コマンドリストを開いたまま（`bRecording`）にして、次のフレームを始められなかった（そのため、終了するしかなかった）。
- **故障の注入**（検査用）: `--dx12-drop-frame=<番号>`（そのフレームだけ）・`--dx12-drop-frames-from=<番号>`（そのフレームから先）・`--dx12-drop-frame-every=<N>`（N フレームに 1 回）。フレームの番号は `--capture-frame` と同じ。ログに `(injected for a test)` と付く。
- **確認**: デバッグレイヤーを有効にして、Hello・RenderTarget（フレームの途中で命令列を区切る）・PostEffects（MRT）・Deferred・Shadows・Character で、5 フレーム目を落としても、続きを描き、30 フレーム目を撮れる（エラー 0）。Release・Debug の両方。`RunDX12SampleImageTests.ps1`（139 項目）に、1 フレームだけ落とす 4 サンプル・落とし続けて理由つきで終了する・飛び飛びの失敗（2 フレームに 1 回を 300 フレーム）が積み重なって終了にならない、の検査を足した。変異（Samples を作り直す）: 表示待ちから外さない（次のフレームが始まらない）・連続の上限が効かない・1 回で終了（以前の動き）・連続の数を戻さない、の 4 件を検出（最後の 1 件は、最初に生き残ったので、飛び飛びの失敗の検査を足した）。
- **残り**: 確認したのは、上の 6 サンプルだけ（ほかのサンプルは、全体の検査で、落としたフレームの無い経路だけを通る）。外部窓（ImGui の別窓）の描画は、別の経路（`Viewports.Render`）で、この変更の対象ではない。

## 2026-11-24 追記（続き 3）: 登録した共有メッシュの頂点・添字の上限を引き上げる（65,536 → 1,048,576 頂点）
- **問題**: 頂点が 65,536 個（添字が 196,608 個）を超える、登録したバッファのメッシュは、**GPU でも CPU でも拒否され、描かれなかった**（フォールバックが効かない）。実測（Island の地形を、マス数 256 = 頂点 66,049・添字 393,216 にした）: `Draw command ... rejected` の警告が出て、地形が丸ごと消える。MMD 系の PMX は 7 万頂点前後が普通なので、実際のモデルで、GPU スキニングの効果が出ない恐れもあった。
- **原因**: 同じ値が、4 つの層に別々に書かれていた（命令を積む門 `AsyncDrawGate.cpp`、DX12 の描画部品 `DX12GraphicsPipelineDrawer.cpp`、Forward の描画部品 `DX12ForwardMeshRenderer.cpp`、実行側の `CanDrawForward` と `GeometryShapeCommands.cpp`）。
- **変更**: `Library/Core/Render/GraphicsPipelineDraw.h` の **`NGraphicsPipelineLimits`**（`MaxTransientVertices` 65536 / `MaxTransientIndices` 196608 / `MaxRegisteredVertices` `1 << 20` / `MaxRegisteredIndices` `6 << 20`）へ、値を 1 か所にまとめた。登録しない描画（毎回、転送領域へ複写）は、小さいまま。登録した描画は、GPU のバッファ 1 つの上限（64 MiB）に収まる大きさ（頂点 48 バイトで 48 MiB・添字 4 バイトで 24 MiB）。`PrimitiveBuffer3D` の実行側は、GPU の共有メッシュの候補（三角形のリスト・添字つき・基準頂点なし・512 個以上）の 1 回の数の上限を、大きくした。
- **CPU の経路（保険）**: 共有メッシュで描けなかった大きな三角形のリストは、頂点の上限以内の塊（65535 = 3 の倍数）へ分けて描く（以前は、拒否）。24 倍遅い（Island の 66k 頂点の地形で、74.6 ms 対 3.12 ms）ので、**1 度だけ警告を出す**（`The DX12 backend does not support: A registered mesh of more than 65536 indices on the GPU shared-mesh path`）。三角形のリスト以外は、65536 を超えると、これまでどおり拒否。
- **実機の確認**: マス数 256 の Island が、地形つきで描かれる（Release・Debug。D3D12 のデバッグレイヤーのエラー 0）。GPU の経路は、Release の間隔 3.12 ms（下限）、`open` 0.90 ms。自動の検査として、Island サンプルに `--island-cells=<N>`（16〜1024。既定 80）を足し、`RunDX12SampleImageTests.ps1`（141 項目）が、256 マスで、地形の緑の画素・「未対応」の警告が無いこと・落としたフレームとデバッグレイヤーのエラーが無いことを確かめる。
- **検査**: `ForwardMeshContract`（193 項目）: 登録するメッシュの 65537 頂点・ちょうど上限・上限 + 1、添字の上限・上限 + 3、登録しない描画の 65537 頂点拒否・65536 受理・196608 / 196611 添字、実行側（65537 頂点のモデルが GPU へ・上限を超えると送らない）、`TestLargePrimitiveBuffer`（70000 頂点・210000 添字。最初は 65535 頂点の塊 3 つと残り・繰り返すと 1 つの共有メッシュ・GPU が無いと CPU で 4 つの塊・GPU が受け取らないと警告 1 回・三角形の帯は拒否）。`RenderThreadContract`（113 項目）: 門の登録した描画（70000 頂点・210000 添字を受け付ける・上限を超えると同期）、登録しない描画の境目。変異テスト 12 件（各層の上限を戻す・登録しない上限を上げる・塊の大きさ 65536・塊に分けない、など）、**全件検出**。
- **落とし穴**: フォールバック（塊に分ける CPU の経路）が、よくできていて、GPU の共有メッシュの上限を戻しても、**黙って代わりに描いてしまい**、実機の検査が反応しなかった。そこで、遅い経路に落ちたとき、1 度だけ警告を出し、検査が、その警告を見る。
- **残り**: 骨の行列の定数が、骨の数によらず 12 KB（256 個ぶん）で、描画ごとに送られる（群衆では、転送が重い）。DxLib の経路（`Library/Platform/DxLib`）の大きなメッシュの扱いは、確かめていない。

## 2026-11-24 追記（続き 4）: 群衆を測って直す（骨つきのキャラクターが、142 体 → 約 1300 体まで、GPU の経路で描ける）
- **道具**: Character サンプルに `--character-copies=<N>`（同じモデルを、基準の姿のまま、N 体。1〜2000）。`--dx12-frame-timings` と、サンプリング・プロファイラ（`sample_run.ps1` / `sampler.exe`）で測った。以降、Faputa（骨 79 個・頂点 50,243・範囲 7 つ）の Release の `open`（ゲームスレッドの CPU）。
- **1. 描画ごとの、メッシュ全体の添字の検査**（`CDX12ForwardMeshRenderer::Draw`）: ゲームスレッドの 84% が、`Draw` 自身の中のループだった。**描画のたびに、置いてあるメッシュの全部の添字（24 万個）を検査し直していた**。置くとき（`AcquireMesh`）だけへ移した（登録しない描画は、毎回中身が違うので、毎回）。**1 体 0.55 → 0.22 ms、50 体 18.3 → 1.69 ms、200 体 46 → 3.96 ms**。単体のキャラクターも、速くなった。
- **2. 個体数の上限 128**（`CStaticModelStore::Create` / `Duplicate`）: 同じモデルの個体が 128 体までしか作れなかった。`CStaticModelStore::MaxInstances = 4096`（個体は形状と画像を共有する）。
- **3. 拒否のログ**: GPU の経路が描画を拒否するたびに警告を 1 行出していた（1 フレーム 1674 行）。1 度だけ（`NBackendSupport::ReportUnsupported`）。
- **4. 1 フレームの描画回数の上限 1024**（`NGraphicsPipelineLimits::MaxDrawsPerFrame`）: DX12 の描画部品と、命令を積む門の両方が、カスタムグラフィックスパイプラインの描画を 1 フレーム 1024 回（門は 1000 回）に制限していた。**1 フレームに 1024 個を超える描画があるシーンは、すべて、GPU の経路から、遅い CPU の経路へ落ちた**（Faputa は 142 体で。200 体で `open` 194 ms、400 体で 714 ms）。上限は、防御用で、描画ごとの領域は取らない。16384 へ（門は 24 回少なく。実際の制約は、転送領域の予算）。
- **5. 骨の行列の定数の段階分け**: 次の制約は、1 フレームの転送領域の予算（門 40 MiB・DX12 64 MiB）。骨の行列の定数が、骨の数によらず 12 KB で、範囲ごとに複写されていた。骨の数を 32 個ずつの段階（`SkinBoneTierSize`。8 段階）に切り上げた大きさで渡す（Faputa は 79 → 96 個ぶん = 4.5 KB）。段階ごとに別の頂点シェーダー（HLSL の `MAX_SKIN_BONES`）= 別のパイプライン。シェーダーは、初めて使うときに、使う分だけ作る。**群衆の上限: 142 体 → 約 1300 体**。
- **実測**（Release・Faputa 7 範囲・基準の姿。体数: `open` / 間隔）: 1: 0.22 ms。200: 6.1 / 14.9 ms。400: 12.2 / 29.4 ms。1000: 35.5 / 76.6 ms（警告 0）。1500: 64 MiB の予算を超えて、また崖（350 ms）。1 体あたりの CPU は、約 30 µs（7 回の描画 = 約 4.3 µs / 回）。GPU は、1 体あたり約 40 µs（5 万頂点のスキニング）で、約 400 体から、GPU が支配的。
- **検査**: `ForwardMeshContract`（213 項目）: 段階の計算・骨の数ごとの定数の大きさ・同じ段階はパイプラインを共有・先頭に行列で残りは 0・前の描画の残りが混ざらない・置いてあるメッシュを描くとき、全体の添字を検査し直さない（300 万個の添字を 2000 回描いて 1 秒未満）。`ModelRigContract`（251 項目）: 個体数 4096。`RunDX12SampleImageTests.ps1`（143 項目）: Faputa があるとき、Character を 300 体（2100 回の描画）で、警告・落としたフレーム・デバッグレイヤーのエラーが無い。変異テスト 9 件（毎回調べ直す・段階の切り捨て・最大の大きさ・末尾を埋めない・1 つのパイプライン・描画回数を 1024 に戻す、など）、すべて検出。
- **残り・次**: ①初めて骨つきの描画をするときの、シェーダーを作る時間（約 440 ms。1 度だけ）: シェーダーの保存（R9 の shader / PSO キャッシュ）で消せる。②**1500 体を超える群衆**: 転送領域の予算が上限。1 体の 7 回の描画が、同じ個体の定数（個体・光・骨の行列。約 6.9 KB）を、毎回複写している。描画部品の側で、同じ内容の定数の複写を除く設計（1 フレームの定数を 1 度だけ上げて、描画から参照する）が要る。インスタンシング・VAT（R9）と一緒に設計する。③GPU 側: 大量のスキニングの頂点は、GPU が支配的（400 体以上）。距離による簡略化（LOD）や、視野外の除外（R9）が効く。

## 静的モデルの階層鏡映と面の向き（2026-11-15）

- `FStaticModelBuilder` はフレーム階層を頂点へ焼き込むが、負の行列式を持つ変換では三角形の表裏だけが反転し、逆転置で求めた法線と逆を向いていた。親を含む線形変換の行列式をfloat64で求め、鏡映の場合のみ各三角形の後ろ2頂点を入れ替える。UV・頂点色は頂点と共に移動し、三角形・材質範囲の順序は保持する。非有限・特異な変換は理由を返し、出力を保持する。
- これは取り込み時の静的フレームに限る。描画時のモデル個体の負の拡大や、スキン・モーフ・R2全体の完成を意味しない。[Unreal Engineの座標系](https://dev.epicgames.com/documentation/en-us/unreal-engine/coordinate-space-terminology?application_version=4.27)と[Microsoftのカリング説明](https://learn.microsoft.com/en-us/windows/win32/direct3d9/culling-state)を参照。
- 検査側[9d9c183](https://github.com/mynameisGaku/framework-test/commit/9d9c1839b768d64b4c222c882ada24f239fbfaf7)は、親子それぞれの負の拡大・二重鏡映・回転と非一様拡大・正負混在・材質範囲とUV・特異行列・FBX取り込みを検査する。独立した同一検査では修正前に19条件中6失敗し、修正後は追加した混在を含む21条件がDebug／Releaseで成功。続く[f482f34](https://github.com/mynameisGaku/framework-test/commit/f482f3435c187d91b286ef78cc06df79f5744571)では各三角形の材質色も検査する。
- 同じ検査側のGraphicsPipelineは、モデルの通常・鏡映三角形に表面／裏面除去を適用し、GPUから画素を読み戻す。修正前の既定GPUは対応する条件で失敗し、修正後はDebug／Releaseの既定GPU・WARP各110条件、CPU各3条件が成功。SDKデバッグ層は有効。独立コピーでライブラリとprojectを両構成ビルドし、アセット検査は最終的にDebug（ワーカー0）9989条件・4省略、Release（ワーカー4）9986条件・4省略が成功した。全ソリューション・全サンプルや実モデルの全画素比較は今回の検査範囲に含まない。
- Debugアセット検査は最初の2回、`text-input-real` で6件のイベントの並びと編集結果（期待`ba`、実際`b`）が不一致になった。修正前のモデル実装では成功し、その後、診断を外した最終版でも成功したため、原因とモデル変更との関係は未確定。入力実装はShiftの状態を参照するが、その影響と断定していない。比較ログは検証コピーの `Saved/StaticModelMirror-20261115/` に保持する。書式監査は1831ファイル、互換台帳は488項目が成功。
- Claude側は確認時点でローカル `Dx12` の `d057f7e`、描画・ライティングに未コミット変更がある。今回そのファイルは変更していない。後の統合では静的形状の表裏と描画時の法線・カリング処理が重複しないか確認する。

## 2026-11-24: 鏡映モデル修正の統合

- backend-dx12 の 6ebe9e0 と検査側 9d9c183・f482f34 を Dx12 に統合した。スキン付きメッシュの変換を維持し、静的な小物は親を含む行列式で頂点順を補正する。
- Debug / Release でライブラリのビルドとモデル契約 251 項目が成功。鏡映親を持つ骨の重みのない小物を CPU 変形と GPU スキニング相当の計算で比較した。グラフィックスの独立検査は両構成の実 GPU / WARP 各 110 項目が成功。書式と互換台帳 534 項目、DX12 の役割 76 型も確認した。
- 全体 77 ステップ、実モデルの GPU スキニング画像比較、アプリ全体の Debug / Release ビルドは、この統合後には未実行。

## 2026-11-24: 鏡映モデル統合後のサンプル検証

- Debug / Release の Samples をビルドし、DX12 のサンプル画像検査が両構成で 143 項目ずつ成功した。Faputa の GPU と CPU の Forward 比較、および 300 体の描画検査を含む。
- この比較は DX12 内の二つの経路を比べたもの。GPU スキニングと DxLib の画像比較、および統合後の全体 77 ステップは未実行。

## 2026-11-24: GPU スキニングと DxLib の画像比較

- Character の Faputa を 1.0 秒と 2.3 秒、表情 0.5 で固定し、DX12 の GPU 経路と DxLib を撮影する検査を追加した。文字を除いたモデル領域で、輪郭の重なりが 97% 以上、共通領域の各画素の最大色差の平均が 8 以下であることを確認する。モデルがない環境ではこの比較を省く。
- Debug / Release の DX12 サンプル画像検査は、それぞれ 147 項目すべて成功。個別の Release 撮影では輪郭の重なりが約 99.8%、最大色差の平均は約 3.9 だった。モデルや姿勢全般を網羅する検査ではない。

## 2026-11-24: 65536 頂点を超えるモデルの DxLib 描画

- 検査時に 66049 頂点・262144 三角形の両面の平面 OBJ と、同じ形の 4 頂点モデルを作る。StaticModel サンプルの不透明・半透明の 2 個体を、DX12 と DxLib それぞれで描き、同一バックエンドの大小モデルの画素と表示範囲を比べる。
- Debug / Release のサンプル画像検査は各 151 項目が成功。個別の Release 撮影では、小モデルとの対象領域の差は DxLib で 0 画素、DX12 で 3 画素（各成分 3 を超える差）。単純な静的 OBJ に対する検査で、7 万頂点以上の実素材のスキニングを検証したものではない。

## 2026-11-24: 材質効果の派生画像

- 材質効果の表示画像・消失マスク・ゆがみ画像は、それぞれの派生画像の矩形内で折り返し、端の半画素を越えずに読む。元画像と独立した矩形をシェーダーへ渡し、シェーダー用の画像取得では派生元のGPU資源を使う。利用者のシェーダーでは矩形へのUV変換は呼び出し側が指定する。
- Debug / Release の Samples ビルド、材質効果契約 91 項目、固定材質画像 50 項目が成功。実GPU・WARP・UIなし・CPU変換指定・DxLibで、矩形外の色が異なる模様付き画像の派生版と、切り出した独立画像の結果が一致した。元・マスク・ゆがみを同時に使っている。書式 2150 ファイル、互換台帳 534 項目、役割 76 型を確認した。
- モデル材質効果のメッシュごとの表裏設定は残る。[GPUの画像サンプリング](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-to-samplelevel)

## 2026-11-24: モデル材質効果の失敗通知と残件

- DX12 のモデル材質効果で、選択面のシェーダー描画が失敗しても通常モデルの成功だけを返していた。選択された全部分を試した上で、一つでも失敗した場合は命令の拒否を返す。隠したメッシュの表示は描画前に戻し、合成状態も元に戻す。
- Debug / Release のライブラリビルド、材質効果契約 94 項目が成功。シェーダー側の失敗を注入し、残りの面も試すこと、失敗が伝わること、元の表示を戻すことを確認した。書式 2150 ファイル、互換台帳 534 項目、DX12 の役割 76 型を確認した。
- 表裏設定について、DxLib 側はメッシュ単位の設定を描画時に取得する。DX12 の取り込みデータはその情報を保持していない。また、PMX の読み込みは複数材質を一つのメッシュに入れるが、選択形状の構築は一メッシュ一材質を要求する。表裏設定を足す際は、材質ごとに元モデルを隠す方法も合わせて設計し、通常描画と材質効果の両方を検証する。現在この二点は未対応。

## 2026-11-24: モデル材質効果の両面指定

- PMX の材質フラグと、FBX の ufbx が返す両面指定を取り込み、静的面と選択材質の固定形状へ保持する。DX12 のモデル材質効果では、元材質または描画命令が両面を指定した面のカリングを無効にする。元材質が片面の場合は従来どおり呼び出し側の設定を使う。
- Debug / Release のライブラリビルド、モデル契約 253 項目、材質効果契約 98 項目、Forward 契約 213 項目が成功。PMX の両面・片面の取り込み、固定形状への伝播、命令と材質のカリング設定を確認した。書式 2150 ファイル、互換台帳 534 項目、DX12 の役割 76 型も確認した。
- 実モデルの裏面画像による確認と、FBX の両面指定の実素材検証は未実施。通常のモデル描画のカリングは変更していない。1メッシュに複数材質を持つモデルの材質選択、および元材質が片面のときの呼び出し側との優先順位の互換確認は引き続き必要。
- 参照した仕様は [PMX の材質描画フラグ](https://github.com/dskjal/OpenMMD/blob/main/docs/specification/pmx2.1-specification.md) と [ufbx の材質機能](https://ufbx.github.io/reference)。

## 2026-11-24: 複数材質メッシュへのモデル材質効果

- DX12 では、一つの元メッシュが複数材質を持つ場合も選択材質の形状を準備する。描画時に個体の現在の姿勢と表示状態を反映したビューを取得し、選択外の材質範囲は通常描画、選択材質の範囲は効果付きで描く。元メッシュの表示を一時的に切り替えない。
- 選択範囲は三角形順を保ち、効果の命令上限内へ分ける。通常描画用の一時添字には共有GPUメッシュの鍵を使わない。選択面は現在CPUで変形した頂点を使うため、GPUスキニングを使う通常描画よりコストが高い。
- Debug / Release のライブラリ・Samples ビルド、モデル契約 255 項目、材質効果契約 104 項目、Forward 契約 213 項目、DX12 サンプル画像 161 項目が成功。Faputa の2姿勢で不透明度1の輪郭を通常描画と比べ、不透明度0では選択外の面が残り選択面が変化することを実GPUで確認した。
- アプリ本体も Debug / Release でビルドし、アセット検査はワーカー0本・4本でそれぞれ Debug 10409 項目、Release 10406 項目が成功。
- 対象はDX12の複数材質メッシュ。DxLibの形状作成の制約は従来どおり。単一材質メッシュの材質効果は固定した元の面を使い、姿勢変更への追従は今後の課題。表裏の片面設定の優先順位と実FBXは未確認。[Unreal Engine の材質範囲とスキニング](https://dev.epicgames.com/documentation/en-us/unreal-engine/skeletal-mesh-rendering-paths-in-unreal-engine)

## 2026-11-24: 単一材質モデルの効果と将来のボクセル調査

- DX12のモデル材質効果は、単一材質も複数材質と同じく、現在の姿勢と表示を反映した面を材質ごとに描く。面の変形はCPUで行うため、対象が大きい場合の負荷に注意する。元材質が片面の場合のカリング優先順位と、アニメーション付きFBX実素材の確認は残る。
- 単一材質の静的モデルを現在位置で描き、効果の不透明度を変えて選択した個体だけが変化する画像検査を追加した。Debug / Release の画像検査165項目、モデル契約255項目、材質効果契約107項目、Forward契約213項目、描画一覧契約128項目が成功。モデルと材質効果の契約検査でも現在の頂点と位置を確認した。
- 将来の地形生成、モデルのボクセル化と破壊について、[調査と将来計画](VOXEL_TERRAIN_RESEARCH.md)を追加した。ロードマップの既存の段階を維持し、実装時期は未定。
- 共有部分を含む総合確認は `RunAllChecks.ps1 -SkipBuild -Quick` で77ステップすべて成功。今回変更したライブラリとSamplesは別途Debug / Releaseでビルド済み。

## 2026-11-24: モデル材質効果と個体の不透明度

- DX12 と DxLib のモデル材質効果で、選択面の不透明度へモデル個体の不透明度を掛ける。個体が完全に透明なら選択面を描かず、深度も更新しない。DX12 は不正な個体の不透明度を描画前に拒否し、DxLib で取得できない値は通常描画へ戻す。
- Debug / Release のライブラリ・Samples のビルドと、材質効果契約113項目、サンプル画像171項目が成功。単一材質のモデルで、DX12・DxLibそれぞれの不透明・半透明・透明を比較し、別個体の見た目を変えないことを確認した。半透明の面が重なると合成結果は単純な半分にならないため、画像検査はフェードの有無と別個体への影響を調べる。
- サンプルのビルド先は `x64/<構成>/Samples.exe`。以前の検証で `Samples/x64/<構成>/Samples.exe` から古い実行ファイルをコピーしたため、今回の検証ではコピーを行わず、正しい出力を使用した。前回の画像検証はこの点に制約があるが、今回の最新ビルドで同じ画像検査を両構成とも再実行した。
- モデルの不透明度の仕様は [DxLib リファレンス](https://dxlib.xsrv.jp/function/dxfunc_3d_model_0.html) を参照。元材質の片面設定の優先順位とアニメーション付き FBX 実素材は引き続き未確認。
- 変更後の `RunAllChecks.ps1 -SkipBuild -Quick` は77ステップすべて成功。Release の Samples はリンク時に LNK1103 / LNK1236 が発生したため再リンクし、成功した。

## 2026-11-24: モデル材質効果の材質範囲順

- DX12 のモデル材質効果で、通常面をすべて描いてから効果面を描いていた順序を、元の材質範囲順に変更した。効果面と通常面の合成状態を範囲ごとに切り替えて元に戻す。範囲内・異なる個体間の透明面を距離で並べ替える機能ではない。DxLib の実装は従来どおり、通常面を先に描いてから効果面を描く。
- 通常面のビューは一度だけ全体検査し、画像・添字・頂点が不正なら描画前に拒否する。効果面の頂点も描画前に検査する。検査済み範囲を描くときは全頂点を範囲ごとに調べ直さない。実行中の GPU 描画の失敗では、残りの範囲も順に試して、命令の失敗を返す。
- Debug / Release のライブラリ・Samples ビルド、材質効果契約123項目、DX12サンプル画像171項目が成功。契約検査は効果・通常・効果の順序、範囲ごとの合成、途中失敗後の継続、後続面の不正による描画前の拒否を検査する。重なった透明面の専用画像比較は未実施。Release のSamplesはリンクを再試行して成功。
- ブレンドの順序と描画先の関係は [Microsoft のアルファ合成の説明](https://learn.microsoft.com/en-us/windows/win32/direct3d9/frame-buffer-alpha)を参照。元材質の片面設定の優先順位、アニメーション付きFBXの実素材確認は残る。
- 変更後の `RunAllChecks.ps1 -SkipBuild -Quick` は77ステップすべて成功。

## 2026-11-24: 質感とUVの継ぎ目

- Surface マテリアルに `LocalPosition`、`Noise3D`、`Noise3DNormal` を追加した。局所座標で立体ノイズを評価し、勾配から法線を作る。法線変換は非一様拡大と鏡映に対応し、CPU評価にも同じ入力と計算を追加した。DX12 固有機能には依存しない。
- RustedMetal は金属と酸化した非金属を別の層として混ぜ、腐食範囲、色、粗さと大小2種類の凹凸を変える。HammeredMetal も局所座標の凹凸を使う。細かな粒子の強さは `RustGrainStrength`。`--materials-fixed-time=1 --materials-rust-closeup` で拡大して確認できる。
- 旧 RustedMetal の UV を変更すると比較対象領域の 705 画素が変化した。局所座標の版は通常画角の比較で画面全体の差が 0 画素だった。拡大画角の比較では画面全体で 1 画素が変化した。自動画像検査には通常画角の UV 変更の比較を追加した。画像差ゼロはこの見本・視点での結果であり、すべての形状で継ぎ目がないという保証ではない。
- 重なった半透明モデルの実 GPU 検査を追加した。通常描画とエフェクト描画の差は 0 画素で、入力順を逆にした対照では 1151 画素が変化した。
- 当時は高周波ノイズに距離に応じたフィルタリングがなかった（後述の画素化対策を参照）。凹凸は法線による陰影であり実際の変位ではない。局所位置は描画へ渡した頂点に従うため、変形モデルでの模様の安定性も別途検証する。実写素材との比較、近距離・遠距離の画質と負荷、素材全般の品質向上は継続課題。
- RTX 4070 SUPER、Release、1280×640 の Materials サンプルで錆球を拡大し、固定視点で120フレームずつ計測した。描画パスの平均は旧錆マテリアル約 0.14 ms、新マテリアル約 0.15 ms（ログの表示精度は 0.01 ms）。同じ現行レンダラー上で錆マテリアルだけを切り替えたシーン全体の値であり、錆だけのコストや大量配置時の性能を示すものではない。
- 検証: Debug / Release の project と Samples をビルドし、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` の全77ステップに合格。DX12 サンプル画像、マテリアル評価、描画順序、スレッド数別テストを含む。

## 2026-11-25: 錆の輪郭の見直し

- 実物の参考として、[塗膜の損傷と腐食の写真](https://www.pexels.com/photo/close-up-of-a-surface-with-corrosion-16584487/)と[細かな腐食点を伴う錆の写真](https://www.pexels.com/photo/close-up-of-rusty-aged-metal-texture-31236819/)を確認した。腐食の状態や下地によって見え方は異なる。
- RustedMetal は粗い領域の縁に細かな欠けと離れた腐食点を加え、周辺金属の色と粗さも変える。局所座標を使うため UV には依存しない。画像の再現を保証する素材ではなく、法線による凹凸である。遠景のちらつき、実写との比較、大量使用時の負荷は引き続き検証が必要。
- 検証: Debug / Release の assets テストと DX12 サンプル画像各177項目に合格。拡大した球で `Amount` を 0 と 1 に変更し、それぞれ金属のみと全面の錆になることを確認した。
- RTX 4070 SUPER、Release、1280×640、固定した拡大画角で120フレームずつ計測した描画パス全体の平均は、変更前後とも表示精度 0.01 ms で 0.15 ms。単一画角の値であり、多数の物体での費用を表すものではない。

## 2026-11-25: 立体ノイズの画素化対策

- `Noise3D` と `Noise3DNormal` は、GPU 側で位置の画面方向の変化量から画素が覆う範囲を推定し、画素より細かいノイズ値を平均に、法線の勾配をゼロに近づける。画素内を厳密に積分する処理ではない。CPU は点を評価するため、画素の広がりがある場合は GPU と値が一致しない。
- RustedMetal の腐食分布と表面の凹凸を別の尺度にし、近距離で細かな凹凸を持たせた。通常画角ではフィルタで点状の模様を抑えるが、表示できない細部も薄くなる。サンプルの3D描画先は 1280×640 で、画像出力も画素の解像度を超える情報は持たない。
- 1画素より十分細かいノイズが平均値に近づく実描画検査を追加した。移動中のちらつき、超近距離での実写比較、細部を失わずに平均化する手法と高解像度表示の検証は残る。
- 参考: [Microsoft HLSL fwidth](https://learn.microsoft.com/en-us/windows/win32/direct3dhlsl/dx-graphics-hlsl-fwidth)、[NVIDIA GPU Gems: procedural filtering](https://developer.nvidia.com/gpugems/gpugems/part-iv-image-processing/chapter-25-fast-filter-width-estimates-texture-maps)。
- 検証: Debug / Release の project と Samples をビルドし、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` の全77ステップに合格。画素より細かいノイズの実描画検査と、DX12 のサンプル画像検査を含む。

## 2026-11-25: 錆の実素材と局所法線

- RustedMetal は [ambientCG Metal041C](https://ambientcg.com/view?id=Metal041C) の CC0 2K 色・粗さ・金属度・DirectX 法線画像を局所空間の三方向へ投影する。素材と出典は `EngineContent/Textures/Materials/Metal041C/ATTRIBUTION.md` に置いた。従来の金属との混合と `Amount` は保ち、既定値は腐食域が広く見える 0.82 とした。
- `LocalNormal` と `LocalNormalToWorld` をマテリアルグラフへ追加した。配置前の法線を画像の投影に使い、非一様拡大・鏡映時は逆転置、特異変換時はワールド法線へ退避する。ノーマル画像の三方向合成は近似であり、三平面の境界、タイリングの境界、変形前後の座標、画像の色空間は今後も検証する。
- 画像は JPEG 合計約 14 MB、RGBA8 へ展開した4枚の基本レベルだけで GPU 約64 MiB（ミップ・CPU側などは別）。3方向×4枚の画像参照があるため、大量使用時には画像圧縮、品質段階とプロファイルが必要。
- Debug の assets と DX12 サンプル画像179項目が合格。画像テストでは色と法線をそれぞれ単色に置き換え、画面の変化も確認する。`Amount` の 0 と 1 で、それぞれ金属と全面の腐食素材になることも画像で確認した。RTX 4070 SUPER の固定した拡大画角・1280×640・Release で120フレームずつ測ったシーン描画パス全体の平均は、前の手続き材質が約0.16 ms、今回が約0.17 ms。単一画角・単一物体の参考値で、多数使用時の性能ではない。
- 完了検証: Debug / Release ビルド、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` 全77ステップ、配布検査 `RunPackageTest.ps1` に合格。配布検査は素材画像4枚と出典ファイルが一致することも確認した。

## 2026-11-25: 繰り返し境界と素材画像の縮小

- `TextureSampleTiled` は入力を繰り返しつつ、繰り返す前の座標の画面上の変化からミップを選択する。錆の三方向投影に適用した。画像端の線形補間には描画側の Wrap と Bilinear が必要で、Materials サンプルはこれを明示する。一般の描画状態を無断で変更しない。
- ミップを使う `--dx12-look=standard` で画像を多く繰り返し、DX12 のハードウェア Wrap と比較した。拡大画角の対象範囲で正しい経路は差0画素、繰り返し後の勾配を誤用する対照は253画素に差が出た。対照を含む自動画像検査を追加した。通常の画像の読み方・最近傍指定は維持する。
- 当時発見した残課題: 法線・粗さ・金属度のミップが色画像と同じ扱いだった。対応の詳細は次の追記と `R7_MIPMAPS.md` を参照。
- RTX 4070 SUPER の標準見た目・Release・1280×640・固定した拡大画角で120フレームずつ計測したシーン描画パスの平均は、変更前後とも表示精度 0.01 ms で約 0.16 ms。素材1個・単一画角の参考値であり、大量使用時の計測ではない。
- 検証: Debug / Release の project・Samples・Editor をビルドし、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` の全77ステップと `RunPackageTest.ps1` に合格。Release の Editor は `LNK1103` で一度失敗したが、指定された `StaticModelStore.cpp` を再コンパイルして再リンクに成功した。

## 2026-11-26: 線形データ画像のミップ

- 色画像と区別する `LinearData` を画像の読み込み、共有キー、DX12 資源と更新、マテリアルの定義・コンパイル・エディタまで渡す。既存の指定なしは `Color`。線形データは RGBA を互いに独立して面積平均し、錆の法線・粗さ・金属度へ適用した。同じファイルの色用とデータ用は別の資源になる。
- DX12 の Standard は用途に応じた段を作り、Compat は段なし。既定の描画資源実装はデータ用ミップを実装しない場合に段なしで作成する。DxLib と Null のアセット窓口は従来の画像読み込みへ渡すため、DX12 と同じミップ生成の保証はない。読み込みは既存どおりゲームスレッドから行い、DX12 資源の操作は描画スレッドへ渡す。
- 色空間の自動変換、法線の分散に合わせた粗さの補正、画像圧縮は今回の対象外。三方向投影や実写との比較、移動中のちらつき、多数の材質を使った性能の検証も残る。
- 検査: データの各成分の平均とアルファからの独立、奇数幅、無効な入力、画像用途ごとの共有、マテリアル定義と不一致の拒否を検査する。DX12 実機と WARP で色画像とデータ画像の縮小結果および更新後を比較し、ミップ生成の変異 28 件をすべて検出した。
- DX12 サンプル画像は Debug / Release とも 183 項目に合格。高い繰り返し率の錆を色用ミップに変えた対照と比較し、材質が描かれた状態で線形データ用との差を確認する。Release の配布検査も合格。
- Release の増分リンクで複数のオブジェクトに `LNK1103` が発生し、個別の再コンパイルでは解消しなかった。共通ライブラリとサンプル・エディタの中間ファイルを通常の最適化設定で作り直したところ、project・Samples・Editor のリンクに成功した。エラーの根本原因は未特定。
- 描画順序・描画スナップショット・マテリアル表面の画像検査は、既定で古い `Samples/x64` 側を見ていたため、ソリューションの出力先 `x64` を参照するよう変更した。独自の実行ファイルの場所を指定するオプションは維持する。
- 全体検査は 77 手順中 74 手順に合格し、残る Release の 3 手順は旧出力先に実行ファイルがなく失敗。検査の参照先を修正後、影響する 3 手順を Debug / Release で再実行し、6 手順すべてに合格した。

## 2026-11-26: 既定の錆の被覆

- RustedMetal の `Amount` の既定値を 0.82 から 0.5 にした。前の値では腐食しきい値が約 0.052 となり、サンプルのほぼ全面が錆になって未腐食の金属と腐食境界を確認しづらかった。計算式とパラメーターの 0 / 1 の意味は変えていない。
- 固定画角の DX12 撮影を `Amount = 0`・既定・`1` で比較する検査を追加した。対象範囲で、両端の差が十分ある画素を基準に、既定で両方の領域が一定数見えることを確認する。従来の既定値へ戻した対照は未腐食側が 0 画素となり、この検査で失敗する。
- 局所三方向の投影には、物体移動に追随する局所座標と局所法線を使う。参考: [Epic の局所法線](https://dev.epicgames.com/documentation/unreal-engine/vector-material-expressions-in-unreal-engine) と [NVIDIA の三方向投影](https://developer.nvidia.com/gpugems/gpugems3/part-i-geometry/chapter-1-generating-complex-procedural-terrains-using-gpu)。実物との比較、境界の形状と法線、距離による反射の変化は引き続き検討する。
- 検証: Debug / Release の DX12 サンプル画像各 184 項目、Release の配布検査、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` 全 77 手順に合格。既存のミップ比較は錆量を 1 に固定して、既定値に左右されず比較する。

## 2026-11-26: 錆と金属の境界の細部

- RustedMetal の腐食域を決める3Dノイズに、より細かい尺度のノイズを追加し、混ざり幅を 0.05 から 0.036 にした。`RustEdgeDetailStrength` で境界の細部の強さを変えられる。大きな腐食分布と別の金属の変色には細部を加えず、腐食マスクにだけ使う。
- 使用する `Noise3D` は従来の画素幅によるフィルターを通る。遠景で表現できない細部は弱まるが、境界のしきい値そのものの厳密な面積積分ではなく、移動時のちらつきは未検証。サンプルの描画先は 1280×640 なので、画素より細かい輪郭は表示できない。参考: [Epic の画素幅とノイズ](https://dev.epicgames.com/documentation/en-us/unreal-engine/bump-mapping-without-tangent-space-in-unreal-engine)、[NVIDIA のフィルター幅](https://developer.nvidia.com/gpugems/gpugems/part-iv-image-processing/chapter-25-fast-filter-width-estimates-texture-maps)。
- 近距離の固定画角で、細部を有効／無効にした比較を画像検査へ追加。RTX 4070 SUPER、Release、標準見た目、1280×640、単一の固定画角で120フレーム計測した全描画時間は、変更前後とも約 0.27 ms。表示精度と測定条件が限られるため、大量の材質や別GPUの性能は示さない。
- 検証: Debug / Release の DX12 サンプル画像各 185 項目、Release の配布検査、`Tools/RunAllChecks.ps1 -SkipBuild -Quick` 全 77 手順に合格。

## 2026-11-28: 錆の境界の、動いたときの確認

- 前回の未確認事項「移動中のちらつき」を測った。Materials の錆の拡大（標準見た目・Release・1280×640・固定画角）で、`--materials-fixed-time` を進めた 13 枚を撮り、境界の範囲の輝度の 2 階差（前 - 2 × 今 + 次）を、現在・境界の細部なし（`RustEdgeDetailStrength` 0）・細部を足す前（`94baaa7`）で比べた。
- 画素より小さい刻み（1/1200 秒。約 0.1 画素）では、1 階差の平均が 0.22（刻みに比例して減る）、2 階差の平均が 0.235（8 ビットの丸めの範囲）、2 階差が 12 を超える画素が 0.004% で、3 つの版に差が無い。時間に対して境界が跳ねることは見つからなかった。実際の再生の速さ（1/60 秒、1 コマで約 1.8 画素）では、細部を足した版の 2 階差が、前の版より約 8% 多い（4.94 と 4.57）。動く細かい模様の本来の変化で、細部なしの版にも同程度ある。
- `RunDX12SampleImageTests.ps1` に、1/1200 秒刻み 3 枚の 2 階差が大きい画素が 0.1% 以下（実測 0.004%）で、表面が動いていること（1 階差の平均 0.05 以上。実測 0.22）の 2 項目を足した。Debug・Release とも 187 項目に合格。感度は低い。最近傍フィルター（`--materials-nearest-filter`。画素ごとに模様が切り替わる）へ替えても、2 階差が大きい画素は 0.0057%（通常は 0.0034%）で、閾値の 0.1% に届かない。1/300 秒刻み（約 0.4 画素）では、鋭い縁の動きが支配的で、通常 0.12%・最近傍 0.14% と、区別できない。この検査が捕まえるのは、コマごとに大きく変わる不連続（時間やコマ番号で変わるノイズなど）で、小さなテクセルの切り替えではない。画素の広がりによるフィルターを外す変異は、シェーダーが実行ファイルへ埋め込まれ、再ビルドが要るので、していない。
- 残る未確認: 速く動くときの、画素より細かい模様のちらつき（時系列の抗エイリアスの範囲）、1280×640 を超える拡大。検査と測定の詳細は `CODEX_HANDOFF_2026-11-24.md` の「13. 足跡」。

## 2026-11-28: 半透明の立体図形のアルファと、時間を固定する起動引数

- 利用者から「DX12 の半透明がおかしくない?」と指摘があり、DxLib と DX12 を、同じカメラ・同じ時間で比べた。RenderState のガラス板（立方体 3 枚、`Blend( Alpha, 130 )`）が、DX12 のほうが濃かった。
- 原因: **DxLib は、立方体・球・カプセル・円錐の面で、指定したアルファを 2 乗で効かせる**。白い不透明な背景・同じ位置の不透明な基準・半透明の 3 枚を撮り、画素ごとに実効アルファ（背景 - 重なり）/（背景 - 基準）を求めた（中央値）: 指定 0.251 -> DxLib 0.062・DX12 0.250、0.510 -> 0.259・0.510、0.784 -> 0.612・0.784。加算合成も同じ（0.510 -> DxLib 0.260・DX12 0.509）。三角形は、どちらも指定どおり（0.507 / 0.510）。DX12 は、すべての図形で指定どおりだった。
- 直し: 互換見た目（`--dx12-look=compat`、既定）の DX12 は、この 4 つの図形の**塗りの面だけ**、アルファを `( A x A + 127 ) / 255` で描く（`FGeometryExecution::bSolidShapeAlphaSquared`、`CGeometryCommandExecutor::SetSolidShapeAlphaSquared`、`CCanvasDrawExecutor` 経由で `CDX12DrawExecutorSubsystem` が、見た目の水準から設定する）。標準見た目は、指定どおりのアルファのまま。ワイヤー表示・三角形・点・線・画像・モデルは変えない。ワイヤー表示の DxLib の効き方は、未計測。
- 確認: ガラス板の範囲（x 820〜1060、y 340〜560）の、DxLib との最大チャンネル差の平均が、修正前（標準見た目で代用）18.1 -> 互換 3.6。契約検査（`ForwardMeshContract` 219 項目、Debug・Release）と、画像検査（`RunDX12SampleImageTests.ps1`。互換が 8 以下、標準の対照が 12 以上）を足した。変異 5 件（2 乗にしない・ワイヤーも 2 乗・切り捨て・円錐だけ 2 乗にしない・三角形も 2 乗）は、狙いの検査項目がすべて検出した。互換台帳（`Draw.Cube3D` / `Sphere3D` / `Capsule3D` / `Cone3D` / `Blend`）の注記も更新。
- **`--fixed-delta-time=<秒>`**（新）: 毎フレームの経過時間を、実際の時間によらず同じ値にする（検査・撮影用。0 以下・NaN は無効、上限 1 秒。スケールは掛かる。既定では、いまの動作とビット単位で同じ）。`FEngineTimeControl::SetFixedDeltaTime`、起動引数は `CEngine::Run` が読む。これで、DxLib と DX12 の撮影の時間とカメラがそろう。全 33 サンプルを、両方で撮って比べた（同じバックエンドの 2 回で変わる画素は除く）ところ、大きな差（最大チャンネル差 24 超）の画素の割合は、時間を固定する前は 0.7〜50%（20% を超えるサンプルが 8 個）、固定したあとは 0.7〜6.5%（RenderState 4.3%・Shapes3D 6.2%・Camera 6.5%・Text 6.5%・Inventory 4.5%・Lighting 3.5%）。差の大半は、時間のずれだった。残る差は、文字の太さ・壁の明るさ・床の質感などの、別の既知の違い。
- 全サンプルの比較に使った道具は、`Docs/AI_WORKFLOW/tools/` の `sample_compare_survey.ps1`（撮影と集計。`-ExtraArgs '--fixed-delta-time=0.016667'` を付ける）・`sheet.ps1`（並べた画像）・`diffsheet.ps1`（差分画像）。実効アルファの測定は、RenderState のサンプルへ一時的に足した分岐（`--glass-probe`。コミットしていない）で行った。

## 2026-11-28: 円錐の面の向きと、太さのある Box の枠線の位置（DxLib との差の続き）

- 全サンプルを、`--fixed-delta-time` で時間をそろえて DxLib と並べたとき、残る差の原因を、差分画像で調べた。見つかった本物の差が 2 つ。直した。
- **円錐（`Cone3D`）の面の向きが逆**だった。`Culling` を「裏を描かない」にすると、DxLib は外側の明るい面だけが見えるが、DX12 は奥の内側の暗い面と底面が見えた（「表を描かない」では逆）。`CGeometryShapeBuilder::BuildCone` の側面・底面の三角形の頂点の順が、立方体・球・カプセルと逆だった。順を入れ替えた。Culling なしの既定では、深度を書く限り同じ絵のため、サンプルでは目立たなかった。DxLib の円錐は外側と内側の 2 組の面を描き、DX12 は 1 組。Culling なし + 深度を書かない描画のときだけ、重なりの順序が違う。球・立方体・カプセルの陰影は、DxLib と一致（不透明な色の平均差 0.6〜2）。
- **太さのある `Box` の枠線の位置が違った**。DxLib の `DrawBox` は、枠線を矩形の内側（左・上は X0・Y0 から、右・下は X1・Y1 の手前まで）へ描く。DX12 は、枠線の帯を辺の座標の中心に置き、左・上が 1 画素外へ出ていた（太さ 1 でも、2 でも）。Inventory のスロット（太さ 2）とパネル（太さ 1）で確認。`CanvasShapePainter` の整数座標の `Box` を、帯の中心線を半分の太さだけ内側へ寄せて描くように直した（`BoxAA` は未計測で、従来どおり。太さが矩形に収まらないときは、矩形全体を塗る）。直したあと、スロット枠の色の画素は、グリッド全体で 9920 画素中 0 画素の不一致、パネルの四辺も一致。枠線を使うサンプルの、大きな差（最大チャンネル差 24 超）の画素の割合: Inventory 4.5% -> 2.6%、Platformer2D 2.4% -> 1.1%、DrawState 3.7% -> 3.2%、Hello 1.4% -> 1.1%。
- 検査: `ForwardMeshContract` 223 項目（+4: 円錐の側面・底面の向き、傾いた円錐、球・カプセルの対照。直す前は円錐が失敗した）。画像検査 191 項目（+2: スロット枠・パネル枠が DxLib と一致）。変異: 円錐の側面だけ・底面だけ逆・側面の法線を反転は、すべて検出。Box は、枠を辺の中心に戻す変異を、新しい 2 項目が検出（スロット枠 15120 画素中 10080 画素が不一致）。互換台帳（`Draw.Cone3D` / `Draw.Box` / `API.IRenderCanvas2D.Box`）の注記を更新。
- 残る差（調べたが、直していない）: 文字の太さ・字形（Text・各サンプルの見出し）、Lighting の床の光だまりの強さ、Shadows の影の縁（PCF の違い）、Island の砂・水の面の色（約 5 階調）、Shapes3D の池（頂点バッファ + 頂点のアルファ。DxLib は半透明、DX12 は不透明に描く。別の項で調べる）、Oval / RoundBox / Circle の縁（点列で描くため）。

## 2026-11-28: 頂点のアルファ（Primitive3D・頂点バッファ）

- 全サンプルの比較で、Shapes3D の池（`PrimitiveIndexedBuffer3D`、頂点のアルファ 190）が、DxLib は床が透けて見えるのに、**DX12 は不透明な青**で描かれていた。「半透明がおかしい」の 3 つ目の原因。
- 実測（池の頂点のアルファを変え、池を隠した絵・不透明の絵・半透明の絵から、実効アルファを画素ごとに求めた中央値。RenderState には、頂点のアルファだけを持つ `Primitive3D` の三角形を、一時的に足した）:
  - **通常の `Primitive3D`（画像なし）**: DxLib は、Blend が不透明でも、頂点のアルファで混ぜる（頂点 100 -> 0.393、頂点 190 -> 0.742）。Blend のアルファとは掛け合わさる（頂点 255 x Blend 130 -> 0.515、頂点 190 x Blend 130 -> 0.377）。DX12 は、Blend が不透明だと、頂点のアルファを無視した（実効 1.0）。Blend が Alpha のときだけ混ぜていた。
  - **頂点バッファ（画像なし）**: DxLib は、Blend（アルファも混ぜ方も）と Tint が効かず、頂点のアルファだけで混ぜる（頂点 190 -> 0.744、Blend 130 を掛けても 0.744、頂点 255 は Blend 130 でも 1.0）。`DrawContext.h` の「DxLib の実測」の記述どおり。DX12 は、頂点のアルファを無視し、Blend のアルファを掛けていた。
- 直し（`GeometryShapeCommands.cpp`）: 画像なしの `Primitive3D` は、常に混ぜる（`bAlphaBlend = true`）。画像なしの `PrimitiveBuffer3D` は、Blend のアルファ・Tint を使わず（アルファ 255・Tint なし）、混ぜ方を通常のアルファ合成にして（`FScopedAlphaBlend` が、描いたあと元へ戻す）、頂点のアルファだけで混ぜる。画像つきは、未計測のため、従来どおり。直したあと、DX12 の実効アルファは、6 つの条件すべてで、DxLib と 0.004 以内で一致。池の内側の、DxLib との平均差は 0.82（最大 3。修正前は 35 前後）。
- 影響: 全サンプルの比較で、悪化したものは無し。大きな差の画素の割合: Shapes3D 6.2% -> 4.6%（池）。ほかの改善（円錐・Box の直しを含む）: Inventory 4.5% -> 2.6%、Platformer2D 2.4% -> 1.1%、PixelEffects 2.1% -> 1.3%、AI 2.2% -> 1.9%。不透明な頂点バッファ（森・地形）も、いまは常に混ぜる描画になる（見た目は同じ。混ぜる分の負荷は、未計測）。
- 検査: `ForwardMeshContract` 231 項目（+8: Primitive3D が Blend 不透明でも混ぜる・Blend のアルファと掛け合わさる、頂点バッファが Blend のアルファ・混ぜ方・Tint を無視する、混ぜ方が戻る、Blend 不透明でも混ぜる）、画像検査 192 項目（+1: 池が DxLib と一致）。Debug・Release とも合格。変異 6 件（頂点バッファの特例なし・Blend のアルファが効く・Tint が効く・混ぜ方を戻さない・Primitive3D が頂点のアルファで混ぜない・画像検査の池）は、すべて検出（池の変異の差は 35.39、閾値 6）。互換台帳（`Draw.Primitive3D` / `Draw.PrimitiveBuffer3D`）の注記を更新。
- 未確認: 画像つきの `Primitive3D` / 頂点バッファの、頂点のアルファ・画像のアルファ・Blend の組み合わせ。ワイヤー表示（`Cube3D` などの線）・`Pixel3D`・`Line3D` の、DxLib でのアルファの効き方。

## 2026-11-28: ワイヤー表示と、画像つきの頂点のアルファ（DxLib との差の続き）

- 前の節の「未確認」に残した 2 つ（画像つきの `Primitive3D` / 頂点バッファ、ワイヤー表示・`Pixel3D`・`Line3D`）を、同じ方法で測った。実効アルファ = 画素ごとの（描かない絵 - 半透明の絵）/（描かない絵 - 不透明の絵）の中央値。RenderState に、一時的な分岐 `--probe=...` を足した（コミットしない）。背景は白（Add 合成は黒）、光を切り、Culling なし。画像は単色 (20, 40, 200) で、アルファだけ 255 / 128 に変える。
- 実測（Blend 130 = 0.510 を頼んだとき。DX12 の「直す前」は、同じ条件の値）:
  - **ワイヤー**: `Cube3D` / `Sphere3D` / `Capsule3D` / `Cone3D` の線は、面と同じく **2 乗**（0.259。Alpha・Add とも）。`Triangle3D` / `Line3D` / `Pixel3D` は指定どおり（0.510）。DX12 は、4 種の線も 0.510 だった。
  - **画像つきの `Primitive3D`**: 頂点のアルファ 190・Blend 不透明 -> 0.745（DX12 は 1.0。画像つきは、Blend が Alpha のときだけ混ぜていた）。画像のアルファ 128 -> 0.502（DX12 は 1.0）。頂点 190 と画像 128 -> 0.374（1.0）。Blend 130 -> 0.511、画像 128 と Blend 130 -> 0.255、Add 130 -> 0.510、Tint は、DX12 も一致していた。
  - **画像つきの頂点バッファ**: 画像なしと同じく、Blend（アルファ 130・Add 130）と Tint が**効かない**。頂点 190 -> 0.745、画像のアルファ 128 -> 0.502（Blend 130 を掛けても 0.502）。DX12 は、Blend と Tint が効いていた。
- 直し（`GeometryShapeCommands.cpp`）: (1) アルファの 2 乗を、面だけでなく線にも掛ける（`ShapeAlpha`。互換の見た目のときだけ。立方体・球・カプセル・円錐）。(2) `Primitive3D` は、画像つきも、常に混ぜる（頂点と画像のアルファが効く）。(3) 頂点バッファは、画像つきも、Blend・Tint を使わず、通常のアルファ合成（`FScopedAlphaBlend` から、切り替えの引数を外した）。
- 確認: 同じプローブを DX12 で撮り直し、全条件（ワイヤー 7 種、画像なし・画像つきの `Primitive3D`・頂点バッファ、Alpha・Add・Tint）が DxLib と一致した（差は 0.005 以内。頂点 190 と Blend 130 の 0.374 と 0.379 は、8 ビットの丸め）。
- 検査: `ForwardMeshContract` 242 項目（+11: 4 種の線の 2 乗・既定は指定どおり・不透明のまま、三角形と線分は指定どおり、画像つきの `Primitive3D` が Blend 不透明でも混ぜる・Blend のアルファと掛け合わさる、画像つきの頂点バッファが Blend・Tint・混ぜ方を無視する・混ぜ方が戻る・Blend 不透明でも混ぜる）。画像検査は 192 項目のまま（ワイヤーや画像つきの頂点のアルファを使う、サンプルの場面がないので、契約検査で守る）。Debug・Release とも合格。変異 11 件（線 4 種が 2 乗でない、`Primitive3D` が画像つきで混ぜない・Blend のアルファを無視する、頂点バッファが画像つきで Blend のアルファ・Tint を使う・混ぜない、混ぜ方を Alpha にしない・戻さない）は、すべて検出。
- 落とし穴: 変異の置換元の文字列が、別の場所にも 1 つあった（`Quad3D` の行）。最初の 2 件は、その行へ当たって、ビルド失敗と「生き残り」になった。置換元は、1 か所だけに合う長さにする（`SubmitPrimitive( Ordered, ...` まで含める）。
- 影響: 全サンプルの比較（`--fixed-delta-time`）で、悪化したものは無し（大きな差の画素の割合 0.73〜6.38%。Shapes3D 4.56%・Inventory 2.61%・Platformer2D 1.13%・PixelEffects 1.28%・AI 1.88%）。互換台帳 6 行（`Draw.Cube3D` / `Sphere3D` / `Capsule3D` / `Cone3D` / `Primitive3D` / `PrimitiveBuffer3D`）を更新。
- 負荷（測定済み。同日の続き）: 不透明な `Primitive3D` と頂点バッファ（画像つきも）は、いまは常に混ぜる描画になる。混ぜる分の GPU の負荷を、RenderState へ一時的に足した分岐（`--probe=stress`。画面全体を覆う三角形を、奥から手前へ N 枚重ねる）で測った。1280x720・Release・RTX 4070 SUPER・`--dx12-gpu-timings --no-vsync`・120 フレームの窓の中央値（最初の窓は除く）。混ぜない `Triangle3D`、混ぜる `Triangle3D`（Blend Alpha 255）、`Primitive3D`、`PrimitiveBuffer3D` の 4 種類を、交互に 3 回ずつ。100 枚 = 1.07〜1.10 ms、300 枚（1 フレーム約 2.8 億画素）= 2.75〜2.77 ms、600 枚（約 5.5 億画素）= 5.69〜5.73 ms。**4 種類の差は 0.04 ms 以下（ばらつきの内）**。1 枚あたり約 9.5 µs で、枚数に比例する（GPU の仕事を測れている）。つまり、この GPU では、混ぜる分の負荷は測れない。メモリ帯域の細い GPU（内蔵 GPU など）では、測っていない。道具: `Docs/AI_WORKFLOW/tools/gpu_cost_probe_*`（`inject.py` で RenderState へ注入 -> Samples の Release をビルド -> `run.ps1`。層の数は `powershell -Command "& '...run.ps1' -Layers 300,600"` で渡す。`-File` で渡すと、`300,600` が 300600 の 1 つの値になる）。
- 再測定の道具: `Docs/AI_WORKFLOW/tools/alpha_probe_inject.py`（RenderState へ一時的な分岐を入れる）、`alpha_probe_run1.ps1`（ワイヤー・画像つき）、`alpha_probe_run2.ps1`（カプセル・Add・Tint）。`-Backends dxlib,dx12`。終わったら、その `StageScenery.cpp` を `git checkout` で戻す。
- 残る差（原因を特定できていない）: Lighting の床の光だまり、Shadows の影の縁、Island の砂と水の色（5 段階ほど）、文字の太さ。未測定: `BoxAA` の枠線の置き方。

## 2026-11-28: BoxAA の枠線（DxLib との差の続き）

- 前の節で「未測定」に残した `BoxAA` の枠線（塗りつぶさない `BoxAA`）を、DxLib について測り、DX12 を合わせた。
- **測り方**: RenderState に、一時的な分岐 `--probe=boxaa` を足した（コミットしない）。黒い背景に、白い枠を 112 個: 太さ 0.5・1・2・3・4・5・6 × 左・上の小数部（0・0.25・0.5・0.75）× 右・下の小数部（同じ）。4 辺ごとに、辺の中央を横切る 1 列の濃さから、帯の範囲 [a, b)（座標からの相対位置）を読む。両方のバックエンドで撮り（`--fixed-delta-time`、DX12 は compat）、帯と、セルごとの最大差を比べる。
- **DxLib の規則**: 帯は、辺の座標から半画素だけ内側の線を中心に、太さの分だけ引く（左・上は x0 + 0.5 ± t/2、右・下は x1 - 0.5 ± t/2）。座標の小数部には依らない（丸めない）。太さ 1 と 3〜6 は、全小数部で、この規則どおり。例: 太さ 1・整数の座標 (10..90) は、10 と 89 の 1 画素の枠。座標が 10.5 なら、10 と 11 に半分ずつ。
  - 太さ 2 の癖: 内側の縁の小数部が .5・.75 のとき、その画素を全部の濃さで塗る（例: 整数の座標で、右・下の帯が 2.5 画素の幅になる）。太さ 1 未満（0.5）は、1 画素の幅で描く。どちらも、合わせていない。
  - 塗りつぶしは、DX12 も一致（最大差 63 が 4 画素）。
- **直す前の DX12**: 辺の座標を中心にした帯（x0 ± t/2）。太さ 1・整数の座標では、DxLib が 1 画素（10〜89）なのに、DX12 は 9 と 90 へ半分ずつ広がっていた（セルの最大差 112〜255）。
- **直し**（`CanvasShapePainter.cpp`）: 塗りつぶさない `BoxAA` は、矩形を 0.5 ずつ内側へ寄せてから、従来の「辺を中心にした帯」で描く（幅か高さが 1 以下の矩形は寄せない。幅 0 は、これまでどおり線）。整数の `Box` の枠線（矩形の内側に収める）は、変えていない。
- **確認**: 同じ掃引を DX12 で撮り直すと、太さ 1・3〜6 は、4 辺の帯が全小数部で DxLib と一致した（セルの最大差 64 は、小数の座標の角の 2 画素だけ。DxLib は重なりを面積どおりに、DX12 は辺ごとに足す）。契約 250 項目（+8: 太さ 1・3 の寄せ、小数部で吸着しない、角の順序、塗りつぶしは寄せない、小さい矩形は寄せない、幅 0 は線、整数の `Box` は変えない）が、Release・Debug で合格。変異 7 件（寄せなし・塗りつぶしにも適用・小さい矩形の保護なし・寄せが 1 画素・角の順序の無視・上だけ寄せない・右だけ寄せない）は、すべて検出。
- **落とし穴**: 変異テストの最後に、`Copy-Item` で元のファイルを戻すと、更新日時が古いまま残る。msbuild は「オブジェクトのほうが新しい」と見て、再コンパイルしないので、最後の変異が入ったライブラリが残り、あとの全体検査で 4 項目が落ちた（変異 7 の症状と同じだった）。戻したあとは、更新日時を現在に直す（`(Get-Item $path).LastWriteTime = Get-Date`）。`git checkout` で戻す場合は、問題ない。
- **UI への影響（直していない。提案）**: 枠線つきの `BoxAA` を使うのは、角丸なしの単色ブラシの枠（`UIBrush.cpp`）だけで、いまのサンプルには、その使い方が無い（角丸ありの枠は `RoundBoxAA`、別の図形）。`UIBrush` は、辺から太さの半分だけ縮めた位置を渡していて（辺を中心にする前提）、DxLib の規則では、半画素内側にずれて、太さ 1 の枠は 2 画素に薄くまたがる。DX12 も、いまは同じずれ方になった。角丸なしの枠をくっきりさせるなら、`Left + ( 太さ - 1 ) / 2`（右・下は `Right - ( 太さ - 1 ) / 2`）を渡す（DxLib・DX12 の両方で、枠が矩形の端にぴったり収まる）。DxLib の見た目が変わるので、提案にとどめた。
- **未測定**: `RoundBoxAA`・`CircleAA`・`LineAA` の太さの置き方（同じ種類の差がありうる）。
- 再測定の道具: `Docs/AI_WORKFLOW/tools/boxaa_probe_inject.py`（RenderState へ注入）-> Samples の Release をビルド -> `boxaa_probe_run.ps1`（`-ShowDx12` で DX12 の帯も、`-Raw 36,37` で生の濃さ。配列は `powershell -Command "& '...ps1' -Raw 36,37"` で渡す）。終わったら、その `StageScenery.cpp` を `git checkout` で戻す。

## 2026-11-28: 2D 図形（整数座標）を、DxLib と画素まで合わせた（R6 の残り）

- ロードマップの順（R6 の残り -> R7）に沿って、互換台帳の R6 `Partial` のうち、2D の平らな図形（`Draw.Line` / `Circle` / `Oval` / `RoundBox` / `Triangle` / `Quad`）の「DxLib との画素比較」を、同じ方法で測った。
- **測り方**: RenderState に、一時的な分岐 `--probe=shapes2d` を足した（コミットしない）。`tools/shapes2d_cases.txt` の 109 ケース（線・点・円・楕円・三角形・四角形・角丸の、整数版と AA 版）を、黒の上に白で、64 x 56 画素のセルへ描く。両方のバックエンドで撮り（`--fixed-delta-time`、DX12 は compat）、セルごとに、点いた画素の集合を比べる（xor = 片方だけが点いた画素の数）。全セルを `-Export` で書き出し、Python で仮説を検証した。
- **直す前の差**（整数の図形 66 ケースの xor の合計 3449）: ①軸に平行な線が、奇数の太さ（1・3・5）で 1 画素ずれる（DX12 が上・左）。②太さ 1 の斜めの線が、DxLib より細い（傾き 0.83 の線で 64 画素、DxLib は 88）。③円の塗りが、1 画素小さい（半径 10 で 312、DxLib は 349）。円の枠も 1 画素ずれる。④三角形・四角形の枠が、幅 1 で、DxLib より細い。⑤角丸の枠が、辺を中心に描かれて、矩形の 1 画素外へ出る。⑥楕円の塗りが 5% 小さく、中心が半画素ずれる。
- **DxLib の規則**（実測で決めた）:
  - **円**: 中点円アルゴリズム（判定値の初期値 1 - r）。塗りは、半径 0・1・2・3・4・8・9・10・16・20 の 10 通りで、全画素一致。太さ 1 の枠は、塗りの 4 近傍の境界で、7 通りとも全画素一致。「中心から半径 + 0.5 以内」などの式は、半径 4・9・16 などで一致しない。
  - **太さ 1 の線**: 幅 1.4 画素の帯。端点は画素の中心（+ 0.5）、終点側を半画素縮める。12 ケースの合計 xor 2。正確には、太さ 1.4 〜 1.4142 が合う。逆向き・45 度・浅い・急・短い線を含む。長さ 0 は何も描かない。**軸に平行な線**は、画素に揃えた帯: 行（列）は [y - 太さ/2, + 太さ)。太さ 1 は始点から終点の手前まで（逆向きなら、始点の次から終点まで）、太さ 2 以上は、小さい側から大きい側の手前まで。**太さ 2 以上の斜めの線**は、DX12 の（中心を通る）多角形と全画素一致で、変更なし。
  - **三角形・四角形の枠**: 頂点を中心にした、幅 1.4 画素の帯を、辺ごとに（端は四角、延長も短縮もしない）。6 ケースとも全画素一致。塗りつぶしは、元から全画素一致。
  - **角丸**: 四隅の楕円（中心は角から丸みの半径 + 0.5 内側、半軸は丸みの半径 + 0.25）の内側と、四隅の間の矩形。塗りは、丸み 8・2 で全画素、16x8 で 4 画素差。枠は、塗りの 4 近傍の境界の 1 画素（丸み 8・2 は全画素、16x8 は 16 画素差）。
  - **楕円**: 中点楕円アルゴリズムの変種（初期値・領域の切り替え・向きの入れ替えの組み合わせ）では一致しなかった。行ごとの式（半軸 + 0.25（横）・+ 0.5（縦）の楕円）で近似し、画素の 1〜2% が違う（塗りと太さ 1 の枠）。
  - **太さ 2 以上の円・楕円の枠**: 塗りの差や輪では再現できなかった（画素の約 20% が違う）。DxLib の中心が (X + 0.5, Y) に近い非対称な形で、多角形で描いているらしい。**未対応**（以前の経路のまま）。
- **直し**: 新しい役割クラス `CCanvasPixelShapes`（`Library/Platform/Render/Canvas/CanvasPixelShapes.h` / `.cpp`）に、整数座標・変換なし・AA なしの命令の規則を集め、`CCanvasShapePainter` が先に呼ぶ（扱わない形は何も描かずに `false` を返し、これまでの経路で描く）。円・楕円・角丸は、行ごとの区間を求めて矩形で描く（縦に同じ区間は 1 つにまとめる。半径は 2048 まで）。線は、軸に平行なら矩形、太さ 1 の斜めなら幅 1.4 の帯（`Canvas->Line`）。`mazigatiDX.vcxproj`・`.filters`・`Tools/CheckDX12Architecture.ps1` に登録。
- **確認**: 同じ調査を撮り直すと、整数の図形 66 ケースの xor の合計が 3449 -> 731 画素（DxLib の点いた画素の合計 20691 の 3.5%。66 ケース中 48 ケースが全画素一致）。線・円の塗りと太さ 1 の枠・三角形と四角形の枠・角丸は、ほぼ全画素一致。残りは、太さ 2 以上の円・楕円の枠と、楕円の近似。契約 `ForwardMeshContract` 276 項目（+26: 線の位置・向き・太さ、斜めの帯、円の画素数（塗り 10 半径・枠 7 半径）、半径 1 の十字、角丸の画素数、三角形・四角形の枠、AA・変換・太い枠は規則を使わない）が、Release・Debug で合格。変異 22 件のうち 21 件を検出（残る 1 件は、`Above.IsEmpty()` のときの `Right = -1` が内側を空にするので、判定を `&&` に変えても結果が同じになる、等価な変異）。
- **未対応・未測定**: 太さ 2 以上の円・楕円の枠。2D の変換（`Transform2D`）があるときは、この規則を使わず、これまでの経路。**AA の図形の枠**（`CircleAA` / `OvalAA` / `TriangleAA` / `QuadAA` / `RoundBoxAA`）は、DxLib との差が大きい（調査の worst: `RoundBoxAA` の太さ 1 の枠 420 画素、`QuadAA` の太さ 1 の枠 314、`CircleAA` の太さ 3 の枠 286、`OvalAA` 285、`TriangleAA` 270）。`BoxAA` の枠と同じ種類の、枠の置き方の差とみられる。次の候補。`LineAA` の水平線は、DxLib が +0.5 の位置（y + 0.5 を中心）で、DX12 は y を中心にしていた（直していない）。
- 再測定の道具: `Docs/AI_WORKFLOW/tools/shapes2d_probe_inject.py`（RenderState へ、`shapes2d_cases.txt` の表を展開して注入）-> Samples の Release をビルド -> `shapes2d_probe_run.ps1`（`-Only <名前の一部>`・`-Dump <名前>`・`-Export <ファイル>`）。終わったら、その `StageScenery.cpp` を `git checkout` で戻す。

## 2026-11-29: なめらかな 2D 図形（..AA）を、DxLib に合わせた（R6 の残り）

- 前の節（整数座標）の続き。残っていた AA の図形（`LineAA` / `CircleAA` / `OvalAA` / `TriangleAA` / `QuadAA` / `RoundBoxAA`）を、同じ方法（探針 + 画素の比較 + 取り出した画素での仮説の検証）で測って合わせた。2 回目の探針として、`tools/shapes2d_cases_aa2.txt`（71 ケース: 軸に平行な辺で帯の端を直接読める四角形・直角三角形、太さ 1〜6、整数と .5 の座標、円・楕円・線の追加）を足した。`shapes2d_probe_inject.py` は 2 つ目の引数でケースのファイルを、`shapes2d_probe_run.ps1` は `-CasesFile` で受ける。
- **DxLib の規則**（測って決めた。画素の濃さは、DxLib が 16 段階ほどに丸めるので、誤差 0〜4 までが一致）:
  - **AA の円・楕円は、正多角形**。分割数は、DxLib バックエンドが渡している `ResolveSegments`（1 辺のたわみが 0.25 画素以下、4 の倍数、12〜256。半径 8 -> 16、10.5 -> 16、20 -> 20、25 -> 24）、頂点は角度 0 から。**中心は (x + 0.5, y + 0.5)**。外接する半径は、塗りが **r + 0.5**、枠が外側 **r + t / 2**・帯の幅 **max(t, 1.2)**（太さ 1 だけ 1.2）。楕円も、半軸に同じ量を足した形の多角形。円の塗りの 7 つの半径（3.5〜25）で、画素の濃さまで一致した（差が 32 を超える画素は 0）。円は「半径 + 0.35 の円」でも近い値が出たが、それは、多角形のたわみの、半径による違いを平らにしただけで、半径が大きいほど差が残った。
  - **`LineAA`**: 両端点に **(+0.5, +0.5)**、終点側を **0.5 縮める**（整数座標の線と同じ）。太さはそのまま。水平・垂直の線が、画素の行にぴったり載る（DX12 は、2 行にまたがる半分の濃さだった）。斜めの線の横ずれの予想値（急な線 +0.315、斜め -0.1）が、測定（+0.316、-0.101）と一致した。
  - **三角形・四角形の枠**: 太さ 1 は、辺から内側へ幅 1 の帯。太さ 3 以上は、辺の外へ (t - 1) / 2、内へ t / 2 - 0.19（整数座標の軸に平行な辺での測定。幅は t - 0.69 ほど）。太さ 1.5・2・2.5 は、DxLib が帯の位置を整数に丸めるらしく不規則（1.5 は幅 3 の帯、2 は上下で位置が違う）で、合わせていない。塗りは、元から一致。
  - **`RoundBoxAA` の枠**: 太さ 1 は、辺から内側へ幅 1.25 の帯。太さ 1.5 以上は、辺を中心にした帯（元から合っている）。塗りは、元から一致。
- **実装**: 新しい `Library/Platform/Render/Canvas/CanvasAntiAliasRules.h` / `.cpp`（名前空間 `NCanvasAntiAliasRules`: `GetCurveFrameBand` / `GetPolygonFrameBand` / `GetRoundBoxFrameBand` / `GetSegments` / `GetEdgeWidth` / `GetLineSegment` / `InsetPolygon`、定数 `PointShift` `FillSpread`）に、位置と太さの規則を集め、`CCanvasShapePainter` が、AA の命令だけ、キャンバスへ渡す座標・半径・太さをこの規則で直す（描画先は、面積から端の濃さを決めるので、そのまま）。2D の変換（`Transform2D`）があるときも、DxLib と同じく、変換の前に規則を当てる。三角形・四角形の枠は、辺を内側へ寄せた点列（隣り合う辺の交点。小さすぎて寄せられないときは元の辺）に、帯の幅を掛ける。円・楕円の帯の幅は、多角形の辺に垂直な幅（頂点の向きの幅 x cos(π / 分割数)）へ直して渡す。`mazigatiDX.vcxproj`・`.filters` に登録。DxLib 側の `ResolveSegments` と同じ式を、`GetSegments` に写した（DxLib の境界の外なので、共有はしていない。式を変えるときは両方）。
- **確認**: AA の図形 103 ケース（`shapes2d_cases.txt` の AA 32 + `shapes2d_cases_aa2.txt` の 71）で、差が 32 を超える画素の合計が 14886 -> 1945。103 ケース中 88 ケースが 20 画素以下の差（円 23 ケースは 0〜8、線 25 ケースは 0〜5、楕円 15 ケースは 0〜18）。残りは、太さ 1.5・2・2.5 の三角形・四角形の枠（上の不規則な形）と、角丸の太さ 1.5 以上（16〜40）。契約 `ForwardMeshContract` 319 項目（+43: ルールの関数、線・円・楕円・三角形・四角形・角丸の渡す値、描かない入力）。前の `LineAA` の確認（座標がそのまま渡る）は、新しい規則（半画素）に直した。
- **変異テスト**: `Docs/AI_WORKFLOW/tools/aa_mutation_run.ps1`。77 件（規則 36 件、ペインター 41 件）のうち 73 件を検出。残り 4 件は、`R35`（頂点の鋭角で、外向き方向の長さの上限 0.25 を外す。鋭い三角形の動きは、DxLib で測っていないので検査していない。描画先の帯と同じ上限なので残す）、`R37`・`R38`（`InsetPolygon` の、動かした後の面積の検査。各辺の向きの検査が、同じ誤りを先に見つけるので、結果は変わらない）、`P45`（`DrawAntiAliasedFrame` の、太さ 0・NaN の検査。上流の検査で、すでに描かれない。念のための二重の検査）。1 回目の実行で `P27`・`P32`（楕円の、片方の半径だけ内側が無くなるとき）が残ったので、検査を足して検出した。変異の実行のあとは、ライブラリが最後の変異のままなので、ソースを戻したら、ライブラリを作り直してから、基準の検査を動かす。
- **未対応・次の候補**: 太さ 1.5・2・2.5 の三角形・四角形の枠（整数の位置へ丸める規則を探す）。太さ 2 以上の（AA でない）円・楕円の枠は、中心が縦に半画素ずれた非対称な形で、N 角形の帯でも一致しない（10〜46 画素の差）。`UIBrush` の枠を、BoxAA の内側 0.5 に合わせて、両バックエンドでくっきり出す案（DxLib の見た目が変わるので、相談してから）。
- 再測定の手順: 前の節と同じ（`shapes2d_probe_inject.py <worktree> [ケースのファイル]` -> Samples を Release でビルド -> `shapes2d_probe_run.ps1 [-CasesFile <ファイル>] -Export <ファイル>`）。終わったら `StageScenery.cpp` を `git checkout` で戻す。

## 2026-11-29: フォグを、DxLib と同じく、画素ごとに丸めて混ぜる（Island の海の色。R6 の残り）

- 前の節までの「残る差（原因を特定できていない）」のうち、Island の水の色を調べた。測り直すと、砂と草は全画素一致で、水だけが違った（R で約 20 段階。画面の約 2 割。DxLib (115,172,217)・DX12 (135,184,220)）。原因は、水（頂点アルファ 176・±260 の 1 枚の四角形）に、DX12 だけ、手前の画素まで霧が掛かっていたこと。
- **切り分け**: Island の海の色・アルファ・分割数を環境変数で変える一時的な分岐（`IslandScenery.cpp`。コミットしない）で撮った。海を不透明にすると、DxLib (52,135,224)・DX12 (81,152,227)。黒の海は DxLib (0,0,0)・DX12 (41,49,55)。白の海は DxLib (255,255,255)・DX12 (236,245,250)。DX12 だけ、約 23% の霧（霧の色 (174,208,234)）が掛かっている。海を 8 x 8 以上に分けると、DX12 も DxLib と一致した（頂点ごとの評価と補間が原因）。
- **DxLib の霧の規則**（RenderState に、一時的な探針 `--probe=fog` を足して測った。巨大な地面（±2000 の 1 枚）と巨大な壁を、白・霧の色は黒で描き、カメラ (0,3,0) から (0,0,20) を見て、各行の奥行きの式と、DxLib の値を比べた）:
  - 頂点ごとに、**0..1 に丸めない係数**（距離は (終わり - z) / (終わり - 始まり)、指数は exp(-密度 x z)、指数二乗は exp(-(密度 x z)^2)。z は、カメラから見た奥行きで、**カメラの後ろは負のまま**）を計算し、透視補間して、**画素ごとに 0..1 へ丸める**。線形は、巨大な 1 枚の面でも、画素ごとの式と 1 以内で一致した（z = 25.55 で 0.889 -> 227、z = 134.8 で 0.108 -> 28）。ユークリッド距離ではなく、奥行き z。
  - 指数・指数二乗は、巨大な 1 枚の面で、DxLib が「いつも 255（霧に隠れない）」「いつも 0（霧の色）」になる。角が前後 ±2000 離れていて、後ろの角が exp(+40) になるのを補間した結果（丸めていたら、中間の灰色になる）。この癖まで、同じ式で再現した。
  - 高さフォグの線形も同じ（巨大な壁で、画素ごとの式と全画素一致）。高さの指数・指数二乗は、Start より下だけ濃い式（元から DX12 と同じ）で、頂点の値の補間（どちらも、壁で一様な灰色 127）。
- **直す前の DX12**: 頂点ごとに 0..1 へ丸めて、さらに距離は max(0, z)（カメラの後ろを 0）にしてから補間していた。巨大な面では、遠い角が 1 になるので、手前の画素まで引きずられた（探針の線形・指数・指数二乗の地面が、ほぼ全行 127 の一様な灰色）。
- **直し**:
  - `GetFogFactor` / `GetHeightFogFactor`（`GeometryCommandHelpers.cpp`）: 丸めない係数。指数は、カメラの後ろの遠い点で無限大にならないよう、指数部を 80 までにする。`GetFogVisibility` / `GetHeightFogVisibility` は、その係数を 0..1 に丸めた値で、線・点の、頂点の色へ混ぜる従来の経路が使う。
  - GPU Forward（`ForwardMesh.hlsl`）: 頂点シェーダーが係数（`o.Fog.x` = 距離・`.y` = 高さ。丸めない）を出し、ピクセルシェーダーの `ApplyFog` が、補間した値を 0..1 へ丸めて、色へ混ぜる（距離 -> 高さの順。画像つきは、画像の色を掛けた後）。頂点の色への焼き込み（と、画像つきの「色 + 割合」）はやめた。
  - CPU の経路（`GeometryVertexSubmitter.cpp`）: 三角形は、画像なし・画像つきとも、`ShadowLit` 頂点シェーダーと、`Fog`（新しい。画像なし）/ `FogTextured`（画像つき）ピクセルシェーダーで描く。頂点の `Normal.x / y` に係数を、ピクセルの定数 b8（32 バイト）に、距離・高さの色（4 つ目 = 使うなら 1）を渡す。線・点は、従来どおり頂点の色へ混ぜる（画像つきの線・点は、フォグなしのまま）。影を受ける面は、フォグなしのまま。`FogTextured` の渡し方（`Specular` に色と割合）は変えた（`IShaderDrawSource.h` の説明も直した）。
  - Island の GPU と CPU の経路の比較（40 画素まで許す）に、巨大な海が入っているので、両方の経路を同じ方式にした。
- **確認**: 同じ探針を、直したあとの DX12 で撮り直すと、距離の線形・指数・指数二乗（巨大な地面）と、高さの線形・指数・指数二乗（巨大な壁）が、DxLib と全画素一致した（行ごとの最大差 0。画面中央の列で差が出る数行は、サンプルの文字）。CPU の経路（`--no-gpu-forward`）、半透明（頂点アルファ 128）と色つきの霧（霧 (30,60,200)・地面 (200,100,50)）も、差 0。Island の水は、DxLib と同じ (115,171,217)（`--island-fixed` でも同じ）。全サンプルの比較（`--fixed-delta-time`）で、Island の「差が 8 を超える画素」が 20.85% -> 3.35%（平均差 6.59 -> 2.96）。ほかのサンプルは、悪化していない（Shapes3D 4.56%・Inventory 2.61%・PixelEffects 1.28%・AI 1.88% は、前と同じ）。
- **検査**: 契約 `ForwardMeshContract` 344 項目（+25: CPU の経路の三角形が、画像なし・画像つきの両方で、フォグのシェーダー・丸めない係数（カメラの後ろ > 1・終わりの先 < 0・指数・指数二乗・高さ）・色の定数 b8・頂点の色とアルファを渡す、距離だけ・高さだけを切ったときの印、指数の上限、シェーダーの実行先が無いときの頂点の色への混ぜ方（0..1 に丸める）、影を受ける面はフォグなし、線は従来どおり）。画像検査（`RunDX12SampleImageTests.ps1`）の Island の GPU と CPU の経路の比較に、海の 4 画素が DxLib の (115,171,216)（誤差 3）であることを足した。変異テスト: 契約の変異 30 件（距離・高さの係数の式と丸め、指数の上限、シェーダーの経路・種類・色の定数・係数の位置・画像の段・頂点の色とアルファ、影を受ける面と線の除外、シェーダーの実行先が無いときの代替）を、すべて検出した（`fog_mutation_run.ps1`。実行先が無いのに呼ぶ誤りは、ヌル参照のクラッシュで検出）。HLSL の変異 10 件（`fog_hlsl_mutation.ps1`）は、9 件を画像検査で検出した（画素ごとの丸めを外す 3 件を、Island の海の基準画素が。色の向き・混ぜの欠落・係数の欠落の 6 件を、GPU と CPU の経路の比較が）。残る 1 件（`ForwardMesh.hlsl` の頂点シェーダーで、距離の奥行きを 0 以上に丸める）は、サンプルの場面では差が出ない（探針の巨大な地面では出る。CPU の経路の同じ誤りは、契約が検出する）。関連の全体検査 20 手順（Debug・Release）は、すべて合格。
- 道具: `Docs/AI_WORKFLOW/tools/fog_probe_block.cpp.txt`（探針。`--probe=fog --probe-fog=lin|exp|exp2 --probe-start --probe-end --probe-density --probe-hfog=... --probe-shape=wall --probe-grid --probe-vertex ...`）、`fog_probe_inject.py <worktree>`（RenderState へ注入）-> Samples を Release でビルド -> `fog_probe_run.ps1 -Variants '<引数>',...`（`-Out` へ列の画素を書く）-> `fog_analyze.py <結果> [間隔]`（式との比較）・`fog_diff.py <結果>`（DxLib と DX12 の差）。終わったら、その `StageScenery.cpp` を `git checkout` で戻す。シェーダー（HLSL）は、ビルド時にライブラリへ埋め込まれる（`mazigatiDXd\<構成>\EngineShaders\MazigatiEngineShaderSources.generated.h`）ので、HLSL を直したら、ライブラリを作り直してから撮る（検査用コピーの `EngineContent` を書き換えても、効かない。HLSL の変異を、検査用コピーで試したら、全部が「生き残り」に見えた）。`fog_mutation_run.ps1`（契約の変異テスト）・`fog_hlsl_mutation.ps1`（HLSL の変異。ワークツリーの HLSL を書き換えて Samples をビルドし、Island の基準画素で調べる）。
- **未対応・次の候補**: 影を受ける面と、画像つきの線・点は、フォグなしのまま（DxLib の振る舞いは測っていない）。`Camera`（差が 8 を超える画素 7.2%）・`Text`（文字の太さ）・`Shapes3D`（6.5%）・`Shadows`（6.6%）・`RenderState`（6.7%）・`Lighting`（5.4%）が、全サンプルの比較の上位。

## 2026-11-29（続き）: Clear が深度も消す・3D の線の太さ・Triangle3D / Line3D / Pixel3D にフォグを掛けない（R6 の残り。Camera・RenderState）

- 前の節の候補のうち、全サンプルの比較で差が最大だった Camera（差が 8 を超える画素 7.22%）から調べた。差の大半は、文字の太さ（別の既知の違い）で、残りが、次の 3 つ。いずれも、探針で DxLib を測って、規則を決めてから直した。
- **1. Clear が深度も消す**（Camera の上から見る図の、暗い三角形）: 上から見る図（深度つきの別の描画先）の格子線が、足跡の線（毎フレーム動く）の脇で、細い帯状に欠けていた。原因は、DX12 の `Clear` が色だけを消し、前のフレームの深度が残ること（足跡の線が手前の深度を残し、次のフレームの格子線が、その跡で深度に負ける）。**測定**: 近い赤い三角形 -> `Clear` -> 遠い緑の三角形を描くと、DxLib は緑が見える（`ClearDrawScreen` が Z バッファも消す）。DX12 は見えなかった（`ClearDepth` を足すと見える）。**直し**: `CDX12GameSurface::RecordClear`（画面・描画先・撮影の 3 つに共通）が、色を消したあと、その描画先の `ClearDepth` も呼ぶ。
- **2. 3D の線の太さ**（Camera の格子線）: DxLib の 3D の線は、1 画素の線より太い。**測定**: 向きの違う 16 本（長さ 60 画素。始点・終点は小数の位置）を、白で、黒に近い背景へ描き、画素の中心から線までの符号つきの距離を調べた。塗られた画素は、全部が、線に垂直な距離 0.6846 以下、塗られなかった画素は、0.6866 以上（向きによらない）。端は延ばさず、始点・終点の位置までの画素だけを塗る（線に沿った位置が 0 から長さまで）。つまり、**幅 約 1.37 画素の長方形で、画素の中心が入る画素を塗る**。塗られた画素は、すべて純白（部分的な濃さはない）。**直し**: 見た目の水準が compat（既定）のとき、`CGeometryVertexSubmitter::DrawWideLines` が、線のリスト（クリップ座標の 2 頂点で 1 本）を、`NGeometryCommand::ExpandLinesToQuads` で、半幅 0.686 画素の長方形（三角形 2 つ）に広げて描く。同次座標のまま、近い面（z = 0）と画面の 2 倍の外（NDC で ±2）で切ってから広げる（遠い端で、広げた幅が、float の精度で潰れない）。頂点の深度・W は、線の端のまま（深度は、線と同じ）。切った端の色・画像座標は補間する。Culling は、線ごとに三角形の向きが違うので、描く間だけ切る。頂点バッファの線（`PrimitiveBuffer3D`）は、CPU で広げられないので、そのまま。**確認**: 同じ 16 本を、直したあとの DX12 で撮り直すと、14 本が DxLib と画素単位で一致し、残る 2 本の差（2・7 画素）は、同じ画面の円の枠（別の既知の違い）が重なる所だけ。
- **3. Triangle3D / Line3D / Pixel3D に、フォグを掛けない**（RenderState の壁）: RenderState の部屋の壁（`Triangle3D`）が、DX12 だけ、高さのフォグ・距離のフォグで、下ほど青白くかすんでいた（DxLib は、壁の色のまま）。`RenderState3D.h` に「三角形（Triangle3D）・線（Line3D）・ビルボード（Billboard3D）には、DxLib の仕様で掛からない」とある仕様を、DX12 が守っていなかった。**測定**: 強い赤のフォグ（Linear 5..30）を掛けた場面で、同じ物を、フォグあり（左）・なし（右）で並べて描き、赤みの画素の数を数えた。DxLib で、フォグが掛からないのは、**`Triangle3D`（塗り・枠）・`Line3D`・`Pixel3D`**。掛かるのは、`Cube3D`（塗り・枠）・`Sphere3D`（塗り・枠）・`Capsule3D`・`Cone3D`（塗り・枠）・`Primitive3D`（三角形・線・帯・点）・`PrimitiveIndexed3D`。**直し**: `GeometryShapeCommands.cpp` の `FScopedNoFog` が、この 3 つの命令を描く間だけ、距離・高さのフォグを切る（抜けるとき、元へ戻す）。GPU Forward（三角形）も、CPU の経路も、同じ。API の仕様なので、見た目の水準によらない。**未測定**: `Billboard3D` と、画像を置く物（`BillboardPivot3D` / `BillboardQuad3D` / `Sprite3D` など）。仕様の文書は、`Billboard3D` を掛からないとするが、DX12 の実装は、まだ掛けたまま（要確認）。
- **結果**（全サンプルの比較、`--fixed-delta-time`。差が 8 を超える画素）: Camera 7.22% -> 4.32%（平均差 6.29 -> 4.21）、RenderState 6.65% -> 4.01%（5.08 -> 4.49）。ほかのサンプルは、変わらない（悪化なし）。残る上位: Text 6.91%、Shadows 6.62%、Shapes3D 6.44%、Lighting 5.37%、Materials 4.64%。
- **検査**: `ForwardMeshContract` 344 -> 378 項目（`TestWideLines`: 幅・端・垂直・深度と W・色・U の補間・近い面で切る・画面の外・長さ 0 の線・Culling の復元。`TestNoFogForTriangleLinePixel`: 3 つの命令 x GPU Forward / CPU の経路で、フォグなし・状態の復元。既存の「線は頂点の色へ混ぜる」検査は、`Primitive3D` の線へ移した）。画像検査（`RunDX12SampleImageTests.ps1`）に、Camera の上から見る図の格子線の画素（DxLib で測った色。足跡の線の跡の 6 画素と、幅 1.37 画素の線でだけ塗られる 8 画素）を足した。**変異テスト**: 線の幅の契約の変異（`wide_lines_mutation_run.ps1`）27 件のうち 24 件を検出。生き残った 3 件のうち、1 件（W の下限の検査を消す）は、近い面で切ったあとは W が必ず正なので同値。2 件（つなぎ方の復元・空のときの早期の戻り）は、元から冗長な処理（`Submit` が毎回つなぎ方を決め直す・空なら描画ループが回らない）だったので、コードを削った。フォグ免除の変異（`no_fog_mutation_run.ps1`）7 件の結果は、下の「確認」を参照。
- 道具: `Docs/AI_WORKFLOW/tools/wide_lines_mutation_run.ps1`・`no_fog_mutation_run.ps1`（契約の変異）。探針は、`TopView.cpp`（Camera の上から見る図）・`MainView.cpp` へ、環境変数（`TOPSKIP` / `TOPTEST` / `TOPCLR` / `FOGPROBE`）で切り替える一時的な分岐を足して測った（コミットしない。終わったら `git checkout` で戻す）。線の画素の解析は、画素の中心から線までの符号つきの距離（始点からの位置と垂直な距離）を、塗られた画素・塗られなかった画素で比べて、しきい値を挟む。
- **未対応・次の候補**: `Billboard3D` と画像を置く物のフォグ（測って、DX12 を合わせる）。`PrimitiveBuffer3D` の線の太さ。`Text`（文字の太さ。`Standard` の `Hello` は、DxLib の縦線が 3 画素・DX12 が 2 画素。DxLib の既定のフォントは、アンチエイリアスなし（0 / 255 の 2 階調）で、DX12 の既定は、アンチエイリアスあり。文字の送り幅も違い、折り返しの行数が変わる）、`Shadows`・`Shapes3D`・`Lighting`・`Materials`。

## 2026-11-29（続き）: 既存の数学・光の計算の精査（R7 の前。逆行列の特異判定・Substrate の環境光のエネルギー）
- **指示（利用者）**: 「見た目が変わるのは仕方ない。不具合でないなら DX12 の表現として残してよい」（R6 の残りの DxLib との画素比較は、ここで終了）。続けて「既存の機能は、数学的・物理的に正しいかを再精査する。既存が正しいと決めず、疑って進める」。R7 は、光・色・影の式の上に積むので、機能を足す前に、式を、独立した基準（倍精度・解析的な値）と比べた。結果と分類（不具合 / DxLib と同じだが物理的でない / 正しい / 近似の誤差）は [数学・光の精査](MATH_AUDIT.md)。
- **直した 2 件**: (1) `FMatrix4x4::TryInverse` が、行列式の絶対値 1e-8 以下を特異にしていた。0.001 倍の変換や、ピクセルの単位の正射影（幅 1280・高さ 720・奥行き 1000 で 4e-9）が、逆行列を持てず、`ScreenToRay` が false・モデルの読み込みが "Singular static mesh transform"・`FModelCollision::Raycast` が false になっていた（ルートモーションは、局所的に避けていた）。行列式を、各行の最大の成分の積に対する割合（1e-7）で比べる形に直した（アフィン変換は、平行移動の行を除く。NaN は断る）。(2) Substrate のまわりからの光の拡散が、鏡面が反射した残り（1 - フレネル）を引いていなかった。白い物が、白い炉の中で、1.58 倍を返した（斜めから見て、粗さ 0.05）。`DiffuseColor * ( 1 - EnvironmentFresnel )` に直した（C++ の `ShadeSlab` と HLSL の `SubstrateShadeSlab`）。
- **検査**: `Source/SelfTest/RunMathAuditTests.ps1`（`MathAuditContract`。52 項目。`RunAllChecks.ps1` に登録）。倍精度のガウス・ジョルダン法・解析的な値で、行列の逆行列・カメラの往復と視錐台・回転（オイラー角・`FromBasis`・`Slerp`・`FromToRotation`・`LookRotation`）・色・イージング・ライトの強さ・白い炉と方向ごとの反射率を調べる。修正前に、検査 11 件が失敗することを確かめ、変異（`TryInverse` 8 件・環境光 2 件）10 件をすべて検出（`Docs/AI_WORKFLOW/tools/math_audit_mutation_run.ps1`）。
- **検査の期待値が、式から取られていた**: `AssetSelfTestMaterial.cpp` の「つやのない緑は、base x 0.966 + 0.0145」は、環境光の誤りを写していた（説明の文は「鏡面が反射した 4% を引いたもの」）。解析的に解くと、直接光 0.85 x ( 0.96 base + 0.01 ) + 環境 0.15 x ( 0.96 base + 0.04 ) = 0.96 base + 0.0145 になり、説明の文と一致する。期待値を直した（0.9805 -> 0.9745・環境光だけの 0.156 -> 0.150）。
- **未対応の指摘**: `FQuaternion::Equals` の許容が内積にかかり、既定で 0.16 度まで「等しい」（呼び出し 32 か所）。距離フォグは奥行き（z）で決まる・色空間（光・混ぜ合わせ・フォグ・画像のフィルターが sRGB の値のまま。ミップは線形の光）・点光源の窓関数・鏡面の打ち切り（16）・影を受ける光の `saturate`。アニメーションの混ぜ合わせ・スキニング・Jolt・音・UI のレイアウトは、まだ精査していない（MATH_AUDIT.md）。
- **落とし穴**: 一時フォルダーのパスに `	`（例 `D:\ClaudeVerification	mp`）があると、アセットの自己確認の `console-builtin` が 3 件失敗する（パスの中の `	` が、タブとして解釈される）。`TEMP` は、`\scratch` のような名前にする。
- **push はしていない**。

## 2026-11-29（続き）: 水のシェーダー（後ろの不透明な物までの長さ `OpaqueThickness`・深度の画像 `CMaterialSceneDepth`・組み込みの `Water`・サンプル `Water`）と、凹凸のある法線の反射の折り返し
- **依頼（利用者）**: Qiita の海のシェーダー（深度による色と透明度・空の映り込みとフレネル・ノイズの波・遠くのちらつきの抑え）を使えるようにし、**平面以外のジオメトリにも使えるように**。設計は [マテリアルの「水・ガラス・霧」](MATERIAL.md)。
- **作ったもの**: Surface の入力ノード `OpaqueThickness`（この面から視線の先の不透明な物までの長さ。深度の差を、視線とカメラの向きの cos で割る）、`CMaterialSceneDepth`（不透明な形を、カメラから見た深度の画像へ描く。`CMaterialShadowMap` と同じ使い方）、`FMaterialSceneState::SetCamera`・`OpaqueDepth`、cbScene への `CameraForward`・`OpaqueDepth`、`Engine:/Materials/Surface/Water.gxmaterial`（Beer-Lambert の色と透明度・2 つのノイズの波・F0 = 0.02 の Substrate・岸の泡。`Tools/GenerateEngineMaterials.ps1`）、サンプル `Water`（平面の湖と、宙に浮かぶ水の玉。1 キーで深度・2 キーで玉・3 キーで時間）。波は、ワールドの座標の 3 次元ノイズ（`Noise3DNormal`）で、画素より細かい波は、位置の画面上の微分で消えるので、面の向きに依らない（元の記事は水平な平面を仮定した `ddy( length( v.xz ) )`）。
- **測って分かったこと**: (1) DX12 のピクセルシェーダーで `SV_Position.w` は、仕様の `1 / w_clip` でなく `w_clip`（約 30）だった。最初の版は、これで深度を書いて、水が全部「厚さ 0」になった。ワールドの位置から `dot( 位置 - カメラ, 向き )` で求める形にした（バックエンドに依らない）。(2) 凹凸のある法線の反射が、形の面の下へ潜り、地面の色を映して、水が暗い染みになった。見ている側へ折り返す形に直した（Substrate の C++ と HLSL。凹凸のある面すべてに効く）。(3) 1 回に描ける頂点の数に上限があり、9,409 頂点の地形が黙って描かれなかった。169 頂点の区画に分けた。
- **検査**: `AssetSelfTestMaterial.cpp` の `TestOpaqueThickness`（型・コンパイル・HLSL・深度の画像の段・能力が無いバックエンド・Water の読み込み）。`RunDX12SampleImageTests.ps1` の Water: 平らな底（水面の 2 下）で長さを灰色で見せ、解析的な `2 / |視線の y|` と画素を比べる（DxLib・DX12 とも 93 点で最大の差 0.6 / 255）。DxLib と DX12 の絵は、ほぼ同じ（平均 0.05、16 を超える画素 0.06%）。変異: シェーダー 6 件（`Docs/AI_WORKFLOW/tools/water_thickness_mutation_run.ps1`）・反射の折り返し 4 件（`math_audit_mutation_run.ps1`）、すべて検出。`MathAuditContract` に折り返しの 4 項目（56 項目）。
- **未対応**: 固定した材質（`CreateSurfaceSnapshot`）の深度の画像。水中の光の屈折・コースティクス・水に入ったときの波紋（記事の「今後」）。水面の動く頂点（高さの波）。
- **落とし穴**: プロジェクトの一覧は、`GenerateProjectFiles.bat` が、ファイルの順を入れ替えて大きな差を作るので、`mazigatiDX.vcxproj`・`Samples/Samples.vcxproj`（と `.filters`）は、新しいファイルの行だけを手で足した。ビルドの出力を取り違えると（ライブラリを作り直したあと、Samples を作り直さない）、古い絵を測ってしまう。
- **push はしていない**。

## 2026-11-30: 水の岸の泡が、陸との境で段になる問題（泡を縁で 0 から立ち上げる）と、水の作り方の調査
- **依頼（利用者）**: 「水と陸の間の泡の境界がハッキリしすぎてて違和感がすごい。陸になる時にパッキリ切れてるからだと思う。貼ったやつ以外の水の作り方色々調べて続けて欲しい」「式とかは論文とかもあるだろうから、そういうのも見てみて」。
- **原因**: 泡の帯が `saturate( 1 - 厚み / FoamDepth )` で、厚み 0（陸との接触線）で最大。不透明度が `max( 水, 泡 )`、泡は発光。水の面は接触線で深度に切られるので、泡が全強度のまま陸へ段で切れた（拡大した画像で確認）。
- **調べたこと**: 論文（Dupuy & Bruneton 2012・Tessendorf 2004/2023・Bosboom & Stive）・講演（Valve の Portal 2・Naughty Dog の Uncharted）・記事（ameye・Godot の gist・80.lv・Unity・UE フォーラム）。読めた範囲・読めなかったものは [WATER_SURVEY.md](WATER_SURVEY.md)。貼られた note の記事は前編で、深度の透明度の入口だけだった。
- **直したこと**（`Tools/GenerateEngineMaterials.ps1` の Water。ノードの追加なし）: 水深を、面に垂直な深さ `h = d * abs( n . v )` に。縁の重み `smoothstep( 0, EdgeSoft, h' )` を、水の不透明度と泡に掛けて、接触線で 0 に。泡は縁から `exp( -h' / FoamDecay )` で減り、ノイズでしきい値をずらして穴をあけ（レース状）、模様は波の法線で歪ませる（Valve）。泡は発光をやめて、拡散の面に（Dupuy & Bruneton は、泡を反射率 0.4 のランバート面とする）。水の縁は、周期で前後する（`SwashRange`・`SwashPeriod`・`SwashSpread`）。`FoamStrength` は無くなり、`EdgeSoft`・`FoamDecay`・`FoamRagged`・`FoamRipple`・`FoamRoughness` が増えた。
- **検査**: `AssetSelfTestMaterial.cpp` の `TestWaterShore`（接触線で不透明度 0・深さに沿った変化に段が無い・深い所は 0.92・泡は白で発光でない・同じ水深なら視線の角度に依らない・縁の往復）。変異 `water_shore_mutation_run.ps1`（H01〜H11）は、性質を壊す 9 件をすべて検出（泡の荒さだけを大きくする変異は、泡が深さの範囲の外へ出ないようにしたので、残る）。`opaque thickness` のドメインの検査は、ノードを出力につないでいない誤りがあり、直した（コンパイラは、出力につながったノードだけを検査する）。
- **落とし穴**: `GenerateEngineMaterials.ps1` を、Windows PowerShell 5.1 で動かすと、コミット済みの `RustedMetal.gxmaterial`（別の整形で保存されている）が、書式だけ変わる。意味は同じなので、`git checkout` で戻す（コミットしない）。
- **未対応**: 岸線のマスク・距離場（深度の方式の限界: 水面に近い砂州を岸と見る）、波頭の泡（頂点を動かす波が無い）、泡の時間の履歴、屈折・コースティクス、波長ごとの吸収（Pope & Fry の表は、数値を取り出せていない）。
- **push はしていない**。

## 2026-11-30（続き）: 頂点で動かす波（WorldPositionOffset・TravelingWaves）・ノイズの層・大きなメッシュの分割
- **依頼（利用者）**: 「ノーマルでの波もいいんだけど、やっぱり頂点で波作りたい。あとこの水も錆の時と同じで解像度が荒く見える。どうにかしてほしい。使用者がパラメータ調整しやすいようにしておいて。マテリアルエディタのUX改善も後のタスクに組み込んどいて」。最初に水専用のノードで設計を示したら、「この機能限定の実装ってすごく無駄なので、他でも使いまわせるような設計にしてほしい」。部品は、どれも「水」の名前を持たない汎用のものにした。
- **頂点シェーダー段**（コミット `5814369`）: Surface の出力 `WorldPositionOffset`（Float3。どの陰影でも）。つないだマテリアルだけ、グラフのうちオフセットに要る命令で、専用の頂点シェーダーを作る（`NMaterialHlsl::GetSurfaceVertexSource( Program )`。パラメーターは頂点シェーダーにも b6 で置く）。法線は、面に沿う 2 方向へ局所の 0.01 ずらした点も動かし、差分の外積で自動に求める。画素シェーダーだけのノード（画像・`OpaqueThickness`・`Noise3DNormal`・接線）はエラー。CPU は `NMaterialEval::DisplaceVertex`。
- **`TravelingWaves`**: 進む波の和（6 本、波長比 0.7、振幅と波長の比は一定、深い水の分散 `ω = sqrt( g k )`、`Steepness = 1` は物理の Gerstner の円の軌道、`Steepness * Σ k A <= 1` で折り重ならない、`Spacing` で格子より短い波を消す、`Up` で向きを変えられる）。式は GPU Gems 1 章（本文の式は画像なので、画像を読んだ）。論文の法線の式（各波の和）は、波が複数あると 1.4〜31 度ずれる近似だったので、使わない。
- **ノイズの層**: `Noise3D`・`Noise3DNormal` に `Octaves`・`Lacunarity`・`Gain`。画素シェーダーでは層ごとに画素の大きさで弱める。1 層のままなら、これまでと同じ命令。
- **大きなメッシュの分割**（`NShaderMeshSplit`）: 1 つの命令の上限（約 2,600 頂点）を超えるメッシュを、`DrawSurfaceMesh`・深度・影のパスが、何も知らせずに描かなかった（以前、水のサンプルの地形が消えた原因）。三角形の順のまま、分けて描く。
- **水とサンプル**: `Water.gxmaterial` は、頂点の波（`WaveHeight` ほか）・層つきの細かい波（`DetailOctaves`）。サンプルは、格子（`NShaderMeshes::MakeGrid`）1 枚の地形と湖、湖は `MeshSpacing` を入れたインスタンス、水の玉は `WaveHeight` 0 のインスタンス。`--water-debug-waves` で、動かした面の高さと法線を色で見せる。
- **検査**: `TestWorldPositionOffset`・`TestTravelingWavesNode`・`TestNoiseOctaves`・`TestShaderMeshSplit`（assets）、`MathAuditContract`（64 項目。波の倍精度の基準・折り重ならない・抑えを外すと折り重なる）、`SubstrateIntegrationMain`（生成した頂点シェーダーが D3DCompile でき、b4・b5・b6 を読み、DX12 のパイプラインになる。既定の GPU と WARP）、`RunDX12SampleImageTests.ps1`（`--water-debug-waves` を DX12 と DxLib で撮り、同じ式から解析的に求めた高さ・法線と比べる。最大の差: 高さ 1.2 段・法線 3.6 段）。変異: CPU 側 `vertex_offset_mutation_run.ps1`（13 件中 11 件を検出。残る 2 件は GPU だけの HLSL）、GPU 側 `vertex_offset_gpu_mutation_run.ps1`（Release のサンプルを作り直して両方のバックエンドで撮る）。
- **落とし穴**: (1) 定数の Speed = 1 だと、HLSL の速さの掛け算を外しても値が同じ（等価な変異）。測定用の速さを 0.7 にした。(2) DX12 は、画素シェーダーの b6 の定数を頂点シェーダーからも読めるので、頂点側の置き場を間違えても DX12 では気づかない（DxLib で撮る）。(3) PowerShell では `a * 255, b * 255` のカンマが掛け算より先に配列を作る。(4) HLSL の三項演算子は両方の枝を計算するので、`normalize( up )` が `up = 0` の定数で、ゼロ除算の警告になる。
- **後のタスク**: マテリアルエディタの UX 改善（`ROADMAP.md` の「後で入れる制作環境の改善」）。パラメーターの範囲・グループ・説明と、どのマテリアルにも使える調整パネルは、次に入れる。
- **push はしていない**。

## 2026-11-30（続き）: パラメーターの範囲・見出し・説明と、どのマテリアルにも使える調整パネル
- **依頼（利用者）**: 「使用者がパラメータ調整しやすいようにしておいて」。水だけでなく、どのマテリアルにも使える形にした（前の依頼「機能限定の実装は無駄」）。
- **やったこと**: パラメーターのノードに `Group`・`Description`・`Range`（.gxmaterial のキーも同じ）。コンパイルで `FMaterialParamSlot` へ写る。生成スクリプトの `Set-ParameterInfo`。マテリアルエディタは、見出しごとに区切り、範囲があればスライダー、説明はツールチップ（UX 改善の本体は後のタスク）。UI の部品 `CUIMaterialParameterPanel`（範囲のある数のパラメーターを、見出しごとに、名前と値の行とスライダーで並べ、動かすとマテリアルの値を変える。見出しの順は指定できる）。水の 25 個の数のパラメーターに、範囲・見出し・説明を付けた。サンプル `Water` は P（撮影は `--water-show-panel`）で、湖の水のパネルを出す（パネルの上ではカメラを動かさない）。
- **検査**: `TestParameterPanel`（assets）。変異 `parameter_panel_mutation_run.ps1`。
- **落とし穴**: スライダーの刻みに定数 0 を渡すと、Release の最適化で、`Step > 0` の中の割り算に定数が伝わり、C4723（ゼロ除算の可能性）の警告になる。刻みは、範囲の 1/1000（実行時の値）にした。
- **push はしていない**。

## 2026-11-30（続き）: R7 の始まり、3D を線形の光の HDR で描く（段階 A）
- **決めたこと（利用者）**: 「2D は従来のまま」。標準見た目だけ、3D を線形の光の HDR で描いてトーンマップし、2D・UI・文字は sRGB の値のまま重ねる（Unreal と同じ形）。互換見た目・DxLib は変えない。設計・検査の結果: `R7_COLOR_SPACE.md`。
- **やったこと**: 描画先ごとの「3D の区間」。3D を描き始めるとき、描画先を HDR の画像へ持ち上げ（アルファ 0）、3D は HDR へ描いてアルファに「触れた割合」を残し、2D・色の消去・ユーザーのシェーダー・画面の写し取り・フレームの終わりの前に、触れた画素だけトーンマップして書き戻す。部品: `CDX12SceneColor`（HDR の画像・写し・持ち上げ・書き戻し、`SceneColor.hlsl`）、`CDX12GeometryRenderer` の `BeginSceneSegment` / `EndSceneSegment`、パイプラインの鍵の `bSceneLinear` と `Geometry.hlsl` の `LINEAR_OUTPUT`、`CDX12SceneDrawRoute` / `CDX12OverlayDrawRoute`（3D の窓口は開け、2D のキャンバスは閉じる）、主画面・撮影・`CDX12GameSurface` の配線。
- **検査**: `CaptureContractMain.cpp` の `CheckSceneLinear`（Capture・NativeGame の両方、GPU と WARP）。2D だけの画素 2048 個が完全一致、灰色の 3D が倍精度の PBR Neutral の肩から 1 段以内・229 まで不変・白 241、2D と 3D の順序、半透明 1 枚・2 枚が線形の光の基準から 1 段以内、線と点、色の消去。見本 19 個で変更前と変更後を比べた（互換見た目は全部 1 画素も変わらない）。主画面の経路は `RunDX12SampleImageTests.ps1` の Geometry3D（互換見た目で 250 以上の画素が、標準見た目で 236〜244 になる数。区間の前は 106、後は 1437。しきい値 600）。変異 `scene_linear_mutation_run.ps1`（S01〜S16、すべて検出。S10 は鍵のハッシュと `==` の両方から外す: `==` だけでは、ハッシュが違う鍵どうしは比べられないので等価）。主画面へ描画先を渡さない変異は、見本の検査が検出（106 個）。
- **段階 A の範囲**: ユーザーのシェーダー・材質・模型（パイプラインの描画）は、区間を閉じてから従来どおり描く。見本の多くは見た目が変わらない。段階 B で、画像・頂点・光・フォグ・材質の色を線形にし、材質・模型・粒子を区間へ入れる。
- **落とし穴**: (1) 見本は時間で絵が動くので、`--fixed-delta-time=0.0166`（と `--water-fixed-time`・`--materials-fixed-time`）で撮る。(2) 標準見た目は、元から 3D の線を太らせない（互換見た目は DxLib の太さ）。見た目どうしを比べると線の太さの差が出るので、比べるのは「同じ見た目の変更前と変更後」。(3) 灰色 230 は基準が 229.535 で丸めの境目に近く、GPU で 229 / 230 に分かれる。(4) PNG を Python で読むときは、PIL が無いので、標準ライブラリで復号する（`-I` だと numpy も読めない）。 (5) 基本の 3D のパイプラインのキャッシュの上限（128）は、従来の版と 3D の区間の版で、別に数える（全体の上限を上げると、既存の検査「129 個目を断る」が落ちる。全体検査で見つかった）。
- **既知の限界**: 3D → 2D → 3D で同じ画素に描くと、2 回トーンマップされる（0.76 まで恒等なので、明るい所だけ）。描画先のパス（`CRenderTarget`）は区間を使わない。
- **push はしていない**。

## 2026-11-30（続き）: R7 段階 B1、模型・材質・組み込みのシェーダーも 3D の区間で描く
- **きっかけ**: 段階 A では、パイプラインで描くもの（模型・材質・組み込みの光とフォグ・粒子）が区間の外で、見本の多くは見た目が変わらなかった。材質を見せる見本（Materials・Water）は、場面を描画先のパスへ描いてからポスト処理するので、描画先のパスにも区間が要った。
- **やったこと**: シェーダーの描画に「区間用の版」を持たせた。`FGraphicsPipelineDraw(TransientDraw)::SceneLinearPipeline`・`FGraphicsPipelineDesc::bSceneLinear`（RGBA16F の 1 枚、触れた割合の積み方は `NDX12BlendState::ConfigureSceneCoverage` で基本の 3D と共有）。描く側（`CDX12GeometryRenderer`）は、版があり区間を使えるなら区間で、無ければ区間を閉じて描く。版を作るのは、`CDX12ShaderService`（組み込みは `BuiltIn.hlsl` の `…Scene` の入り口、ユーザー・材質は `SCENE_LINEAR_OUTPUT` でもう一度コンパイルしたもの）、`CDX12ForwardMeshRenderer`（`ForwardMesh.hlsl` の `…Scene`）。`CShader::CompileWithSceneLinearVariant` と、バックエンドの窓口 `MakeShaderWithSceneLinearVariant`（既定は版を無視）。材質は `MatEvaluatePixel` と `MatSceneOutput`（Surface・Particle だけ版を作る）。描画先のパスは、RGBA8 の 1 枚なら区間を作る（`CDX12RenderTargetPass::SetRenderLook`。消去・写し取りの前に閉じる）。`CDX12SceneColor` は、大きさごとの組（最大 4）を、最初の 3D で選ぶ（作った組の記述子は書き直さない）。`--dx12-look` の読み方を `NDX12RenderLook::GetRequested` に 1 つにまとめた。B1 の版は、計算は sRGB の値のまま、最後に線形の光へ直す（B2 で中身を線形の計算にする）。
- **検査**: `CaptureContract`（版つきのパイプライン: 白 241・229 以下そのまま・半透明は線形の光の基準・加算も触れた割合が付く・版なしは従来どおり）、`RenderTargetContract`（RGBA8 のパスでの区間・途中の消去・途中の写し・同じ大きさの組の使い回し）、`GraphicsPipelineContract`（版は RGBA16F の 1 枚だけ）、`ShaderMeshCacheContract`（組み込みのピクセルシェーダーごとの版）、`RunDX12SampleImageTests.ps1`（Lighting・Materials・Water・StaticModel が区間で描かれる数、Lighting と Materials は中間の明るさが 2 つの見た目で 100% 一致）。見本 25 個で、段階 A と B1 の互換見た目は 1 画素も変わらない。変異 `scene_pipeline_mutation_run.ps1`（B01〜B20 の 18 個、すべて検出。最初に残った 3 個は契約の検査を足して検出）。
- **落とし穴**: (1) 描画先のパスは、パスごとに大きさの違う描画先を受け持つ。大きさが変わるたびに同じ記述子を書き直すと、前のパスの命令が GPU で実行される前に書き換える危険があるので、大きさごとの組にした。(2) 描画先のパスの契約テストのリンクが、ライブラリの中の目的ファイルの破損で `LNK1163` になったことがある（作り直すと直る。LNK1103 と同類の不安定さ）。(3) 見本どうしを比べるとき、Materials・Water は描画先のパス、PostEffects は浮動小数点の描画先、Deferred は MRT なので、B1 の前後で変わり方が違う（PostEffects・Deferred は B1 でも変わらない）。(4) 加算の粒子は、線形の光で足すと、オレンジのまま明るくなる（sRGB の値で足すと黄白へずれていた）。芯が白い火は、段階 C の HDR の光で取り戻す。
- **push はしていない**。

## 2026-11-30（続き）: R7 段階 B2a、光の式を線形の光で計算する
- **きっかけ**: B1 の区間の版は、計算は sRGB の値のまま、最後に線形の光へ直すだけだった。
- **やったこと**: 組み込みの画素ごとの光と前方描画の模型の光の式を `EngineContent/Shaders/DX12/LightModel.hlsli`（`cbLight` と `LightSum`）にまとめ、C++ が 2 つのソースの前に置く（互換見た目は 1 画素も変わらない）。区間の版は、同じ入り口を `SCENE_LINEAR_OUTPUT` つきでコンパイルしたもの（`LIGHT_COLOR` が色を線形の光へ直す）。色（材質・光・環境光・明るさ・頂点・画像・フォグ）を線形へ直し、光を線形で足し、和を丸めない（HDR）。影を受ける光と受けない光も丸めずに足す（精査の 12 番）。前方描画の模型は、頂点シェーダーにも区間の版（GPU スキニングの段階ごとの版は、初めて使うときに作る）。効果の材質は、線形の光で掛けて丸めない。詳細: `Docs/R7_COLOR_SPACE.md` の「段階 B2a」。
- **検査**: `CaptureContract` の `CheckSceneLighting`（前方描画の模型 8 例）と `CheckSceneBuiltIns`（組み込み 4 例）を、倍精度の基準と比べる（GPU と WARP。1 段以内）。`ForwardMeshContract`（区間の版の頂点・ピクセルシェーダー）。見本 22 個で、互換見た目は 1 画素も変わらない。見本の画像の検査の MidShare は、Lighting から外した（光の式が変わったので、中間の明るさも変わってよい）。変異 `scene_light_mutation_run.ps1`（L01〜L21。21 個すべて検出）。
- **落とし穴**: (1) 互換見た目の明るさに合わせて決めた光（太陽 + 補助光 + 環境光の和が 1 を超える場面）は、標準見た目で暗めになる（sRGB の値で足すと明るすぎた）。段階 C の露出で合わせる。(2) `GetGeometry3D()` は、撮影の `Begin` と `End` の間だけ有効。(3) `-File` で渡すと、カンマ区切りの配列は 1 つの文字列になる（見本の撮り比べのスクリプトは、同じ PowerShell の中で `&` で呼ぶ）。
- **push はしていない**。

## 2026-11-30（続き）: R7 段階 B2b、材質を線形の光で計算する
- **やったこと**: 材質の区間用の版で、`MAT_COLOR`（`Helpers.hlsli`）が、色の出力（層の `BaseColor`・`Emissive`・`Subsurface`、Unlit の発光、粒子の色）・光の色（`MatLighting`）・環境マップ・粒子の頂点の色を、線形の光へ直す。グラフの中は sRGB の値のまま（定数のノードに色の印が無いので、色の出力の手前で直す）。`MatSceneOutput` は、そのまま書く。精査の 11 番（点光源の減衰・鏡面の上限）は、光の単位と一緒に段階 C で決める。詳細: `Docs/R7_COLOR_SPACE.md` の「段階 B2b」。
- **検査**: `CaptureContract` の `CheckSceneMaterial`（材質のシステムが作った HLSL を GPU と WARP で描き、CPU の `NMaterialEval` → `NMaterialSubstrate::Shade` を線形の光で計算した基準と比べる。7 例）。見本 22 個で、互換見た目は 1 画素も変わらない。見本の画像の検査は、Materials・Water を Differ で数え、錆のデータの段の検査は 1 段より違う画素を数える。変異 `scene_material_mutation_run.ps1`（M01〜M14。14 個すべて検出）。
- **落とし穴**: (1) パイプラインは、使わない定数の枠を断る（パラメーターの無い材質は、b6 を読まない）。検査は、シェーダーの反映（`D3DReflect`）で、読む枠だけを渡す。(2) Bash のヒアドキュメントで書いた Python は、`\\n` が `\n` に半分になり、C++ の文字列に本物の改行が入った（Write で書く）。
- **push はしていない**。

## 2026-12-01: R7 段階 C1、露出
- **決めたこと**（利用者）: 露出の既定は固定の +0.25 段（自動露出は API で選べる）、bloom は既定で弱くオン、材質の点光源は標準見た目で物理的な減衰。経緯は `Docs/R7_COLOR_SPACE.md` の「段階 C の決めたこと」。
- **やったこと**: `FSceneExposure`（Core）・`IRenderLookSettings` と `CRenderLookSettingsSubsystem`（どのバックエンドでも値を持つ）。DX12 のプラットフォームが、フレームの初めに読んで、主画面・描画先のパス・撮影の描画器へ倍率を渡し、書き戻しが、3D の光に掛けてからトーンマップする（ルートの定数 b0）。描画器の既定は 1 倍、アプリの既定は +0.25 段。
- **検査**: `CheckSceneExposure`（GPU と WARP）、アセットの自己検査の `TestRenderLookSettings`、見本の画像の検査（Lighting を Differ へ、Geometry3D の期待値を約 4300 へ、主画面の白が約 244）、`RenderTargetContract` の露出。変異 `scene_exposure_mutation_run.ps1`（E01〜E14。14 個すべて検出）。
- **落とし穴**: `move_windows_off_main.ps1` は終わらない。検査のたびに起こすと残り続ける（1 つだけ起こして、終わったら止める）。
- **自動露出**（選べる。`FSceneExposure::Mode = Auto`）: 書き戻しの前に GPU で 3D の輝度の幾何平均を測り（16 x 16 → 1 画素）、1 x 1 の露出を、対数で時間をかけて `AutoKey / 平均` へ近づける（範囲に収める）。`CheckSceneAutoExposure`。
- **次の予定**: 材質の点光源の物理的な減衰（光の単位）。

## 2026-12-01（続き）: R7 段階 C2、bloom
- **やったこと**: `FSceneBloom`（Core。既定は弱くオン: 強さ 0.25・しきい値 1）と、`IRenderLookSettings` の `SetSceneBloom` / `GetSceneBloom`。`CDX12SceneColor::Resolve` が、書き戻しの前に、露出を掛けた光のしきい値を超える分を、半分の大きさへ取り出し、5 段まで縮め、足し戻して広げ、書き戻しで光へ足す（`SceneColor.hlsl` の `BloomBrightPS`・`BloomDownPS`・`BloomUpPS`）。描画器（主画面・描画先のパス・撮影）の既定は、にじませない。詳細: `Docs/R7_COLOR_SPACE.md` の「段階 C2」。
- **検査**: `CheckSceneBloom`（全画素を倍精度の基準と比べる。GPU と WARP）、`RenderTargetContract`、アセットの自己検査、見本の画像の検査（Lighting・Materials の領域の平均の明るさ）。見本 6 個で、互換見た目は 1 画素も変わらない。変異 `scene_exposure_mutation_run.ps1` の L01〜L18（18 個すべて検出）。
- **落とし穴**: (1) 表の記述子が、まだ作っていない画像を指すと、無効な記述子になる。置き場は、最初に空の画像で埋める。(2) 見本の撮り比べは、`--dx12-look` のような起動オプションを増やさず、一時的に既定の強さを 0 にしたビルドで撮った（撮ったら戻して確認した）。
- **次の予定**: 材質の点光源の物理的な減衰（光の単位）。
- **push はしていない**。

## R7: CORTAO の prepass を公開計算 API で動かす（2026-12-04）

- **何を作ったか**: `FComputeTextureSlot::ArrayCount`（既定1、2〜8は書き込み画像だけ）で、`RWTexture2D<uint> x[8] : register(u0)` のような UAV 配列を宣言できる。dispatch の `FComputeDispatch::TextureViews` には要素ごとに一つずつ並べ、`Texture` が無効値の要素は何も書かない空の UAV になる。`Texture2D<float3>`（3成分）の読み取りは、RGBA8／RGBA16F の読み取りスロットで受け付ける。[契約](R1_COMPUTE_TEXTURE_RESOURCES.md#書き込み画像の配列と3成分の読み取り)
- **実装の要点**: パイプライン登録で reflection の `BindCount` とスロットの `ArrayCount` を照合し（バッファは1のまま、無制限は拒否）、ルートシグネチャの範囲の数を `ArrayCount` にする。キューは要素ごとに連続した記述子を作って一つのテーブルへ渡し、空の要素は書式だけを持つ null UAV で埋める。遷移は空でない要素だけ。同じ画像の同じ段を複数の要素に割り当てること、従来の `Textures`（ハンドルだけ）で配列を使うことは拒否する。
- **検査**: `RunComputeDxilTests.ps1` に3成分と配列の項目を追加した（末尾・途中の空の要素、隣のスロット、上限と範囲外、バッファ配列と読み取り配列の拒否、不正な提出の拒否）。`RunCortaoPrepassTests.ps1` は公式 prepass の DXIL を公開 API と Direct3D 12 の直接実行で動かし、8種類の寸法（奇数・1画素を含む）の全段・全画素を比べる（実機と WARP で77項目、Debug／Release とも失敗0）。変異検査は14件で、初回の生存1件（読み取り配列の拒否）は検査を足して検出した。
- **落とし穴**: 契約の実行ファイルは `x64/<構成>/mazigatiDX.lib` にリンクするので、`FComputeTextureSlot` の大きさが変わったあとはライブラリを作り直さないと、既存のミップ検査まで失敗する。変異ごとにも作り直す。公開 API には任意の値の R32Float 画像を計算で読めるように渡す経路がなく、prepass の検査は深度を定数の描画先で与える（法線は画素ごとに変える）。
- **次**: 主処理とフィルターの接続（次の節で完了）。残りは、フレームワーク（+Z）と CORTAO（−Z）の前方の規約の合わせ込み、Deferred の名前付きパスでの間接光への適用。Chickxel との統合は将来の課題で、まだ始めない。

## R7: CORTAO の主処理とフィルターを公開計算 API で動かす（2026-12-04）

- **何を作ったか**: プログラムに固定する sampler（`FComputeSamplerSlot`、`CreateComputePipelineWithSamplers`）、読み取り専用の三次元 R16_UINT 画像（`CreateComputeTexture3DR16UInt`、`EComputeTextureDimension`）、R8_UNORM の二次元画像（`CreateComputeTextureR8UNorm`）、能力フラグ（`bR16UIntRead3D` / `bR8UNormRead` / `bR8UNormReadWrite` / `bIntegerSampling`）。公式の主処理・フィルターの DXIL が、変更なしで登録され、動く。
- **実装の要点**: 整数形式は `SHADER_SAMPLE` の対応を報告しない（R16_UINT の support1 に無い）ので、整数の標本化は `D3D12_OPTIONS14.AdvancedTextureOpsSupported` で判定する。パイプライン登録は、reflection の `D3D_SIT_SAMPLER` を番号で宣言と照合し、`Texture3D` は読み取り専用のスカラー uint だけを R16UInt の三次元スロットへ対応づける。静的 sampler の境界色は透明な黒（整数でもゼロ）。キューは三次元の SRV を作り、画像の種類・次元が宣言と合わなければ提出前に拒否する。
- **検査**: `RunComputeDxilTests.ps1`（標本化4通り、三次元の全値、R8_UNORM の全画素、拒否、sampler 上限は s16 と9個のシェーダーで規則だけを確かめる）、`RunCortaoPassesTests.ps1`（公式の主処理とフィルターを直接実行と全画素で照合。5つの寸法、実機と WARP、25項目）。共有部品は `CortaoNativeProbe.h`（直接実行）と `CortaoContractCommon.h`。変異は27個を入れ、生き残りは次の3種類で、いずれも等価か実機の対応に依存する: sampler の重複拒否（個数と照合で先に拒否される）、整数標本化の能力ゲート（この機器は対応している）、取得時の次元の二重確認（登録時の検査が先に拒否する）。
- **落とし穴**: `std::max` は Windows のマクロと衝突するので `( std::max )` と書く。契約の実行ファイルは構成ごとのライブラリにリンクするので、変異のあとは必ずライブラリを作り直す。
- **次**: 前方の規約の合わせ込み（フレームワーク +Z と CORTAO −Z。視点空間法線の Z の反転、射影と逆射影、`CGBuffer` の正規化した線形深度を二重に線形化しない）、Deferred の名前付きパスで可視率を間接光へ適用。Chickxel との統合は将来の課題で、まだ始めない。
- **push はしていない**。

## R7: 描画命令の Dispatch（フレームの途中で計算シェーダーを動かす、2026-12-05）

- **何を作ったか**: `FDrawContext::Dispatch( TArrayView<const FComputeDispatch> )`。新しい命令 `EDrawCommand::Dispatch`（番号 106）が、計算ごとのパイプライン・グループ数・バッファ・画像・ミップ範囲つきの画像を、番号の値のまま命令の中へ写して持つ（`DrawDispatchData.h/.cpp` の `NDrawDispatch::Encode / Decode`。1 命令に 64 個の計算、1 回の計算にバッファ・画像それぞれ 64 個まで）。記録のあとで呼び出し側の配列を手放してよい。
- **実行**: `IRenderSurface::RecordCompute`（既定は false）。DX12 は `SubmitPendingMainCommands`（主画面の記録を確定）→ `CDX12ComputeQueue::SubmitCompute` の順で同じ DIRECT キューへ出すので、先に記録した描画は古い内容を読み、あとの描画は結果を読む。描画スレッドを挟む窓口は、先行する 2D 命令を確定してから同期して提出する。描画先パス・撮影中・フレーム外・不正な命令は false で、その命令だけを飛ばして続きを描く（警告）。DxLib は計算を持たないので警告を出して飛ばし、Null は取り出せるかだけ検査する。
- **使い方の決まり**: 描画先（PushTarget〜PopTarget）・影の絵・3D の並べ替えの範囲（BeginScene3D〜EndScene3D）の外で使う。提出するだけで完了は待たない（計算の保留は同時に 8 件までなので、1 フレームの計算は 1 つの命令にまとめるとよい）。
- **検査**: `RunDrawDispatchTests.ps1`（記録・取り出しの全値、箱の間での順序、拒否された提出と壊れた命令の読み飛ばし、Null、実 GPU と WARP で「先の画像は古い・後の画像は結果・同じ命令の 2 つ目も実行・デバッグ層に警告なし」）。窓は表示しないので、画面には何も出ない。変異（主画面の記録を確定せずに計算を出す）は、先に描いた画像が結果を読んで落ちることを確かめた。
- **次**: CORTAO の前方の規約のアダプター（深度とフリップした法線を作る描画の一手）、Deferred の名前付きパスに G バッファ → prepass → main → filter を並べて、間接光だけに可視率を掛ける。
- **push はしていない**。

### 計算が書ける画像を資産にする（CComputeTexture、2026-12-05）

- **何を作ったか**: `CAssetSubsystem::CreateComputeTexture( Name, Width, Height )` → `CComputeTexture`（RGBA8、不透明な黒から始まる、毎回別の画像）。`ITextureBackend::CreateComputeTexture`（既定は InvalidHandle）と `ITextureDrawSource::GetTextureResource`（既定は false）を足し、DX12 だけが実装する。`CComputeTexture::GetTextureResource` が、`FDrawContext::Dispatch` の Textures に渡す GPU 資源の番号を返す。
- **なぜ**: Dispatch で書いた画像を、ふつうの画像（ShaderTexture / Image）として、あとの描画が読むため（CORTAO の可視率を Deferred のライティングが読む経路の土台）。DxLib は作れず nullptr なので、呼び出し側は計算なしの経路（可視率 1）へ戻す。
- **検査**: `RunDrawDispatchTests.ps1` が、CTextureAssetStore から作った画像を Dispatch で書いて、同じ登録番号で読めること、不正な大きさ・未知の番号の拒否を、実機と WARP で確かめる（35 項目）。


### 環境遮蔽（CORTAO）を Deferred へ接続（2026-12-05）

- **何を作ったか**: `CAmbientOcclusion`（`Library/Framework/Render/AmbientOcclusion`）。`Create( Assets, Name, W, H )`・`Record( CommandList, GBuffer, Camera )`・`GetTexture()`。アダプターは `EngineContent/Shaders/AmbientOcclusion/OcclusionInputs.hlsl`（G-buffer → 透視射影のデバイス深度と、視点空間の法線の Z 反転）。DXIL・表は `EngineContent/AmbientOcclusion/`（`Tools/BuildAmbientOcclusionShaders.ps1`、`-Check` あり）。`NMath::Log2` を足した。`Build/mazigatiDX.props` の `CopyDxcDlls` が `dxcompiler.dll` / `dxil.dll` を出力先へ複写する。出典は `THIRD_PARTY_NOTICES.md` だけに書く。
- **見つけた穴**: `CDX12PlatformSubsystem` が `IRenderSurface::RecordCompute` を転送していなかった（契約の検査は面を直に使うので、見えなかった）。実アプリで「描画命令 106（Dispatch）が拒否された」警告が出て、可視率が空のままだった。転送を足して解決。
- **Deferred サンプル**: キー 5 で入切（既定は切。Forward = Deferred の画像比較を保つ）、`--deferred-ao`、`--deferred-view=6`（可視率の表示）。ライティングは `t5` を読み、空の環境光と月の回り込みの光にだけ掛ける。
- **検査**: `RunCortaoConstantsTests.ps1`（公式の populate との照合 365 項目、変異 5 件を検出）。実アプリは隔離したデスクトップで撮影して確認。
- **次**: Substrate の点光源の距離減衰・光の単位（先に単位を確認する）。
- **push はしていない**。

## 描画の待ち行列が満杯のとき、フレームを捨てない（2026-12-07）

- **見つけたこと**: 多数の物を描く負荷用の場面（Shapes3D に、立方体 `Cube3D` を足した一時の変更。コミットしていない）で、DX12 は、約 4000 個で時々、5000 個以上でいつも、フレームを捨てた（`DX12 frame dropped: game commands failed`。ログに理由は出ない。120 回続くと終了する）。DxLib は、2 万個でも描ける。
- **原因**: 描画スレッドの待ち行列（`COrderedTaskQueue`）は、4096 件で満杯になる。ゲーム側が速く積むと、待たずに積んだ描画（`Render.QueuedDraw`）で埋まり、2D の命令の束（`Render.CanvasBatch`。64 命令ごと）を積めなかった。`CThreadedRenderSurface::Flush` は、断られると、フレームを失敗にしていた（同期呼び出しの `CRenderCommandThread::Execute` は、満杯でも待って出し直す）。待たずに積む描画（`Render.QueuedDraw`）は、断られると同期の描画へ戻るとみられ、これは落ちない（2 万個の場面で `DrawGeometry` の同期が、223 回から 3914 回へ増えた）。
- **直したこと**: `Flush` が、命令の束を共有の持ち物にして渡し、断られたら、描画スレッドが追いつくまで待って（`WaitForCommands`）出し直す（4 回まで。待てない・終了中のときだけ失敗）。出し直しのコピーは、持ち主の数を増やすだけ。1 フレームの命令の上限（65536）を超えたときは、1 フレームに 1 回、警告を出す（これまでは、理由なしに捨てていた）。検査: `RenderThreadContractMain.cpp` の `TestCapacity`（満杯の待ち行列で、200 命令の束が待って、全部実行される。直す前のライブラリでは失敗する。116 項目）。
- **測った値（Release、DX12 標準、`--no-vsync`、立方体を足す）**: 0 個 = 2.94 ms（床）、5000 個 = 13.5 ms、2 万個 = 73 ms（13 FPS。直す前は、5000 個以上が全フレーム捨て）。DxLib は、5000 個 = 3.8 ms、2 万個 = 12.8 ms。DX12 は、1 個あたり 約 2〜3.6 マイクロ秒の CPU（記録と実行）で、DxLib の 6〜15 倍（DxLib は、1 個あたり 0.14〜0.49 マイクロ秒）。画面の外の物を描かない（カリング）か、まとめて描く（インスタンス描画）ことが、効く場面。
- **次**: 視錐台カリング（利用者が選んだ段階 1）。いまは、シーンに「いまのカメラ」も、物の大きさ（境界）も無い（カメラは、描画命令の流れの中だけにある）ので、実装の形（物が境界を持つ・命令の流れのカメラを追う）を決めてから進める。
- **push はしていない**。

## 描画 1 回あたりの CPU の時間を下げる（2026-12-08）

利用者が「まず DX12 の描画コストを下げる」を選んだ。視錐台カリングは、その後。

- **測り方**: 立方体 5000 個の負荷用の場面（上の節と同じ、一時の変更）を、DX12 標準・Release・`--no-vsync` で動かし、外から標本を取る道具（プロセスの外から、スレッドを止めて、スタックを集める。管理者権限は要らない）で、描画スレッドとゲームスレッドの時間を見た。道具と手順は、`Docs/AI_WORKFLOW/tools/` の側に残す（コミットしない）。
- **見つけたこと**: 描画スレッドが、全体の足を引っ張っていた（ゲームスレッドは、約半分の時間、待っていた）。描画スレッドの時間の大半は、`ID3D12Device::GetDeviceRemovedReason`（カーネルへ入る。1 回 約 184 ns）だった。1 回の描画の中で、PSO の取得・転送領域の確保（頂点・添字・定数ごと）・画像や頂点バッファの取得が、それぞれ確認するので、1 回の描画で 5 回ほど呼んでいた。
- **確かめ方**: 確認を一時的に外して測ると、`Render.QueuedDraw` は 5000 件で 9.21 ms から 4.85 ms へ（1 件 1.81 µs から 0.94 µs へ）、フレームの間隔は 13.2 ms から 8.6 ms へ。つまり、確認が、描画 1 回の時間の半分近くだった。
- **直したこと**: `FDX12RemovalCheckScope`（`Library/Platform/DX12/Device/DX12RemovalCheck.h`）を足した。区間（描画 1 回）の中では、最初の確認の結果を覚え、同じデバイスへの確認には、その結果を返す（同じスレッドの中だけ。同じデバイスで入れ子にしたら、外側の結果を使う。区間の外は、これまで通り、毎回デバイスへ尋ねる）。描画の入口（`CDX12GraphicsPipelineDrawer::Record` / `RecordTransient`、`CDX12GeometryRenderer::DrawInternal` / `DrawBufferGeometry`）で区間に入り、描画の中で呼ばれる 5 か所（`CDX12UploadArena::Allocate`、`CDX12GraphicsPipelineStore::AcquirePipeline`、`CDX12TextureStore::AcquireGraphicsTexture`、`CDX12BufferStore::AcquireGeometryBuffer`、`CDX12GeometryPipelineStore::GetOrCreatePipeline`）は、`NDX12DeviceRemoval::IsRemoved` を使う。描画 1 回につき、確認は 1 回になる。
- **測った値（5000 個）**: `Render.QueuedDraw` 9.21 ms から 6.03 ms（1 件 1.18 µs）、フレームの間隔 13.2 ms から 9.9 ms。絵は変わらない（確認を 1 回にまとめただけ）。
- **注意**: 確認を「描画 1 回」より長い区間（フレーム全体など）にまとめれば、あと約 0.9 ms 減るが、描画の途中で喪失したときに、同じフレームの残りの描画が、そのまま積まれる（フレームの終わりの提出で、失敗として分かる）。まだ、やっていない。
- **ファイル名の注意**: `Tools/CheckGameRenderDependencies.ps1` が、`DX12Device` を含む名前の取り込みを禁じるので、ファイル名は `DX12RemovalCheck`（`DX12DeviceRemoval` にすると、撮影の検査が失敗する）。テストのプロジェクト（`ComputeContract` / `RenderBufferContract`）は、ライブラリの `.cpp` を直接コンパイルするので、新しい `.cpp` を足してある。
- **次の候補を測った結果（2026-12-09）**: ①光の定数を、同じフレームの間は載せ直さずに使い回す案は、描画スレッドで 4.90 ms から 4.81 ms（約 2%）しか縮まず、フレームの間隔は、ゲームスレッド側が長い（約 9 ms）ので変わらなかった。仕組みが増える割に効かないので、入れていない。②ゲームスレッドは、5000 個で約 8 ms（1 個 1.6 µs）で、特に重い所はなく、広く散らばっている（立方体の頂点の組み立てと確保、描画ごとの有限の検査、定数の組み立て、命令の複写と待ち行列への積み込みなど）。立方体の頂点列の使い回しは約 0.06 ms（0.7%）、有限の検査をまとめる案は約 0.16 ms（2%）、2 つ合わせて約 0.22 ms（2.4%）で、どれも小さいので入れていない。③描画ごとのデバイス喪失の確認を、フレームに 1 回へ減らす案も、あと約 0.9 ms だが、描画の途中で喪失したときの安全が弱くなる。小さな最適化は、ここで打ち止め。これ以上は、構造を変える案になる（同じ形の描画をまとめて 1 回にする実体化 = R9、見えない物を描かない視錐台カリング、描画の命令をまとめて積む）。
- **描画 1 回ごとの入れ物の使い回し（2 つ目）**: 描画スレッドで、描画のたびに作っていた、パイプライン宣言の複写・画像の配列・定数アドレスの配列を、描画器が持つ 1 つの入れ物（`FDX12GraphicsDrawScratch`）に集めて使い回す。描画が終わるたびに、COM の参照は手放し、配列の領域だけを残す。5000 個で、`Render.QueuedDraw` は 6.03 ms から 4.91 ms、フレームの間隔は 9.9 ms から 8.65 ms。DX12 のサンプル画像（Release、251 項目）と、グラフィックスパイプラインの契約（cpu・既定 GPU・WARP）は、変わらず通る。描画の保管場所（`MaxPooledStorages`）を 8192 に増やす案は、効果がなかったので戻した。
- **push はしていない**。

## 視野の外の図形を、描かずに省く（視錐台カリング 段階 1）（2026-12-09）

利用者が、DX12 の描画コストを下げる続きとして、視錐台カリングと、同じ形の描画をまとめる実体化（R9）の両方を選んだ。まず視錐台カリング。

- **何を作ったか**: `CGeometryViewCulling`（`Library/Platform/Render/Geometry/GeometryViewCulling.h/.cpp`）。3D の図形の命令（Cube3D・Sphere3D・Capsule3D・Cone3D・Triangle3D・Line3D）が、頂点を作る前に、図形のローカルの箱を、描くときと同じ変換（ワールド・ビュー・射影・画面のずれ）で、クリップ座標の 6 つの面と比べる。1 つの面の外へ完全に出ていれば、何も描かずに成功として戻る。判定を、命令を実行する側（命令の流れ）に置いたので、シーンに「いまのカメラ」や、物の境界を足さずに済んだ（カメラは `PushCamera` / `PopCamera`、ワールドは `WorldMatrix` の流れに従う）。公開の API は変えていない。
- **安全側にした点**: 画面の縁へ 4 画素の余裕（線の太さのため）と、行列を掛ける順序の違いによる丸めの誤差ぶんの余裕を持たせた。丸めの余裕は、W の割合でなく、計算に使った値の大きさの割合にした（W の割合だと、透視射影で遠くの深度が詰まるので、遠い面の判定が効かなくなった。検査が見つけた）。影の絵を描いている間は判定しない（光から見た範囲が要る）。有限でない値や、作り手が断る値（半径が負・分割数が範囲外）は、省かずに、これまでどおり断る。
- **基準の経路**: `--no-view-culling`、または `CGeometryCommandExecutor::SetViewCulling( false )`。省いた数は `GetNumCulledDraws()`。
- **まだの対象**: Model3D・Mesh3D・Quad3D・ビルボード・材質つきの描画・シェーダーの描画。モデルやメッシュは、境界を持たせてから（`ModelAnim` などは、次の描画に結びつくので、描画と一緒に省く必要がある）。
- **測った値（立方体 5000 個、Release、DX12 標準、`--no-vsync`、省く・省かないを交互に 3 回ずつ、中央値）**: ほぼ全部が視野の外のとき、フレームの間隔は 9.14 ms から 3.00 ms（床は 2.94 ms）、描画は 5093 から 93。全部が視野の中のときは、9.22 ms と 9.27 ms で、差は誤差の中（立方体 1 個あたり約 10 ns）。
- **検査**: `ForwardMeshContractMain.cpp` の `TestViewCulling`（外・中・端・カメラの後ろ・遠い面の外・正射影・画面のずれ・ワールド行列・カメラの押し引き・影の絵・不正な入力が、切っても切らなくても同じ）と、`TestViewCullingNeverHidesVisibleBoxes`（乱数のカメラと箱 4000 件。独立の計算で、「箱の中の点が視野の中なら、省かれない」。厳密に外の箱の 99.7% を省く）。契約は 433 項目が通る。DX12 のサンプル画像（Release）は 251 項目が通り、絵は変わらない。書式（2239 ファイル）と、描画の依存の検査も通る。
- **注意**: 新しい `.cpp` は `mazigatiDX.vcxproj` と `.filters` に足してある（足さないと、契約のリンクで未解決になる）。
- **push はしていない**。

## 続けて来た同じ状態の立体図形を、1 回の描画にまとめる（R9 の第一歩）（2026-12-09）

視錐台カリングの次に、同じ形の描画をまとめる方を作った。まとめるのは命令を実行する側で、公開の API は変えていない。

- **何を作ったか**: `CGeometryShapeBatch`（`Library/Platform/Render/Geometry/GeometryShapeBatch.h/.cpp`）。面を塗る立方体・球・カプセル・円錐（`Fill` つき）の三角形を、状態（ワールド・カメラ・ライト・フォグ・深度・合成・明るさ・アルファ）が同じ間、1 つの配列に並べ、まとめて 1 回の `Submit` で出す。図形ごとの描画は、定数の組み立て・命令の複写・待ち行列への積み込み・転送領域の確保・描画の記録が、1 回ごとに要る（立方体 1 個あたり約 2.6 マイクロ秒）。これを、図形の数から、まとめた数へ減らす。
- **いつ出すか**: 状態を替える命令・ほかの種類の描画（2D・画像・シェーダー・材質・モデル・描画先の命令など）・命令の列の終わり。`CCanvasDrawExecutor` が、`CanBatchShape( View )` が false の命令の前と、列の終わり（描画先を戻す前）で `FlushShapeBatch()` を呼ぶ。`CGeometryCommandExecutor::Execute` も、まとめられない命令の前に自分で出す。モデルを描く関数と、描画の状態・実行先を替える setter（`SetBlend`・`SetGeometry`・`SetForwardPath`・`BeginShadowCasting` など）も、先に出してから替える。1 回の上限は 16384 頂点（転送領域の 1 ページ 1 MiB に、頂点と定数が収まる大きさ）。
- **なぜ同じ画素か**: 1 回の描画の中の三角形は、並べた順に描かれる。頂点（位置・色・画像座標）も並びも、まとめる前と同じ（検査で 1 つ残らず比べている）。状態が同じ間だけまとめるので、ワールド行列・ライトなどの定数も同じ。
- **視野の外の図形**: まとめる列へ足さない（カリングは、各命令の中で、足す前に判定する）。頂点を作る段階で断られる図形（分割数が範囲外など）も、足さずに断る（前後の図形は、そのまま続けてまとめる）。
- **出せなかったとき**: まとめた描画が失敗したら、図形ごとに出し直す。それでも断られた図形があれば、警告を 1 回出す（図形ごとの命令名は出ない）。GPU の経路が失敗すると、`Submit` の中で CPU の経路へ 1 回だけ落ちる（まとめない場合と同じ）。
- **基準の経路**: `--no-shape-batching`、または `CGeometryCommandExecutor::SetShapeBatching( false )`。`CGeometryCommandExecutor` の既定は「まとめない」で、`CCanvasDrawExecutor` が、既定で有効にする（`--no-shape-batching` で切る）。
- **本物の GPU の実体化（インスタンス化）ではない**: 描画の呼び出しは減るが、1 つの描画の頂点は、まとめた分だけ送る。インスタンス化は、シェーダー・PSO・ルートシグネチャへ踏み込むので、後にする。
- **まだの対象**: Triangle3D・Line3D・Quad3D・ビルボード・材質つき・シェーダーの描画・モデル。線の立体図形（`Fill` なし）は、まとめない（線の太さの処理が別）。
- **測った値（立方体 5000 個を、間隔 0.1 の格子で全部視野の中に置く、Release、DX12 標準、`--no-vsync`、まとめる・まとめないを交互に 3 回ずつ、中央値）**: フレームの間隔は 10.94 ms から 3.91 ms（床は 2.94 ms）、開く時間（open）は 7.9 から 3.05 ms、描画の仕事は 5093 から 85 個、`Render.QueuedDraw` は 4.97 から 0.45 ms/フレーム。「まとめない」側の 10.9 ms は、カリングの測定の 9.2 ms より高いが、同じ時刻に交互に測っているので、比べられる（機械の負荷の差）。
- **画像が同じこと**: `--fixed-delta-time=0.0166` で時間を固定し、同じ場面（Shapes3D + 立方体 5000 個）を、まとめる・まとめないで 2 回ずつ撮って、画素ごとに比べた。差は 0 画素（同じ設定の 2 回も同一）。時間を固定しないと、撮影は実行ごとに変わる（11 万画素違う）ので、比べられない。
- **検査**: `ForwardMeshContractMain.cpp` の `TestShapeBatching`（18 項目）。既定は 1 個ずつ・100 個が 1 回・上限での分割（600 個が 2 回）・状態の命令で区切る・混ぜた並びの頂点が 1 つ残らず同じ（CPU の経路。位置・色・画像座標・順序・つなぎ方・合成）・断られた図形と省いた図形の扱いが同じ・まとめた描画の失敗の落とし先・setter の前に出す・どの命令がまとめられるか。契約は 451 項目が通る（前は 433）。`RunDrawDispatchTests`（実機と WARP）35 項目、DX12 のサンプル画像（Release）251 項目、書式（2241 ファイル）、描画の依存の検査も通る。
- **注意**: 新しい `.cpp` は `mazigatiDX.vcxproj` と `.filters` に足してある。撮影専用の実行（`--capture`）は窓を出さない（監視で `visible=False` を確かめた）が、サンプル画像の検査の窓は出るので、移動ツールが要る（`TEMP` と `TMP` の両方を、ツールの見る場所へ合わせる。`GetTempPath()` は `TMP` が先）。
- **未確認**: Debug、`project.exe` の `-Platform` の検査、`RunAllChecks`、まとめる検査の変異試験。
- **push はしていない**。

## 視野の外のモデルとメッシュを、描かずに省く（視錐台カリング 段階 2）（2026-12-09）

図形（立方体・球など）だけだったカリングを、モデル（`Model3D`・固定姿勢の `ModelPoseSnapshot3D`）と、登録したメッシュ（`Mesh3D`）へ広げた。公開の API は変えていない。

- **箱の持ち方**: `FStaticModelDrawView` に `bHasBounds` / `BoundsMin[3]` / `BoundsMax[3]` を足した（モデルの手元の座標。配置の前。いまの姿のすべての頂点を包む、軸に平行な箱。包むだけで、ぴったりとは限らない）。`bHasBounds` が false（箱を持たない実行先・頂点が有限でない個体）のモデルは、どこにあっても描く。
- **箱の作り方（`CStaticModelStore`）**:
  - 動かない個体（共有の頂点をそのまま貸すもの）: 登録のとき、`FResource::Bounds`（頂点の箱）を 1 度だけ作る。
  - 変形済みの頂点を貸す個体（CPU の変形・アニメーション・骨の上書き・非表示）: 姿勢を作り直すとき（`BuildDeformed`）に、そのスナップショットの全頂点（非表示の範囲の頂点も含む）の箱を作る。姿勢が変わらない間は、作り直さない。
  - GPU スキニングの個体: 骨の行列ごとに、「その骨が効く（重みが 0 より大きい）頂点の、骨の変形の前の箱」（`FSkinGeometry::BoneBounds`。形状の割合・非表示で形状が替わるときに作り直す）を持ち、いまの骨の行列で動かして重ねる（`MoveBoneBounds`）。スキンの位置は、重みの合計が 1 の骨ごとの位置の足し合わせなので、骨ごとの箱を骨の行列で動かした箱の中に、必ず入る（凸包）。個体ごとの結果は、骨の行列の版が変わったときだけ作り直す（`FInstanceRig::SkinBounds` と、鍵・版・骨の行列の版。同じ形状を共有する個体でも、骨の姿勢が違えば、箱は別）。浮動小数点の丸めのぶん、相対 1e-5 だけ広げる。
- **省くところ（`CGeometryModelCommands`）**: `DrawModel` は、アニメーションの時間と配置（`SetStaticModelAnimTime` / `SetStaticModelPlacement`）を設定し、ビューを取ってから、ワールド行列を個体の配置にして、視野の外なら描かずに戻る（状態の設定は、描いても省いても同じ）。固定姿勢を描く `DrawModelView`（`ModelPoseSnapshot3D` と、材質効果の `DrawModelViewAt` が通る）も、同じ判定をする。`Mesh3D` は、これまでの検査（添字・有限）のついでに、参照される頂点の箱を作り、検査を通ったあとで、視野の外なら省く（範囲が正しくないメッシュは、視野の外でも、これまでどおり断る）。
- **省かない場合**: 箱が無い・材質範囲が添字を覆わない（描く側の検査に任せて、断られ方を変えない）・影の絵を描いている間（`CGeometryViewCulling` の既存の規則）・`--no-view-culling`。
- **数**: 省いた個数は、図形と同じ `GetNumCulledDraws()` に数える。
- **測った値**（Release・DX12・群衆サンプル `--character-copies=N`・`--capture`・各 2 回・交互）: 全員が視野の中（既定の並び）では、省く仕事も、省くものも無いので、コストは見えない（N = 200: 描画の間隔 13.4 ms（省く）／13.4 ms（省かない）、N = 1000: 67.6 ／ 67.8 ms）。横に 4 倍へ広げて、視野の外を増やした 1000 体では、間隔が 58.1 → 33.6 ms、ゲームスレッドの「開く」が 26.0 → 12.6 ms、GPU の待ちが 31.9 → 20.8 ms。（広げる引数は、測るときだけの一時パッチで、戻してある。）
- **画像が同じこと**: `--fixed-delta-time=0.0166` で撮った 1280x720 の絵が、省く／`--no-view-culling` で 0 画素の差（N = 200・1000 の既定の並び、広げた 1000 体を 2 回ずつ）。DX12 のサンプル画像の検査（`RunDX12SampleImageTests.ps1`、Release）は 251 項目合格。
- **検査**: `ModelRigContractMain.cpp`（286 項目）: `SkinnedMatchesDeformed` に、「GPU スキニングのビューの箱と、変形済みのビューの箱が、描く頂点をすべて包み、広すぎない」を足したので、既存の多数の場面（基準の姿・骨を動かす・アニメーション・形状・非表示・複製・骨の影響の無い頂点）で、箱が試される。`TestViewBounds`: 骨組みなしの静的なモデルは頂点の箱そのもの・骨組みつきで動かないうちは同じ・骨を動かすと箱がついてくる・同じメッシュを共有する 2 体で、1 体だけ動かしても、もう 1 体の箱は動かない・材質の色を上書きした個体の変形済みビューの箱。既存の検査 1 つ（`Model3D` の配置が、フレームの位置のために覚えられること）は、配置 x = 3 のモデルが、その検査のカメラの視野の外で、描かれなくなったので、配置 x = 1（視野の中）に直し、視野の外のモデルが「描かれない・エラーでない・配置は覚えられる」検査を足した。`ForwardMeshContractMain.cpp`（475 項目。前は 451）: `TestModelViewCulling`（視野の中・縁をまたぐ・外・CPU の経路・GPU スキニングのビュー・箱が無い・影の絵・材質範囲が正しくない・省いたあとに配置が戻る・`DrawModelView`）と、`TestMeshViewCulling`（中・外・参照される頂点だけで箱を作る・範囲が正しくなければ視野の外でも断る・省いたあとに配置が戻る）。
- **注意**: ストアの箱は、描く側（GPU のスキニング・CPU の変形）と同じ式でなければならない。式を替えるとき（骨の行列の並び・重みの正規化・形状の足し方）は、`TestGpuSkin` の「箱が包む」検査が崩れる。
- **変異試験**（8 件、ライブラリを 1 件ずつ作り直して検査。全部、検査が落ちた＝生き残り 0）: 骨の中心の項を 0 にする・骨の向きの広がりを絶対値にしない・骨の行列の版が変わっても箱を作り直さない・変形済みの箱を先頭の 1 頂点だけで作る（以上、`TestGpuSkin` の「箱が包む」）・箱が無くても省く・省かない（`DrawModelView`）・メッシュの箱を最後の頂点だけで作る・材質範囲が正しくない view も省く（以上、`ForwardMeshContractMain.cpp`）。
- **未確認**: Debug、`project.exe` の `-Platform` の検査（窓が移せないので、頼まれるまで走らせない）、`RunAllChecks`（重いので走らせていない）。
- **push はしていない**。
