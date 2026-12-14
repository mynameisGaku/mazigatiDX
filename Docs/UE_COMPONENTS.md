# UE 5.9 と GX のアセット参照・当たり判定

UE 5.9.0（CL 60738873）の実装を確認した。以下の UE のパスは `Engine/Source/` からの相対位置で、行番号はこの版に対応する。

## 配置したメッシュの向き

UE の `Runtime/Engine/Private/StaticMeshSceneProxy.cpp` 1240–1250 行と `Runtime/Renderer/Private/MeshPassProcessor.cpp` 1870–1877 行では、配置による反転と[両面材質の指定](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-material-properties)を考慮して描く向きを決める。GX では [RecordPlacedMesh](../Library/Framework/World/Runtime/WorldRender.cpp) を編集画面と再生で共有し、負の倍率の軸が奇数のときだけ向きを反転する。材質の両面指定を優先し、描画後は `FDrawContext::GetCulling()` で保存した状態に戻す。直接 `FMeshRenderer::Record` を呼ぶ場合は従来どおり呼び出し側が向きを決める。

## 宣言した型からアセットを選ぶ

アクターやコンポーネントに次のメンバーを置くと、詳細パネルにモデルの選択欄が出る。種類を指定するメタデータは不要。

```cpp
GXPROPERTY()
TAssetRef<CModel> Mesh; // 表示するときに読み込むモデル。
```

UE ではヘッダー解析時にテンプレート引数を解決し、詳細パネルが `FObjectPropertyBase::PropertyClass` を読んで候補を絞る。[参照の種類](https://dev.epicgames.com/documentation/en-us/unreal-engine/object-pointers-in-unreal-engine)によって読み込みの時期も変わる。

|用途|UE|GX|
|---|---|---|
|必要なときに読む|`TSoftObjectPtr<UStaticMesh>`|`TAssetRef<CModel>` にパスを保存し、`Mesh.Load( Assets )` で読む|
|実体を保持する|`UPROPERTY` 付きの `TObjectPtr<UStaticMesh>`|`TSharedPtr<CModel>` にワールドの配置時に読み込む。寿命は共有ポインターで管理する|

GX は [GXHeaderTool](../Tools/Reflection/GXHeaderTool.cs) が対応する型から種類を決め、[詳細パネル](../Library/DebugUI/World/WorldEditorClassProperties.cpp)が拡張子で候補とドロップを絞る。対応型や操作は [GX リフレクション](GX_REFLECTION.md)を参照。

表示は参照を使う側が行う。UE では `UStaticMeshComponent::SetStaticMesh` が描画と物理を更新する。GX の[物理ボール](../Source/Object/PhysicsObjects.cpp)はワールド再生時に選択したモデルを読み込めた場合に表示を切り替える。モデルの選択は当たり判定を変えない。編集時に任意のモデル参照を自動描画する機能はない。

**UE の確認箇所**

- `Programs/Shared/EpicGames.UHT/Types/Properties/` の `UhtObjectPropertyBase.cs` 1009–1024 行、`UhtSoftObjectProperty.cs` 107–119 行
- `Runtime/CoreUObject/Public/UObject/UnrealType.h` 2788–2795 行
- `Editor/PropertyEditor/Private/` の `UserInterface/PropertyEditor/SPropertyEditorAsset.cpp` 405–421、2079–2086 行、`PropertyHandleImpl.cpp` 4514–4528 行
- `Runtime/Engine/Private/Components/StaticMeshComponent.cpp` 2388–2440 行

## 高速で動く剛体に CCD を使う

UE は物理シミュレーションの有効化と CCD（移動区間も調べる連続衝突判定）を別々に保持する。[Set Use CCD](https://dev.epicgames.com/documentation/en-us/unreal-engine/BlueprintAPI/Physics/SetUseCCD) は対象の剛体を取得し、設定が変わったときだけ物理側を更新する。

GX では **物理シミュレーション** を有効にした箱・球・カプセルで **CCD を使用** を選ぶ。実行中は [CWorldColliderComponent](../Library/Physics/WorldPhysics.h) の `SetUseCCD` で切り替える。`GetUseCCD()` は固定中も残る設定値で、有効な剛体の `IsContinuousCollisionEnabled()` が実際の状態を返す。トリガーや固定メッシュには適用しない。[Jolt の判定範囲と設定例](DEVELOPMENT.md#動く当たり判定と-ccd)も参照。

物理ボールでは `SetOnUseCCDChanged` に本体側で処理を登録し、変更が成功したときに限り保存用の値を更新する。毎フレームの読み戻しは不要で、一時停止中に変更してすぐ保存しても新しい値が残る。コライダーの所有と破棄はライブコーディングで差し替える DLL の外に置く。

UE の独立した動的剛体は再生開始時に親から外れる。GX の親は寿命と保存も管理するため、[物理更新後](../Library/Physics/WorldPhysics.cpp)にワールド姿勢を親からの相対姿勢へ戻し、親子関係を維持する。

**UE の確認箇所**

- `Runtime/PhysicsCore/Public/BodyInstanceCore.h` 30 行、`Runtime/Engine/Classes/PhysicsEngine/BodyInstance.h` 416–418 行
- `Runtime/Engine/Private/` の `PrimitiveComponentPhysics.cpp` 807–819 行、`PhysicsEngine/BodyInstance.cpp` 4067–4081 行、`Components/PrimitiveComponent.cpp` 4398–4413 行

## 親クラスから継承した球を確認する

UE の `ADefaultPawn` は球を既定の[コンポーネント](https://dev.epicgames.com/documentation/en-us/unreal-engine/components-in-unreal-engine)として作る。`USphereComponent` が持つ半径を物理と輪郭の表示に使う。

GX では物理ボールの **球コリジョン（継承）** で半径と CCD を変更できる。編集時はゲームを動かさず、[FSphereCollider](../Source/Object/SphereCollider.h) の既定値と配置ごとの変更から輪郭を描く。静的なメッシュ判定は重ねない。配置に別の動的判定を指定するとそちらが優先される。非均一な拡大では、UE の球は最小軸、GX の球は既存の物理判定に合わせて絶対倍率が最大の軸を使う。

実行中のワールドを保存するときは、配置した箱などを無効にしていても元の形状・寸法・CCD 設定を残す。継承した球の設定も個別に保存する。旧ワールドの `Radius` は `Collision.Radius` が未設定で、派生クラスなどに独立した `Radius` の宣言がない場合にだけ引き継ぐ。

- 編集中は選択した物体を確認し、[Alt+C](https://dev.epicgames.com/documentation/en-us/unreal-engine/viewport-show-flags-in-unreal-engine) で全体表示に切り替える。
- プレイ中は [show collision](https://dev.epicgames.com/documentation/en-us/unreal-engine/review-collision-in-your-unreal-engine-game) で実際に生成された判定を確認する。[エディターの表示操作](EDITOR_WORKSPACE.md#当たり判定を表示する)も参照。

**UE の確認箇所**

- `Runtime/Engine/Private/` の `DefaultPawn.cpp` 36–48 行、`ActorConstruction.cpp` 861–901 行、`Components/SphereComponent.cpp` 83–99、145–180 行
- `Runtime/Engine/Classes/Components/SphereComponent.h` 71–83 行
- `Editor/UnrealEd/Private/EditorShowFlags.cpp` 69 行、`Runtime/Engine/Private/GameViewportClient.cpp` 3740–3742、3847–3872 行
