# CORTAO 参照実装の DX12 検証

2026-12-04。R7 の SSAO に向け、ウィンドウを作らない DX12 の検査器で CORTAO v1.0.3 の可視率を求めた。検査器は本体とは独立し、ゲームでの利用には描画グラフと照明への接続が残る。

## 再現方法

Visual Studio の v145、Windows SDK 10.0.26100.0、および Shader Model 6.7 をコンパイルできる x64 DXC を用意する。ローカルでは Windows SDK 10.0.28000.0 の DXC 1.9.2602.17 を使用した。検査は `framework-test` の `Dx12` ブランチにあり、フレームワークの `Source/SelfTest` に取り付けて実行できる。

```powershell
.\Source\SelfTest\RunCortaoReferenceTests.ps1 -WorkDirectory 'D:\Verification\Cortao' -Configuration Debug
.\Source\SelfTest\RunCortaoReferenceTests.ps1 -WorkDirectory 'D:\Verification\Cortao' -Configuration Release
```

空の作業先には参照実装の `src` とルックアップテーブルを取得する。取得先は MIT ライセンスのコミット `420b168d88dd6f9276077ba62f3711cac9d7b46c` に固定し、16レイ用の `24x24x16x16_R16_UINT.bin` は SHA-256 も照合する。`-DxcPath` でコンパイラを指定できる。対応能力が不足する環境の確認には `-AllowUnsupported` を使い、実行できたアダプターを結果で確認する。[公式ソースとライセンス](https://github.com/theagentd/CORTAO/tree/420b168d88dd6f9276077ba62f3711cac9d7b46c)

## 実測

|条件|RTX 4070 SUPER|WARP|
|---|---:|---:|
|平面の全画素の可視率|255|255|
|板に近い背景の平均可視率|243.13|243.06|
|離れた背景の平均可視率|255|255|
|板に近い背景の平均可視率（LUTなし）|243.96|243.90|
|LUTあり・なしの全画素の平均絶対差|0.27|0.27|

可視率は0〜255で表し、255が遮蔽なし。画面は65×49、ミップは4段、主処理は16サンプル・16レイで実行した。平面の手前に板を置くと、深度段差の近くの背景で遮蔽が増えた。空間フィルター前後の画像は異なり、フィルター後の実機とWARPの全画素の平均絶対差は0.031、最大3階調だった。Debug・Release とも同じ画素統計となり、SDK デバッグレイヤーのエラーは0だった。HLSL 6本のコンパイルと、可視率を返す prepass → main → 空間 filter の実行を確認した。

検査ログのタイムスタンプは、65×49 の入力を各1回処理した値。計測点を各 dispatch の前後に置く。実際の場面での比較には定常状態と複数解像度が必要。[Direct3D 12 の GPU タイムスタンプ](https://learn.microsoft.com/en-us/windows/win32/direct3d12/timing)

## 描画経路への接続条件

- Shader Model 6.7 に加え、`D3D12_OPTIONS14.AdvancedTextureOpsSupported` を照会する。整数テクスチャの point サンプリングおよび gather に必要となる。今回のフィルターはネイティブ16ビット演算を使い、`R32_UINT` のミップ別 UAV、`R16_UINT` の3D LUT、`R8_UNORM` の出力を使った。[Microsoft の整数画像サンプリング仕様](https://microsoft.github.io/DirectX-Specs/d3d/HLSL_SM_6_7_Advanced_Texture_Ops.html)
- フレームワークの `FMatrix4x4::Perspective` は左手系でカメラ前方が +Z。公式 CORTAO は右手系でカメラ前方が −Z。アダプターで視点空間法線の Z を反転し、射影と逆射影も同じ規約へ揃える。初期検査で左手系を渡した場合は段差の可視率まで255になった。通常の D32 を使う経路では、深度の線形化を公式 prepass に任せる。`CGBuffer` の正規化した線形深度から接続する場合は二重に線形化しない。[公式の投影条件](https://github.com/theagentd/CORTAO/blob/420b168d88dd6f9276077ba62f3711cac9d7b46c/README.md#projection-matrix)
- `CDX12ComputePipelineStore` は既存 CS 5.x と [DXIL の資源情報](R1_COMPUTE.md#dxil-を使うとき)を共通の検証処理で照合する。`R32_UINT` の二次元画像は [計算 API でミップ別に読み書き](R1_COMPUTE_TEXTURE_RESOURCES.md#整数画像とミップ範囲)できる。公式 prepass は公開計算 API で動く（下記）。主処理とフィルターは、固定 sampler・R16UInt の3D LUT・R8Unorm の出力を持つ公開計算 API でも動く（下記）。次は前方の規約を合わせ、Deferred の名前付きパスで可視率を間接光へ適用する。
- prepass は同じ `R32_UINT` 画像の各ミップへ別の UAV で書き、main はその範囲をひとつの SRV で読む。計算キューは範囲の重複を検査し、状態遷移を対象ミップに限る。実機と WARP で、7×5 画像の三段を同じ提出で読み書きし、各画素の整数値を照合した。
- 公式 prepass の DXIL は、法線を3成分の画像として受け、`u0` から8要素の UAV 配列を要求する。参照検査は実際に使う段を割り当て、残りを null UAV とする。公開計算 API は `FComputeTextureSlot::ArrayCount` と、`Texture` が無効値のビュー（空の UAV）でこの配列を受ける。[配列と3成分の読み取り](R1_COMPUTE_TEXTURE_RESOURCES.md#書き込み画像の配列と3成分の読み取り)
- 公式 prepass の DXIL（`cs_6_7`、`-enable-16bit-types`）を、そのまま公開計算 API の画像スロット（深度 R32Float、法線 RGBA16F、パック済み R32UInt の8段）で動かした。同じ入力を Direct3D 12 へ直接渡した結果と全段・全画素のビットが一致する。65×49・7×5・3×2・1×1・17×1・2×33・8×8・9×17 の八つの寸法、深度0.5／0.9／0.998、乱数の種2つで確かめ、実機と WARP で77項目、Debug・Release とも失敗0だった。段数が8未満の画像は残りの UAV を空にし、8要素より短い配列は拒否される。
- 公式の主処理と、フィルター（`CORTAOMainPassOcclusionReference.dxil` / `CORTAOFilterPassOcclusionReference.dxil`）も、そのまま公開計算 API で動く。`CreateComputePipelineWithSamplers` で `s0`（ゼロ境界の point）と `s1`（clamp の point）を固定し、24×24×16 の公式 occluder テーブルを `CreateComputeTexture3DR16UInt` で渡し、出力は `CreateComputeTextureR8UNorm` の画像にした。prepass の出力は直接実行の基準から読み、R32UInt 画像の各ミップへ書き込んで主処理へ渡すので、ここで確かめるのは主処理とフィルターだけである。65×49（4段）・33×20（3段）・17×9（2段）・16×16（1段）・129×33（5段）で、主処理の生の可視率とフィルター後のどちらも、直接実行と全画素が一致した。実機と WARP で25項目、Debug・Release とも失敗0。出力は遮蔽を含み、3種類以上の値を持つことも確かめている。
- 再現は `RunCortaoPassesTests.ps1`（引数は prepass と同じ）。sampler と3D 画像の細かい挙動は `RunComputeDxilTests.ps1` で確かめる。変異（sampler の境界、フィルター、境界色、次元、3D 画像の行の置き場）を入れると失敗する。
- 再現は `RunCortaoPrepassTests.ps1 -FrameworkRoot <作業コピー> -WorkDirectory <作業先> -Configuration Debug`（先に同じ構成の `mazigatiDX.lib` をビルドする） で、参照実装の取得と DXC の検出は `RunCortaoReferenceTests.ps1` と共通。深度は定数の描画先で与えるため、画素ごとに変わるのは法線で、深度が変化する入力は主処理の接続で確かめる。


## フレームワークへの組み込み（2026-12-05）

- 公式の 3 つの計算（prepass / main / filter）を、固定したコミットの参照シェーダーから `Tools/BuildAmbientOcclusionShaders.ps1`（`cs_6_7`、`-enable-16bit-types`）で DXIL にし、ルックアップテーブルと一緒に `EngineContent/AmbientOcclusion/` へ置いた（`THIRD_PARTY_NOTICES.md` に出典と MIT ライセンス）。可視率を RGBA8 へ広げる `OcclusionExpand`（`cs_6_0`）だけが、フレームワークの自前のシェーダー。
- 定数は `NAmbientOcclusion::MakeConstants`（公式の `populate*Parameters` の移植）。`RunCortaoConstantsTests.ps1` が、カメラ・設定の組 10 通りで、公式の実装と全ての値を比べる（設定・整数は完全一致、レンズから決まる値は 4 ULP 以内。射影行列は倍精度で独立に作る）。拒否する入力（正射影・レンズのずらし・範囲の外の大きさ・段の数・設定）と、出力が変わらないことも確かめる。変異（係数の取り違え、深度のオフセット、種の複写の漏れ、符号）はすべて検出する。
- 実行は `CAmbientOcclusion::Record`。アダプター（G-buffer → 深度・法線の描画先）と、4 つの計算を 1 回の `Dispatch` で提出する。`CDX12PlatformSubsystem` が `RecordCompute` を面へ転送する（これが無いと、実アプリでは描画命令の Dispatch が拒否される）。
- 実アプリ（Deferred サンプル）で、接触の暗がり（箱・球の根元）が出て、空は遮られず、環境光だけが暗くなることを、隔離したデスクトップの撮影で確かめた。
