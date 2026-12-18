#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""解析 dtbo_a.img 的 dt_table，统计每个 overlay 条目 __fixups__ 里的符号；输出并集。

FDT 最小解析：只为从根节点下找 "__fixups__" 子节点并列出其属性名（= 符号名）。
用法: python dtbo_symbols.py [dtbo.img] [--json out.json]
"""
import json
import struct
import sys
from pathlib import Path

DTBO_MAGIC = 0xD7B7AB1E
FDT_MAGIC = 0xD00DFEED
FDT_BEGIN_NODE, FDT_END_NODE, FDT_PROP, FDT_NOP, FDT_END = 1, 2, 3, 4, 9


def cstr(buf, off):
    end = buf.index(b"\x00", off)
    return buf[off:end].decode("utf-8", "replace")


def parse_fdt(buf):
    magic, totalsize, off_struct, off_strings, off_rsv, ver, lastc, cpu, sz_str, sz_struct = \
        struct.unpack_from(">10I", buf, 0)
    if magic != FDT_MAGIC:
        raise ValueError("not FDT")
    strings = buf[off_strings:off_strings + sz_str]
    pos = off_struct
    end = off_struct + sz_struct
    path = []
    fixups = None
    while pos < end:
        tok = struct.unpack_from(">I", buf, pos)[0]
        pos += 4
        if tok == FDT_BEGIN_NODE:
            nul = buf.index(b"\x00", pos)
            name = buf[pos:nul].decode("utf-8", "replace")
            pos = (nul + 4) & ~3
            path.append(name)
        elif tok == FDT_END_NODE:
            path.pop()
        elif tok == FDT_PROP:
            plen, nameoff = struct.unpack_from(">II", buf, pos)
            pos += 8
            pname = cstr(strings, nameoff)
            if len(path) == 2 and path[0] == "" and path[1] == "__fixups__":
                if fixups is None:
                    fixups = []
                fixups.append(pname)
            pos = (pos + plen + 3) & ~3
        elif tok == FDT_NOP:
            continue
        elif tok == FDT_END:
            break
        else:
            raise ValueError(f"bad token {tok} at {pos}")
    return fixups or []


def main():
    img = Path(sys.argv[1] if len(sys.argv) > 1 and not sys.argv[1].startswith("--")
               else r"./stock/dtbo_a.img").read_bytes()
    magic, total, hsz, esz, cnt, eoff, psz, ver = struct.unpack_from(">8I", img, 0)
    if magic != DTBO_MAGIC:
        sys.exit("dtbo magic 不符")
    union = []
    per = []
    for i in range(cnt):
        sz, off, idv, rev = struct.unpack_from(">4I", img, eoff + i * esz)
        syms = parse_fdt(img[off:off + sz])
        per.append(syms)
        for s in syms:
            if s not in union:
                union.append(s)
    print(f"entries={cnt}  union_symbols={len(union)}  per_entry={[len(x) for x in per]}")
    bad = [s for s in union if not all(c.isalnum() or c in "_,.-" for c in s)]
    print("non-property-name-safe:", bad[:20])
    if "--json" in sys.argv:
        out = sys.argv[sys.argv.index("--json") + 1]
        Path(out).write_text(json.dumps({"entry_count": cnt, "per_entry": per, "union": union},
                                        ensure_ascii=False, indent=1), encoding="utf-8")
        print("wrote", out)


if __name__ == "__main__":
    main()
