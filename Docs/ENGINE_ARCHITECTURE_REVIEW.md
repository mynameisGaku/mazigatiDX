# エンジン全体の責務と拡張点の見直し

2026-12-13。比較の基点は `Dx12` の `3da8be6` とローカルの UE 5.9。実装規約は [開発手順](DEVELOPMENT.md) に従う。

**処理の順序は所有者の関数で読めるようにする。ゲーム側が動作を選ぶ箇所には差し替え口を残す。** たとえば、シーンの更新順を知るために登録先を何個も探す必要はない。一方、ワールドに新しい種類の部品を置くためにシーン本体の変更が必要なら、登録先が役に立つ。

## UE 5.9 から取り入れるところ

以下の UE のパスは `Engine/Source` からの相対位置。クラスの対応は設計を比較するためのもので、機能やスレッドの一致は前提にしない。

- **標準の経路を関数名で追えるようにする。** UE のゲーム実行時は `Runtime/Launch/Private/LaunchEngineLoop.cpp` の `FEngineLoop::Tick` からエンジンを更新し、`Runtime/Engine/Private/GameEngine.cpp` の `UGameEngine::Tick` から各ワールドを更新する。描画も `Runtime/Renderer/Private/DeferredShadingRenderer.cpp` の `Render` で処理を明示し、ポストプロセス後に `GetPostRenderDelegateEx()` を呼ぶ。通常の順序は関数で示し、外から処理を足したい境目を登録先にする。
- **同じ所有者で実装を分ける。** UE は `UWorld` の開始を `Runtime/Engine/Private/World.cpp`、更新を `LevelTick.cpp`、生成と破棄を `LevelActor.cpp` に置く。本体にも [CWorldEditorSession](../Library/Framework/World/Editor/EditorSession.cpp) と [メッシュ編集](../Library/Framework/World/Editor/EditorSessionMesh.cpp) で同じ実例がある。これらは一つの編集セッションの操作。独自の状態、依存、差し替え先を持つ別の責務が生じた場合は、[開発手順](DEVELOPMENT.md) に従って役割を表すクラスにする。
- **所有者と同じ寿命で登録を管理する。** UE の `Runtime/Engine/Public/Subsystems` に対応する考え方は本体のアプリ・ゲームインスタンス・シーンの三段階に既にある。[FSubsystemCollection](../Library/Framework/Subsystem/SubsystemCollection.cpp) は初期化の逆順で終了する。シーンを閉じたら不要になる処理をアプリ全体に登録する場合は、閉じる前に登録を外す。[Epic のサブシステム解説](https://dev.epicgames.com/documentation/en-us/unreal-engine/programming-subsystems-in-unreal-engine)
- **配布先が違う機能の依存を限定する。** UE の `Editor/UnrealEd/UnrealEd.Build.cs` は Engine を参照し、`Runtime/Engine/Engine.Build.cs` は UnrealEd への依存にビルド条件を設けている。本体では DebugUI の 63 ファイルが Framework を直接参照し、逆方向は 0 ファイル。この方向を維持し、ゲームの読み込みに編集画面の実装を持ち込まない。[Epic のモジュール解説](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules)

## 本体で維持する境界

| 領域 | 順序や寿命を追う入口 | 拡張の判断 |
|---|---|---|
| 起動・ゲーム・シーン | [CEngine::Run](../Library/Framework/Engine/Engine.cpp) → [CGameInstance](../Library/Framework/GameInstance/GameInstance.cpp) → [CSceneManager](../Library/Framework/Scene/SceneManager.cpp) | ゲームスレッドへの依頼を更新前に処理し、更新後に描く。スタック最上段の更新と全段の描画は区別する。 |
| オブジェクト・ECS | [CScene::TickScene](../Library/Framework/Scene/Scene.cpp) と [CGameObject::TickObject](../Library/Framework/Object/GameObject.cpp) | シーンが更新対象の範囲と前後のシステム実行を決める。個体の振る舞いはオブジェクトやコンポーネントに置く。途中生成・破棄の扱いを個々の処理に分散させない。 |
| ワールド・物理 | [FWorldSpawnerRegistry](../Library/Framework/World/Runtime/WorldSpawner.cpp) と [NPhysicsWorld::RegisterSpawners](../Library/Physics/WorldPhysics.cpp) | 物理側が部品の設置処理を登録する。将来の地形部品でもこの方向を保つ。ゲームが空間検索だけを使う場合は [IPhysicsQuery](../Library/Core/Interfaces/Physics/IPhysicsQuery.h) を使う。 |
| アセット・音声 | [CAssetSubsystem](../Library/Framework/Asset/AssetSubsystem.cpp) と [CAudioSubsystem](../Library/Framework/Audio/AudioSubsystem.cpp) | 読み込みと解放は資源側、再生中の状態とリスナーの更新は音声側が持つ。ファイル形式を増やすだけならローダーに閉じる。 |
| AI・アニメーション | [CBehaviorTreeComponent](../Library/Framework/AI/BehaviorTreeComponent.cpp) と [FModelAnimator](../Library/Framework/Animation/ModelAnimator.cpp) | 同じ定義を共有しても、実行中の判断や再生位置は個体ごとに違う。定義の再読込と個体の更新を独立に試せる状態を保つ。 |
| ジョブ・専用スレッド | [CJobPipe](../Library/Framework/Job/JobPipe.h) と [CCommandThread](../Library/Framework/Thread/CommandThread.h) | UE の `Runtime/Core/Public/Tasks/Pipe.h` の考え方と同様に、順に処理するだけなら共有ワーカー、同じスレッドでの実行が必要なら専用スレッドを使う。完了前に外部資源を解放しない。[Epic のタスク解説](https://dev.epicgames.com/documentation/en-us/unreal-engine/tasks-systems-in-unreal-engine) |
| UI・編集 | [FUIMarkupBuilder](../Library/Framework/UI/Markup/UIMarkupBuilder.h) と [要素別の設定](../Library/Framework/UI/Markup/UIMarkupElementAttributes.cpp) | 属性、バインド、動作は同じ構築処理の一部として分ける。マークアップの変更で画面スタックや入力の所有を変えない。 |
| 描画・バックエンド | [CSceneRenderer](../Library/Framework/Render/Scene/SceneRenderer.cpp) と [描画グラフ](R3_RENDER_GRAPH.md) | シーン側に順序を集める。モデル固有の画像はビュー側、利用者の追加処理は登録先、API 固有の命令は Platform 側が扱う。 |

## 差し替えの具体例

[開発規約の四項目](DEVELOPMENT.md#インターフェースと拡張性の基準) はゲーム側から必要な機能だけを実装できるかで判断する。

| 変更したいもの | ゲームが用意する実装と寿命 | 検査例（`Source/SelfTest`） |
|---|---|---|
| シーンの描画方式 | [ISceneRenderPasses](../Library/Framework/Render/Scene/SceneRenderPasses.h) の必要な段階だけを実装し、ビューの組み立て時に渡す。登録した命令から参照する値は記録完了まで保持する。効果を足すだけなら [段階ごとのデリゲート](R3_RENDER_GRAPH.md#シーン共通の描画段階) を使う。 | `DrawDispatchContractMain.cpp` でオブジェクトがないシーンに独自の空と仕上げを提供し、追加効果との順序と失敗時の中断を検査する。 |
| エフェクトの再生方式 | [IEffectBackend](../Library/Framework/Effect/EffectBackend.h) を一覧に登録し、個々の再生は `IEffectPlayback` が扱う。一覧が実装を共有所有し、コンポーネントが一覧を借りる。 | `WorldEffectSelfTestSim.cpp` で差し替え、再生失敗時の次候補、解除を検査する。 |
| 物理の接触通知 | [IPhysicsContactListener](../Library/Core/Interfaces/Physics/IPhysicsContacts.h) を所有者が登録し、破棄前に外す。通知中の解除と、次のステップからの追加を区別する。 | `AssetSelfTestPhysicsContacts.cpp` で通知中の登録変更を検査する。 |
| AI からのアニメーション操作 | ゲームが所有する [IAIAnimationControl](../Library/Core/Interfaces/AI/AIAnimationControl.h) をコンポーネントに貸す。アニメーターがなくても判断は実行できる。 | `AssetSelfTestAIStateMachine.cpp` で制御先を省く場合と、試験用の制御先が受け取る再生要求を検査する。 |

[CheckInterfaceDependencies.ps1](../Tools/CheckInterfaceDependencies.ps1) は上記の各分野に加え、音声、入力、動画、ウィンドウ操作、描画資源、計算、描画グラフ、コンソールの入口から自作の `#include` をたどる。[描画 API と OS の役割分担](BACKEND_PORTABILITY.md) に沿って、OS 機能の生成条件と環境遮蔽のシェーダー選択も調べる。たとえばシーンの段階を実装するためにモデルのヘッダーを読む、音声のために描画の定義を読む、といった依存の再発を検出する。対象はソースに直接書いた参照で、マクロの展開や条件分岐は評価しない。

## 改善の優先順位と確認方法

1. **今回の対象はコンソールの共通ヘッダー。** 基点の [BuiltinCommandHelpers.h](../Library/Framework/Console/BuiltinCommandHelpers.h) は 25 本を直接読み込み、13 本の `.cpp` から使われる。音声のコマンドをビルドする際にも AI や画面撮影の宣言を読む構成だった。今回は分類別の登録関数と共通の補助を残し、個別機能のヘッダーを利用する実装に寄せた。共通ヘッダーの直接の読み込みは 2 本になった。確認には分類別ファイルのビルドと `ConsoleSelfTest.cpp` を使う。
2. **音声だけのバックエンドを独立して実装できるようにした。** 基点では Core から Framework への直接参照 19 組のうち 9 組が [AssetBackendTypes.h](../Library/Core/Interfaces/Asset/AssetBackendTypes.h) に集まっていた。[ISoundBackend](../Library/Core/Interfaces/Asset/SoundBackend.h) からこの一括読み込みを外し、[無効な資源番号](../Library/Core/Interfaces/Asset/AssetHandle.h) と [音の読み込み方](../Library/Core/Interfaces/Asset/SoundLoadMode.h) を個別に参照できるようにした。これまでの一括読み込みも使える。音声の窓口からたどれる自作ファイルは起点を含め 42 から 20、うち `Render` または `Model` 配下は 12 から 0 になった。Windows の音声ストアの実装からも同じ依存を外した。
3. **DX12 のウィンドウと GPU 資源の変更範囲を狭める。** [DX12PlatformSubsystem.cpp](../Library/Platform/DX12/Window/DX12PlatformSubsystem.cpp) はウィンドウ処理、フレーム開始・終了、計算資源の問い合わせなどを一緒に扱う。次の資源追加時は、同じスレッド確認と `ExecuteRender` 呼び出しが各形式に重複するかを調べる。同じクラス内で共通化できる部分を先にまとめ、資源固有の実装は既存の `Device->GetTextureResources()` の先に置く。デバイス、待機、終了順序の所有者は増やさない。リサイズ、終了、実機と WARP の描画・計算検査で確認する。

## 比較の範囲

| 対象 | 実装ファイル数 | 行数の中央値 | 40 行以下 | 1,000 行以上 |
|---|---:|---:|---:|---:|
| 本体 Library | 616 | 180 | 46（7.5%） | 15 |
| UE Runtime | 7,361 | 201 | 1,125（15.3%） | 960 |
| UE Editor | 3,721 | 195 | 461（12.4%） | 413 |
| UE Developer | 1,414 | 216 | 150（10.6%） | 162 |

本体は基点の Git 管理下の `Library`、UE はローカルの `Engine/Source` の表の三領域で、読み取れた `.cpp` の物理行を空行・コメント込みで数えた。UE は `ThirdParty / Intermediate / Generated / Binaries / External / Vendor / Tests / Test` という名前のディレクトリと `.gen.cpp` を除外した。層をまたぐ直接参照は `Library` の `.h / .cpp / .inl` から引用符で書かれた `#include "Library/…"` の参照元と参照先の組を数えた。コンソールの個別集計では同じフォルダからの相対指定も数えた。プリプロセッサの条件分岐は評価せず、実行時の呼び出し頻度や再ビルド時間は測っていない。

短い実装の割合だけでは、本体全体を一律にまとめる根拠は得られない。変更時には、**順序を一か所で読めるか、所有者が一意か、差し替えに無関係な実装まで変更が及ぶか**を確認する。
