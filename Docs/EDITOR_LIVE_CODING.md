# ゲームとエディターを閉じずに C++ を変更する

Windows x64 の開発環境で、`LiveCoding` 以下の C++ モジュールを実行中に差し替える。Visual Studio の C++ ビルドツールが必要。DLL はプロセス内で直接実行するため、信頼できるプロジェクトでだけ使う。

## ゲームで試す

開発ツリーのルートで次を実行する。`Debug` は `Release` でもよい。

```powershell
.d\Debug\project.exe --backend=dx12 --live-coding --live-coding-watch
```

1. `--live-coding` を付けると直接 Game シーンに入り、初回のビルドを始める。黄色い太陽の周りを青い惑星が回る。左上に `C++ #1` と表示されたら、惑星の速さが毎秒 45 度から 90 度に変わる。デバッグ窓は F1 で開ける。
2. [GameModule.cpp](../LiveCoding/GameModule.cpp) の `PlanetSpeed = 90.0f` を `PlanetSpeed = -150.0f` に変えて保存する。`#2` に進み、その場で逆回転に変わる。惑星の位置、ボール、モジュールの実行時間は引き継がれる。
3. `--live-coding-watch` を省いた場合は保存後に **Ctrl+Alt+F11** を押す。監視中も手動で再ビルドできる。F11 単独は全画面の切り替え。
4. 失敗すると `Failed, previous active` のまま前の速度で回り続ける。修正後に再ビルドする。Esc でシーンを出ると監視と DLL の使用が終わり、次の入場では状態を初期化する。

監視だけを指定してもビルドしない。通常起動や配布物に開発用のツールは不要。監視対象は `LiveCoding` 以下のファイルとフォルダー。保存の通知が 350 ミリ秒途切れたところでまとめて処理する。ビルド中の保存も次の一回にまとめる。出力先は監視範囲外に置く。

## エディターで試す

エディターは `x64/Debug/Editor.exe` または `x64/Release/Editor.exe` から起動する。対象は `--assets` で指定した Assets の親、または既定のプロジェクト。

1. ワールドに箱を置いて選択する。
2. 「ツール」→「C++ をコンパイルして反映」または **Ctrl+Alt+F11** を押す。初回の操作で DLL を読み込む。設定ファイルやフォルダーを開いただけではビルドしない。プロジェクトの C++ が直接動くので、信頼できるソースを使う。
3. 上部に `C++  #1` が出たら「ツール」→「選択に C++ を実行」を押す。サンプルは選択物を親の Y 軸に沿って 0.25 m 持ち上げる。`Ctrl+Z` で位置を戻せる。
4. [ProjectModule.cpp](../LiveCoding/ProjectModule.cpp) の `Step` を `0.5f` に変更して保存し、もう一度コンパイルする。表示が `#2` に変わり、実行回数を保って次の実行から 0.50 m 動く。
5. 「ツール」→「C++ をアンロード」で停止する。既に反映した編集はワールドに残る。

別プロジェクトで使う場合はサンプルを `<ゲーム>/LiveCoding/ProjectModule.cpp` にコピーする。内部のサブフォルダーも含めて `*.cpp` がビルドされる。ビルドスクリプト、ツール用プロジェクト、共通ヘッダーはエディターのあるツリーから使う。

## 更新時の動き

- [ビルドスクリプト](../Tools/BuildLiveModule.ps1) はゲーム本体から独立した [プロジェクト](../Tools/LiveCoding/LiveModule.vcxproj) を使う。出力は `Saved/LiveCoding/<世代>/` に分離する。ビルド中は旧版を動かし続ける。診断は同じフォルダーの `Build.log` で、上部の結果にカーソルを置くと場所を確認できる。
- ゲームは `GetLiveGameModuleAPI`、エディターは `GetLiveModuleAPI` を使う。共通の [ホスト](../Library/Framework/LiveCoding/LiveModuleHost.inl) がゲームスレッドの更新時に各関数が返す [関数表](../Library/Framework/LiveCoding/LiveModuleAPI.h) を確認する。ビルド失敗、読み込み失敗、版やサイズの不一致、必須関数の欠落、`Prepare` の失敗では旧版と保存済み状態を維持する。
- ホストが保持する `double` 64 個の状態は `StateVersion` が一致するときに複製して渡す。意味を変えるときは版を上げる。版が異なり変換関数がなければ初期化する。ワールドの Undo とツール内部の実行回数は別に管理する。
- エディターの `Update` には [そのフレームだけの値](../Library/Framework/LiveCoding/LiveModuleFrame.h) が渡る。選択物の位置変更を要求できるのは明示的な実行時だけ。非表示の物やメッシュ編集中の物には適用しない。文字列やポインターを次の呼び出しへ持ち越さない。
- 処理は同期的に完了させ、DLL 外に関数ポインターや実行中のスレッドを残さない。モジュールのクラッシュを隔離する仕組みはない。読み込みに失敗した世代の `Prepare` が取得したリソースは、その関数内で解放する。

## 自分のゲームへ組み込む

- [GameModuleFrame.h](../LiveCoding/GameModuleFrame.h) のように一回の更新で交換する値、入口の名前、変換関数の名前と版番号を決める。フレームはホストと DLL の双方が同じヘッダーを使う。ゲーム用はフレームのサイズも検査する。項目の意味や順番を変えたときも `Version` を進め、ゲーム本体を再ビルドする。
- [GameScene.cpp](../Source/Scene/GameScene.cpp) のようにシーンが `TLiveModuleHost<FGameModuleFrame>` を持ち、`Compile` で開始、毎フレームの冒頭で `Tick`、終了時に `Shutdown` を呼ぶ。シーンは出力を検査し、生きている物体だけに適用する。サンプルでは毎秒 ±3600 度を超える回転速度、負の経過時間、有限でない値を受け取ったら前回の速度を保つ。
- 内部に持つ数値の意味が変わる場合は `StateVersion` を進める。例として、旧版で `State[0]` に持っていた秒数を新版で `State[1]` に移すには、新しい DLL に次の関数を追加し、`Update` の参照先も変更する。

```cpp
// 第 1 版の経過時間を第 2 版の位置へ移す。知らない版なら今回の適用を取り消す。
extern "C" __declspec( dllexport ) bool MigrateLiveGameState( unsigned PreviousVersion, const double* Previous, double* Pending ) noexcept
{
    if ( PreviousVersion != 1 )
    {
        return false;
    }
    Pending[1] = Previous[0];
    return true;
}
```

変換先はゼロで初期化した別の配列。変換に成功すると `Prepare( Pending, true )` を呼ぶ。どちらかが失敗した場合も旧版の状態と関数表を保持する。両方が成功してから旧版の `Shutdown` を実行する。エディターでの変換関数名は `MigrateLiveModuleState`。ゲームとエディターはそれぞれ独立した状態を持ち、ビルドは同じフォルダーの全 `.cpp` が対象になる。

## 対応範囲と検査

[UE の Live Coding](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-live-coding-to-recompile-unreal-engine-applications-at-runtime) の操作を参考にした。切り替える単位は `LiveCoding` の DLL。ゲーム本体やエンジンの任意の関数の書き換え、既存クラスのメモリ配置変更、オブジェクトの再生成には対応していない。実行時に必要な Windows の処理は [WindowsLiveModule.cpp](../Library/Platform/Windows/LiveCoding/WindowsLiveModule.cpp) にまとめた。

[変更通知](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-findfirstchangenotificationw) と [DLL の解放](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-freelibrary) は Windows の API を使う。

ゲーム本体をビルドしてテストリポジトリを `Source/SelfTest` に置いた環境で、次の検査がサンプルのビルド、旧版の継続、別実装への変更、状態の引き継ぎを調べる。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunEditorLiveModuleTests.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunGameLiveModuleTests.ps1 -Configuration Debug
```
