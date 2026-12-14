# ゲームとエディターを閉じずに C++ を変更する

Windows x64 の開発環境で、`Source` 以下のゲームクラスと `Source/LiveCoding` 以下の専用モジュールを実行中に差し替える。Visual Studio の C++ ビルドツールが必要。DLL はプロセス内で直接実行するため、信頼できるプロジェクトでだけ使う。

[UE のディレクトリ構成](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-directory-structure)に合わせ、再生成できるファイルはゲームの `Intermediate` に置く。通常クラスは `Intermediate/LiveClasses`、専用モジュールは `Intermediate/LiveCoding` に世代を分ける。使用中の DLL を含むため、削除するときはゲームとエディターを閉じ、ビルドの完了を待つ。設定ファイルは `Saved/Editor` に残る。

[C++ から作る初期配置](WORLD_GENERATION.md)の `BuildWorld` を変更したときはゲーム本体をビルドする。実行中のワールドを残す場合は先に **配置を保存** を使う。初期配置はビルド後に更新され、ライブコーディングで既存の物体を再配置することはない。

## 普段のゲームクラスを変更する

1. Visual Studio でゲーム本体をビルドし、通常どおり起動する。エディターも専用の起動引数も不要。`Debug` と `Release` の両方で使える。
2. `Source` のゲームクラスの `.cpp` を編集し、保存する。
3. ゲームまたは開発ツールで **Ctrl+Alt+F11** を押す。Windows では Visual Studio、Visual Studio Code、Rider、CLion が手前にあるときもゲームがこの組み合わせを検出する。複数の開発用ゲームを同時起動すると、それぞれが反応する場合がある。

ゲームを起動したまま同じプロジェクトをエディターで開くと、右下の金づちからも同じ処理を呼べる。ビルド、反映、オブジェクトの管理は常にゲーム側が担当する。エディターの有無でゲームのソース、プロジェクト設定、対象の選び方を変える必要はない。ゲーム単体でも反映結果はゲームのログ、診断は `Intermediate/LiveClasses/<世代>/Build.log` で確認できる。

[ワールドの再生](EDITOR_WORKSPACE.md#ワールドの再生)では、中央ビューポート、シミュレート、別ウィンドウのどれでも、起動したゲームごとに接続先を分ける。エディターの金づちとエディターにフォーカスがあるときの **Ctrl+Alt+F11** はそのゲームだけを対象にする。**F8** で自由カメラへ移っても接続先は変わらない。ゲームが応答しない場合は失敗を表示する。一時停止中も描画の変更は確認できる。更新処理の変更はコマ送りか再開で次の更新から反映する。

開発用の起動時は実行ファイルの隣の `.live.json` と `.live.lib`、ゲームの `Source` を確認する。起動しただけではビルドしない。`--no-live-coding` でゲームクラスのセッションを無効にできる。配布物にこれらの開発ファイルは含めない。

保存のたびに反映したい場合は起動時に指定する。付属ゲームで次を実行する。

```powershell
.\Intermediate\Binaries\x64\Debug\project.exe --backend=dx12 --live-coding --live-coding-watch
```

1. `--live-coding` を付けると付属ゲームは直接 Game シーンに入り、登録したクラスのビルドを始める。初回は `Classes #1` の表示を待つ。F1 でログを確認できる。
2. [Source/Object/OrbitMarker.cpp](../Source/Object/OrbitMarker.cpp) の `Tick` で `SpinDegreesPerSecond * DeltaTime` を `-SpinDegreesPerSecond * DeltaTime` に変更して保存する。`Classes #2` で、既に動いている惑星や月がその位置から逆回転する。
3. 同じファイルの `Draw` で `CommandList.Box` の最後の引数を `Color` から `FColor32::Red` に変える。次の反映から同じ三つの物体が赤く描かれる。
4. `--live-coding-watch` を省いた場合は **Ctrl+Alt+F11** で再ビルドする。F11 単独では全画面の切り替え。監視だけを指定してもコードは実行されない。

### 自分のクラスを登録する

`CGameObject` 派生クラスの実装ファイルに、ヘッダーと登録を一度だけ足す。登録は名前空間の外に単独の行で置く。クラスの宣言は `Source` 以下のヘッダーに置く。専用フォルダーへの移動や別のコールバックの作成は不要。

```cpp
#include "Player.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"

REGISTER_LIVE_GAME_CLASS( CPlayer )
```

初回と登録を変えたときはゲームを閉じて本体をビルドする。`Source` のサブフォルダーは自由。`Source/SelfTest` は除外する。ビルド対象の `.cpp` に登録したゲームオブジェクトでは公開 `Tick` と `Draw` を差し替える。継承先で独自の処理を差し替える場合は派生クラスも登録する。

`Tools/NewProject.ps1` で生成した Minimal では [CPlayer](../Templates/Minimal/Source/Object/Player.cpp) を登録済み。外部プロジェクトでも本体のビルド記録からツールの場所が決まる。開発環境を移動した場合だけ `--live-framework` で上書きできる。次は起動時のビルドと保存監視を有効にする例。

```powershell
.\Intermediate\Binaries\x64\Debug\MyGame.exe --live-coding --live-coding-watch
```

### シーンを開いたまま入力と表示を変更する

付属ゲームでは [GameScene.cpp](../Source/Scene/GameScene.cpp) の `OnDraw` で `"GAME   [Space]` の先頭を `"PLAY   [Space]` に変えて保存する。左上の表示が変わってもボールと惑星は動き続ける。次に `OnTick` のボール生成キーを `EKey::Space` から `EKey::Enter` に変更する。反映後は Enter でボールが増える。生成数とそれまでに経過した時間は引き継がれる。

Minimal の [タイトル](../Templates/Minimal/Source/Scene/TitleScene.cpp) と [プレイ画面](../Templates/Minimal/Source/Scene/PlayScene.cpp) も登録済み。タイトルを表示したまま `PlayScene.cpp` の案内を編集して保存し、ビルド後に Enter を押すと、最初のフレームから新しい案内が出る。

自分のシーンでは、ヘッダーのクラス内に次のように書く。`friend` により `protected` のまま関数を登録できる。

```cpp
class CStageScene : public CScene
{
    friend struct ::FLiveGameClass; // 更新と描画の登録を許可する。

protected:
    // 物体の更新前に入力を処理する。
    void OnTick( float32 DeltaTime ) override;
    // 物体を描いた後に画面上の表示を描く。
    void OnDraw() override;
};
```

この二つのメソッドを実装する `.cpp` に次を追加する。

```cpp
#include "Library/Framework/LiveCoding/LiveGameClass.h"

REGISTER_LIVE_GAME_CLASS( CStageScene )
```

- `OnEnter`、`OnExit`、`OnPause`、`OnResume` は本体で実行する。差し替えのたびに入場処理をやり直すことはない。シーンの描画順や、被写体だけの撮影で画面上の表示を省く条件も変わらない。
- 登録した実装からの `SpawnObject<T>` と `AddComponent<T>` は本体で生成する。引数の値や呼ぶタイミングは変更できる。本体ビルド時の登録ソースで使っていない型や引数の組み合わせを追加するとリンクに失敗するので、本体をビルドし直す。参照や `const` の違いも組み合わせに含む。
- シーンの切り替えは従来どおり `GetSceneManager()->ChangeScene( "Play" )` で予約する。DLL 内で作ったラムダや独自の所有ポインターをシーンに残さない。

### ゲームを止めずに ECS の計算を変える

ECS は物体に付けたデータを型ごとにまとめて扱う仕組み。登録したシーン、物体、部品でも、普段の `SpawnEntity`、`AddData`、`GetData`、`GetOrAddData`、`HasData`、`RemoveData` を使える。シーンの `ForEach`、`CountData`、`FindFirstData` も同じデータを参照する。この変更を取り込むときはライブラリとゲーム本体を同じヘッダーでビルドし直す。

例えば `Source/Data/Stamina.h` に次の型を宣言する。

```cpp
// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 物体ごとに保持する残りの体力。
struct FStamina
{
    float32 Value = 0.0f; // 現在値。最大値は 100。
};
```

登録済みのシーンのヘッダーに `void OnEnter() override;` を宣言し、実装に `#include "Source/Data/Stamina.h"` と次の処理を入れて一度ビルドする。プレイ中に `8.0f` を `12.0f` に変えて保存すると、今の値を引き継いだまま回復速度が変わる。

```cpp
// 入場時に本体で一度だけ生成する。
void CStageScene::OnEnter()
{
    SpawnEntity( FStamina{ 20.0f } );
}

// 体力を持つ物体だけを、そのフレームの経過時間に応じて回復させる。
void CStageScene::OnTick( float32 DeltaTime )
{
    ForEach( [DeltaTime]( FStamina& Stamina )
    {
        Stamina.Value = NMath::Min( 100.0f, Stamina.Value + 8.0f * DeltaTime );
    } );
}
```

- 型の宣言は `Source` 以下のヘッダーに置く。登録した実装で本体ビルド時に使った型だけが対象。読み取りだけだった型を初めて追加する場合は、保管場所を作る関数も必要になるため本体を再ビルドする。型名、サイズ、配置境界が同じまま意味が変わる編集は、実装ファイル内の宣言では検出できない。
- そのままコピーできる値型（`bIsTriviallyCopyable<T>`）を使う。DLL 内のアドレスや関数を値に入れて持ち越さない。文字列や配列を所有する型の操作、`AddSystem` と `AddDrawSystem` による継続的な処理の登録は本体側に置く。登録したファイルは全体が DLL のコンパイル対象になる。同じファイルの `OnEnter` でこの処理を行う場合は、その関数の定義を `#if !defined( MAZIGATI_LIVE_CLASS_DLL )` と `#endif` で囲む。登録していない別ファイルに移してもよい。
- `ForEach` の中では値だけを更新する。付け外しは走査の前後に行い、取得したポインターは付け外し後に取り直す。型番号と保管場所の生成は [EcsWorld.h](../Library/Framework/Ecs/EcsWorld.h) で本体に集約している。
- `Build.log` の `LiveTypeId` は未公開の型や配置の不一致、`GetOrCreateStorageSlow` は生成処理の不足を示す。コピーに特別な処理が必要な型の使用とシステム登録はコンパイル時に `Live ECS` で始まる診断が出る。いずれも直前の世代が動き続ける。

### 配置したアクターから使うクラス

[詳細パネルから選ぶ](EDITOR_WORKSPACE.md#配置したアクターに-c-を付ける) C++ 型は、通常のゲームクラスに次のどちらかを一度だけ記述する。どちらも Live Coding に登録されるので、同じ型に `REGISTER_LIVE_GAME_CLASS` を重ねる必要はない。

|目的|継承と登録|付属ゲームの実装|
|---|---|---|
|すでにあるアクターに処理を足す|`CComponent` と `ITickable` を継承し、`REGISTER_WORLD_SCRIPT( CMover, CComponent )`|[CMover](../Source/Object/Mover.cpp)、[CCameraControl](../Source/Object/CameraControl.cpp)|
|配置物そのものの生成型を選ぶ|`CGameObject` を継承し、`REGISTER_WORLD_ACTOR( CMovingActor, CGameObject )`|[CMovingActor](../Source/Object/MovingActor.cpp)|

例えば回転を追加する場合、ゲームの `Source` 以下に次の二つのファイルを用意する。プロジェクトのビルド対象に含める。

**Spin.h**

```cpp
// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Interfaces/Tickable/ITickable.h"
#include "Library/Framework/Component/Component.h"
#include "Spin.generated.h"

// 配置ごとに指定した速さで所有者を回す。
GXCLASS( DisplayName="回転" )
class CSpin : public CComponent, public ITickable
{
    GXGENERATED_BODY()

public:
    // 回転を持つ所有者なら経過秒数に応じて回す。
    void Tick( float32 DeltaTime ) override;

private:
    GXPROPERTY( Min=-360.0, Max=360.0, Default=45.0, DisplayName="角速度", Category="回転" )
    float32 Speed; // 毎秒の角度。負なら逆回転。
};
```

**Spin.cpp**

```cpp
// SPDX-License-Identifier: MIT
#include "Spin.h"
#include "Library/Framework/Component/TransformComponent.h"
#include "Library/Framework/World/Runtime/WorldScriptRegistry.h"

REGISTER_WORLD_SCRIPT( CSpin, CComponent )

void CSpin::Tick( float32 DeltaTime )
{
    if ( auto* Transform = GetOwner()->GetComponent<CTransformComponent>() )
    {
        const auto Turn = FQuaternion::FromAxisAngle( FVector3::Up, NMath::ToRadians( Speed * DeltaTime ) ); // このフレームの回転。
        Transform->SetLocalRotation( ( Turn * Transform->GetLocalRotation() ).Normalized() );
    }
}
```

- 型は引数なしで生成でき、更新などの登録対象の関数を公開する。第 2 引数は実際に公開継承している型。派生スクリプトは `REGISTER_WORLD_SCRIPT( Game::CFastSpin, CSpin )` のように書ける。登録は名前空間と条件コンパイルの外で、ビルド対象の `.cpp` に 1 行 1 件。英数字と下線の識別子、区切りの `::` を使い、異なる型には別々の名前を付ける。
- `OnSpawn` の後にワールドの親と位置が決まる。配置された位置を使う処理は部品の `OnAttach` や `Tick` に書く。アクターのプロパティは `GetOwner()->GetData<FWorldObjectRef>()` の結果と `Get()` を確認してから `FindProp` で読める。`FWorldObjectRef` の宣言は [WorldSpawner.h](../Library/Framework/World/Runtime/WorldSpawner.h)。
- エディターを使わない場合も、`FWorldObject::ActorClass` に名前を設定し、`Scripts.Add( "CSpin" )` を呼んで `NWorld::Spawn` する。ゲーム本体が型を生成し、通常のコンポーネントと同じ寿命・更新順で処理する。タグから子を生成する `FWorldBindings` とも併用できる。
- ゲームのビルドで `.live.json` の `WorldClasses` が更新される。エディターは型名、継承元、種類、公開項目の型と既定値・範囲を読む。配布版は本体に登録した生成関数を使う。ワールドファイルが指定した DLL やソースをロードする処理はない。
- `Tick` などの本体だけの変更は **Ctrl+Alt+F11**。登録の追加・削除、型名・継承元・ヘッダーの変更にはゲーム本体の再ビルドと再起動が必要。既存ワールドの型名は自動改名されない。名前を解決できない場合は警告を記録し、アクターは標準の `CGameObject`、スクリプトは未追加で他の部品を保つ。

### 配置ごとに編集できるメンバー

[GX リフレクション](GX_REFLECTION.md)で、通常の C++ メンバーの前に `GXPROPERTY(...)` を書く。上の例で `Speed` に 90 を指定した箱は 4 秒で一周する。別の箱は指定しなければ 8 秒で一周する。生成された `Spin.generated.h` はビルドの中間フォルダーにあり、自分で作成したり編集したりする必要はない。

エディターを通さず配置する場合も同じ設定を使える。

```cpp
FWorldObject& Box = Definition.Objects[0]; // 作成済みの最初の箱。
Box.Scripts.Add( "CSpin" );
Box.SetClassProp( "CSpin", FWorldProp::MakeFloat( "Speed", 90.0 ) );
```

- 通常の `Props` と別に、`ClassProperties` に配置クラス名とメンバー名の組で保存する。派生型で継承した項目にも派生型の登録名を使う。エディターで既定値に戻すと保存項目が消え、以降はゲーム側の既定値に追従する。
- `NWorld::Spawn` はコンストラクターの後、アクターの `OnSpawn` と部品の `OnAttach` より前にそれぞれの値を代入する。数値は範囲に収める。小数には整数も渡せる。型が合わない値は適用しない。先にコードから同型の部品を追加済みなら、二重に追加せず既存の部品の値を保つ。
- 再生中のメンバーはゲームが更新できる。Live Coding で関数だけを差し替えても値を初期化し直さない。`GXPROPERTY` の追加、削除、並べ替え、既定値や範囲の変更はゲーム本体をビルドし直す。型や項目を改名しても古い保存値は移行されない。

### コンポーネントの処理を変更する

`CComponent` と `ITickable` を継承した部品も同じマクロで登録できる。所有者を登録していなくてもよい。例えば `Source/Component/StaminaComponent.cpp` に次のように書く。

```cpp
#include "StaminaComponent.h"
#include "StaminaRule.h"
#include "Library/Framework/LiveCoding/LiveGameClass.h"

REGISTER_LIVE_GAME_CLASS( CStaminaComponent )

void CStaminaComponent::Tick( float32 DeltaTime )
{
    Stamina += CStaminaRule::RecoveryRate() * DeltaTime;
}
```

上の例では `StaminaComponent.h` に宣言した `Stamina` の値を保ち、回復の計算を差し替える。`CStaminaRule` は次の例のクラスで、宣言を `StaminaRule.h` に置き、呼び出し側でも読み込む。

- 公開 `GetTickGroup() const`、`IsTickable() const`、`Tick(float32)` を一緒に切り替える。前の二つを省略すれば `ITickable` の既定値を使う。変更する関数の定義は `.cpp` に置く。
- `PreUpdate` なら所有者の前、`PostUpdate` なら所有者の後に更新する。更新が無効な部品や破棄予約済みの部品には `Tick` を呼ばない。
- 最初から必要な部品は `OnSpawn` で付ける。更新中の `AddComponent` でも生成と `OnAttach`、`OnDetach` は本体が担当する。

### 別の cpp に書いた計算クラスや関数を変更する

Minimal で Enter を押してプレイ画面に進み、[PlayerMovement.cpp](../Templates/Minimal/Source/Gameplay/PlayerMovement.cpp) の `Speed = 320.0f` を `Speed = 480.0f` に変えて保存し、**Ctrl+Alt+F11** を押す。現在位置を保ったまま速度が 1.5 倍になる。`CPlayer` は移動を担当する `CPlayerMovement` をメンバーとして持ち、更新のたびに `Movement.Move(...)` を直接呼ぶ。`CPlayerMovement` にエンジンの基底クラスや登録マクロは要らない。

**初期設定のままで自動選択される。** [本体のビルド](../Tools/LiveCoding/PrepareGameClasses.ps1) が実際にコンパイルする `Source` 以下の `.cpp` を集め、同じ一覧を保存監視と DLL のビルドに使う。階層やフォルダー名を登録する必要はない。

- `Source/SelfTest` とビルド対象外の実装は含めない。
- 自動選択からは `Source/main.cpp`、`Source/Application/`、プログラムの入口、起動時の登録（`NStartupHook::Add`、`REGISTER_SUBSYSTEM`）を含むファイルを外す。未登録の物体やシーンの生成・破棄を本体に残すため、`::OnSpawn`、`::OnDestroy`、`::OnEnter`、`::OnExit` を含む実装も自動では選ばない。処理はソースの記述から判定する。長く残るコールバックの登録や外部資源の初期化は本体に置く。
- 更新・描画の入口になるシーン、物体、部品には `REGISTER_LIVE_GAME_CLASS` が最低一つ必要。登録した更新・描画から DLL 内で直接呼ぶクラスに反映される。本体が呼ぶ未登録の仮想関数は切り替わらない。
### ゲームを開いたまま補助クラスを追加する

自動選択を使うゲームでは、**実行中でも新しいクラスを追加できる**。エディターも設定ファイルも不要。以前のバージョンのゲームは、最初の一回だけ本体をリビルドして起動し直す。

1. Minimal のプレイ画面で、`Source/Gameplay/Tuning` に次の二つを作る。
2. `Source/Gameplay/PlayerMovement.cpp` に `#include "Source/Gameplay/Tuning/MovementRule.h"` を加え、`constexpr float32 Speed = 320.0f;` を `const float32 Speed = CMovementRule::GetSpeed();` に変える。
3. 全ファイルを保存し、**Ctrl+Alt+F11** またはエディターの金づちで反映する。プレイヤーは同じ位置から 2 倍の速度で動く。次は `MovementRule.cpp` だけを編集して反映できる。保存監視中は自動で反映する。ヘッダーを先に保存して対応する実装の保存を求められたら、同名の `.cpp` を保存する。

`MovementRule.h`

```cpp
// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"

// 移動速度の計算をプレイヤーの状態から切り離す。
class CMovementRule
{
public:
    // 1 秒あたりの移動ピクセル数を返す。
    static float32 GetSpeed();
};
```

`MovementRule.cpp`

```cpp
// SPDX-License-Identifier: MIT
#include "MovementRule.h"

float32 CMovementRule::GetSpeed()
{
    return 640.0f;
}
```

- 対象は本体ビルド後に増えた、同じフォルダーで同じ名前の `.cpp` と `.h`、`.hpp` または `.hxx` の組。ビルド前からプロジェクト外だった実装、除外済みの実装、単独の `.cpp` は取り込まない。既存の明示設定があれば引き続き設定の範囲だけを使う。
- 追加したクラスは DLL 内で使い切る。起動処理、シーンや物体の登録、長く残るコールバックや静的オブジェクト、既存インスタンスへのメンバー追加には使わない。既存ヘッダーの読み込み先と衝突する名前は避ける。追加を取り消す場合は呼び出し元を戻してから両方のファイルを削除する。
- この操作ではソリューションを変更しない。Visual Studio でプロジェクトに追加したファイルは次の本体ビルドでも使える。フォルダーに直接作った場合は次の本体ビルドまでに `GenerateProjectFiles.bat` で一覧を更新する。

### 既存のプロジェクトで対象を限定している場合

ゲーム直下に従来の `LiveCoding.json` がある場合、明示された範囲を優先する。以前の Minimal も同様。自動選択に切り替えるにはファイルを別名で退避し、本体をリビルドして再起動する。次は範囲を限定したい場合だけの例。

```json
{
    "Include": ["Source/Gameplay/", "Source/Balance/BonusOffset.cpp"],
    "Exclude": ["Source/Gameplay/Startup/", "Source/Gameplay/Initialize.cpp"]
}
```

- `Include` は必須、`Exclude` は省略できる。末尾が `/` のフォルダーは子孫も含む。ファイルは `.cpp` の相対パスで指定する。ワイルドカードや `..` は使えない。実際にビルドする `Source` 以下が対象で、`Source/SelfTest` は常に外れる。
- 設定を変更したときはゲームを閉じて本体をリビルドし、起動し直す。設定ファイル自体は保存監視の対象外。内容が本体ビルド時と異なると、次の DLL ビルドを拒否する。

従来どおり、個別の `.cpp` に `REGISTER_LIVE_GAME_SOURCE()` を一度書く方法も使える。設定ファイルは省略できる。二つの登録マクロはどちらも設定の `Exclude` より優先される。

```cpp
#include "StaminaRule.h"
#include "Library/Framework/LiveCoding/LiveGameSource.h"

REGISTER_LIVE_GAME_SOURCE()

float32 CStaminaRule::RecoveryRate()
{
    return 8.0f;
}
```

初回は両方の `.cpp` をゲームのビルド対象に含めて本体をビルドする。新規ファイルを作ったときは `GenerateProjectFiles.bat` で一覧を更新する。保存監視中に `8.0f` を `12.0f` に変更して保存すると、次の反映から同じ部品の回復速度が変わる。

呼び出しを残したまま補助関数の定義を消すと、リンクが失敗し、直前の世代が動き続ける。

### 状態、依存関係、失敗時の扱い

- ゲーム本体が、物体とコンポーネントをそのまま所有する。クラスごとの関数表だけをゲームスレッドのシーン更新前に交換する。複数のシーンにいる物体や交換後に生成した物体にも適用する。DLL 内の静的変数は再初期化される。
- 登録した更新・描画と、そこから同じ DLL 内で直接呼ぶ補助処理が対象。コンストラクター、`OnSpawn`、`OnDestroy`、既存オブジェクトの仮想関数表、登録外のコードは本体のまま。クラスの構成を変える場合はゲームを終了し、ビルドし直す。
- [本体のビルド](../Build/LiveGameClasses.targets) で登録した翻訳単位の外部参照を調べ、実行ファイルの隣に `.live.lib` と `.live.json` を生成する。[クラスのビルド](../Tools/LiveCoding/BuildGameClasses.ps1) はその関数を使い、ゲーム本体のエンジンを共有する。新しく呼ぶ外部関数が公開されていないとリンクに失敗するので、本体を再ビルドする。共有データは実行中のエンジンへの入口に限定する。通常の `GetAppSubsystem<IInput>()` は本体の入力を参照する。
- `Source` 内のヘッダー（`.h`、`.hpp`、`.hxx`、`.inl`）は本体のビルド時と内容を照合する。既存ヘッダーの削除や同じサイズの型への変更は再起動が必要。新規のヘッダーだけで実装する場合も本体をビルドし直す。エンジンや外部ヘッダーの内容、コンパイル設定を変えたときも本体を再ビルドする。
- 保存監視は自動選択または明示指定した `.cpp` と上記ヘッダーを対象とする。350 ミリ秒の間の変更をまとめ、進行中のビルドと重なった保存は次回に回す。ビルド後の照合でコピー元の変更を検出したら、その DLL は公開しない。手動ならもう一度 **Ctrl+Alt+F11** を押す。失敗時は前の世代、初回なら本体の処理が続く。診断は `Intermediate/LiveClasses/<世代>/Build.log` とゲームのログに残る。ビルド終了時にソースのコピーと中間ファイルを片付ける。成功した世代には `GameClasses.dll` も残る。
- `FMemory` を使う配列や文字列の確保・再確保・解放は、DLL からも本体に依頼する。通常の `new` や `malloc`、ファイル、外部ライブラリの資源は生成した側で解放する。DLL の関数、ジョブ、コールバック、ポインターをフレームをまたいで本体に残さない。DLL 内のアクセス違反は隔離できない。ビルド用の情報と DLL は配布物に含めない。

Live Coding とエディターの動作検査は [FindMSBuild.ps1](../Tools/FindMSBuild.ps1) で C++ 用の MSBuild を探す。Visual Studio の更新直後などで検出できない場合は、起動元の環境変数 `MSBUILD_EXE_PATH` に使用する `MSBuild.exe` の絶対パスを指定できる。

## 専用モジュールを変更する

専用 DLL の実演は `Samples` にまとめている。`Samples/Source/LiveCoding` の `.cpp` はソリューションに表示し、DLL のビルド時だけコンパイルする。通常のゲームクラスは `Source` 配下の任意の場所に置ける。専用モジュールを使わないゲームには `Source/LiveCoding` は不要。

1. `Samples` フォルダーから `..\Intermediate\Binaries\x64\Debug\Samples.exe --sample=LiveCoding --live-coding --live-coding-watch` で起動する。
2. [GameModule.cpp](../Samples/Source/LiveCoding/GameModule.cpp) の `PlanetSpeed = 90.0f` を `PlanetSpeed = -150.0f` に変えて保存する。惑星の位置と経過時間を引き継いで逆回転する。
3. `--live-coding-watch` を省いた場合は保存後に **Ctrl+Alt+F11** を押す。監視中も手動で再ビルドできる。F11 単独は全画面の切り替え。
4. ビルドに失敗した場合も前の速度で回り続ける。シーンを出ると監視と DLL の使用が終わる。

専用モジュールの監視は `Source/LiveCoding` 以下の C++ ソースとヘッダーが対象。保存の通知が 350 ミリ秒途切れたところでまとめて処理する。ビルド中の保存も次の一回にまとめる。出力先は監視範囲外の `Intermediate/LiveCoding` となる。

## エディターで試す

エディターは `Intermediate/Binaries/x64/Debug/Editor.exe` または `Intermediate/Binaries/x64/Release/Editor.exe` から起動する。対象は `--assets` で指定した Assets の親、または既定のプロジェクト。

同じプロジェクトの開発用ゲームが動いていると、右下の金づち・「ツール」からのコンパイル・**Ctrl+Alt+F11** でゲームに反映する。専用コンソールにビルドの診断が出て、右下に結果が出る。プロジェクトごとに一つのゲームが受け付ける。別のエディターからの要求が残っている場合は、専用モジュールに切り替えずに失敗を通知する。Windows の共有領域で操作と番号だけを渡し、実行するファイルやパスはゲームが決める。

金づち横の ▼ から有効化、セッション開始、コンソール表示、起動方法の設定を選べる。初期状態は自動開始・非表示。設定を変えたときだけ `Saved/Editor/LiveCodingPreferences.json` に保存する。無効化はエディター側だけに適用する。

### エディターの選択物を操作する専用モジュール

ゲームを閉じた状態でエディター用のモジュールを試す。通常のゲームクラスではこのモジュールは不要。

1. [ProjectModule.cpp](../Samples/Source/LiveCoding/ProjectModule.cpp) を対象ゲームの `Source/LiveCoding` に置く。ワールドに箱を置いて選択する。
2. 「ツール」→「C++ をコンパイルして反映」または **Ctrl+Alt+F11** を押す。初回の操作で DLL を読み込む。設定ファイルやフォルダーを開いただけではビルドしない。プロジェクトの C++ が直接動くので、信頼できるソースを使う。
3. 専用コンソールに `C++  #1` が出たら「ツール」→「選択に C++ を実行」を押す。サンプルは選択物を親の Y 軸に沿って 0.25 m 持ち上げる。`Ctrl+Z` で位置を戻せる。
4. [ProjectModule.cpp](../Samples/Source/LiveCoding/ProjectModule.cpp) の `Step` を `0.5f` に変更して保存し、もう一度コンパイルする。表示が `#2` に変わり、実行回数を保って次の実行から 0.50 m 動く。
5. 「ツール」→「C++ をアンロード」で停止する。既に反映した編集はワールドに残る。

別プロジェクトで使う場合はサンプルを `<ゲーム>/Source/LiveCoding/ProjectModule.cpp` にコピーする。内部のサブフォルダーも含めて `*.cpp` がビルドされる。ビルドスクリプト、ツール用プロジェクト、共通ヘッダーはエディターのあるツリーから使う。

## 専用モジュールの更新時の動き

- [ビルドスクリプト](../Tools/BuildLiveModule.ps1) はゲーム本体から独立した [プロジェクト](../Tools/LiveCoding/LiveModule.vcxproj) を使う。出力は `Intermediate/LiveCoding/<世代>/` に分離する。ビルド中は旧版を動かし続ける。診断は同じフォルダーの `Build.log` に残る。エディターでは右下の金づち横の ▼ から Live Coding コンソールを開く。
- ゲームは `GetLiveGameModuleAPI`、エディターは `GetLiveModuleAPI` を使う。共通の [ホスト](../Library/Framework/LiveCoding/LiveModuleHost.inl) がゲームスレッドの更新時に各関数が返す [関数表](../Library/Framework/LiveCoding/LiveModuleAPI.h) を確認する。ビルド失敗、読み込み失敗、版やサイズの不一致、必須関数の欠落、`Prepare` の失敗では旧版と保存済み状態を維持する。
- ホストが保持する `double` 64 個の状態は `StateVersion` が一致するときに複製して渡す。意味を変えるときは版を上げる。版が異なり変換関数がなければ初期化する。ワールドの Undo とツール内部の実行回数は別に管理する。
- エディターの `Update` には [そのフレームだけの値](../Library/Framework/LiveCoding/LiveModuleFrame.h) が渡る。選択物の位置変更を要求できるのは明示的な実行時だけ。非表示の物やメッシュ編集中の物には適用しない。文字列やポインターを次の呼び出しへ持ち越さない。
- 処理は同期的に完了させ、DLL 外に関数ポインターや実行中のスレッドを残さない。モジュールのクラッシュを隔離する仕組みはない。読み込みに失敗した世代の `Prepare` が取得したリソースは、その関数内で解放する。

## 独自の数値状態を持つモジュールを組み込む

- [GameModuleFrame.h](../Samples/Source/LiveCoding/GameModuleFrame.h) のように一回の更新で交換する値、入口の名前、変換関数の名前と版番号を決める。フレームはホストと DLL の双方が同じヘッダーを使う。ゲーム用はフレームのサイズも検査する。項目の意味や順番を変えたときも `Version` を進め、ゲーム本体を再ビルドする。
- サンプルのシーンが `TLiveModuleHost<FGameModuleFrame>` を保持し、`Compile` で開始する。毎フレームの冒頭で `Tick`、終了時に `Shutdown` を呼ぶ。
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

[UE の Live Coding](https://dev.epicgames.com/documentation/en-us/unreal-engine/using-live-coding-to-recompile-unreal-engine-applications-at-runtime) の操作を参考にした。ゲームクラスと専用モジュールをそれぞれ別の DLL で切り替える。ゲーム本体やエンジンの任意の関数の書き換え、既存クラスのメモリ配置変更、オブジェクトの再生成には対応していない。既存の物体の照合には [typeid](https://learn.microsoft.com/en-us/cpp/cpp/typeid-operator?view=msvc-170) による実行時の型を使う。実行時に必要な Windows の処理は [WindowsLiveModule.cpp](../Library/Platform/Windows/LiveCoding/WindowsLiveModule.cpp) にまとめた。

[変更通知](https://learn.microsoft.com/en-us/windows/win32/api/winbase/nf-winbase-readdirectorychangesw) と [DLL の解放](https://learn.microsoft.com/en-us/windows/win32/api/libloaderapi/nf-libloaderapi-freelibrary) は Windows の API を使う。ゲーム本体との接続には MSVC の [エクスポート](https://learn.microsoft.com/en-us/cpp/build/reference/export-exports-a-function?view=msvc-170) を使う。[DLL とランタイム間の所有権の注意点](https://learn.microsoft.com/en-us/cpp/c-runtime-library/potential-errors-passing-crt-objects-across-dll-boundaries?view=msvc-170) も参照。

ゲーム本体をビルドしてテストリポジトリを `Source/SelfTest` に置いた環境で、次の検査がサンプルのビルド、旧版の継続、別実装への変更、状態の引き継ぎを調べる。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunLiveGameClassTests.ps1 -Configuration Debug
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunLiveGameComponentTests.ps1 -Configuration Debug
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunLiveGameSceneTests.ps1 -Configuration Debug
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunEditorLiveModuleTests.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Source/SelfTest/RunGameLiveModuleTests.ps1 -Configuration Debug
```
