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
- `CDX12ComputePipelineStore` は既存 CS 5.x と [DXIL の資源情報](R1_COMPUTE.md#dxil-を使うとき)を共通の検証処理で照合する。次は整数画像・3D LUT・ミップ別の読み書きとサンプラーを描画パスから使える契約にし、Deferred の名前付きパスで可視率を間接光へ適用する。
- 次の実装では、画像の形式と、シェーダーへ渡すミップ範囲を分けて扱う。prepass は同じ `R32_UINT` 画像の各ミップへ別の UAV で書き、main はその範囲をひとつの SRV で読む。現在の計算キューは同じ画像を一回の dispatch に複数指定すると拒否するため、ミップ範囲で重複を検証し、状態遷移も対象ミップに限る必要がある。最初の検査では、奇数の幅・高さを持つ画像の各段から値を読み返す。
