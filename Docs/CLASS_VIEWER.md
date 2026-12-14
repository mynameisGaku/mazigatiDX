# クラス参照ビューア

Visual Studio の C++ ソリューションを開き、ある型がどの型を使い、どこから使われるかを調べる独立ツール。ゲーム、エディター、DX12 へ追加のコードやライブラリを組み込まない。各クラスに登録用マクロを書く必要もない。

## 起動

Windows x64 と Visual Studio 2022 17.8 以降の MSBuild、C++ デスクトップ開発、Windows SDK、Windows 用 C++ Clang ツールを使う。Visual Studio の同じインストールに MSBuild と x64 版の libclang.dll が必要。動作を確認した環境は Visual Studio 18 Community、Clang 22.1.3、Python 3.11 x64。

1. `Intermediate\Binaries\Tools\ClassViewer.exe` があれば、そのままダブルクリックして起動できる。初回の作成や更新には、エクスプローラーで `Tools\ClassViewer\Build.cmd` をダブルクリックする。PowerShell からはリポジトリのルートで次を実行する。

   ```powershell
   .\Tools\ClassViewer\Build.cmd
   .\Intermediate\Binaries\Tools\ClassViewer.exe
   ```

   ビルドには Python と初回のネットワーク接続が必要。`Intermediate\ClassViewer\Build` の専用の仮想環境に PyInstaller と Python 用の Clang バインディングを用意する。実行だけなら Python のインストールは不要。

   起動中の exe は上書きできないため、既定の出力先が使用中なら `Intermediate\Binaries\Tools\Next\ClassViewer.exe` に出力する。元の解析は継続する。通常の出力先を更新するときはビューアの「終了」を押してから再ビルドする。`-Output` を指定した場合は指定先を使う。

   `Build.ps1` を直接実行して `PSSecurityException` になった場合も `Build.cmd` を使う。内部で `powershell.exe -NoProfile -ExecutionPolicy Bypass -File` を使い、このビルド用プロセスだけに指定する。PC やユーザーの実行ポリシーは変更しない。組織のグループポリシーがある場合はそちらが優先される。[Microsoft の実行ポリシーの説明](https://learn.microsoft.com/ja-jp/powershell/module/microsoft.powershell.core/about/about_execution_policies)

2. 「ソリューションを開く」で信頼できる .sln を選ぶ。構成とプラットフォームを選んで「解析開始」を押す。MSBuild の設定評価を行うので、入手元の不明なプロジェクトを開かない。ソリューションのビルドは行わない。生成ヘッダーが必要なプロジェクトは先に通常の手順で用意する。
3. 既定では VendorModules、ThirdParty、node_modules などを起点から外す。登録された外部コードも調べる場合はチェックを入れる。どの .cpp にも取り込まれない登録ヘッダーは別途解析する。テスト用 CortaoNativeProbe.h のように別の検査専用設定が必要な場合は「単独ヘッダー用の追加 include フォルダー」に CORTAOParameters.h を含むフォルダーを指定する。
4. Edge があればアプリ用ウィンドウで開く。なければ既定のブラウザーを使う。「終了」で監視とローカルサーバーを停止する。ウィンドウだけを閉じた場合、解析が終わり、画面からの通信が 3 分途絶えると終了する。

開発中は Python 環境に `clang==16.0.6` のバインディングを入れ、`python -B Tools/ClassViewer/viewer.py` でも起動できる。DLL は Visual Studio 側のものを使う。ゲーム配布物にこのツールは含めない。

## 図の読み方

|操作|内容|
|---|---|
|左の一覧または Ctrl+K|型名・パスで検索。上の選択欄で所属プロジェクトを限定する。|
|中央の左右|左が参照元、右が依存先。矢印は使う側から使われる側へ向く。片側ごとの深さは 0～2 段。表示幅を超えた相手は追加表示できる。|
|クリック|ノードまたは線に対応する根拠を下部に表示。関数名で絞り込める。「全関係」で画面に収まらない直接参照も確認できる。|
|ダブルクリック・Alt+左右|中心を移動し、履歴を戻る・進む。ドラッグで移動、ホイールで拡縮、F で全体表示。|
|関係のボタン|分類ごとに表示を切り替える。Shift+クリックで一種類だけに絞る。|
|VS で開く・下部のファイル名|型の宣言または参照行を Visual Studio に渡す。既に開いている IDE の選択やフォーカスが変わる場合がある。|
|JSON 出力|中心の型と直接の全関係を、表示フィルターをかける前の状態で書き出す。Clang の型識別子、関係、関数、式、ファイル、行、列を含む。|
|クラス・モジュール・フォルダー・プロジェクト|表示単位を切り替える。モジュールは Library 直下の区分、その他は最上位フォルダーでまとめる。所属クラスから個々の型に戻れる。|

### 設計を調べる

- **循環** は相互に到達可能なグループを表示する。グループ内の型を選ぶと、その型から出発して戻る実際の閉路を一つ表示する。クラス自身への参照は集計しない。相互参照は調査候補で、メモリリークを証明するものではない。
- **影響範囲** は逆方向に幅優先探索する。直接と間接を分け、距離と経路を確認できる。
- **経路検索** は中心から指定先へ向かう最短の有向経路を表示する。矢印を選ぶとその区間の根拠に戻る。
- 上の三機能は関係フィルターを反映し、深さや表示幅による省略の影響は受けない。折り畳み時はグループ間の辺を探索する。同じグループ内の別の型を経由してつながる場合があるため、実際の型の経路はクラス表示で確認する。
- **規約違反** は折り畳み前の全クラスで判定する。ソリューションから見た型の定義フォルダーを rules.json の from と to で指定する。任意の kinds で「呼出」「継承」などの関係に限定できる。ソリューション直下の `Saved/Tools/rules.json`、exe と同じフォルダーの `rules.json`、同梱の規約の順に探す。個人設定は掃除しても残る `Saved/Tools` に置く。編集後は再解析する。サンプルは次のとおり。

```json
[{"name":"Core から Framework への逆依存","from":"Library/Core","to":"Library/Framework","kinds":["呼出","内包"]}]
```

## 構成と限界

- 構成別に .sln の ActiveCfg と .vcxproj の ClCompile・ClInclude を評価する。C++ の言語規格、プリプロセッサー定義、インクルード、強制インクルードを反映する。追加オプションの全解釈、独自ビルド、C++ モジュール、プリコンパイル済みヘッダー、.slnx、C# は未対応。MSVC と Clang で解析結果が異なる場合がある。
- 型、構造体、テンプレートの宣言を識別子で統合する。値メンバー、単独所有、共有保持、生ポインター・参照、要素、型引数、引数・戻り値、ローカル変数、呼び出し、サブシステム取得などを区別する。スマートポインターは型名で判定する。自由関数からの参照や仮想呼び出し先の実行時の確定、マクロ・テンプレートの全展開を保証しない。複数プロジェクトで共有する型は一つにまとめ、代表の所属を表示する。
- 関数内の構文木の走査は libclang に任せ、必要な節だけを取り出す。解決した宣言は同じ翻訳単位の中だけで再利用する。異なる定義や include 順序で読み込まれるヘッダーを、ファイル名だけで同一とみなさない。
- 各翻訳単位の解析結果は ソリューション直下の `Intermediate/ClassViewer/Index` に SQLite で保存する。フォルダーを作成する権限がない場合は `%LOCALAPPDATA%/mazigatiDX/Intermediate/ClassViewer/Index` を使う。解析中のキャンセルでは直前の確定済みキャッシュを維持する。失敗した単位は次回再試行し、古い参照を新しい図に混ぜない。「解析範囲」で診断を確認する。
- 自動更新は対象ファイルの更新時刻とサイズを約 2 秒間隔で確認する。保存された .cpp、取り込まれたローカルヘッダー、登録ファイルと主なプロジェクト設定を監視する。変更された単位とそのヘッダーを使う単位を再解析し、全体の表示を再構成する。外部 SDK、未登録ファイル追加、特殊なインポート、時刻とサイズが同じ変更では全件再解析を使う。
- UI との通信は 127.0.0.1 のランダムなポートに限定する。起動ごとに URL を生成し、操作は同一オリジンからのみ受ける。解析結果、索引、JSON はプロジェクト内部の型名やパスを含む。

## 並列数と再解析

- 「ソリューションの解析」の「解析の並列数」で自動または 1～32 を選ぶ。起動引数では `--workers 0` が自動、`--workers 6` は最大 6。変更監視も同じ指定で動く。操作が重ければ少なめに設定する。
- 解析開始時に、論理 CPU 数の 75%（最低 1、最大 16）を自動設定の候補とする。手動指定時も論理 CPU 数を超えず、空きメモリから 2 GiB を引き、1 プロセス 768 MiB と見積もって上限を決める。メモリ使用量を保証する値ではない。空き容量を取得できない場合の上限は 4。低優先度の別プロセスで Clang を並行実行し、SQLite への書き込みは親だけが行う。
- 全件成功した場合は、型・依存・ソース位置を統合した結果も保存する。ファイルの更新日時とサイズ、ソリューションの構成・所属・コンパイル引数、追加 include、解析器の版が一致すれば、ワーカーを起動せずに読み出す。並列数を変えただけでは再解析しない。変更があれば以前の単位別の索引を使って差分更新する。
- 「キャッシュを使わずに全件を再解析する」または `--fresh` で両方の再利用を無効にできる。保存に失敗した場合やキャンセルした場合には前回の確定版を残す。個別の解析失敗がある場合は次回もその単位を試すため、統合結果は再利用しない。

## 検査

```powershell
python -B Source/SelfTest/ClassViewerTests.py -v
node Source/SelfTest/ClassViewerGraphTests.cjs
python -B Tools/ClassViewer/viewer.py --index --solution project.sln --config "Release|x64"
```

最初の二つは別リポジトリの SelfTest を配置した環境で行う。最後のコマンドは GUI を出さずに索引を作成し、解析できない単位があれば終了コード 1 を返す。単独の検査ヘッダーに必要なパスは `--header-include` で指定する。対話試験時は `--no-open` でブラウザーの起動を抑止できる。

## 参考資料

- [Python のプロセスプール](https://docs.python.org/3.11/library/concurrent.futures.html#processpoolexecutor)、[Windows の空きメモリ取得](https://learn.microsoft.com/en-us/windows/win32/api/sysinfoapi/nf-sysinfoapi-globalmemorystatusex)、[libclang の構文木の走査](https://clang.llvm.org/doxygen/group__CINDEX__CURSOR__TRAVERSAL.html) を並列化と参照抽出の参考にした。
- [Unreal Engine Reference Viewer](https://dev.epicgames.com/documentation/en-us/unreal-engine/reference-viewer-in-unreal-engine) の参照方向・深さ・幅の扱いを参考にした。
- [MSBuild の評価](https://learn.microsoft.com/en-us/visualstudio/msbuild/evaluate-items-and-properties?view=visualstudio) と [MSBuild の信頼範囲](https://learn.microsoft.com/en-us/visualstudio/msbuild/msbuild-security-best-practices?view=visualstudio) を確認した。
- [Clang のインターフェース選択](https://clang.llvm.org/docs/Tooling.html)、[Clang USR](https://clang.llvm.org/doxygen/group__CINDEX__CURSOR__XREF.html)、[clangd のインデックス](https://clangd.llvm.org/design/indexing) を解析と保存の参考にした。
- [Visual Studio /Edit](https://learn.microsoft.com/en-us/visualstudio/ide/reference/edit-devenv-exe?view=visualstudio) と [/Command](https://learn.microsoft.com/en-us/visualstudio/ide/reference/command-devenv-exe?view=visualstudio) を組み合わせて行番号を渡す。
