# エディターと UE 5.9 の操作差

[操作リファレンス](EDITOR_WORKSPACE.md)・[ロードマップ](ROADMAP.md)の補足。2026-12-15 時点のソースと資料に基づく。下表の「確認」は再現手順であり、試験結果を示すものではない。

材質の適用範囲は UE 5.9 の `UnrealEd/Private/LevelEditorViewport.cpp` で、選択状態・面の材質番号・Shift による分岐を確認した。[詳細パネルの複数値と固定](https://dev.epicgames.com/documentation/unreal-engine/details-panel-customization-in-unreal-engine)も参照した。部品の複数選択は `SubobjectEditor/Private/SSubobjectEditor.cpp`、親行・単一アクター・固定中の区別は `LevelEditor/Private/SActorDetails.cpp` と[公式の詳細パネル説明](https://dev.epicgames.com/documentation/unreal-engine/unreal-editor-interface)で確認した。このエディターでは、同じアクターの編集メッシュと静的モデルのマテリアルをまとめて編集できる。組み込み部品の任意の組み合わせには対応しない。

C++ スクリプトの複数選択は [UE の詳細パネルが扱う共通の基底クラス](https://dev.epicgames.com/documentation/unreal-engine/API/Editor/PropertyEditor/FDetailsViewObjectRoot?application_version=5.8) と UE 5.9 の `PropertyEditor/Private/ObjectPropertyNode.cpp` を参照した。異なる型で同じ基底クラスから継承した項目だけを一括編集する。軸ごとの編集は `MathStructCustomizations.cpp`、混在したチェックを最初のクリックでオフにする操作は `SPropertyEditorBool.cpp` と `SCheckBox.cpp` に合わせた。同じアクターの部品を Ctrl で追加選択し、共通の数値をドラッグしてから取り消す。ベクトルの一軸だけを編集し、他の軸が各部品に残ることも確認する。

コンテンツブラウザの「エクスプローラーで開く」は [UE のフォルダー操作](https://dev.epicgames.com/documentation/unreal-engine/sources-panel-reference-in-unreal-engine?lang=en-US) と UE 5.9 の `ContentBrowser/Private/SContentBrowser.cpp`、`PathContextMenu.cpp`、`AssetContextMenu.cpp` を参照した。フォルダーを開く、ファイルを選択する、余白で現在地を開く操作を固定タブとドロワーで共通にした。対象は右クリックした 1 件。

## 変更時の調べ方

1. 該当する Epic の公式ページの図と操作説明を確認する。次に手元の `UE_5.9/Engine` で実際の初期値、パネルの順序、操作の受け取り条件、保存先を調べる。比較用の画面は開発側で用意し、利用者からの画像提供を前提にしない。
2. 検証用の別デスクトップと複製したプロジェクトを使う。通常の作業画面には検証用のウィンドウを出さない。初回と配置復元後、空の状態と選択中、狭い画面と 1440×880、日英両方を比較する。拡大率、背景、アイコン、ラベルの切れ、入力欄の高さ、重なりを確認する。
3. マウスとキーで同じ操作を行う。入力中、別パネルにフォーカスがある時、ドラッグ中、確認画面の表示中も試す。取り消し、保存失敗、再起動後まで比較する。再現できた差は条件と結果を残し、自動化できるものを `Source/SelfTest` に加える。

変更時の重点は、**優先1** が編集内容の保護と誤操作の防止、**優先2** が日々の編集、**優先3** が用途別の機能拡充。優先度は次の作業候補を示す。

## 画面と操作

|優先|確認先|現状と差|確認する操作|
|---|---|---|---|
|1|[Live Coding](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-live-coding-to-recompile-unreal-engine-applications-at-runtime)|Ctrl+Alt+F11、右下のコンパイル、セッション開始、起動設定、結果通知、ログ。ゲーム単体とエディターで同じ C++ が対象。新規の補助クラスは同名のヘッダーと実装を組にして反映。UE のクラス作成時の自動コンパイルに近い動作には保存監視を使う。UE のオブジェクト再生成や任意の関数の差し替えには未対応。|ゲームを通常起動し、手動で反映する。新しい補助クラスを追加し、次に同じプロジェクトを開いて金づちでその実装だけを変更する。失敗と復帰、別プロジェクト、再起動時の設定保持を確認する。|
|1|[保存と画面構成][0]|変更表示はワールドと個別編集を含む9文書を集計。Ctrl+S の対象は編集画面ごとに異なる。[終了時は 9 文書の未保存一覧と一括保存を確認](EDITOR_WORKSPACE.md#終了するときの確認)できる。作業中の全保存と、保存先が未指定の文書をその場で名前を付けて保存する操作は未対応。|ワールドを保存済みにし、音声だけ変更してタブを隠す。表示、保存先、終了時の一覧と保存結果を確認する。|
|1|[コンソールと出力ログ][16]|Cmd と F3 は履歴・候補・実行処理を共有。出力ログには重要度と文字列による絞り込み、自動スクロールがある。UE のカテゴリ別フィルターと折り返し設定に差がある。|`culture=en` を実行し、空欄で ↑、さらに ↑、↓ を押す。下書き中は Ctrl+↑ から ↓ で復元。F3 と再起動後でも試す。候補を Tab・矢印で選び、Esc と Enter を別々に確認する。|
|1|[選択][3]|編集メッシュと三角形を取得できるモデルは実面を優先。同じ位置で繰り返しクリックすると候補を巡回する。変形した表示面やプレハブ内部は必ずしも一致しない。|大きい箱の隙間に小物を置き、手前の面、空隙、重なり、非表示、視点変更後を比較する。ギズモ直下は Q でも試す。|
|1|[アウトライナー][5]|階層、タグ・種類の検索、行ごとの一時非表示。H は選択階層の表示切替、Shift+H は再表示、Ctrl+H は全表示。選択追従と F2 改名に差がある。F2 はデバッグ機能と競合する。|親を隠して子とギズモを確認し、保存し直してもゲームの有効状態が変わらないことを調べる。|
|1|[プレイとシミュレーション](https://dev.epicgames.com/documentation/en-us/unreal-engine/ineditor-testing-play-and-simulate-in-unreal-engine)|[ワールド再生](EDITOR_WORKSPACE.md#ワールドの再生)は別プロセス。DX12 では Alt+P で中央、Alt+S で自由カメラ、Shift+F1 で入力解放、F8 で視点切替。別窓でも Pause、コマ送り、Esc が使える。実行時の物体選択や変更の書き戻しは未対応。|未保存のまま開始し、余白や別パネルをクリックして入力先を確認する。Pause 中に F8 で移動、復帰、C++ の変更と 2 コマ送りを試す。停止後の選択、視点、Undo／Redo、保存済みファイルを照合する。|
|1|[カメラ](https://dev.epicgames.com/documentation/en-us/unreal-engine/cameras-in-unreal-engine)|[配置と詳細](EDITOR_WORKSPACE.md#カメラを置く)から透視カメラを編集。選択中は視野の輪郭と編集用プレビューを表示。最初の一台をプレイヤー 0 に自動設定する。カメラの画面効果はボリュームの後に項目ごとに合成する。正投影とプレイヤー別の割り当ては未対応。|二台置いて自動有効化を切り替え、一度の Undo で戻す。親を回転してプレビュー、再生、保存後の単体起動の向きを比べる。|
|2|[画面][0]・[操作欄][1]|左に配置、中央にビューポート、右にアウトライナーと詳細、下にコンテンツ。制作時に使う左・下のタブを起動時に開く。文字倍率は初期85%。上部の再生ボタンはゲーム用。単体のエフェクトは「表示」から操作する。|文字倍率を変え、標準配置へ戻す。編集内容と選択、タブの閉じるボタン、上端の操作が背後のシーンに伝わらないことを確認する。|
|2|[詳細][6]|名前、追加・固定、部品の階層、検索、値の順。検索はカテゴリ・部品のキーワードが中心。[C++ の親クラス選択とスクリプト](EDITOR_WORKSPACE.md#配置したアクターに-c-を付ける)は[UE のコンポーネント](https://dev.epicgames.com/documentation/en-us/unreal-engine/components-in-unreal-engine)を参考に、選択物への一括追加・削除と一括の親クラス変更に対応。[UE の配置ごとの編集指定](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-uproperties)に合わせ、[GX リフレクション](GX_REFLECTION.md)で小数・整数・真偽値・三次元ベクトル・列挙型・構造体を公開できる。表示名、階層カテゴリ、ツールチップ、読み取り専用、検索、範囲制限、既定値への復元、複数選択に対応。C++ ソースの継承宣言の書き換え、未公開メンバーの自動表示、その他の項目の一括変更、お気に入りは未対応。|A を固定し B を選ぶ。編集先が A のままか確かめ、固定解除と A 削除も試す。部品を選んで絞り込み、幅を狭める。C++ の部品を一括追加して一度で取り消し、詳細の絞り込みが残らないことも確かめる。速度が違う箱をまとめて編集し、元の値へ一度で戻せるか試す。|
|2|[変形][4]・[移動][3]|Q で選択のみ、W/E/R で移動・回転・拡縮、Space で切替。3軸の色、比率固定、変更した行のリセットを用意。X は既存の座標軸切替。正投影や軸別のスナップ設定に差がある。|非均一な拡縮を固定し、ゼロをまたいでドラッグする。行のリセットと Undo を確認し、右ボタン移動時や名前の入力中にモードが変わらないことを試す。|
|2|[アクター配置][2]|シェイプは立方体・球・円柱・円錐・平面。お気に入りと最近の配置20件に対応。「基本」はアクター、カメラ、箱と球のトリガー。Character、Pawn、Point Light、Player Start やアセットを含む配置履歴には差がある。|検索後に項目をドラッグし、途中で中断、配置、取り消し。別プロジェクトの履歴と混ざらないか確認する。|
|2|[コンテンツ][7]|空フォルダー、パンくずと履歴、種類の絞り込み、タイル・表、作成と配置。Ctrl+Space で一時ドロワーを開閉。固定タブとは検索と選択を別々に保持する。複数の固定ブラウザ、複数選択、コレクション、外部取り込み、実画像プレビューは未対応。|余白・親フォルダーの右クリックと Ctrl+Shift+N から作成する。空のまま更新し、重複名・取消・親移動・戻るを確認。選択を検索で隠したまま Ctrl+E を押す。|
|2|[太陽光][9]・[画面効果][8]|新規ワールドには固定方向の太陽、空の補助光、全域の露出補正・周辺減光・彩度低下を用意。空はグラデーション、補助光は近似。[配置できるボリューム](EDITOR_WORKSPACE.md#ポストプロセスボリューム)は回転する箱と全域に対応。優先度・ブレンド半径・ウェイト・項目別の上書きを使える。UE で順序が未定義の同順位は、このエンジンでは定義順に合成する。[ブルーム](https://dev.epicgames.com/documentation/en-us/unreal-engine/bloom-in-unreal-engine)は DX12 の標準表示で強度としきい値に対応。[自動露出](EDITOR_WORKSPACE.md#自動露出)は基本測光、64 区間のヒストグラム測光と測光範囲、明るさの上下限、目標輝度と明暗別の順応速度に対応。[測光マスク](EDITOR_WORKSPACE.md#測光マスクの編集)は 12 × 12 の重みを手描きまたは画像から取り込む。元の画像との自動同期と被写界深度の調整は未対応。設定のない既存ワールドはゲーム側の従来の描画が残る。|同じ視点で配置前・配置後・削除後を撮り、背景と格子の範囲を比較する。カメラだけを回して拡散光の向きが固定か確認。箱の境界をカメラで横切り、プレビュー・プレイ・F8 の視点ごとの補正を確認する。選択カメラだけブルームを 0 にし、編集視点に影響しないことを確かめる。同じ画像を使う二つの視点に別の目標輝度を設定し、互いの履歴が混ざらないことを調べる。画面の左右で明暗が異なる場合にマスクを反転し、明順応と暗順応の片方ずつ速度を 0 にして比べる。|

## 個別ツール

|優先|確認先|現状と差|確認する操作|
|---|---|---|---|
|1|[音声][15]|加工、WAV 保存、範囲再生、停止。ブラウザで同じ音を選び直すと編集中の内容を維持する。UE の Space 一時停止・再開、Shift+Space 先頭再生、Enter 停止に差がある。|加工後に同じパスを選び直し、選択範囲と Undo を確認。明示的な再読込と区別する。|
|1|[マテリアル][14]|新規・開く操作で未保存の変更を確認する。一覧から新規作成・専用エディターでの表示が可能。[面または詳細欄へのドロップ](EDITOR_WORKSPACE.md#メッシュにマテリアルを適用する)で選択中の同番号へ一括適用。ビューポートは Shift で全スロット、詳細は複数の値の表示と固定に対応。半透明、背景を参照するガラスと水、同梱の表面材質の表示切替に対応。変形中のモデル、交差する透明面とグラフ編集の取り消しに差がある。|別々の箱とモデルを選ぶ場合と、同じ配置の二部品を Ctrl で選ぶ場合の両方で、同番号と全スロットを変更し、一度で戻す。選択外へのドロップ、固定した詳細、混在時の既定への復元、保存後の画素、保存失敗時のグラフも確認する。|
|3|[AI][13]|ステートマシン、ビヘイビアツリー、ブラックボードの編集と実行の追跡。ステップは1回の更新単位。ノードごとの停止点がない。|条件が変わる前後でステップ実行し、選択ノードと変数の値を比べる。|
|3|[エフェクト][10]|複数の発生器と再生速度に対応。Niagara の発生器タイムラインや Scratch Pad は未対応。|発生器を切り替え、停止と再生、速度変更、変更後のタブ閉鎖を試す。|
|3|[スプライト][11]|グリッドと基準点の調整に対応。Paper 2D の当たり形状やソケットの編集には差がある。|コマと基準点を移動し、保存して開き直す。|
|3|[モデルアニメーション][12]|タイムラインでイベントを扱える。カーブ、圧縮、再取り込みの操作が未対応。|再生中と停止時にイベント位置を変え、保存後と比較する。|

## 手元の UE 5.9 で確認する場所

`Engine/` を起点とする。下表の `Editor/` は `Source/Editor/`、モジュール名の後ろのファイルは各 `Private/` 以下。バージョン更新時はファイル名と処理名で検索し直す。

|対象|実装の手がかり|
|---|---|
|初期配置と色|`Config/Layouts/DefaultLayout.ini`、`Editor/LevelEditor` の `SLevelEditor.cpp`、`Source/Runtime/SlateCore/Private/Styling` の `StyleColors.cpp` と `StarshipCoreStyle.cpp`|
|配置とコンテンツ|`Editor/PlacementMode` の `SPlacementModeTools.cpp` と `PlacementModeModule.cpp`、`Editor/StatusBar` の `StatusBarSubsystem.cpp`、`Developer/ToolWidgets` の `SWidgetDrawer.cpp`、`Editor/UnrealEd` の `LevelEditorViewport.cpp`（[マテリアルの適用](https://dev.epicgames.com/documentation/unreal-engine/previewing-and-applying-your-materials-in-unreal-engine)・[コンテンツの表示設定](https://dev.epicgames.com/documentation/en-us/unreal-engine/content-browser-settings-in-unreal-engine)・[半透明と深度](https://dev.epicgames.com/documentation/en-us/unreal-engine/depth-material-expressions-in-unreal-engine)）、`Editor/ContentBrowser` の `ContentBrowserSingleton.cpp`、`SContentBrowser.cpp`、`SPathView.cpp`、`SAssetView.cpp`、`ContentBrowserCommands.cpp`|
|詳細と選択|`Editor/LevelEditor` の `SActorDetails.cpp`、`Editor/PropertyEditor` の `SDetailsView.cpp`、`Editor/DetailCustomizations` の `ComponentTransformDetails.cpp`、`Editor/SceneOutliner` の `ActorBrowsingMode.cpp`|
|キーと表示|`Editor/UnrealEd` の `EditorViewportCommands.cpp`、`EditorActor.cpp`、`EditorComponents.cpp`、`Source/Runtime/Engine/Classes/Engine/PostProcessVolume.h`|
|プレイと視点|`Editor/UnrealEd` の `Kismet2/DebuggerCommands.cpp` と `PlayLevel.cpp`。オンラインの操作説明では F10、手元の 5.9 の `PossessEjectPlayer` は F8。後者に合わせ、`GetLastPlaySessionCommand` と同じくシミュレート後の Alt+P は中央でプレイする。|
|配置カメラ|`Editor/LevelEditor` の `LevelEditorCreateActorMenu.cpp`、`Source/Runtime/Engine/Private/Camera/CameraActor.cpp` の `GetAutoActivatePlayerIndex` と `BeginPlay`、同モジュールの `Classes/Camera/CameraComponent.h` の視野角。|
|履歴と保存|`Source/Developer/OutputLog/Private/SOutputLog.cpp` の `SConsoleInputBox::OnPreviewKeyDown` と `MarkActiveSuggestion`、`Editor/MainFrame` の `Frame/MainFrameActions.cpp` と `Frame/MainFrameHandler.h`、`Editor/UnrealEd` の `Subsystems/AssetEditorSubsystem.cpp`|
|専用ツール|`Editor/` 下の `BehaviorTreeEditor.cpp`、`MaterialEditor.cpp`、`AnimationEditor.cpp`、`Plugins/` 下の `WaveformEditorCommands.cpp`、`NiagaraSystemToolkit.cpp`、`SpriteEditor.cpp`|

[0]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-editor-interface
[1]: https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-toolbar
[2]: https://dev.epicgames.com/documentation/en-us/unreal-engine/placing-actors-in-unreal-engine
[3]: https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-controls-in-unreal-engine
[4]: https://dev.epicgames.com/documentation/en-us/unreal-engine/transforming-actors-in-unreal-engine
[5]: https://dev.epicgames.com/documentation/en-us/unreal-engine/outliner-in-unreal-engine
[6]: https://dev.epicgames.com/documentation/en-us/unreal-engine/level-editor-details-panel-in-unreal-engine
[7]: https://dev.epicgames.com/documentation/en-us/unreal-engine/content-browser-interface-in-unreal-engine
[8]: https://dev.epicgames.com/documentation/en-us/unreal-engine/post-process-effects-in-unreal-engine
[9]: https://dev.epicgames.com/documentation/en-us/unreal-engine/directional-lights-in-unreal-engine
[10]: https://dev.epicgames.com/documentation/en-us/unreal-engine/editor-ui-reference-for-niagara-effects-in-unreal-engine
[11]: https://dev.epicgames.com/documentation/en-us/unreal-engine/paper-2d-sprite-editor-in-unreal-engine
[12]: https://dev.epicgames.com/documentation/en-us/unreal-engine/animation-sequence-editor-in-unreal-engine
[13]: https://dev.epicgames.com/documentation/en-us/unreal-engine/ai-debugging-in-unreal-engine
[14]: https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-material-editor-ui
[15]: https://dev.epicgames.com/documentation/en-us/unreal-engine/waveform-editor-quick-start-in-unreal-engine
[16]: https://dev.epicgames.com/documentation/en-us/unreal-engine/logging-in-unreal-engine
