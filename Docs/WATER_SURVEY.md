# 水のシェーダー: 調べた作り方と、採用したもの

2026-11-30。利用者から「水と陸の間の泡の境界がハッキリしすぎてて違和感がすごい。陸になる時にパッキリ切れてるからだと思う。貼ったやつ以外の水の作り方色々調べて続けて欲しい」「式とかは論文とかもあるだろうから、そういうのも見てみて」という依頼があった。水の材質は [MATERIAL.md](MATERIAL.md) の「組み込みの水」、検査は `AssetSelfTestMaterial.cpp` の `TestWaterShore`。

## 原因（式で分かったこと）

最初の水の泡は、`foamBand = saturate( 1 - 厚み / FoamDepth )`（厚み = 後ろの不透明な物までの長さ）に、ノイズを掛けたものだった。

- 厚みが 0（陸との接触線）で、泡の強さは**最大**になる。
- 不透明度は `max( 水の不透明度, 泡 )`。水の不透明度は接触線で 0 でも、泡が不透明度を押し上げる。
- 水の面は、陸の深度に切られて、接触線でちょうど終わる。
- 泡の光は発光（`Emissive`）で、周りの光に関係なく白く光る。

接触線の上で、泡が全強度のまま、陸の色へ段で切り替わる。これが「パッキリ切れている」の正体。拡大した画像でも、接触線に沿って、明るい泡のかたまりが、鋭く切れていた。

調べた資料も、同じ構造のものが多い。たとえば Godot の水（BanchouBoo の gist）は、水深 0 で泡のしきい値が 0 になり、ノイズのほぼ全域が泡になる。

## 調べた資料と、わかったこと

読めた範囲を書く。要約だけ読んだものは、そう書く。

|資料|読んだ範囲|作り方|採用|
|---|---|---|---|
|[Dupuy & Bruneton 2012](https://liris.cnrs.fr/Documents/Liris-5812.pdf) 白波のリアルタイム描画|本文（全文）|泡の被覆率 `W` は、画素の範囲で平均した誤差関数 `1/2 + 1/2 erf( ... )`（段でなくなめらか）。泡の面は、反射率 0.4 のランバート面（発光ではない）。泡の減衰は、扱っていない（数秒続くと注記）|泡を**拡散の面**にした（発光をやめた）。縁をなめらかにする根拠|
|[Tessendorf 2023](https://jtessen.people.clemson.edu/reports/papers_files/whitecap_fraction.pdf) 白波の現象論|導入・モデル（式 7・8）|白波の濃さ `O` は、生まれる所で 1 にして、それ以外では `O <- O e^(-dt/T)`（半減期で消える）|時間の減衰を、**距離の減衰**へ置き換えた（下）|
|[Tessendorf 2004](https://jtessen.people.clemson.edu/reports/papers_files/coursenotes2004.pdf) 海の水のシミュレーション|分散関係・ヤコビアンの節|浅い水の分散 `w^2 = g k tanh( k D )`。ヤコビアン `J` が 0 以下の所（波が折り重なる所）に、泡・しぶき|未採用（頂点を動かす波が、まだ無い）|
|[Bosboom & Stive, Coastal Dynamics](https://geo.libretexts.org/Bookshelves/Oceanography/Coastal_Dynamics_(Bosboom_and_Stive)/05%3A_Coastal_hydrodynamics/5.02%3A_Wave_transformation/5.2.5%3A_Wave_breaking) 砕波|砕波・浅水化・屈折の節（遡上の節は無い）|砕波の指数 `H_b / h_b` は 0.78（孤立波）〜 0.88（Miche）。浅水化で波高は `h^(-1/4)` に比例。緩い斜面では、沖から広い範囲で崩れ、薄い泡の層が残る|泡の幅は、波の高さに比例して決める目安（未使用。`FoamDepth` で手動）|
|[GPU Gems 1 章: 物理モデルによる水（Finch）](https://developer.nvidia.com/gpugems/gpugems/part-i-natural-effects/chapter-1-effective-water-simulation-physical-models)|本文と、式の画像（式 9〜13。画像を読んだ）|Gerstner 波の位置 `P = ( x + Σ Q_i A_i D_i.x cos(...), y + Σ Q_i A_i D_i.y cos(...), Σ A_i sin(...) )`、接線・従法線・法線（式 10〜12）、分散 `w = sqrt( g 2π / L )`（式 13）。振幅と波長の比を一定に、向きは風向きの周りの範囲、頂点の波は 4 本。頂点の間隔は、いちばん短い波長の半分以下。波長が辺の 4 倍より短い波を弱め、2 倍で消す|**頂点の波**（汎用のノード `TravelingWaves`。6 本、振幅と波長の比は一定、間隔で短い波を消す）。ただし、`Q_i` の正規化（振幅 0 でも横に揺れる）は使わず、`Steepness = 1` を物理の円の軌道にした。法線の式 12（各波の項の和）は、波が複数あると厳密でない（倍精度で 1.4〜31 度ずれた）ので、使わない（動かした面の差分の外積）|
|[Valve: Portal 2 の水（GDC 2011）](https://www.hlportal.de/files/GDC2011_BronwenGrimes_NonstandardTextures.pdf)|泡の節|泡を、法線の揺れで歪ませると、水面に乗って見える。泡は、流れが遅い所・縁に集まり、乱れた所では減る|**泡の位置を、波の法線で歪ませる**（`FoamRipple`）|
|[ameye.dev: 様式化した水](https://ameye.dev/notes/stylized-water-shader)|全文（要約経由）|深度の差から、水深・色・不透明度・交差の泡。視線の角度で水深が変わるので、ワールド空間の深度を勧める。泡のしきい値を深度で変える|水深を、**面に垂直な深さ** `h = d * abs( n . v )` にした|
|[Godot の様式化した水（gist）](https://gist.github.com/BanchouBoo/3a219148b29dbac4747321476c0df501)|コード全文（要約経由）|泡のしきい値 = 水深に比例。縁は `smoothstep( しきい値 ± 0.01 )`（ほぼ段）。接触で 0 に落とす処理は無い|反面教師（原因と同じ構造）|
|[Game Developer: 漫画風の泡](https://www.gamedeveloper.com/programming/how-to-create-a-semi-procedural-cartoon-foam-shader)|全文（要約経由）|岸からの距離 `v` を、正弦波・距離テクスチャのしきい値へ足す（岸ほど泡が太く、沖で細く消える）。縁は、わざと鋭い|縁から離れるほど泡が痩せる形（しきい値を深さでずらす）|
|[80.lv: 岸の形に合わせた水（Unity）](https://80.lv/articles/beautiful-unity-water-shader-affected-by-shoreline-shape-wind)|記事全文（開発者の発言の引用）|境界を 1 つのしきい値で切らず、幅のある帯（濡れた砂 0.45〜0.5、水際 0.49〜0.51、浅瀬 0.5〜0.6、波が出る深さ 0.6〜0.9）に分ける|縁を**幅のある帯**にする考え方|
|[Unity: 自然のシェーダー（2022 LTS）](https://unity.com/blog/engine-platform/nature-shaders-with-shader-graph-in-2022-lts)|水の節|縁は、深度の差を `Emission` へ。反射は、リフレクションプローブか、平面の反射|参考のみ|
|[UE フォーラム: 岸の検出](https://forums.unrealengine.com/t/shore-detection-for-water-surfaces/64505/24)|投稿 24 のみ|深度の方式は「面から地面までの距離」であって、岸ではない（水面に近い砂州を岸と誤認する）。正確な岸には、テクスチャのマスクが要る|限界として記録（下）|
|[Naughty Dog: Uncharted の水（GDC 2012）](https://www.slideshare.net/slideshow/water-technologyofunchartedgdc2012/12977478)|スライド 1〜89 相当|流れの二重位相のスクロール `f1 = frac( T )`, `f2 = frac( T + 0.5 )`・重み `abs( 2 frac( T ) - 1 )`。泡は、波の高さで量を変える|参考のみ（流れの図は未対応）|

## 採用した式（`Water.gxmaterial`）

記号: `d` = `OpaqueThickness`（視線に沿った長さ）、`h = d * abs( n . v )`（水面に垂直な深さ。底の点が、水面から何メートル下か）。

1. **水の縁**: 波打ち際の動き `s(t)` を引いた深さ `h' = h - SwashRange * s(t)`。`s` は 1 周期の放物線 `1 - 4 t ( 1 - t )`（`t = frac( 時刻 / SwashPeriod + 場所のノイズ * SwashSpread )`）。弾道モデルの遡上（汀線が放物線で上がって戻る）の形。場所ごとに位相をずらして、縁を不ぞろいにする。
2. **縁の重み** `w = smoothstep( 0, EdgeSoft, h' )`。水の不透明度と泡に掛ける。接触線（`h' <= 0`）で、水も泡も透明になる。
3. **泡の強さ** `E = w * exp( -h' / FoamDecay ) * ( 深さの範囲 )`。縁から離れるほど、指数で減る（Tessendorf 2023 の半減期の減衰を、距離に置き換えた形）。
4. **泡の穴**: `foam = smoothstep( 0.35, 0.65, E + ( ノイズ - 0.5 ) * FoamRagged ) * w`。強さが弱い所ほど穴だらけ（レース状）。最後に `w` を掛けるので、縁では必ず 0。
5. **泡の面**: 基本色を `FoamColor` へ寄せ、荒さを `FoamRoughness` へ寄せる（発光は使わない）。
6. 泡のノイズの位置は、波の法線の傾きで歪ませる（Valve）。

水の色・不透明度は、これまでどおり、視線に沿った長さ `d` の Beer-Lambert（光が水の中を通る道のりだから）。

## 使っていないもの（理由）

|もの|理由|
|---|---|
|岸線のマスク・距離場（UE フォーラム）|深度の方式の限界（水面に近い砂州を岸と見る）を、避けられる。ただし、形ごとのマスクが要る。「どんな形にも使える」を優先して、深度の方式のまま|
|波頭の泡（ヤコビアン）|頂点の波（`TravelingWaves`）はできた。泡は、横の写像のヤコビアン（`1 - q Σ k A sin`）から作れるが、まだ入れていない|
|泡の時間の履歴（減衰する画像）|前の画面を覚える描画先が要る。代わりに、縁からの距離の指数で近似した|
|屈折（底の見え方のずれ）・コースティクス|描画先の色を読む機能が、まだ無い|
|波長ごとの吸収（赤が先に消える）|Pope & Fry の吸収の表は、数値を取り出せていない。色空間の整理（R7 の最初の仕事）のあとに行う|

## 読めなかったもの

note.com の記事（hayu500ml）は前編で、深度による透明度の入口だけだった（泡・フレネルは無し。後編への URL は無い）。gamedev.net ShaderLab は 403、phuongpham7112 のページは 404、Shen & Meyer 1963（弾道の遡上）の論文は、開いていない（放物線の形は、一般に知られる結果を使っただけ）。Naughty Dog のスライドは、後半（90〜156 枚目）が未読。Valve の SIGGRAPH 2010 のスライド PDF は、泡の記述が少なく、GDC 2011 の資料から読んだ。
