# エディターを閉じずに C++ を変更する

Windows x64 のエディターで、プロジェクト直下の `LiveCoding` にある C++ をビルドし、実行中のツールを差し替える。Visual Studio の C++ ビルドツールが必要。エディターは `x64/Debug/Editor.exe` または `x64/Release/Editor.exe` から起動する。対象は `--assets` で指定した Assets の親、または既定のプロジェクト。

## サンプルを試す

1. ワールドに箱を置いて選択する。
2. 「ツール」→「C++ をコンパイルして反映」または **Ctrl+Alt+F11** を押す。初回の操作で DLL を読み込む。設定ファイルやフォルダーを開いただけではビルドしない。プロジェクトの C++ が直接動くので、信頼できるソースを使う。
3. 上部に `C++  #1` が出たら「ツール」→「選択に C++ を実行」を押す。サンプルは選択物を親の Y 軸に沿って 0.25 m 持ち上げる。`Ctrl+Z` で位置を戻せる。
4. [ProjectModule.cpp](../LiveCoding/ProjectModule.cpp) の `Step` を `0.5f` に変更して保存し、もう一度コンパイルする。表示が `#2` に変わり、実行回数を保って次の実行から 0.50 m 動く。
5. 「ツール」→「C++ をアンロード」で停止する。既に反映した編集はワールドに残る。

別プロジェクトで使う場合はサンプルを `<ゲーム>/LiveCoding/ProjectModule.cpp` にコピーする。内部のサブフォルダーも含めて `*.cpp` がビルドされる。ビルドスクリプト、ツール用プロジェクト、共通ヘッダーはエディターのあるツリーから使う。

## 更新時の動き

- [ビルドスクリプト](../Tools/BuildLiveModule.ps1) はゲーム本体から独立した [プロジェクト](../Tools/LiveCoding/LiveModule.vcxproj) を使う。出力は `Saved/LiveCoding/<世代>/` に分離する。ビルド中は旧版を動かし続ける。診断は同じフォルダーの `Build.log` で、上部の結果にカーソルを置くと場所を確認できる。
- エディターはゲームスレッドの更新時に `GetLiveModuleAPI` が返す [関数表](../Library/Framework/LiveCoding/LiveModuleAPI.h) を確認する。ビルド失敗、読み込み失敗、版やサイズの不一致、必須関数の欠落、`Prepare` の失敗では旧版と保存済み状態を維持する。
- エディターが保持する `double` 64 個の状態は `StateVersion` が一致するときに複製して渡す。意味を変えるときは版を上げる。版が異なると状態は初期化される。ワールドの Undo とツール内部の実行回数は別に管理する。
- `Update` には [そのフレームだけの値](../Library/Framework/LiveCoding/LiveModuleFrame.h) が渡る。選択物の位置変更を要求できるのは明示的な実行時だけ。非表示の物やメッシュ編集中の物には適用しない。文字列やポインターを次の呼び出しへ持ち越さない。
- 処理は同期的に完了させ、DLL 外に関数ポインターや実行中のスレッドを残さない。モジュールのクラッシュを隔離する仕組みはない。読み込みに失敗した世代の `Prepare` が取得したリソースは、その関数内で解放する。

## 対応範囲と検査

[UE の Live Coding](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-live-coding-to-recompile-unreal-engine-applications-at-runtime) の操作を参考にした。切り替える単位はこのエディター用の DLL。ゲーム本体やエンジンの任意の関数の書き換え、既存クラスのメモリ配置変更、オブジェクトの再生成には対応していない。実行時に必要な Windows の処理は [WindowsLiveModule.cpp](../Editor/Source/LiveCoding/Windows/WindowsLiveModule.cpp) にまとめた。

テストリポジトリを `Source/SelfTest` に置いた環境で、次の検査がサンプルのビルド、旧版の継続、別実装への変更、状態の引き継ぎを調べる。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunEditorLiveModuleTests.ps1
```
