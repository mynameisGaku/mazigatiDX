# 描画 API と OS の実装を追加するとき

## どこまで共通にできるか

ゲームやプラグインは必要な機能のインターフェースを使う。描画 API と OS は別々の変更理由になる。たとえば Windows 上で描画 API を増やしても、既存の音声・入力・ウィンドウ操作・動画の実装を選び直せる構造にしておく。

|対象|共通で利用できる部分|新しい実装で必要な作業|
|---|---|---|
|シーン、描画パス|`ISceneRenderPasses`、各段階の登録、`CRenderGraphBuilder` の依存順、初期化・利用期間の検査|描画命令の実行、表示先、形式の対応、状態遷移、同期と完了までの保持|
|GPU 計算|バッファ・画像・パイプラインの作成と提出の窓口、計算パスの宣言|対応するシェーダー、資源の割り当てと入力検査、キューの実装。未提供の機能は利用者が判定する|
|Windows の機能|音声、入力、表示先情報・ウィンドウ操作、動画を選ぶ仕組み|ウィンドウ本体の生成、イベント配送、依存するサービスの用意。SDL のゲームパッドは独立|
|ほかの OS・CPU|操作の窓口と、機器を必要としないゲーム側の処理|OS サービス、ファイル・スレッド・メモリ・数値演算、ツールチェーンと配布の移植|

現在選べるバックエンドは DxLib、DX12、Null。Vulkan、D3D11、Metal のデバイスや実行系は未実装。テスト内で D3D11 を使ってシェーダーを比較できても、ゲームの起動先としては選べない。

## 実装の選び方

1. [BackendSelection.cpp](../Library/Platform/BackendSelection.cpp) の `GetServices` に、実際に組み合わせて使える構成を登録する。`Audio`、`Input`、`Window`、`Video` を各サブシステムの `ShouldCreateSubsystem` が参照する。DX12 は四つとも Windows、DxLib と Null はそれぞれ自身の実装を選ぶ。未知の列挙値には何も割り当てない。従来の起動引数の解釈は維持する。
2. Windows で Vulkan や D3D11 を追加するときは、既存の Windows 実装が要求するネイティブウィンドウとイベントを供給する。Windows の動画は音声デバイスも使うので組み合わせを検査する。この選択は起動時の構成で、任意の組み合わせや起動後の交換は未対応。アセットの実装とウィンドウ本体は別途接続する。
3. GPU の資源、命令、同期を `Core/Interfaces/Render` の必要な窓口で実装する。ゲーム側で具象クラスへの変換やバックエンド名による分岐が増える場合は、足りない能力や操作を共通の窓口に戻す。たとえば計算を提供しない実装では環境遮蔽を無効にしてシーンの描画を続ける。
4. ほかの OS へ進む前に [FileSystem.cpp](../Library/Platform/System/FileSystem.cpp) の Win32、[Memory.h](../Library/Core/Memory/Memory.h) の整列付きメモリ確保、[String.h](../Library/Core/Collection/String.h) の SAL 注釈、[NativeMath.h](../Library/Math/NativeMath.h) の x64 専用処理を分離する。特に Apple Silicon では現在の平方根の実装がコンパイルを止める。これらは内部でビルド時に選べる実装にし、計算一回ごとに仮想呼び出しを増やさない。

## シェーダーと計算の実例

`CAmbientOcclusion` は `Engine:/AmbientOcclusion/OcclusionMain` など四つの名前を [IComputeShaderAssets](../Library/Core/Interfaces/Render/IComputeShaderAssets.h) に渡す。DX12 は `.dxil` 付きの仮想パスを返す。読み込みは既存のアセット管理、プログラムの作成とスロットの検査は `IComputePipelineResources` が担当する。共通の参照表 `OcclusionTable.bin` には拡張子の変換を行わない。

ファイル名の選択だけでは別の API 用に変換できない。[Vulkan のシェーダー仕様](https://docs.vulkan.org/spec/latest/chapters/shaders.html) に合わせた SPIR-V の生成、[D3D11 の計算シェーダー作成](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11device-createcomputeshader) に渡せるバイトコードと対応機能の確認、[Metal のライブラリ](https://developer.apple.com/documentation/metal/mtllibrary) からの関数の選択など、実行先ごとの準備が必要になる。複数の関数を一つのライブラリに収める場合はエントリーポイントも扱えるようにする。描画用の `FGraphicsPipelineDesc` には DXBC やレジスター指定の前提が残り、共通の一部は HLSL を組み立てている。

## 変更を確かめる

- `Tools/CheckInterfaceDependencies.ps1` で代表的な窓口からの SDK 参照と、OS 機能の生成条件での描画 API 参照を検出する。ソース上の依存を調べる検査なので、他 OS でのビルドは別途必要。
- `AssetSelfTestNullBackend.cpp` で構成、`ComputePlatformSelfTest.cpp` でプログラムの選択と未提供時の動作を調べる。`DrawDispatchContractMain.cpp` は異なる作成元の代替実装を使った寿命の検査と、実際の GPU の読み戻しを行う。
- `RunDeferredTests.ps1 -FrameworkRoot <ルート> -Configuration Release -AmbientOcclusionOnly` で、表示時刻を固定した画像の遮蔽あり・なしを比較する。DX12 では通常のビルドが配置する `dxcompiler.dll` が必要。専用の検査では見つからなければ失敗する。通常の全画像比較では省略した旨を表示する。
