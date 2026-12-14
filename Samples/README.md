# mazigatiDX Samples

mazigatiDX の機能を、1 つずつ動かして見られるサンプル集です。起動すると、サンプルの一覧が出ます。上下キーで選んで Enter で動かし、サンプルの中から Esc で一覧へ戻ります。

## 動かす

1. `project.sln` を開き、`Samples` プロジェクトを x64 の Debug か Release でビルドします（フレームワーク本体の `mazigatiDX` が先にビルドされます）。
2. `Samples` を起動します。実行ファイルは `../Intermediate/Binaries/x64/<構成>/Samples.exe` です。Visual Studio、実行ファイルのダブルクリック、リポジトリのルート、`Samples` のいずれから起動しても、開発ビルドは `Samples/Config/ScreenConfig.json` と `Samples/Assets` を使います。素材だけを別の場所から読む場合は `--assets=フォルダー` を指定します。
3. サンプルを直接動かすには、起動引数 `--sample=Hello` のように、サンプルの名前を付けます。一覧の画面（Browser）で、最初に選んでおくサンプルは、`--browser-select=Shapes3D` のように指定できます（検査用。キー操作なしで、その項目を選んだ画面を撮れます）。

デバッグ表示は、F1（ウィンドウ）、F2（プロファイラー）、F3（コンソール。Debug だけ）、F11（フルスクリーン）です。

## サンプル

|名前|内容|
|---|---|
|`Geometry3D`|箱・球・カプセル・基準点付きビルボード・画像付き四角形・メッシュと頂点／indexバッファ。カメラ・深度・輪郭・半透明を比較する|
|`StaticModel`|静的OBJとMTLを読み、形状を共有する二つの個体を回転する。一方だけを半透明にする。DX12 で `--model-scene-path=forward`、`forward+`、`deferred`、`deferred+` のいずれかを指定すると、左のゲームオブジェクトと右の ECS 描画システムのモデルを一つのビューに集め、同じ点光源・スポットライトで各方式を比較できる。`--model-scene-transparency=layers` を併用すると、不透明な板に照明を受けた二枚の半透明面が重なる。`cutout` は格子越しの壁とガラス、`cutout-fade` は前板の半透明化を表示する。`mixed-glass` では同じモデルの前後にあるガラスの間へ別モデルのガラスを重ね、同じ個体に含まれる銅板・格子・ガラスの違いを確認できる。`--model-scene-graph=temporary` は合成後の画像を一時描画先に縮小し、画面に重ねる。`insert` で直接縮小した結果と比較できる。[描画グラフの拡張例](../Docs/R3_RENDER_GRAPH.md#命令を記録して後から実行する場合)。`--model-scene-timings` を加えると各方式のライト数と GPU 時間の内訳を表示する。`--model-scene-lights=24` または `25` で同じ板に当てる点光源数を切り替え、＋方式では一覧があふれた区画数を表示する。[境界の見方](../Docs/R4_LIGHT_CULLING.md#モデルビューのライト一覧があふれる境界)|
|`Hello`|図形・文字を、オブジェクトの `Draw( FDrawContext& CommandList )`（コマンドリストへの記録）で描く。`DeltaTime` で動くオブジェクト|
|`Shapes`|2D の図形を、整数の座標（ギザギザ）と、なめらかな `*AA`（float の座標）で、同じ動きで並べて比べる|
|`Images`|1 枚の画像を、等倍・拡大・自由な四角形・一部分・基準点と回転・タイル・円グラフの 7 通りで描く（画像は、メモリの上で作る）|
|`DrawState`|描画の状態を、動かして見る。ブレンド（6 種類とカスタムブレンド）・加算する色・アルファテスト、クリップのウィンドウ（入れ子）、Nearest と Bilinear の拡大、拡大・回転・移動する 2D のカメラ|
|`Filters`|画像の処理とマスク。1 枚の画像に、フィルター（単色化・反転・ぼかし・色相・レベル補正・2 階調化・グラデーションマップ）と、別の画像との混ぜ方（乗算・加算・スクリーン・減算）を並べる。動くスポットライトの形のマスクで、絵を段階的に見せる|
|`Pixels`|CPU 側の画像（`FPixelImage`）を、動かして見る。画素を毎フレーム書いて画像を更新する（模様の上に、半透明の光を重ねる）、スプライトシートを格子で 1 コマずつの画像に分ける、S キーで PNG に保存して読み直す|
|`RenderTarget`|描画先（描き込める画像）を、動かして見る。ミニマップへ描いて、ふつうの画像として貼る（等倍・2 倍）、画面の一部を別の描画先へ写す、描画先から色を読む、S キーで PNG に保存する|
|`Text`|文字とフォント。フォントの指定（アンチエイリアスの段階・斜体と太さ・縁取り・字間・行の送り幅・文字の代わりのアイコン）を 1 つずつ変えた行、幅が動く箱への折り返し（日本語と英語。句読点は行頭に来ない）と、右揃え・3 行で切る箱、拡大・回転・影・基準点・縦書き|
|`Village`|小さな村を歩き回る、トップダウンの 2D のゲーム画面（2D の機能を 1 つにまとめた見本）。タイルの地図、2D の変換で主人公を追うカメラ、歩く主人公（キーを押すまでは、ひとりで歩く）、回る金貨、村人との会話（折り返し・1 文字ずつ表示）、夜の明かり（描画先とカスタムブレンド）、金貨の数と体力（円グラフ）とミニマップ|
|`Camera`|3D のカメラ。注視点のまわりを回る軌道カメラ（透視射影 / 正射影、視野角）で景色を見る。真上から見下ろす 2 つ目のカメラを別の描画先に描いて右下に貼り、メインのカメラが映す地面の範囲を重ねる。世界の点が画面のどこに見えるか（WorldToScreen）で物の名前を置き、マウスの位置を通る光線（ScreenToRay）で指している物を調べ、視錐台に入らない物は描かない|
|`RenderState`|3D の描画状態。一つの舞台に、描画状態の使いどころを並べる: 深度バッファ（半透明のガラス）、カリング（部屋）、画像の貼り方と変換（壁・水面）、距離のフォグと高さのフォグ（遠くの柱・足元の霧）、フィルターと異方性（地面の市松模様）、3D 図形の変換の積み重ね（腕）、深度バッファの消去（手前に描く光線）。数字キーの 1〜8 で切り替える|
|`Lighting`|3D のライティング。夜の中庭を、月明かり（方向ライト）・床の上を回る電球（点光源）・床を舐めるスポットライト・周りの街灯（同時に 6 つまで）で照らす。材質の違う 5 つの球（つや消し・つや・自己発光・プラスチック・金色の金属）と、床・壁・柱・箱の陰影。数字キーの 1〜9 で、各ライト・全体の環境光・画素ごとの光・ハイライト・やわらかい光・街灯の数・光の計算そのものの入り切りを切り替える|
|`Shapes3D`|3D 図形の追加。夜の広場に、松（円錐）・星（点）・蛍（点の並び）・座標軸とらせん（線）・波（帯）・傘（扇）・宝石（インデックスつきの三角形）と、カメラへ向ける画像（足元が基準点の草・4 つの角を動かす旗・回る星・脈打つ心臓・揺れるランタン）と、頂点バッファ・インデックスバッファで描く森（木 1 本の形を、位置を変えて何度も描く）・池の水面（頂点を毎フレーム書き換える）を並べる。数字キーの 1〜7 で、円錐の線描き・フォグ・多角形のカリング・ビルボードの基準点・画像の半透明・光の入り切り・森の木の数を切り替える|
|`Shadows`|影（シャドウマップ）。昼の中庭に、家・木・木箱・すき間のある柵・歩き回る旅人を置き、動く太陽の影を落とす。影の絵（`BeginShadowMap` ～ `EndShadowMap`）を毎フレーム描き、`UseShadowMap` で影を受ける。数字キーで、影の入り切り・影の絵の大きさ・影を計算する範囲・太陽の動き・補正の深さ（0 だと床が縞になる）・影の絵の中身の表示（`PreviewShadowMap`）・ランタン（影を受けない点光源。`FLight::ShadowMapSlots`）を切り替える。マウスで回り、ホイールで近づく|
|`Shaders`|シェーダー。庭に球と柱を置き、自分で書いた HLSL のシェーダー（物の行列とカメラの行列で位置を決める頂点シェーダー、トゥーン・法線の色・奥行き・波紋・市松模様のピクセルシェーダー）で描画先へ描き、ポストエフェクト（白黒・周りを暗く・モザイク・ゆがみ。`ShaderRect`）をかけて画面に貼る。数字キーの 1〜4 で、物の見え方・地面・ポストエフェクト・時間を切り替える|
|`Materials`|DX12 で `--material-glass` を付けると、透明な板・色付きの球・すりガラスを比較するスタジオを表示する。`--glass-close-up=frost --glass-yaw=28` ですりガラスを斜めから接写する。`--glass-roughness=0.08` で右の球の粗さを調整する。[ガラスのパラメーター](../Docs/MATERIAL.md#substrate-のガラス)。マテリアル。ノードのグラフで作った、組み込みのマテリアル（`EngineContent/Materials`）を読んで使う。庭の球・柱・地面（大理石・車の塗装・縁の光・市松模様）と、手前の小さな球 6 つ（Substrate 風: 磨いた金属・真珠・ろう・さびた金属・キャンディ塗装・槌目の金属）を、太陽（影つき）・点光源・空の映り込み（環境マップ）で照らす。描画先の絵に掛けるポストプロセスのチェーン（白黒・周りを暗く・モザイク。数字キーで入れる・外す）、UI のマテリアル（マウスののり方・押し方で光るボタン、時間で光が流れる帯）。ドラッグで回る、ホイールで近づく|
|`PostEffects`|描画先とポストエフェクト。夜の広場（光る玉・ネオンの溝）を 16 ビットの浮動小数点の描画先へ描き（1 を超える明るさが残る）、同じピクセルシェーダーで深度を 32 ビットの描画先へ同時に書く（`ShaderOutputTarget`。複数の出力）。明るい所を抜き出してぼかし（ブルーム）、深度で霧をかけ、トーンマップ（ACES・Reinhard）で画面に貼る。1 キーで見せるもの（仕上がり・8 ビット相当・ブルームだけ・深度）、2〜5 キーでトーンマップ・ブルーム・霧・時間、Q / E キーで露出を切り替える|
|`Deferred`|Deferred（後から光を当てる）描画。夜の広場（動く光 64 個（点の光とスポットライト）・光る溝・球と柱）を、Forward と Deferred の 2 つの経路で描き、同じ絵になることを見せる。Forward は、物を描くときに光を計算する。Deferred は、まずジオメトリのパスで、物の面の情報（地の色・法線・深度・自分で光る色）を、1 回の描画で 4 枚の描画先（G-buffer。複数の出力）へ書き、ライティングのパスで、G-buffer を画素ごとに読み、深度とカメラから世界の位置を求めて光を当てる（光は、物の数でなく、画素の数だけ計算する）。光を当てた場面の色へ、半透明のガラスの球と板を、奥から手前の順にアルファ合成で重ねる（Deferred 経路は、G-buffer の深度で、不透明の物より奥の画素を省く）。16 ビット浮動小数点の場面の色を、露出と ACES のトーンマップで画面へ貼る。シェーダーは `EngineContent/SampleShaders/Deferred` から実行時に読み、製品の G-buffer とライトカリングの部品と連ねる。光は、画面をタイルに、さらに奥行きを層に分けて、クラスタ（タイル x 層）ごとに届く光の一覧を作り（ライトカリング。CPU の基準実装）、画素が属するクラスタの一覧だけを評価する（Forward+ / Deferred+。同じ一覧を両方の経路が使う）。キーで、見せるもの（仕上がり・地の色・法線・位置・深度・自分で光る色）と経路、ライトカリングの入り切り、露出を切り替え、ドラッグで回り、ホイールで近づく|
|`Island`|3D の見本（ゲームの画面らしい構成）。探検家が島を歩き、光る結晶を集める。地形（頂点バッファ + インデックスバッファ。決まったシードから作る）・木と灯台（3D 図形）・空を動く太陽と影（シャドウマップ）・回る灯台の光（スポットライト）・霧・半透明の海・加算の光のにじみ・地図・名札（`WorldToScreen`）・右クリックの目的地（`ScreenToRay`）。WASD で歩き、右クリックでその場所へ歩き、ドラッグでカメラを回し、ホイールで近づく。数字キーの 1〜3 で、影・霧・時刻を切り替える|
|`Input`|キーボード・マウス・ゲームパッドの状態を表示する|
|`Audio`|音。音のファイルを使わず、計算で作った音を鳴らす（始めは無音。操作したときだけ鳴る。音量は小さめ）。鍵盤（1〜8 キー / クリック。1 つの音を`Pitch`と`Pan`を変えて鳴らす）、左右に動く球（Enter / クリックで、ずっと鳴る音を始める / フェードで止める。球の位置を`SetPan`に渡す）、シンセ（左ボタンを押しながらなぞると、その場で計算した波形を`CPcmStream`に足し続けて鳴らす）、上下キーで全体の音量（`SetMasterVolume`）|
|`Adventure`|**3D 探索アクションの参照ゲーム「遺跡からの脱出」**。ここまでのサンプルの機能を、1 つのゲームにまとめたもの。目的は、敵を倒しながら、宝箱の鍵を見つけて、門を開け、奥の祭壇（出口）へ行くこと。面は、ワールド（`Worlds/ruins.gxworld`: 壁・柱・門・焚き火・宝箱・敵の置き場所・出口を、タグとプロパティで決める）。主人公は、ステートマシン（`Assets/Adventure/Player.gxstate`: 待つ・走る・斬る・転がる（無敵）・のけぞる・倒れる。キー入力は、ブラックボードへ）。敵（スライム・スケルトン）は、体の状態がステートマシン（`Enemy.gxstate`）、頭脳がビヘイビアツリー（`Enemy.gxbt`: 殴れる距離なら殴る / 見つけたら追う / 巡回する）。宝箱・門・焚き火・拾うもの・敵は、タグにコードを結び付ける（`FWorldBindings`）。持ち物（回復薬・鍵・宝石）と UI（体力・案内・メッセージ）、セーブ（焚き火で休む = 回復 + セーブ、F5 セーブ、F9 ロード。`CSaveGameStorage`）、メッシュと炎・火花のエフェクト、効果音。W A S D 動く、← → カメラ、Space / J 斬る、Shift / K 転がる、E 調べる、F 回復薬、R やり直し。`--start=2 / 3`で途中の部屋から、`--selftest`でセーブデータの検査|
|`UI`|UI の部品（ボタン・チェックボックス・スライダー・プログレスバー・ラベル・画像）で作った設定の窓。エンジン組み込みの画像（`Engine:/UI`）の既定のスタイル、描画先（レンダーターゲット）を表示する部品（動くミニマップ。クリックすると位置が分かる）、スクロール枠の中のアイコンの一覧、1 万行の仮想化したリスト、名前を入れる入力欄（日本語の変換も使える。ダブルクリックで単語を選ぶ）、複数行のメモの入力欄、Reset ボタンで出る確認のダイアログ。設定の窓は、ビューモデル（`SettingsViewModel.h`）に結んである（MVVM）。窓の形は、`Assets/UI/Settings.gxui`（XML）に書いてあり、動かしたまま保存すると、作り直される。窓は、ふわっと下から現れ、ボタンは、乗ると少し大きく、押すと少し小さくなる（マークアップの `<Animation>` と `HoverScale`・`PressedScale`）。Theme ボタンで、色のテーマ（共通・Blue・Green・Rose。`Assets/UI/Themes/*.gxuitheme`。動かしたまま保存すると、読み直される）を切り替える（引数 `--theme-steps=N` で、N 回進めた状態から始める）。画質のドロップダウン（`--open-dropdown` で、開いた状態から始める）、各部品のツールチップ（ポインターを 0.5 秒止める）、入力欄の範囲選択とコピー・貼り付け（ドラッグ・Shift + 矢印・Ctrl + C / X / V）、リストのスクロールバーのドラッグ、10 行ごとに高さが違う 10000 行のリストも試せる。マウス・矢印キー・Tab・Enter・Escape・パッドで操作する。[UI の文書](../Docs/UI.md)|
|`Inventory`|ゲームの UI とセーブ（マウスで遊ぶ）。持ち物の枠（5 x 4。左クリックで持ち上げる / 置く / 入れ替える / 山にまとめる、右クリックで使う・装備する）、装備（武器・防具・お守り。攻撃・防御が変わる）、店（買う・半値で売る）、セーブのスロット 3 つ（`CSaveGameStorage`: 一時ファイルへ書いてから置き換え、1 つ前を残し、壊れたファイルはバックアップから読む。中身は JSON）、ツールチップ。ルール（`FInventoryModel`: 描かない・入力を知らない）と、UI のパネルを分ける。形の悪いセーブ（存在しない道具・多すぎる個数・負のお金）は、安全な値に直して読む。`--selftest`で、保存・読み込み・買う・売るの検査を、ログに出す|
|`World`|ワールド（`.gxworld`）。中庭のレベルを、ファイル（位置・メッシュ・炎のエフェクト・タグ・プロパティ）で作り、コードは、`LoadWorld`で読んで`NWorld::Spawn`で置き、タグに自分のクラスを結び付ける（`FWorldBindings`）だけ。タグ`Coin`（プロパティ`Value`）→回って、触れると集まるコイン、タグ`Crystal`（プロパティ`Speed`）→置き物のメッシュを回す、タグ`PlayerStart`→主人公の開始位置（`FindFirst`）、タグ`Pillar`→よける柱（`FindAll`）。Rで、`Despawn`して、もう一度置く。W A S D で歩き、← → か Q / E でカメラ、Shift で走る|
|`Effects`|エフェクト（`.gxeffect`。内蔵のパーティクル）。夜の舞台に台座を並べて、オーラ・炎・火花・マテリアル（Particle ドメイン）で描く炎・尾を引く帯・枝分かれする雷・終点を指定できる雷を再生する。← → で選び、Space で最初から、↑ ↓ で大きさ、マウスで雷の終点と帯の先頭（選んでいるもの）を動かす。エフェクトは`FEffectBackendRegistry::Global().Play( パス, Assets, FEffectPlayParams, 位置 )`で作り、`IEffectPlayback`の`SetTransform` / `SetTargetPosition` / `Update` / `Record`を呼ぶだけ（ゲームのオブジェクトには、`CEffectComponent`を付けるのが手軽）。`--select=番号`で、最初に選ぶものを決められる|
|`Platformer2D`|横スクロールのアクション（有名な配管工のゲームのような遊び）。右へ進んでゴールのポールを目指す。走る・ジャンプ（押している間は高く）・敵を踏む・ブロックを下から叩く。敵は、歩く敵（踏むとつぶれる）と甲羅の敵（踏むと甲羅になり、蹴ると滑って、ほかの敵を倒す）。パワーアップは、キノコで大きく、花でファイア（X / J で火の玉）、スターで 10 秒無敵。敵に当たると一段階小さくなり、小さいときに当たるとやられる。**状態は、ステートマシン（`Assets/Platformer/*.gxstate`）が決める**: 主人公は、階層のステートマシン（Alive の中が ちいさい / 小さくなった直後 / おおきい / ファイア。やられた・ゴール・ゲームオーバー。キノコ・花・ダメージは、イベントで遷移する）、敵は、歩く・止まった甲羅・すべる甲羅・つぶれる・吹き飛ぶ、のステートマシン。コードは、各ステートの動きだけ。A / D か左右キー、Shift で走る、Space / Z でジャンプ。`--autoplay`で自動で遊ぶ（画面の確認用。**ビヘイビアツリー**`Autopilot2D.gxbt`が、操作をブラックボードへ書く）、`--form=big / fire`・`--star`で最初の姿を決められる|
|`Platformer3D`|3D のアクション（`Platformer2D`と同じルールの、3D 版）。奥（+Z）へ進んでゴールを目指す。カメラは主人公の後ろから追い、W A S D（カメラから見た向き）で動き、← → か Q / E でカメラを回す。追いかけてくる敵、甲羅の敵、階段・土管・浮いた足場・穴、ブロック（コイン / キノコ・花 / スター / レンガ）、コイン。ジャンプ中はカメラの上下移動を抑え、足元の影と足場から高さを読める。Space は崖を離れた直後と着地の少し前にも受け付ける。主人公・甲羅の敵のステートマシンと、自動操作のビヘイビアツリーは、2D と同じ仕組み（部品も共通）。追いかけてくる敵は、**頭脳がビヘイビアツリー**（`Chaser3D.gxbt`: 死んでいたら何もしない / 近ければ追いかける / そうでなければ うろうろして休む）、体の状態がステートマシン（`Chaser3D.gxstate`: 生きている・つぶれる・吹き飛ぶ）|
|`LiveCoding`|公転の速度を専用 DLL で変更する例。通常起動ではビルドを始めない。`--sample=LiveCoding --live-coding --live-coding-watch` で起動し、[GameModule.cpp](Source/LiveCoding/GameModule.cpp) の速度を変えて保存すると、現在の位置を保って回転が変わる。[動かし方](../Docs/EDITOR_LIVE_CODING.md#専用モジュールを変更する)|
|`Physics`|物理（Jolt）。横から見た 2D の画面で、剛体（球・箱が落ちて積もる。動かない床・壁・足場）、関節（ロープでぶら下がった球が振り子のように揺れる。`FConstraintSettings::Distance`）、センサー（緑の枠。入った / 出た物を接触の通知で数える）、空間クエリ（マウスが指す物を`RayCast`で見つけて白く縁取り、左クリックで蹴る）を見せる。Space / 右クリックで物を足せる。F4 で物理の形の線（デバッグビュー）を出せる|
|`AI`|AI（ステートマシンとビヘイビアツリー）。Hero（`Hero.gxstate`。Idle / Run / Attack / Hurt のステートマシン）を A / D キーで歩かせ、Space / J で攻撃させる。Guard（`Guard.gxbt`。見回り・追いかけ・攻撃）・Scout（`Scout.gxbt`。遠くから見つけて付きまとう）・Villager（`Villager.gxbt`。巡回するだけ）は、同じ C++ のクラスに別のツリー（JSON）を渡しただけ。F1 > AI Debugger で、ステート・ノード・ブラックボードを見られ、AI Editor で、ファイルを編集して保存すると、動いたまま反映される（`--tool=ai` / `--tool=aieditor` で最初から開く。`--ai-count=300` で、負荷の確認用に見張りを増やす）|

## 構成（クラスとファイルの分け方）

```
Samples/
  Source/
    main.cpp                    入口（NGameMain::RunGame を呼ぶだけ）
    Application/                ゲームインスタンス（CSamplesApplication）。一覧の画面と、すべてのサンプルを登録する
    Catalog/                    サンプルの一覧（CSampleCatalog）、サンプルの情報（FSampleInfo）、サンプルのシーンの基底（CSampleScene）
    Browser/                    一覧の画面（CBrowserScene）
    Hello/                      サンプル Hello: シーン（CHelloSample）と、それが置くオブジェクト（CShapeGallery、CBouncingBox）
    Shapes/                     サンプル Shapes: シーン（CShapesSample）と、オブジェクト（CShapeShowcase）
    Images/                     サンプル Images: シーン（CImagesSample）と、オブジェクト（CImageShowcase）
    DrawState/                  サンプル DrawState: シーン（CDrawStateSample）と、オブジェクト（CBlendShowcase、CViewShowcase）
    RenderTarget/               サンプル RenderTarget: シーン（CRenderTargetSample）と、オブジェクト（CTargetShowcase）
    Filters/                    サンプル Filters: シーン（CFiltersSample）と、オブジェクト（CFilterGallery、CSpotlightView）、画像を CPU で作る関数（NFilterImages）
    Pixels/                     サンプル Pixels: シーン（CPixelsSample）と、オブジェクト（CPlasmaView、CTileView）、シートの画像を CPU で作る関数（NSpriteSheetMaker）
    Text/                       サンプル Text: シーン（CTextSample）と、オブジェクト（CFontShowcase、CWrapShowcase、CStyledShowcase）
    Camera/                     サンプル Camera: シーン（CCameraSample）と、オブジェクト（CCameraRig、CMainView、CTopView、CLabelOverlay）、共有する状態（FCameraDemoState）、景色（NScenery）
    RenderState/                サンプル RenderState: シーン（CRenderStateSample）と、オブジェクト（CRenderStateRig、CStageView、CInfoPanel）、共有する状態（FRenderStateDemoState）、舞台（NStageScenery）
    Lighting/                   サンプル Lighting: シーン（CLightingSample）と、オブジェクト（CLightingRig、CLightingView、CLightingPanel）、共有する状態（FLightingDemoState）、中庭（NLightingScenery）
    Shapes3D/                   サンプル Shapes3D: シーン（CShapes3DSample）と、オブジェクト（CShapes3DRig、CShapes3DView、CShapes3DPanel）、共有する状態（FShapes3DDemoState）、広場（NShapes3DScenery）
    Shadows/                    サンプル Shadows: シーン（CShadowsSample）と、オブジェクト（CShadowsRig、CShadowsView、CShadowsPanel）、共有する状態（FShadowsDemoState）、中庭（NShadowsScenery）
    Shaders/                    サンプル Shaders: シーン（CShadersSample）と、オブジェクト（CShadersRig、CShadersView、CShadersPanel）、共有する状態（FShadersDemoState）、HLSL のソース（NShadersSources）
    Materials/                  サンプル Materials: シーン（CMaterialsSample）と、オブジェクト（CMaterialsRig、CMaterialsView）、共有する状態（FMaterialsDemoState）
    PostEffects/                サンプル PostEffects: シーン（CPostEffectsSample）と、オブジェクト（CPostEffectsRig、CPostEffectsView、CPostEffectsPanel）、共有する状態（FPostEffectsDemoState）、シェーダーのソースと定数（NPostEffectsSources）
    Deferred/                   サンプル Deferred: シーン（CDeferredSample）と、オブジェクト（CDeferredRig、CDeferredView）、共有する状態（FDeferredDemoState）、シェーダーのコンパイルと定数（NDeferredSources。HLSL は EngineContent/SampleShaders/Deferred から実行時に読む）
    Island/                     サンプル Island: シーン（CIslandSample）と、オブジェクト（CIslandClock、CIslandExplorer、CIslandCrystals、CIslandView、CIslandHud）、共有する状態（FIslandState）、地形（NIslandTerrain）、舞台（NIslandScenery）
    AI/                         サンプル AI: シーン（CAISample）と、オブジェクト（CAIActor、CAIHero、CAIGuard）、AI の部品（AIParts）
    Village/                    サンプル Village: シーン（CVillageSample）と、オブジェクト（CTileMap、CPlayer、CCoin、CVillager、CDialogue、CDarkness、CStatusPanel）、共有する状態（FVillageState）、絵を CPU で作る関数（NVillageArt）
    Common/                     複数のサンプルで使うもの。2D / 3D のアクションの共通のルール（PlatformerStatus: 大きさの段階・無敵・コイン・点数・残機。描かない・動かさない）・表示（PlatformerHud）・起動の引数（PlatformerOptions）、物理のサンプルの座標変換（PhysicsView）、確認用の画像を、メモリの上で作る関数（NTestPattern）、光の当たらない側を真っ黒にしない、やわらかい光（FSoftLightingScope）、シェーダーで描く形（球・立方体・地面。NShaderMeshes）
    Adventure/                  サンプル Adventure（参照ゲーム。Assets/Adventure/ に、ステートマシン・ビヘイビアツリー・ブラックボードのデータがある）: シーン（CAdventureSample）、状態（FAdventureState）、当たり（NAdventureCollision）、主人公（CAdventurePlayer）、敵（CAdventureEnemy）、宝箱・門・焚き火・拾うもの、AI の部品（AdventureParts）、セーブデータ（FAdventureSave）、描画（CAdventureView）と表示（CAdventureHud）
    Inventory/                  サンプル Inventory: シーン（CInventorySample）、ルール（FInventoryModel）、道具の表（ItemDatabase）、状態（FInventoryState）、パネル（CInventoryGrid、CEquipmentPanel、CShopPanel、CSavePanel）、手前の表示（CInventoryOverlay）、UI の部品（InventoryUi）
    World/                      サンプル World: シーン（CWorldSample。読んで置く・結び付ける・読み直す）、状態（FWorldSampleState）、結び付けるコード（CWorldCoin、CWorldCrystal）、主人公（CWorldExplorer）、CWorldSampleView（メッシュ・粒子・アクターをカメラの中で描く）、CWorldSampleHud
    Effects/                    サンプル Effects: シーン（CEffectsSample）と、状態（FEffectsState）、再生を作って動かす CEffectsGallery、舞台と粒子を描く CEffectsView
    Platformer2D/               サンプル Platformer2D（Assets/Platformer/ に、ステートマシン・ビヘイビアツリー・ブラックボードのデータがある）: シーン（CPlatformer2DSample）と、面（FPlatformer2DLevel。タイルと当たり）、状態（FPlatformer2DState）、オブジェクト（CPlatformer2DPlayer、CPlatformer2DEnemy / CPlatformer2DWalker / CPlatformer2DShelled、CPlatformer2DPowerUp、CPlatformer2DFireball、CPlatformer2DCoinPop、CPlatformer2DLevelView、CPlatformer2DHud）
    Platformer3D/               サンプル Platformer3D: シーン（CPlatformer3DSample）と、面（FPlatformer3DLevel。箱と当たり）、状態（FPlatformer3DState）、アクター（CPlatformer3DActor を継承: CPlatformer3DPlayer、CPlatformer3DEnemy / CPlatformer3DWalker / CPlatformer3DShelled、CPlatformer3DPowerUp、CPlatformer3DFireball、CPlatformer3DCoinPop）、CPlatformer3DView（カメラとライトを決めて、すべてのアクターの 3D を記録する）、CPlatformer3DHud
    Programming/                サンプル LiveCoding のシーンと DLL の呼び出し側
    LiveCoding/                 ゲームとエディターの専用 DLL の作例。通常のビルドではコンパイルしない
    Audio/                      サンプル Audio: シーン（CAudioSample）と、オブジェクト（CToneKeys、CPanBall、CSynthPad）、音を計算で作る関数（NToneMaker）
    Physics/                    サンプル Physics: シーン（CPhysicsSample。`IPhysicsScene` も継承して、物理のワールドを持つ）と、オブジェクト（CStaticBlock、CPhysicsBody、CRopeJoint、CSensorZone）
    Input/                      サンプル Input: シーン（CInputSample）と、オブジェクト（CKeyboardView、CMouseView、CGamepadView）
  Config/ScreenConfig.json      ウィンドウの設定
  Assets/                       画像・音・モデルの置き場
```

- **1 つのサンプル = 1 つのフォルダー**。フォルダーの中は、シーン 1 つと、そのシーンが置くオブジェクトのクラスです。**1 ファイルに 1 クラス**です。
- **シーンは、何をどこに置くかだけを決めます**。描き方・動き方は、オブジェクトのクラスが持ちます。
- サンプルは、自分の `.cpp` の中で `TSampleRegistrar` を使って、自分を一覧へ登録します。サンプルを足しても、アプリケーションや一覧の画面は書き換えません。

## アクションの遊びやすさを確認する

新しいゲームや既存の調整では、最初の操作で何ができるか、危険を冒すと何を得られるか、失敗からすぐに遊び直せるかを確かめます。画面の説明を読まなくても、踏める足場と着地位置が分かるかも確認します。

`Platformer3D` の[主人公の処理](Source/Platformer3D/Platformer3DPlayer.cpp)では、崖から走り出した直後は 0.08 秒、着地前に押した入力は 0.10 秒の猶予を設けています。ジャンプや敵を踏んだ反動で猶予を消費し、空中でもう一度跳ぶことを防ぎます。空中では最後の足場を基準に高低差の 25% をカメラの目標に反映し、大きな段差では主人公が画面から外れないよう追従します。

カメラ調整には「桜井政博のゲーム作るには」の「注視点をくっつけない」をまとめた `sakurai` の仕様メモ（#061）、ジャンプ入力には [Celeste & Forgiveness](https://www.maddymakesgames.com/articles/celeste_and_forgiveness/index.html) を参考にしました。数値はこのサンプル用です。

## サンプルを足す

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File Tools\NewSample.ps1 -Name Physics -Title "Physics: bodies and joints" -Description "Bodies, joints and contacts."
```

`Samples/Source/Physics/` に、シーンのクラス（`CPhysicsSample`）が作られ、プロジェクトのファイル一覧も更新されます。あとは、同じフォルダーに、オブジェクトのクラスを 1 ファイルずつ足していきます。

## ライセンス

このフォルダーのコードは MIT ライセンスです。

`Samples/Assets` の素材は、すべて、このリポジトリで作ったデータのファイル（AI の定義・エフェクト・UI の画面とテーマ・ワールド。文字のファイル）で、コードと同じ MIT ライセンスです。外部の画像・音・モデルは、含みません（画像は、エンジン組み込みの素材 `EngineContent` を使い、音は、サンプルのコードで波形を作っています）。素材を足すときは、権利のはっきりしたもの（自分で作ったもの・再配布できるライセンスのもの）だけを入れ、ここに出どころを書きます。
