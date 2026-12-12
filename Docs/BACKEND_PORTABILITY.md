# 描画 API と OS の実装を追加するとき

起動先の設定と、指定が無効な場合の扱いは [プロジェクトで描画 API を選ぶ](GRAPHICS_API.md) を参照する。

## どこまで共通にできるか

新しいアセットを保存する際は `IPlatformFileSystem::IsDirectDirectory` でリンクによる転送先を避け、`WriteNewText` で既存ファイルの上書きを防ぐ。Windows では [CreateFileW の CREATE_NEW](https://learn.microsoft.com/en-us/windows/win32/api/fileapi/nf-fileapi-createfilew) を使う。別の OS でも存在確認と作成を一つの操作で行う。

ゲームやプラグインは必要な機能のインターフェースを使う。描画 API と OS は別々の変更理由になる。たとえば Windows 上で描画 API を増やしても、既存の音声・入力・ウィンドウ操作・動画の実装を選び直せる構造にしておく。

|対象|共通で利用できる部分|新しい実装で必要な作業|
|---|---|---|
|シーン、描画パス|`ISceneRenderPasses`、各段階の登録、`CRenderGraphBuilder` の依存順、初期化・利用期間の検査|描画命令の実行、表示先、形式の対応、状態遷移、同期と完了までの保持|
|GPU 計算|バッファ・画像・パイプラインの作成と提出の窓口、計算パスの宣言|対応するシェーダー、資源の割り当てと入力検査、キューの実装。未提供の機能は利用者が判定する|
|Windows の機能|音声、入力、表示先情報・ウィンドウ操作、動画を選ぶ仕組み|ウィンドウ本体の生成、イベント配送、依存するサービスの用意。SDL のゲームパッドは独立|
|ファイル|探索順、再帰列挙、更新日時の値、問い合わせと操作の窓口|対象 OS でのファイル操作とパスの解決、ファイルを開く処理、文字コード変換|
|メモリ・数学・計測|整列付きの確保と再確保、平方根、経過時間、短時間の待機|CPU・コンパイラ別の検証、現地時刻の変換、ビルドと配布の整備|

現在選べるバックエンドは DxLib、DX12、Null。Vulkan、D3D11、Metal のデバイスや実行系は未実装。テスト内で D3D11 を使ってシェーダーを比較できても、ゲームの起動先としては選べない。

## 実装の選び方

1. [BackendSelection.cpp](../Library/Platform/BackendSelection.cpp) の `Backends` に、名前、ビルドへの組み込み条件と、組み合わせて使える OS 機能を登録する。各サブシステムの `ShouldCreateSubsystem` は、`GetServices` が返す `Audio`、`Input`、`Window`、`Video` のうち担当する項目を参照する。DX12 は四つとも Windows、DxLib と Null はそれぞれ自身の実装を選ぶ。未知の列挙値には何も割り当てない。不正な起動指定は起動時にエラーとして扱う。
2. Windows で Vulkan や D3D11 を追加するときは、既存の Windows 実装が要求するネイティブウィンドウとイベントを供給する。Windows の動画は音声デバイスも使うので組み合わせを検査する。この選択は起動時の構成で、任意の組み合わせや起動後の交換は未対応。アセットの実装とウィンドウ本体は別途接続する。
3. GPU の資源、命令、同期を `Core/Interfaces/Render` の必要な窓口で実装する。ゲーム側で具象クラスへの変換やバックエンド名による分岐が増える場合は、足りない能力や操作を共通の窓口に戻す。たとえば計算を提供しない実装では環境遮蔽を無効にしてシーンの描画を続ける。
4. ほかの OS を追加するときは、次のファイル操作の実装をビルドに一つだけ含める。確保や短時間の待機など、呼び出し回数の多い処理はコンパイル時に選ぶ。

## ファイルの探索と操作を分ける

ファイルを探すだけなら [IFileLookup](../Library/Core/Interfaces/Platform/IFileLookup.h) を実装し、`NFileSystem::FindFile`、`FindDirectory`、`FindProjectRoot` に渡す。呼び出し中だけ実装を借りるので、検査で仮想のディレクトリを渡しても他のスレッドの探索先は変わらない。絶対パスはその場所だけ、相対パスは作業ディレクトリ、実行ファイルのディレクトリ、その親の順に探す。親を調べる上限は既定で 3 階層。[共通の処理](../Library/Platform/System/FileSystem.cpp) が探索順と再帰列挙を受け持つ。

OS 側では [IPlatformFileSystem](../Library/Core/Interfaces/Platform/IPlatformFileSystem.h) に列挙・日時の取得・移動・削除などを実装し、`NFileSystem::GetPlatformFileSystem` から返す。[Windows 版](../Library/Platform/Windows/File/WindowsFileSystem.cpp) と同様に、実装は起動・終了処理中を含めて複数スレッドから利用できるようにする。パスは UTF-8 で渡し、列挙先の関数や項目名の参照を呼び出し後まで保持しない。

## CPU と実行環境に合わせて選ぶ処理

- **メモリ**　`FMemory` は [整列付き確保の実装](../Library/Core/Memory/AlignedAllocation.h) を通す。MSVC 互換の環境では [Microsoft の再確保関数](https://learn.microsoft.com/en-us/cpp/c-runtime-library/reference/aligned-realloc?view=msvc-170) を使う。別の環境では元の確保位置と長さを保存し、再確保が成功してから新旧の短い方の長さまでコピーする。境界は 2 の累乗を指定し、再確保も同じ境界を使う。長さ 0 は 1 バイト扱い。再確保失敗時には元の領域が残る。
- **書式と文字列**　[FormatAnnotations.h](../Library/Core/Types/FormatAnnotations.h) が [Microsoft の静的解析用の注釈 SAL](https://learn.microsoft.com/en-us/cpp/code-quality/understanding-sal?view=msvc-170) を扱う。他の環境では書式注釈を空にする。`NCString` は MSVC の文字列関数を使えない環境でも、ASCII の大文字小文字を区別しない比較と、終端を残した切り詰めを行う。
- **平方根と短時間の待機**　[NativeMath.h](../Library/Math/NativeMath.h) は x64 の SSE2、MSVC の ARM64 では [Arm の NEON 命令](https://arm-software.github.io/acle/neon_intrinsics/advsimd.html)、Apple Silicon 向け Clang などではコンパイラの組み込み関数を使う。[SpinWait.h](../Library/Core/Thread/SpinWait.h) は x86 系の `pause`、ARM64 の `yield` で待機を CPU に伝える。対応する命令がない場合も、条件と時間の上限を確認する。
- **時間とスレッド**　[PlatformTime.cpp](../Library/Core/Time/PlatformTime.cpp) は Windows の [高精度カウンター](https://learn.microsoft.com/en-us/windows/win32/sysinfo/acquiring-high-resolution-time-stamps) と、移植用の [単調時計](https://learn.microsoft.com/en-us/cpp/standard-library/steady-clock-struct?view=msvc-170) を切り替える。後者はナノ秒単位で値を返す。実際の分解能は環境による。経過時間は `GetTicks` の差を `TicksToMs` などで換算する。現地日時は `GetLocalClock` から別に取得する。`NPlatformTime::GetCurrentThreadId` は計測用の番号で、処理を実行できるスレッドかどうかの判定には `NThread::GetCurrentId` や既存のスレッド判定を使う。

## シェーダーと計算の実例

`CAmbientOcclusion` は `Engine:/AmbientOcclusion/OcclusionMain` など四つの名前を [IComputeShaderAssets](../Library/Core/Interfaces/Render/IComputeShaderAssets.h) に渡す。DX12 は `.dxil` 付きの仮想パスを返す。読み込みは既存のアセット管理、プログラムの作成とスロットの検査は `IComputePipelineResources` が担当する。共通の参照表 `OcclusionTable.bin` には拡張子の変換を行わない。

ファイル名の選択だけでは別の API 用に変換できない。[Vulkan のシェーダー仕様](https://docs.vulkan.org/spec/latest/chapters/shaders.html) に合わせた SPIR-V の生成、[D3D11 の計算シェーダー作成](https://learn.microsoft.com/en-us/windows/win32/api/d3d11/nf-d3d11-id3d11device-createcomputeshader) に渡せるバイトコードと対応機能の確認、[Metal のライブラリ](https://developer.apple.com/documentation/metal/mtllibrary) からの関数の選択など、実行先ごとの準備が必要になる。複数の関数を一つのライブラリに収める場合はエントリーポイントも扱えるようにする。描画用の `FGraphicsPipelineDesc` には DXBC やレジスター指定の前提が残り、共通の一部は HLSL を組み立てている。

## 変更を確かめる

- `Source/SelfTest/RunPortableCoreTests.ps1 -FrameworkRoot <ルート> -Configuration Debug` を実行し、`Release` でも繰り返す。Windows x64 上で `NPortableAlignedAllocation` を直接呼び、`MAZIGATI_USE_PORTABLE_TIME=1` で移植用の時計を選ぶ。境界、再確保の成功と失敗、複数スレッドの計測番号と時刻、短時間の待機、単精度・倍精度の平方根を確認する。平方根と待機命令は実行中の CPU 用のものを通る。
- `AssetSelfTestNullBackend.cpp` の `CTestFileLookup` はファイルを作らずに探索先を差し替える。
- `Tools/CheckInterfaceDependencies.ps1` で代表的な窓口からの SDK 参照と、OS 機能の生成条件での描画 API 参照を検出する。ソース上の依存を調べる検査なので、他 OS でのビルドは別途必要。
- `AssetSelfTestNullBackend.cpp` で構成、`ComputePlatformSelfTest.cpp` でプログラムの選択と未提供時の動作を調べる。`DrawDispatchContractMain.cpp` は異なる作成元の代替実装を使った寿命の検査と、実際の GPU の読み戻しを行う。
- `RunDeferredTests.ps1 -FrameworkRoot <ルート> -Configuration Release -AmbientOcclusionOnly` で、表示時刻を固定した画像の遮蔽あり・なしを比較する。DX12 では通常のビルドが配置する `dxcompiler.dll` が必要。専用の検査では見つからなければ失敗する。通常の全画像比較では省略した旨を表示する。

## 移植の検証範囲

2026-12-13 に Visual Studio 付属の Clang 22.1.3 で、[コンパイル対象を指定](https://clang.llvm.org/docs/CrossCompilation.html) して `x86_64-pc-windows-msvc` と `aarch64-pc-windows-msvc` の両方を確認した。C++17 の構文検査は `CString.h`、`String.h`、`Memory.h`、`NativeMath.h`、`SpinWait.h`、`PlatformTime.h`、`IPlatformFileSystem.h`、`FileSystem.h` と移植用の `PlatformTime.cpp` が対象。ARM64 向けに最適化した短い使用例では単精度と倍精度の `fsqrt` 命令も確認した。

ARM64 実機での実行、GCC でのビルド、macOS や Linux での動作は未確認。新しい OS ではファイル操作の実装に加えて、[File.h](../Library/Core/File/File.h) の共有モードとファイル位置操作、[String.cpp](../Library/Core/Collection/String.cpp) の Win32 文字コード変換などが残る。GPU の実装と対象 OS 用のビルド・配布も個別に必要になる。
