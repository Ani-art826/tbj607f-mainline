#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""给自建最小板级 DTS 附加 __dtbo_dummies + __symbols__，让它能通过 ABL 的 dtbo overlay 合并。

原理：ABL 用 libufdt 把 dtbo_a 各条目的 overlay 合并到 boot.img 的基底 DTB；
overlay 的 fragment target / phandle 引用都写成 <0xffffffff> 占位，靠 overlay 的 __fixups__
里的符号名到**基底 DTB 根节点的 __symbols__** 查路径→phandle。
自建 DTS 没有这些符号 → 合并失败（F-P06）。
这里为所有外部符号建假节点 + 显式 __symbols__，overlay 的改动全部落在 /__dtbo_dummies 下，
真实节点（chosen/framebuffer0、memory、cpus/psci/gic/timer、后续 mainline 外设节点）不受影响。

用法:
  python mk_hybrid_dts.py --base work/dts/sm7225-lenovo-tb-j607f-v1-02.dts \
      --symbols work/dtbo-symbols.json --out work/dts/sm7225-lenovo-tb-j607f-hybrid.dts
"""
import argparse
import json
import re
from pathlib import Path


def find_root_close(src: str) -> int:
    """返回顶层根节点 `/ { ... }` 的闭合 `}` 下标（插入点：插在该 `}` 之前）。

    扫描时跳过 // 与 /* */ 注释、双引号字符串；只认深度 0 处由 `/` 引出的 `{` 块
    （`&label { ... };`、`&{/path} { ... };` 这类覆盖块在根节点之前出现不算）。
    """
    i, n = 0, len(src)
    depth = 0
    is_root = False
    while i < n:
        c = src[i]
        if c == "/" and i + 1 < n and src[i + 1] == "/":
            j = src.find("\n", i)
            i = n if j < 0 else j + 1
            continue
        if c == "/" and i + 1 < n and src[i + 1] == "*":
            j = src.find("*/", i + 2)
            if j < 0:
                raise SystemExit("注释未闭合")
            i = j + 2
            continue
        if c == '"':
            j = i + 1
            while j < n and src[j] != '"':
                j += 2 if src[j] == "\\" else 1
            i = j + 1
            continue
        if c == "/" and depth == 0:
            k = i + 1
            while k < n and src[k] in " \t\r\n":
                k += 1
            if k < n and src[k] == "{":
                depth = 1
                is_root = True
                i = k + 1
                continue
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0 and is_root:
                return i
        i += 1
    raise SystemExit("找不到根节点 / { ... }; 的闭合 }")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--base", required=True)
    ap.add_argument("--symbols", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    base = Path(a.base).read_text(encoding="utf-8")
    if "__dtbo_dummies" in base or "\n\t__symbols__ {" in base:
        raise SystemExit("base dts 已含 __dtbo_dummies/__symbols__，不要重复生成")
    syms = json.loads(Path(a.symbols).read_text(encoding="utf-8"))["union"]
    bad = [s for s in syms if not re.fullmatch(r"[A-Za-z0-9_,.+\-]+", s)]
    if bad:
        raise SystemExit(f"符号名含非法字符: {bad[:10]}")

    lines = ["", "\t/* ---- 自动生成：ABL dtbo overlay 合并用的假目标节点与符号表 ---- */",
             "\t__dtbo_dummies {", "\t\t#address-cells = <0x02>;", "\t\t#size-cells = <0x02>;"]
    for i, _ in enumerate(syms):
        lines.append(f"\t\td{i:x} {{ phandle = <0x{0x1000 + i:x}>; }};")
    lines.append("\t};")
    lines.append("")
    lines.append("\t__symbols__ {")
    for i, s in enumerate(syms):
        lines.append(f'\t\t{s} = "/__dtbo_dummies/d{i:x}";')
    lines.append("\t};")

    # 找到顶层根节点 `/ {` 的闭合 `};`（按花括号深度扫描，跳过注释与字符串）——
    # 不能简单找最后一个 "\n};\n"：基底 DTS 末尾常有 `&label { ... };` 覆盖块（2026-12-15 踩过）
    idx = find_root_close(base)
    out = base[:idx] + "\n".join(lines) + "\n" + base[idx:]
    Path(a.out).write_text(out, encoding="utf-8")
    print(f"wrote {a.out}: +{len(syms)} dummy nodes / __symbols__ entries")


if __name__ == "__main__":
    main()
