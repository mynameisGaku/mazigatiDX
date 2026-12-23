# 変更履歴

[Keep a Changelog](https://keepachangelog.com/ja/1.1.0/) の形で、[セマンティック バージョニング](https://semver.org/lang/ja/)に従います。方針は [Docs/VERSIONING.md](VERSIONING.md) にあります。

## [未リリース]

### 追加
- エディターの終了時の未保存確認。閉じるボタン・Alt+F4・Exit・`quit` で、9 種類の文書の未保存一覧と保存先を示し、保存して終了・保存せずに終了・キャンセルを選べる。`IPlatform` に `RequestClose`・`SetCloseConfirmationEnabled`・`TakeCloseRequest` を追加。
- 専用描画スレッドのIsInRenderThread／RENDER_THREAD_ONLYとIRenderCommandQueue。開始と終了に識別を登録・解除し、ゲーム・共有ワーカー・別の所有者との区別を検査。
- DX12の主画面のゲーム／UI記録、撮影、画像・バッファ・compute操作を専用側へ集約。APIに依存しない2D命令の所有コピーと64件単位の受渡し、同期結果の寿命保証、GPU提出と窓側Presentの分離を追加。外部窓は専用側とCPU完了で同期して排他的に接続。
- 既存ジョブを共有する直列実行CJobPipe、同じ専用スレッドで処理するCCommandThread、CPU処理の区切りFTaskFence。受付上限・順序・自己待機拒否・期限付き完了確認・受付終了と全件実行を共通化し、ローカル／公式オンライン文書に基づくスレッド設計を追加。
- ジョブ終了時の実行待ち・依存待ち・派生する子の全件回収、外部受付の停止、WaitIdle。エンジン終了時にワーカーとゲームスレッドへの結果返送を終えてからゲームを解放。

- computeの定数と構造体配列。既存slotへ配置と要素幅を追加し、宣言範囲・幅・整列を検査。GPUによる定数更新から次の計算、頂点生成と直接描画までを既存の所有・提出へ接続。
- GPUバッファを頂点・16／32bit indexとして直接描く共通窓口。compute出力をCPUへ読み戻さず、通常画面と撮影へ接続。同じ実体の頂点・index、画像付き描画、登録解除後の保持と上限を検査。
- DX12のゲーム2D・基本3D・文字・画像・撮影をImGuiから独立。共通の形状生成、DX12への直接記録、WindowsのCPU文字画像へ分離し、旧UI経由の描画・撮影接続を削除。--no-imguiと、UIをリンクしない画素検査・UIなしの実アプリ撮影を追加。
- GPUデバイスからImGuiの型・文脈・所有・描画呼出しを分離。ImGuiはGPUを借りる利用者とし、GPUの作成・フレーム提出・解放を担当しない。UIなしの通常表示とreadback、UI終了後のゲーム資源保持・再接続、間接includeとリンク結果の依存検査を追加。
- DX12の主画面の画素読み戻しと撮影サービス。ゲーム／UI込みのPNG・BMP・JPEG・GIF、別寸法の描き直しと被写体の透明撮影を接続。GPU撮影先・共通ImGui記録・接続層を分離し、UIなしのGPU検査と依存検査を追加。
- DX12のImGuiマルチビューポート。公式の外部窓を接続し、DxLibの表示順・更新頻度の制限を共通化。主画面の論理描画・クリップと実画素のUI座標を合わせ、GPU待機の完了再確認と終了失敗時の資源保持を追加。
- RAWバッファの用途とIComputePipelineResources／IComputeQueue。DX12のCS5.0／5.1、非同期提出・完了照会・期限付き待機と提出後の資源保持を接続し、CPU参照／既定GPU／WARP・Debug／Releaseの検査を追加。描画との資源共有は後続のGPUバッファ描画で接続。DXC／SM6は未対応。
- 初期バイト列を所有するIRenderBufferResourcesと型付きのFBufferResourceHandle。DX12の同期転送・readback・登録解除後の回収を実装し、CPU参照／既定GPU／WARPの契約検査を追加。
- codec・UIに依存しない画像資源の窓口IRenderTextureResourcesと、アセット番号の共通登録FTextureAssetStore。DX12の画像・転送・遅延解放、記述子のpool、ImGui描画の接続を責務ごとのクラスへ分離。
- DX12構成のバックエンド互換台帳と自動更新・確認（`Docs/BackendCompatibility.csv`・`Tools/UpdateBackendCompatibility.ps1`）。公開窓口・描画命令・サンプル・Editor入口の欠落と宣言変更を検出し、既存の全検査手順へ追加。
- MV1・シェーダー・音声／動画の初期調査と、共通GPU基盤の責務と未解決事項（`Docs/BACKEND_AUDIT.md`）。
- meshletの生成・GPUカリング・index付きindirect drawをv1.0.0の性能計画へ追加。Mesh Shader対応は能力別の拡張経路として次版以降に計画。
- v1.0.0までのロードマップ（`Docs/ROADMAP.md`）。DX12のForward／Deferred／Forward+／Deferred+、既存DxLib公開機能の完全互換、高品質描画と制作機能、Vulkan／OpenGL以降の計画と段階ごとの完了条件を定義。
- バージョンの定義（`Library/Core/Version.h`）。起動ログとクラッシュ報告にバージョンを出す。
- DxLib の取得スクリプト（`Setup.bat DxLib`）、まっさらな環境でのビルドの確認（`Tools/VerifyCleanBuild.ps1`）、検査の取り付けと実行（`Tools/SetupSelfTests.ps1`・`Tools/RunAllChecks.ps1`）。
- Null バックエンドで、TGA の画像の大きさを読めるようにした。
- UI（ウィジェット）システム（`Library/Framework/UI`。[Docs/UI.md](UI.md)）: 部品（画像・文字・ボタン・チェック・スライダー・プログレスバー・スクロール枠・仮想化したリスト（縦・横・行ごとの大きさ）・入力欄（日本語の変換・範囲選択・ダブルクリックでの単語の選択・複数行と折り返し・コピーと貼り付け）・ドロップダウン・ダイアログ・描画先の表示）、ツールチップ、画面のスタック、結び付け（MVVM）、テーマ、XML のマークアップ（`.gxui`・ホットリロード）。
- クリップボードの窓口（`IClipboard`）。
- マテリアル（`Library/Framework/Material`。[Docs/MATERIAL.md](MATERIAL.md)）: ドメイン（UI・Surface・Particle・PostProcess）・ノードのグラフ（`.gxmaterial`）・中間表現・HLSL の生成・CPU での評価・診断・バックエンドの能力の宣言、インスタンス（`.gxmaterialinstance`）、パラメーターコレクション（`.gxmaterialparametercollection`）、ポストプロセスのチェーン、Substrate 風の万能モデル（フルの評価: GGX・異方性・薄膜・サブサーフェス・クリアコート・層ごとの陰影・層を縦に重ねる `SubstrateLayer`・法線マップ `NormalMap`。簡略版もある）、場面の光（色つきの平行光・点光源・環境マップ `CMaterialEnvironmentMap`・影 `CMaterialShadowMap`。DefaultLit も同じ計算で受ける）、HLSL の直指定、ホットリロード、UI のブラシ（`FUIBrush::MakeMaterial`）、エンジン組み込みのマテリアル（`EngineContent/Materials`）。
- UI の動き（`CUIAnimator`・部品の描くときの変換・画面の出入りの演出・ホバーや押下に合わせた動き・マークアップの `<Animation>`）と、どこからでも使えるイージング（`Library/Math/Easing.h`）。
- UI のテーマのファイル（`.gxuitheme`。`CUIThemeLoader`。色・数・ブラシ・部品のスタイルと、スタイルの `Extends`）、そのホットリロード（`CUIThemeDocument`）、状態のブラシのなめらかな切り替え（スタイルの `TransitionDuration`。`CUIWidget::AdvanceTime`）、色の文字の読み取り（`FColor32::TryParseHex`）。
- エフェクトの粒子を、Particle ドメインのマテリアルで描く（エミッターの `MaterialAsset`。`CMaterial::BeginParticles`・描画命令 `ShaderQuad3D`・組み込みの `Engine:/Materials/Particle`）。
- マテリアルエディタ（`Editor.exe`。ノードのグラフ・プレビュー・診断・保存）と、サンプル `Materials`。
- マテリアルエディタの、元に戻す・やり直す、複数のノードの選択、コピー・切り取り・貼り付け・複製と、線を空いた所で放してノードを足す操作。
- マテリアルエディタとエフェクトエディタ、ワールドエディタの材質効果の欄の日本語表示。ノード・ピン・ドメインの名前は、ファイルの形式や説明と同じ英語のままです。`culture=en` で、これまでどおり英語でも表示できます。
- エフェクトエディタのエミッターの設定を、折りたためる見出しに分けました。使っている機能だけが開き、保存の形式は変わりません。
- エフェクトの寿命の曲線を、グラフの上で編集する機能（点のドラッグ・ダブルクリックで追加・右クリックで削除）。色の倍率と、ワールドエディタのメッシュの材質効果でも使えます。数値の欄は「数値で編集」に畳みました。
- マテリアルエディタのノードとピンの説明と、日本語の名前での検索。`LocalNormalToWorld` をノードの一覧から追加できなかった問題も直しました。
- エフェクトエディタの時間の帯。見たい時刻で止め、エミッターの開始の遅れとバーストの時刻をドラッグで変えられます。
- エフェクトエディタのエミッターの一覧で、プレビューの表示・非表示と単独表示を切り替える機能。保存する内容は変わりません。
- チュートリアル（[Docs/TUTORIAL.md](TUTORIAL.md)。最初のゲームを作る）。
- エンジン組み込みの素材の場所を書くファイル（`EngineContent.location`）。フレームワークとは別の場所に作ったゲームのプロジェクトから、`Engine:/` の素材を読める（`Tools/NewProject.ps1` が作る）。
- 配布物を作るスクリプト（`Tools/PackageGame.ps1`。実行ファイル・DLL・`Config`・`Assets`・`EngineContent`・ライセンス文を、フォルダーと zip にまとめて、起動を確かめる）。

### 修正
- アセットの保存に失敗したとき、元のファイルが壊れる問題。JSONのアセットとWAVを一時ファイルに書き終えてから置き換え、失敗したら前の内容を残す（`NAssetFileWriter`）。
- 名前を付けて保存とプレハブの作成が、同じ名前のファイルを確認せずに上書きする問題。置き換える前に警告を出し、プレハブの初期名は既存と重ならないものにする。
- 主画面の移動・拡大時に基本3Dのクリップ範囲がずれる問題。デスクトップ上の範囲を描画先の画素へ戻して適用する。
- DxLib で、使ったあとのシェーダーを消すと、画面の転送で落ちることがある問題（マテリアルエディタで編集を続けたときなど）。
- ImGuiマルチビューポートの実行中の切り替え。DX12で無効起動しても後から有効化できるよう接続を登録し、DX12／DxLibの無効フレームの完了通知と再表示時の更新待ちを修正。
- マテリアルエディタで、グラフの右クリックのメニューが開かない問題と、左の一覧から足したノードが重なる問題。全体の表示（ボタンと A）、選んだノードの表示（F）、Ctrl+S の保存も足した。
- エフェクトエディタで、値を変えるたびにプレビューが最初へ戻る問題と、新規の直後に未保存と扱う問題。選んだ形で使わない項目と、目標を使う雷がないときの目標の操作は表示しない。
- DX12の主画面を移動・拡大したときにゲーム側の文字が消える問題。文字生成時の切り取りと、生成後の頂点変換を同じ論理座標へ合わせ、文字と画素の回帰検査を追加。

### 変更
- DX12の描画用PSO作成・所有を専用クラスへ分離。機能C／データFの規約を統一し、DX12基盤と直接接続する25機能型をCへ改名。デバイス・資源・パイプライン・命令・描画・UIの役割別フォルダーへ移動し、命名・配置とPSOキャッシュの検査を追加。
- DX12でのMV1形式の読み込み・保存互換をv1.0.0の必須範囲から除外。モデルのスキン・モーフ・アニメーション等は引き続き対象。互換台帳へ明示した対象外のExcluded判定を追加。
- FBX取り込みのスキン影響数を指定可能にし、削減と未対応方式を記録。既存のMV1変換は8本を使い、X経由で保持できない変形は既定でエラーにする。省略を許す場合はbAllowUnsupportedDeformationsで明示し、既存の出力を再診断する場合はbForceを指定する。
- 内部のバージョンの数字を 4.1 から、セマンティック バージョニングの `0.9.0` に改めた。
- クラッシュ報告の先頭の行を `mazigatiDX crash report` に、次の行に `Version:` を足した。
- README を刷新した（エフェクトの使い方は [Docs/EFFECTS.md](EFFECTS.md) へ移した）。

## [0.9.0] - 公開前のバージョン（予定）

v1.0.0 に向けた公開準備のバージョンです。これまでの主な機能は、次のとおりです。

- 2D（図形・画像・描画状態・描画先・画素・フィルター・文字）と 3D（カメラ・描画状態・ライト・図形・頂点バッファ・影・シェーダー・ポストエフェクト）の窓口と、DxLib の実装（`Library/Platform/DxLib`）。
- モデル（FBX / OBJ の取り込み、アニメーション）、サウンド、ムービー、物理（Jolt）、AI（ステートマシン・ビヘイビアツリー）、ワールド（`.gxworld`）、エフェクト、セーブ。
- エディタ（`Editor.exe`: エフェクト・ワールド・AI・サウンド・アセットのブラウザー）と、組み込みのデバッグ機能（プロファイラー・ログ・コンソール）。
- サンプル集（`Samples.exe`）と、参照ゲーム（Adventure）。
