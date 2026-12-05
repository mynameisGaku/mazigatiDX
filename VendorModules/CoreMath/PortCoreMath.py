"""CORE-MATH（GCC / Clang 向けの C）を、MSVC の C++ で動くソースへ移植して、VendorModules/CoreMath の Binary32 / Binary64 に書き出す。

使い方:  python port_core_math.py <CORE-MATH のリポジトリ> <VendorModules/CoreMath のフォルダー>
Compat（手書きの互換ヘッダーと積和）と LICENSE は、そのまま残す。元のコードの変更は、機械的な置き換えだけ（アルゴリズムと係数の表には触れない）。
"""
import os
import re
import shutil
import sys

CM_ROOT = sys.argv[1]
OUT = sys.argv[2]

NL = chr(10)
FUNCS = ["sin", "cos", "tan", "asin", "acos", "atan", "atan2", "exp", "log", "log2", "log10", "pow", "cbrt", "hypot"]

NAN_F = "cm_compat::ToFloat( 0x7FC00000u )"
INF_F = "cm_compat::ToFloat( 0x7F800000u )"
NAN_D = "cm_compat::ToDouble( 0x7FF8000000000000ull )"
INF_D = "cm_compat::ToDouble( 0x7FF0000000000000ull )"

BANNER = (
    "// This file is derived from CORE-MATH (https://core-math.gitlabpages.inria.fr/, MIT license, see ../LICENSE)." + NL
    + "// It is changed only mechanically so that MSVC can compile it as C++ (see BUILD_NOTES.md); the algorithms and tables are untouched." + NL
)

U128_BLOCK = re.compile(r"#if \(defined\(__clang__\).*?" + NL + r"#endif" + NL, re.S)


def split_top(text):
    parts, depth, cur = [], 0, ""
    for ch in text:
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
        if ch == "," and depth == 0:
            parts.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        parts.append(cur)
    return parts


ORDERS = {
    ("hi", "lo", "ex", "sgn"): ["lo", "hi", "ex", "sgn"],
    ("hh", "hl", "lh", "ll", "ex", "sgn"): ["ll", "lh", "hl", "hh", "ex", "sgn"],
    ("h", "m", "l", "ex", "sgn"): ["m", "h", "l", "ex", "sgn"],
}
# 共用体になっているファイルだけを組み替える（log / log10 の dint64_t は、普通の構造体）
UNION_FILES = ["tan/tan.cpp", "pow/dint.h", "pow/pow.cpp", "pow/qint.h", "atan2/atan2.cpp", "atan2/tint.h"]
FIX = re.compile(r"\{\s*(\.\w+\s*=[^{}]*?)\}", re.S)


def rewrite_inits(text):
    def repl(m):
        items = [p.strip() for p in split_top(m.group(1))]
        pairs = {}
        for it in items:
            mm = re.match(r"\.(\w+)\s*=\s*(.*)$", it, re.S)
            if not mm:
                return m.group(0)
            pairs[mm.group(1)] = mm.group(2).strip()
        key = tuple(re.findall(r"\.(\w+)\s*=", m.group(1)))
        for names, order in ORDERS.items():
            if set(names) == set(key):
                return "{ { " + ", ".join(pairs[n] for n in order) + " } }"
        return m.group(0)

    return FIX.sub(repl, text)


def swap_structs(text):
    pat = re.compile(r"(  struct \{" + NL + r"    u128 r[l]?;.*?" + NL + r"  \};" + NL + r")((?:  /\*.*?\*/" + NL + r")?)(  struct \{.*?" + NL + r"  \};" + NL + r")", re.S)
    return pat.sub(lambda m: m.group(3) + m.group(2) + m.group(1), text)


def rewrite_uint128(text):
    pat = re.compile(r"\{\s*\.h\s*=\s*([^,{}]+?),\s*\.l\s*=\s*([^,{}]+?)\s*\}")
    return pat.sub(lambda m: "{ .r = u128( " + m.group(1) + ", " + m.group(2) + ", 0 ) }", text)


def common(text, small_u128):
    # 標準ライブラリの <fenv.h> / <errno.h> / <x86intrin.h> は使わない
    text = re.sub(r"#include <fenv\.h>[^\n]*", '#include "CoreMathFenv.h"', text)
    text = re.sub(r"#include <errno\.h>[^\n]*\n", "", text)
    text = re.sub(r"#include <x86intrin\.h>[^\n]*", "#include <immintrin.h>", text)
    text = U128_BLOCK.sub('#include "' + ("CoreMathU128Small.h" if small_u128 else "CoreMathU128.h") + '"' + NL, text)
    text = text.replace('"u128.h"', '"CoreMathU128Small.h"').replace('"u128full.h"', '"CoreMathU128.h"')
    return text


def port32(name):
    src = os.path.join(CM_ROOT, "src", "binary32", name, name + "f.c")
    text = open(src, encoding="utf-8").read()
    text = common(text, True)
    text = text.replace("-1.0f/0.0f", "-" + INF_F).replace("1.0f/0.0f", INF_F).replace("0.0f/0.0f", NAN_F)
    text = text.replace("0x1p127f * 0x1p127f", INF_F).replace("0x1p127f*0x1p127f", INF_F)
    return text


def port64_file(name, fn, text):
    rel = name + "/" + fn
    text = common(text, False)
    text = text.replace("-1.0/0.0", "-" + INF_D).replace("1.0/0.0", INF_D).replace("0.0/0.0", NAN_D)
    text = text.replace("-1.0f/0.0f", "-" + INF_F).replace("1.0f/0.0f", INF_F).replace("0.0f/0.0f", NAN_F)
    text = text.replace("0./0.", NAN_D).replace("-1.0 / 0.0", "-" + INF_D).replace("1.0 / 0.0", INF_D).replace("0.0 / 0.0", NAN_D)
    text = text.replace("-1.0 / -0.0", INF_D).replace("1.0 / -0.0", "-" + INF_D)
    text = text.replace("m2 += lm2 >> -ls;", "m2 += (uint64_t)( lm2 >> -ls );")
    text = text.replace("(k < 128) ? B >> k : 0", "(k < 128) ? B >> k : u128( 0ull )").replace("(k < 256) ? bh >> (k - 128) : 0", "(k < 256) ? bh >> (k - 128) : u128( 0ull )")
    text = text.replace("(k >= 128) ? 0 : bh >> k", "(k >= 128) ? u128( 0ull ) : bh >> k")
    text = text.replace('"PRIx64', '" PRIx64').replace('"PRId64', '" PRId64').replace('"PRIu64', '" PRIu64')
    if rel in UNION_FILES:
        text = swap_structs(text)
        text = rewrite_inits(text)
    text = rewrite_uint128(text)
    if rel == "atan2/atan2.cpp":
        text = text.replace('#include "CoreMathFenv.h"', '#include "CoreMathFenv.h"' + NL + "#pragma fenv_access(on)")
        text = text.replace("  fenv_t env;" + NL + "  feholdexcept(&env);", "  fenv_t env;" + NL + "  double corr; int inv; int sz; uint64_t err;" + NL + "  feholdexcept(&env);", 1)
        text = text.replace("double corr = __builtin_fma", "corr = __builtin_fma").replace("int inv = __builtin_fabs", "inv = __builtin_fabs").replace("int sz = z->sgn;", "sz = z->sgn;").replace("uint64_t err = 662;", "err = 662;")
    if rel == "atan2/tint.h":
        # 上流は、192 ビットの近似が丸めの境界（倍精度の値・中点）の 2^-120 以内に入った入力で、診断を出して exit(1) する（上流の atan2.wc の 29254 件のうち 26 件）。
        # ライブラリがプロセスを止めてはいけないので、止めずに、その近似を丸める（誤差は 0.5 ulp + 2^-120 ulp 以内）。丸めの結果が 1 ulp 違うのは、26 件のうち 2 件
        # （0x1.8000000000003p-51,0x1.0000000000003p+0 と 0x1.8000000000003p-52,0x1.0000000000003p-1）だけだと、mpmath で確かめた（BUILD_NOTES.md）。
        start = text.index('      printf ("Unexpected worst-case found')
        end = text.index("exit (1);", start) + len("exit (1);")
        text = text[:start] + "      // 上流はここで診断を出して終了する。移植版は、近似を丸めて続ける（BUILD_NOTES.md の「atan2 の最難ケース」）。" + text[end:]
    if rel == "pow/pow.h":
        text = text.replace("f64_u v = {.u = hi};", "f64_u v; v.u = hi;")
    if rel == "pow/pow.cpp":
        text = text.replace("  uint64_t t = n << F;" + NL + "  int64_t k = 1;", "  t = n << F;" + NL + "  k = 1;")
        text = text.replace("  int64_t G = E * (n << F);", "  G = E * (n << F);")
        text = text.replace("  uint64_t n;" + NL + "  int64_t F;" + NL + "  extract (&F, &n, y);", "  uint64_t n;" + NL + "  int64_t F;" + NL + "  uint64_t t; int64_t k; int64_t G;" + NL + "  extract (&F, &n, y);", 1)
    return text


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    # BOM つき UTF-8（MSBuild は、BOM のないファイルを、現在のコードページ（日本語は 932）で読む。コメントの日本語・非 ASCII 文字を読み違えないため）
    with open(path, "w", encoding="utf-8-sig", newline=NL) as f:
        f.write(text)


for sub in ("Binary32", "Binary64"):
    if os.path.isdir(os.path.join(OUT, sub)):
        shutil.rmtree(os.path.join(OUT, sub))

for name in FUNCS:
    write(os.path.join(OUT, "Binary32", name + "f.cpp"), BANNER + port32(name))
    d = os.path.join(CM_ROOT, "src", "binary64", name)
    for fn in sorted(os.listdir(d)):
        if fn.endswith(".h") or fn == name + ".c":
            text = open(os.path.join(d, fn), encoding="utf-8", errors="replace").read()
            out_name = (fn[:-2] + ".cpp") if fn.endswith(".c") else fn
            write(os.path.join(OUT, "Binary64", name, out_name), BANNER + port64_file(name, out_name, text))
print("ok")
