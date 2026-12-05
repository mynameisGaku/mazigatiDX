# CORE-MATH（正しく丸めた数学関数）

- 元: CORE-MATH（https://core-math.gitlabpages.inria.fr/ 、リポジトリのコミット e2e6db2d、2026-12-04）。ライセンスは MIT（`LICENSE`）。
- 使うところ: `Library/Math/NativeMath.cpp`（`NNativeMath`）。`NMath` の `Sin` / `Cos` / `Tan` / `Asin` / `Acos` / `Atan` / `Atan2` / `Exp` / `Log` / `Log2` / `Log10` / `Pow` / `Cbrt` / `Hypot` が、これを呼ぶ。
- 何がうれしいか: どの関数も、float32 と float64 の両方で、**どんな入力でも、答えが「正確な値を最近接へ丸めたもの」と同じ**（誤差が 0.5 ULP 以下）。標準ライブラリ（CRT）の `sinf` などは、入力の 0.1〜5% で最後の 1 ビットがずれる。

## 元のコードから変えたところ

`Binary32/` と `Binary64/` は、元の C のソースを、MSVC の C++ でコンパイルできるように、**機械的に**書き換えたもの。アルゴリズムと係数の表には触れていない。書き換えは `PortCoreMath.py` が行う（元のリポジトリへ向けて実行すると、同じ結果が作り直せる）。

- GCC / Clang の機能の代わり: `__builtin_fma` / `__builtin_clz` / `__builtin_copysign` などは、`Compat/CoreMathCompat.h`（全ファイルへ強制 include する）が、MSVC の組み込み関数で与える。`unsigned __int128` は、`Compat/CoreMathU128.h` / `CoreMathU128Small.h` の自作の 128 ビット整数。
- `fma`（積和）: `Compat/CoreMathFma.cpp`。FMA3 を持つ CPU はハードウェア命令、持たない CPU は整数だけの正確な実装（2 千万件のランダムな入力で、ハードウェアと全ビット一致を確認済み）。
- `<fenv.h>`: `Compat/CoreMathFenv.h`（SSE の MXCSR を直接読む。atan2 が、例外フラグで下限の桁あふれを見分ける）。`<errno.h>` は使わない。
- 診断の表示（`printf`）と、到達しないはずの異常終了（`exit`）は、何もしない / `__debugbreak()` にしてある（ライブラリは、標準出力にもプロセスの終了にも触れない）。
- **atan2（float64）の最難ケース**: 上流（コミット e2e6db2d）の `atan2/tint.h` は、192 ビットの近似が丸めの境界の 2^-120 以内に入った入力で、診断を出して `exit(1)` する。上流の最難ケースの一覧（`atan2.wc` の 29254 件）のうち 26 件がこれに当たる。ライブラリがプロセスを止めてはいけないので、移植版（`PortCoreMath.py`）は、止めずにその近似を丸める。誤差は 0.5 ulp + 2^-120 ulp 以内。mpmath（400 桁）で確かめた結果、26 件のうち 24 件は正しく丸まり、`0x1.8000000000003p-51,0x1.0000000000003p+0` と `0x1.8000000000003p-52,0x1.0000000000003p-1` の 2 件だけは、正しい丸めより 1 ulp 小さい（絶対値が 1 ulp 小さい値になる）。どちらも、上流が「151 ビットが同じ」と書いている作為的な入力。上流が修正したら取り込む（上流へは未報告）。
- C99 の書き方で C++ が受け付けないもの: 無名構造体のメンバーを指定した初期化子（位置で書く形へ）、初期化つきの宣言を `goto` が飛び越す箇所（宣言を関数の頭へ）、`0.0 / 0.0` などの定数（NaN / 無限大のビット列へ）。

## ビルドの設定

`Build/CoreMath.targets` が、`VendorModules/CoreMath` のソースだけに、次の設定を足す。

- 浮動小数点は **`/fp:strict`**（コードは、2 数の和の誤差を取り出すなど、式の順序と丸めに頼っている。最適化で組み替えられると壊れる）。
- 強制 include `Compat/CoreMathCompat.h`、言語標準は C++20（`.r = ...` のような指定初期化子のため）、警告なし、Debug でも最適化あり（Debug の遅さを避ける）。

## 試験

試験は別のリポジトリ（`framework-selftests`）にある。基準の値は、mpmath（任意精度）が出した、正しく丸めた値（float32 は各関数 2 万件、float64 は各関数 6 千件）。float32 / float64 とも、全関数で 1 件も違わないことを確かめた。
