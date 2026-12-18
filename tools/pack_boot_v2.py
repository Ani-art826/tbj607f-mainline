#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""按原厂 boot_a 实测布局打 V1+ 的 boot img（header v2，标准 dtb 段）。

布局（见 FACTS.md F-A01 更正、PLAN 1.3）：
  header v2 (1660 B) | pad | kernel(Image, 未压缩) | pad | ramdisk | pad | dtb 段（FDT 首尾相接）| pad
  header.dtb_size = dtb 段总长；header.dtb_addr = 原厂值 0x1f00000
  header 的 addr / os_version / cmdline 默认取自原厂 boot_a.img

用法:
  python pack_boot_v2.py --kernel Image --ramdisk initramfs.cpio.gz \
      --fdt dtb1 [--fdt dtb2 ...] --ref boot_a.img --out boot-v1.img
"""
import argparse
import struct
import sys
from pathlib import Path

PAGE = 4096
FMT = "<8s10I16s512s32s1024sIQIIQ"
FMT_SIZE = struct.calcsize(FMT)
assert FMT_SIZE == 1660, FMT_SIZE
FDT_MAGIC = b"\xd0\x0d\xfe\xed"


def align(n, a=PAGE):
    return (n + a - 1) // a * a


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--ramdisk", required=True)
    ap.add_argument("--fdt", action="append", required=True)
    ap.add_argument("--ref", default=r"./stock/boot_a.img")
    ap.add_argument("--cmdline", help="覆盖 cmdline 全文（默认用 --ref 原文）")
    ap.add_argument("--append-cmdline", default="", help="在原文（或 --cmdline）后追加，空格分隔")
    ap.add_argument("--out", required=True)
    a = ap.parse_args()

    ref = Path(a.ref).read_bytes()
    if ref[:8] != b"ANDROID!":
        sys.exit("ref 不是 boot img")
    (rks, rka, rrs, rra, rss, rsa, rta, rpg, rhv, ros) = struct.unpack_from("<10I", ref, 8)
    if rhv != 2:
        sys.exit(f"ref header_version={rhv}，本脚本按 v2 布局")
    ref_cmd = ref[64:576].split(b"\0")[0]
    ref_extra = ref[608:1632].split(b"\0")[0]
    ref_dtb_addr = struct.unpack_from("<Q", ref, 1652)[0]
    if ref_extra:
        ref_cmd = ref_cmd + b" " + ref_extra

    kernel = Path(a.kernel).read_bytes()
    ramdisk = Path(a.ramdisk).read_bytes()
    if kernel[:2] == b"\x1f\x8b":
        sys.exit("kernel 是 gzip，V1 要求未压缩 Image")

    fdts = []
    for p in a.fdt:
        b = Path(p).read_bytes()
        if b[:4] != FDT_MAGIC:
            sys.exit(f"{p} 不是 FDT")
        ts = struct.unpack_from(">I", b, 4)[0]
        if ts != len(b):
            sys.exit(f"{p} 长度 {len(b)} != FDT totalsize {ts}")
        fdts.append(b)
    dtb = b"".join(fdts)

    cmd = a.cmdline.encode() if a.cmdline else ref_cmd
    if a.append_cmdline:
        cmd = cmd + b" " + a.append_cmdline.encode()
    if len(cmd) > 1536:
        sys.exit("cmdline > 1536 B")

    hdr = struct.pack(
        FMT, b"ANDROID!",
        len(kernel), rka,
        len(ramdisk), rra,
        0, rsa,
        rta, PAGE, 2, ros,
        b"\0" * 16, cmd + b"\0" * (512 - len(cmd)) if len(cmd) <= 512 else cmd[:512],
        b"\0" * 32,
        (cmd[512:] if len(cmd) > 512 else b"") + b"\0" * (1024 - max(0, len(cmd) - 512)),
        0, 0,                  # recovery_dtbo_size / offset
        FMT_SIZE,              # header_size = 1660
        len(dtb),              # dtb_size
        ref_dtb_addr,          # dtb_addr = 原厂 0x1f00000
    )
    assert len(hdr) == 1660

    out = bytearray()
    out += hdr
    out += b"\0" * (align(len(out)) - len(out))
    out += kernel
    out += b"\0" * (align(len(out)) - len(out))
    out += ramdisk
    out += b"\0" * (align(len(out)) - len(out))
    out += dtb
    out += b"\0" * (align(len(out)) - len(out))

    Path(a.out).parent.mkdir(parents=True, exist_ok=True)
    Path(a.out).write_bytes(bytes(out))
    print(f"[pack] {a.out}: {len(out)} B ({len(out)/1048576:.2f} MiB)")
    print(f"  header: hv=2 page={PAGE} header_size={FMT_SIZE} os_version={ros:#x}")
    print(f"  kernel @{PAGE:#x} size={len(kernel)} addr={rka:#x}")
    print(f"  ramdisk @{align(PAGE + align(len(kernel))):#x} size={len(ramdisk)} addr={rra:#x}")
    print(f"  dtb     @{align(PAGE + align(len(kernel)) + align(len(ramdisk))):#x} size={len(dtb)} addr={ref_dtb_addr:#x} count={len(fdts)}")
    print(f"  cmdline({len(cmd)} B): {cmd.decode(errors='replace')}")


if __name__ == "__main__":
    main()
