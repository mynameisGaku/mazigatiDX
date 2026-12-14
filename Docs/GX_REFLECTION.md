# GX リフレクション

ゲームのヘッダーに型と項目を宣言すると、ビルド時に C++ の型情報と詳細パネルの設定を生成する。エディターを起動せずにゲームからも同じ型と既定値を使える。

## 最小の例

`Source/Object/SpeedSettings.h` を作り、最後の include に同名の `.generated.h` を指定する。生成ファイルは通常のビルドで作成する。手書きや Git への登録は不要。

```cpp
// SPDX-License-Identifier: MIT
#pragma once
#include "Library/Core/Types/TypeDefinition.h"
#include "SpeedSettings.generated.h"

// 移動する物体に持たせる速度設定。
GXSTRUCT()
struct FSpeedSettings
{
    GXGENERATED_BODY()

    GXPROPERTY( Max=1000.0, Min=0.0, Default=100.0, DisplayName="Name" )
    float Speed; // 毎秒の移動距離。
};
```

`FSpeedSettings Settings;` で `Settings.Speed` は 100 になる。C++ の初期値を使う場合は次のように書く。二つの初期値を同時に指定するとビルド時にエラーになる。

```cpp
GXPROPERTY()
float Speed = 100.0f; // 毎秒の移動距離。
```

## 配置したアクターで編集する

1. [CMover](../Source/Object/Mover.h) と同様にクラスへ `GXCLASS()` を付ける。クラスと構造体では本体の先頭に `GXGENERATED_BODY()` を独立した行で書く。各メンバーの直前に `GXPROPERTY(...)` を置く。非公開のメンバーにも使える。
2. [C++ クラスの配置手順](EDITOR_LIVE_CODING.md)に沿って、部品は `REGISTER_WORLD_SCRIPT( CMover, CComponent )`、配置物自体は `REGISTER_WORLD_ACTOR( CMovingActor, CGameObject )` を実装ファイルに一度書く。これらは生成方法と配置候補を登録する。型情報だけ使うクラスや基底クラスには不要。
3. ゲームをビルドする。詳細パネルで対象を選び、クラスを指定して項目を編集する。同じクラスを使う別の物体は個別の値を持つ。再生時に保存値を `OnAttach` または `OnSpawn` の前に適用する。

保存先はワールドの `ClassProperties`。C++ のクラス名とメンバー名で識別する。[CCameraControl](../Source/Object/CameraControl.h) のように [GXSTRUCT](../Source/Object/CameraAxisScale.h) を値として持たせた場合は `AxisScale.Horizontal` のようにたどる。表示名や分類を変えても保存値を引き継ぐ。C++ の名前を変えたときは既存データの移行が必要。

## 指定できる項目

|指定|意味|
|---|---|
|`DisplayName`, `ToolTip`|型やプロパティの表示名と補足。省略時の名前は C++ の識別子。|
|`Category="移動\|入力"`|詳細パネルの分類。`\|` で階層を分ける。|
|`Default`|型に合うリテラル。ベクトルは `Default=(1,2,3)`、列挙は `Default=EMovePlane::XZ`。構造体の初期値は構造体内の各メンバーに置く。|
|`Min`, `Max`|整数と浮動小数の上下限。`ClampMin`, `ClampMax` も使える。既定値は範囲内に収める。|
|`Step`|数値やベクトルをドラッグしたときの刻み。正の値を指定する。`Delta` も使える。|
|`EditAnywhere`, `EditInstanceOnly`|現在はどちらも配置ごとに編集できる。省略時も編集可能。|
|`ReadOnly`, `VisibleAnywhere`|詳細に表示し、設定からの変更を禁止する。|
|`Hidden`|詳細に表示せず、設定からの変更も禁止する。|

`GXPROPERTY( EditAnywhere, meta=(ClampMin=0, ClampMax=10, DisplayName="倍率") )` のようにまとめてもよい。数値の別名の重複、矛盾する編集指定、未対応の指定はエラーになる。

- 対応型は `bool`、`int32` / `int`、`float32` / `float`、`FVector3`、`GXENUM` の列挙、`GXSTRUCT` の値。列挙は [EMovePlane](../Source/Object/MovePlane.h) のように各値の後に `GXMETA( DisplayName="床面" )` を書ける。異なる int32 の値を使う。飛び番号も選択でき、未定義の値は受け付けない。
- 初期値を省略した数値とベクトルはゼロ、真偽値は false、列挙は最初の値になる。構造体以外に C++ の初期値のない項目があるときは引数なしのコンストラクターを自動生成する。自前の引数なしコンストラクターを使う場合は、それらすべての項目を C++ のメンバー初期値で初期化する。
- 最初の公開基底型の項目を継承する。親にも `GXCLASS` を付ける。別のインターフェースを併用する場合は [CMover](../Source/Object/Mover.h) のように基底型を先に書く。

## ゲームから調べる

[GXReflection.h](../Library/Framework/Reflection/GXReflection.h) をインクルードする。次は上の `FSpeedSettings` に対する例。

```cpp
FSpeedSettings Settings; // 既定の移動速度を持つ実体。
const FGXType* Type = NGXReflection::FindType<FSpeedSettings>(); // 未登録なら nullptr。
const FGXProperty* Field = Type ? Type->FindProperty( "Speed" ) : nullptr; // 表示名や範囲。
FWorldProp Value; // 読み取った項目の名前、型、値。
const bool bRead = NGXReflection::GetProperty( Settings, "Speed", Value ); // 失敗時は出力を維持。
const bool bSet = NGXReflection::SetProperty( Settings, FWorldProp::MakeFloat( "Speed", 12.0 ) ); // 範囲内に制限して設定。
```

名前から検索する場合は `NGXReflection::FindType( "Game::CPlayer" )` のように完全修飾名を使う。列挙型の情報からは `FindEnumValue(7)` で値を検索できる。書き込みは実際の C++ メンバーに対して行う。実体の寿命と同時アクセスは呼び出し側で管理する。

## 生成と制限

- [GXHeaderTool](../Tools/Reflection/GXHeaderTool.cs) がゲームの `Source` 以下のヘッダーを読み、`Intermediate/Build/<プロジェクト>/<プラットフォーム>/<構成>/LiveGameClasses/GX` に各ヘッダーと `GXReflection.generated.cpp` を生成する。ヘッダーのファイル名は重複させない。実行時の型情報はゲーム本体に組み込む。
- Live Coding では差し替えるコード用のヘッダーも生成する。関数本体だけの変更なら既存の値を保つ。メンバー、範囲、既定値などヘッダーの変更後はゲーム本体を再ビルドする。
- 宣言の解析範囲は限定されている。条件コンパイルに依存する宣言、複雑な初期化式、配列、ポインター、任意のテンプレート型は対象外。関数の動的呼び出し、Blueprint 連携、ガベージコレクション、ネットワーク複製も含まない。
- 検査には `Source/SelfTest` の `RunGXHeaderParserTests.ps1`、`RunEditorViewportSmokeTests.ps1`、`RunEditorPlayTests.ps1`、`RunLiveGameClassTests.ps1` とワールドの自己テストを使う。

設計の参考にした Epic Games の資料は [Unreal Header Tool](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-header-tool-for-unreal-engine)、[プロパティ](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-uproperties)、[メタデータ指定子](https://dev.epicgames.com/documentation/en-us/unreal-engine/metadata-specifiers-in-unreal-engine)。GX で使える指定はこのページの範囲に限る。
