# プロジェクトで描画 API を選ぶ

**エディターの「プロジェクト」メニューを開き、「描画 API」で名前を選ぶ。** 英語では `Project` の `Graphics API` 欄。 次回エディターやゲームを起動したときから有効になる。実装が組み込まれていれば、ソース編集や再ビルドは不要。ゲームの実行中に GPU デバイスを交換する機能はない。

エディターは編集対象の `Assets` と同じ親フォルダーの `Config/ScreenConfig.json` を変更する。「描画 API」にカーソルを合わせると保存先を確認できる。別のゲームを編集するときは `Editor.exe --assets="D:/Games/Example/Assets"` のように起動する。保存する直前にファイルを読み直し、ほかのキーを引き継ぐ。既存の設定を読めない場合、別のフォルダーを探して書き換えることはない。

## ファイルで指定する場合

`Config/ScreenConfig.json` の `Rendering.GraphicsAPI` を一つ変える。既存の `Viewport` やほかの設定はそのまま残す。テンプレートと Samples にも同じ設定がある。

```json
{
  "Rendering": {
    "GraphicsAPI": "DX12"
  }
}
```

|値|動作|
|---|---|
|`Auto` または項目なし|起動環境の既定値を使う。通常のビルドではエディターとソリューションの project は DX12、ゲーム単体の直接起動は DxLib。|
|`DX12`|Direct3D 12 で表示する。|
|`DxLib`|DxLib で表示する。|
|`Null`|ウィンドウを作らずに検査する。設定ファイルと起動引数でだけ明示できる。|

選択名は大文字小文字を区別しない。`Forward`、`Forward+`、`Deferred`、`Deferred+` は [シーンの描画方式](R3_DEFERRED.md) であり、API とは別の設定。Vulkan、D3D11、Metal はまだ実行先として登録していない。

## DX12 の見た目

「プロジェクト」メニューの「DX12 の見た目」で「互換（Compat）」か「標準（Standard）」を選ぶ。DX12 を使うエディターとゲームがそれぞれ次の起動時に読み込む。プレビューとゲームの条件をそろえるには設定を保存してからエディターも再起動する。エディターは起動時に見つけた `Assets` または `--assets` で開いたプロジェクトからこの設定を読み、ウィンドウのサイズはエディター側の設定を保つ。

```json
{
  "Rendering": {
    "GraphicsAPI": "DX12",
    "Look": "standard"
  }
}
```

`Rendering.Look` の省略時は `compat`。既存の見た目を保つ。`standard` では HDR 描画を使い、[カメラや領域ごとのブルーム](EDITOR_WORKSPACE.md#ポストプロセスボリューム)や[自動露出](EDITOR_WORKSPACE.md#自動露出)を設定できる。ゲームからは `FSceneExposure::Mode` に固定の `Fixed`、基本測光の `Auto`、または [ヒストグラム測光](R7_COLOR_SPACE.md#ヒストグラム測光)の `Histogram` を選べる。両方の自動測光で[明暗別の順応速度と測光マスク](R7_COLOR_SPACE.md#方向別の順応と測光マスク)を使える。`--dx12-look=compat` または `--dx12-look=standard` を明示すると起動引数が優先される。エディターへ明示した引数はそこから再生するゲームにも渡す。DxLib と Null の描画は変わらない。

## 起動の優先順位

1. `/p:MazigatiBackend=dx12` などで固定したビルド。ゲームの設定と引数を無視する。
2. `--backend=dx12` などの明示指定。今回だけ設定を上書きする。Visual Studio の個人用引数も同じ扱い。
3. `Rendering.GraphicsAPI`。エディター自身の設定が `Auto` なら、編集するプロジェクトの設定から利用可能な描画 API を読み取る。検査用の `Null` は編集画面に引き継がない。
4. `--backend-default=dx12` などの既定値。ソリューションの共有デバッグ設定のほか、別ウィンドウでの再生でエディターの描画 API を引き継ぐ。ビューポート内の再生はエディターと同じ API に固定する。
5. アプリが `NGameMain::FOptions::PreferredGraphicsAPI` に指定した組み込み済みの実装。エディターはガラスと水面を表示できる DX12 を優先する。
6. 組み込み済みの描画実装を一覧の先頭から選ぶ。画面を出せない Null へ自動で切り替えることはない。

起動ログの `Backend: DX12 (Rendering.GraphicsAPI)` などで選択元を確認できる。初期化の失敗、未知の名前、ビルドから除いた実装、値のない引数や同じ引数の重複では起動を中止する。従来との違いは、誤った起動指定を DxLib として扱わなくなったこと。設定ファイル全体が見つからないか JSON として読めない場合は従来通り警告して既定設定を使う。

## 実装を追加する側

[BackendSelection.cpp](../Library/Platform/BackendSelection.cpp) の一覧が名前、組み込み条件、OS サービスの組み合わせの共通の登録先。実装の番号・ビルド条件と、対応するデバイス、描画命令、アセットなどの実装を用意する。[移植の手順と未対応の依存](BACKEND_PORTABILITY.md) も参照する。

- `NBackendInfo::GetAvailable()` はこのビルドの選択肢を返す。機器の初期化の成功を保証しない。ゲームのビルドがエディターと異なる場合、最終的にゲーム側で選択を検証する。
- `NGraphicsSettings::Load / Save` はプロジェクトの設定を読む、または次回起動用の名前を保存する。値は実際に起動した `NBackendInfo::Get()` と分けて扱う。
- `CStartupBackend` がアプリのサブシステム生成前に一度選択を公開し、終了後に解除する。同じスレッドの入れ子の起動処理は同じ設定を借りられる。異なる設定で上書きすることはできない。
- `Tools/RunAllChecks.ps1 -SkipBuild -Filter "graphics API selection *"` は全実装を含む Samples のコピーで、設定・起動引数・未指定・不正な指定を検査する。アセットの自己検査で保存、他のキーの保持、実行中の選択の保護を検査する。

[UE の Windows プロジェクト設定](https://dev.epicgames.com/documentation/en-us/unreal-engine/windows-settings-in-the-unreal-engine-project-settings) を参考に、ビルドに含める候補と起動時の選択を分けた。
