# クラス参照ビューア

Visual Studio の C++ ソリューションを開き、ある型がどの型を使い、どこから使われるかを調べる独立ツール。ゲーム、エディター、DX12 へ追加のコードやライブラリを組み込まない。各クラスに登録用マクロを書く必要もない。

## 起動

Windows x64 と Visual Studio 2022 17.8 以降の MSBuild、C++ デスクトップ開発、Windows SDK、Windows 用 C++ Clang ツールを使う。Visual Studio の同じインストールに MSBuild と x64 版の libclang.dll が必要。動作を確認した環境は Visual Studio 18 Community、Clang 22.1.3、Python 3.11 x64。

1. exe を作る場合はリポジトリのルートで次を実行する。初回は Python とネットワークが必要。専用の仮想環境に PyInstaller と Python 用の Clang バインディングを用意し、Saved/Tools に ClassViewer.exe を出力する。生成した exe の実行に Python の別途インストールは不要。

   ```powershell
   powershell -NoProfile -ExecutionPolicy Bypass -File Tools/ClassViewer/Build.ps1
   .\Saved\Tools\ClassViewer.exe
   ```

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
- **規約違反** は折り畳み前の全クラスで判定する。ソリューションから見た型の定義フォルダーを rules.json の from と to で指定する。任意の kinds で「呼出」「継承」などの関係に限定できる。exe では隣に置いた rules.json を優先し、存在しない場合は同梱の規約を使用する。編集後は再解析する。サンプルは次のとおり。

```json
[{"name":"Core から Framework への逆依存","from":"Library/Core","to":"Library/Framework","kinds":["呼出","内包"]}]
```

## 構成と限界

- 構成別に .sln の ActiveCfg と .vcxproj の ClCompile・ClInclude を評価する。C++ の言語規格、プリプロセッサー定義、インクルード、強制インクルードを反映する。追加オプションの全解釈、独自ビルド、C++ モジュール、プリコンパイル済みヘッダー、.slnx、C# は未対応。MSVC と Clang で解析結果が異なる場合がある。
- 型、構造体、テンプレートの宣言を識別子で統合する。値メンバー、単独所有、共有保持、生ポインター・参照、要素、型引数、引数・戻り値、ローカル変数、呼び出し、サブシステム取得などを区別する。スマートポインターは型名で判定する。自由関数からの参照や仮想呼び出し先の実行時の確定、マクロ・テンプレートの全展開を保証しない。複数プロジェクトで共有する型は一つにまとめ、代表の所属を表示する。
- 解析は低優先度の最大 4 ワーカーで行う。各翻訳単位の解析結果は %LOCALAPPDATA%/mazigatiDX/ClassViewer の SQLite に保存する。解析中のキャンセルでは直前の確定済みキャッシュを維持する。失敗した単位は次回再試行し、古い参照を新しい図に混ぜない。「解析範囲」で診断を確認する。
- 自動更新は対象ファイルの更新時刻とサイズを約 2 秒間隔で確認する。保存された .cpp、取り込まれたローカルヘッダー、登録ファイルと主なプロジェクト設定を監視する。変更された単位とそのヘッダーを使う単位を再解析し、全体の表示を再構成する。外部 SDK、未登録ファイル追加、特殊なインポート、時刻とサイズが同じ変更では全件再解析を使う。
- UI との通信は 127.0.0.1 のランダムなポートに限定する。起動ごとに URL を生成し、操作は同一オリジンからのみ受ける。解析結果、索引、JSON はプロジェクト内部の型名やパスを含む。

## 検査

```powershell
python -B Source/SelfTest/ClassViewerTests.py -v
node Source/SelfTest/ClassViewerGraphTests.cjs
python -B Tools/ClassViewer/viewer.py --index --solution project.sln --config "Release|x64"
```

最初の二つは別リポジトリの SelfTest を配置した環境で行う。最後のコマンドは GUI を出さずに索引を作成し、解析できない単位があれば終了コード 1 を返す。単独の検査ヘッダーに必要なパスは `--header-include` で指定する。対話試験時は `--no-open` でブラウザーの起動を抑止できる。

## 参考資料

- [Unreal Engine Reference Viewer](https://dev.epicgames.com/documentation/en-us/unreal-engine/reference-viewer-in-unreal-engine) の参照方向・深さ・幅の扱いを参考にした。
- [MSBuild の評価](https://learn.microsoft.com/en-us/visualstudio/msbuild/evaluate-items-and-properties?view=visualstudio) と [MSBuild の信頼範囲](https://learn.microsoft.com/en-us/visualstudio/msbuild/msbuild-security-best-practices?view=visualstudio) を確認した。
- [Clang のインターフェース選択](https://clang.llvm.org/docs/Tooling.html)、[Clang USR](https://clang.llvm.org/doxygen/group__CINDEX__CURSOR__XREF.html)、[clangd のインデックス](https://clangd.llvm.org/design/indexing) を解析と保存の参考にした。
- [Visual Studio /Edit](https://learn.microsoft.com/en-us/visualstudio/ide/reference/edit-devenv-exe?view=visualstudio) と [/Command](https://learn.microsoft.com/en-us/visualstudio/ide/reference/command-devenv-exe?view=visualstudio) を組み合わせて行番号を渡す。
