# C++ の初期配置を編集する・プレイ中の配置を残す

## 付属ゲームで試す

1. `project` と `Editor` を同じ x64 構成でビルドする。ゲームのビルドが更新するファイルは `Intermediate/Binaries/x64/<構成>/project.initial.gxworld`。ビルドで編集中のアセットは変わらない。
2. エディターの **ファイル → C++ から新規作成** で、床、球5個、太陽・惑星・月、カメラの計10個を開く。空いているファイル名が提案される。初回保存と別名保存で既存ファイルを指定した場合は文書を未保存のまま保つ。開いているファイルへは通常どおり上書き保存できる。初期配置のファイルがない場合はこの項目は表示されない。
3. **Alt+P** で再生し、球が落ちたところで **配置を保存** を押す。一時停止中にも使える。**保存先** で `Assets/Worlds/Captures/Play_年月日_時分秒_ミリ秒.gxworld` を選べる。元の文書とその編集履歴は残る。再生を停止し、別名で保存されたワールドを開いて位置を確認する。

ゲームとエディター間の通信形式は第3版。古い `.play` が残っている場合は両方を再ビルドする。通常のゲームは従来の2D表示、ワールドのプレビューと再生は配置の形状とカメラを使う3D表示になる。

## 初期配置を C++ に書く

[付属ゲームの BuildWorld](../Source/Scene/GameScene.cpp) が通常起動とファイル生成に共通の入口。生成時には画面、ゲームのサブシステム、物理シーンを起動しない。位置や部品はこの関数で定義し、実体の初期化は配置時に行う。

```cpp
// 生成元と通常起動に共通の親子とカメラを組み立てる。参照に誤りがあれば理由を返す。
bool BuildWorld( FWorldDefinition& Out, FString& OutError )
{
    FWorldBuilder World( "Stage" ); // 保存するワールド名。
    auto& Root = World.Add( 100, "Platform" ); // 名前を変えても番号を変えない。
    Root.Transform.Position = FVector3( 3.0f, 0.0f, 0.0f );
    auto& Camera = World.Add( 200, "Camera", Root.Id ); // 台に追従するカメラ。
    Camera.Transform.Position = FVector3( 0.0f, 2.0f, -8.0f );
    Camera.Camera.Emplace().bAutoActivate = true;
    return World.Build( Out, OutError );
}
```

- [FWorldBuilder](../Library/Framework/World/Definition/WorldBuilder.h) の `Add` は汎用の配置、`Spawn<T>` は `REGISTER_WORLD_ACTOR` で登録したゲームクラスの配置に使う。`Build` は重複した番号、未登録型、不正な親子関係などを検査する。ゲーム側は `NWorld::Spawn` で同じ定義をシーンへ渡す。
- ほかのプロジェクトでは [main.cpp](../Source/main.cpp) と [GenerateInitialWorld](../Build/project.vcxproj) を参考に、自分の初期配置を `NWorld::PublishInitialWorld` に渡す。`/p:MazigatiGenerateWorld=false` で付属ゲームの生成を省略できる。以前の生成ファイルは残る。
- 分岐、入力、乱数などに従って後から生成する物体は、実際に生成された時点で **配置を保存** する。C++ を静的解析して将来の全出現候補を推測する機能はない。

### コードを変えた後

同じ配置には同じ正の ID を使う。ゲーム本体を再ビルドし、**C++ から新規作成** で作ったワールドで **ファイル → C++ の変更を反映...** を選ぶ。追加・更新・削除・手編集を維持する件数を確認して適用する。まとめて1回の Undo で戻せる。

前回の生成時と異なるアクターは丸ごと保持し、手動で削除したものは復活させない。手動で追加した物体、照明などのワールド設定も維持する。手動で追加した番号と新しい生成番号が重なった場合や、参照が壊れる場合は適用を中止する。比較後に編集した場合は再度比較する。履歴は `GXWorldGeneration` に保存される。履歴のない通常のワールドとコマンドで作った初期配置は直接更新できない。

## エディターを開かずに保存する

付属ゲームの Debug 版ではゲーム中に **F3** を押し、`world.export Worlds/Play.gxworld` で現在のシーンを保存できる。出力はゲームの `Assets` を基準にする。既存ファイルへの上書き、絶対パス、親フォルダーへの移動は拒否する。一時書き込みは `Intermediate/Pending` を使う。

```powershell
$game = '.\Intermediate\Binaries\x64\Debug\project.exe'
& $game --generate-world=Worlds/Initial.gxworld
& $game --backend=null --fixed-delta-time=0.01666667 --export-frame=30 --export-world=Worlds/After30.gxworld
& $game --backend=null --fixed-delta-time=0.01666667 --play-world=Worlds/After30.gxworld --export-frame=30 --export-world=Worlds/Next30.gxworld
```

`--generate-world` は初期配置だけを出力する。`--export-world` はタイトルを経由せず、指定回数の更新後に保存して終了する。`--export-frame` の省略時は1回。`--backend=null` では画面を開かない。再実行時は異なる出力名を指定する。

## 実行中の配置をどこまで残せるか

[CaptureScene](../Library/Framework/World/Runtime/WorldCapture.h) はゲームスレッドでその時点の配置を複製し、[ExportScene](../Library/Framework/World/Runtime/WorldExport.h) がファイルに保存する。

- 生存する物体の親子関係、位置・向き・大きさ、登録クラスとスクリプトの編集可能な `GXPROPERTY`、モデル、画像板、効果の参照などを残す。配置元にある部品やタグ、無効な配置も引き継ぐ。複数のワールドを配置した場合、設定は再生元（通常起動では最初の配置）を使う。追加のワールドは生きている実体から配置元を特定できる場合に限り、無効な子とその参照も残す。エフェクトの終点が無効な子の場合は追従先とずれを保ち、実行中に `ClearTarget()` を呼んだ場合は解除を優先する。プレハブは元の参照を保つ。削除された物体や表示用の補助物は保存しない。
- `SpawnObject` で直接作った物体には、必要に応じて `AddData( FWorldObject )` で素材や配置の初期値を与える。保存したくない物体には `AddData<FWorldCaptureExclusion>()` を付ける。登録済みのスクリプトを `OnSpawn` でも追加する場合、再生時は同じ部品に記録した値を反映する。
- 物理ボールの表示用にクラスから指定したモデルは `Mesh` の参照として保存する。再生時だけ使うモデルを新しいモデル部品として重ねない。参照を消すと元の形状に戻る。
- 再生は保存した配置から始まる。物理速度、アニメーションの途中の姿勢、任意の非公開変数、乱数やタイマーの内部状態までは復元しない。

設計では [UE のアクター生成](https://dev.epicgames.com/documentation/en-us/unreal-engine/spawning-actors-in-unreal-engine) と [エディターでのプレイ](https://dev.epicgames.com/documentation/en-us/unreal-engine/playing-and-simulating-in-unreal-engine) を参照し、配置定義と実行中の実体を分けた。[Level Snapshots](https://dev.epicgames.com/documentation/en-us/unreal-engine/level-snapshots-in-unreal-engine) も参考にし、ここでは取り込む前の比較と、別ファイルへの保存を用意した。
