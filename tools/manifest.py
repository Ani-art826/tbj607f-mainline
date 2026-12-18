#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""生成一轮实验的 manifest.json（D1 变量 diff + D2 预测 + D3 期望值）。

用法示例:
  python manifest.py --round V1-01 \
    --image out/boot-v1-01.img \
    --kernel out/Image --ramdisk out/initramfs-v1.cpio.gz --fdt out/dtb-v1.dtb \
    --config out/.config --base-config work/k619-baseline.config \
    --ref ./stock/boot_a.img \
    --change "CONFIG_DRM: n -> y" \
    --change "DTS: 新增 chosen/framebuffer0 simple-framebuffer 1200x2000@0xa0000000" \
    --prediction "若屏上出现≥1行内核 printk 文本→执行，通道成立；若花屏无字→不确定；若全黑数秒回 fastboot→未执行/极早死亡，进 P0；若 Load Error→镜像结构被拒" \
    --out manifests/V1-01.json

期望值全部从**源产物**计算（Image / ramdisk / DTB / .config / 参考 boot_a），
不取自被检镜像；随后回读 --image 跑同一套断言（D3），失败则 exit 1（禁止上机）。
"""
import argparse
import datetime
import json
import os
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bootimg_lib as L


def die(msg, code=2):
    print(f"[manifest] ERROR: {msg}", file=sys.stderr)
    sys.exit(code)


def parse_args():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--round", required=True, help="轮次 ID，如 V1-01")
    ap.add_argument("--image", required=True, help="打包后的 boot img")
    ap.add_argument("--kernel", required=True, help="未压缩 Image")
    ap.add_argument("--ramdisk", required=True, help="initramfs（cpio[.gz]）")
    ap.add_argument("--fdt", action="append", required=True, help="自建 DTB，可重复（追加顺序）")
    ap.add_argument("--config", required=True, help="本轮生效的 .config")
    ap.add_argument("--base-config", help="基线 .config（用于自动算字段级 diff）")
    ap.add_argument("--ref", default=r"./stock/boot_a.img",
                    help="原厂 boot_a.img（取 addr/tags/os_version/cmdline 基线）")
    ap.add_argument("--cmdline", help="期望 cmdline 全文（默认=参考镜像原文）")
    ap.add_argument("--append-cmdline", default="", help="与 pack_boot_v2.py 对应：在原文后追加")
    ap.add_argument("--dtb-addr", help="头部 dtb_addr，如 0x1f00000（默认=参考镜像值）")
    ap.add_argument("--channel", default="fbcon (simple-framebuffer + simpledrm)")
    ap.add_argument("--change", action="append", default=[], help="本轮改动（字段级），可重复")
    ap.add_argument("--prediction", required=True, help="D2 预测（若/则/否则）")
    ap.add_argument("--out", required=True, help="输出 manifest.json")
    return ap.parse_args()


def main():
    a = parse_args()
    for p in (a.image, a.kernel, a.ramdisk, a.config, a.ref, *a.fdt):
        if not Path(p).is_file():
            die(f"文件不存在: {p}")
    if a.base_config and not Path(a.base_config).is_file():
        die(f"文件不存在: {a.base_config}")

    ref = Path(a.ref).read_bytes()
    refh = L.parse_boot(ref)
    if refh["header_version"] != 2:
        die(f"参考镜像不是 hdr v2 (hv={refh['header_version']})")

    kernel = Path(a.kernel).read_bytes()
    if kernel[:2] == b"\x1f\x8b":
        die("--kernel 应是未压缩 Image（ABL 按未压缩装载），收到 gzip 数据")
    ramdisk = Path(a.ramdisk).read_bytes()
    init_line = L.ramdisk_init_first_line(ramdisk)

    fdts = []
    for p in a.fdt:
        b = Path(p).read_bytes()
        if b[:4] != L.FDT_MAGIC:
            die(f"{p} 不是 FDT（magic={b[:4].hex()}）")
        import struct as _s
        ts = _s.unpack_from(">I", b, 4)[0]
        if ts != len(b):
            die(f"{p} 长度 {len(b)} != FDT totalsize {ts}")
        fdts.append({"file": Path(p).name, "size": len(b), "sha256": L.sha256_bytes(b)})

    cur_cfg = L.read_kconfig(a.config)
    kc_vals = {sym: L.kconfig_val(cur_cfg, sym) for sym in L.TRACKED_KCONFIG}
    changes = []
    if a.base_config:
        base_cfg = L.read_kconfig(a.base_config)
        for sym in L.TRACKED_KCONFIG:
            before, after = L.kconfig_val(base_cfg, sym), kc_vals[sym]
            if before != after:
                changes.append(f"kconfig {sym}: {before} -> {after}")
    changes.extend(a.change)

    dtb_addr = int(a.dtb_addr, 0) if a.dtb_addr else refh["dtb_addr"]
    full_cmd = a.cmdline if a.cmdline is not None else refh["full_cmdline"]
    if a.append_cmdline:
        full_cmd = full_cmd + " " + a.append_cmdline
    if len(full_cmd.encode()) > 1536:
        die("cmdline 超过 1536 字节")

    image_bytes = Path(a.image).read_bytes()
    manifest = {
        "schema": 1,
        "round": a.round,
        "created": datetime.datetime.now().astimezone().isoformat(timespec="seconds"),
        "channel": a.channel,
        "prediction": a.prediction,
        "changes": changes,
        "layout": {
            "header_version": 2,
            "page_size": 4096,
            "header_size": L.HEADER_V2_SIZE,
            "kernel_addr": refh["kernel_addr"],
            "kernel_size": len(kernel),
            "ramdisk_addr": refh["ramdisk_addr"],
            "ramdisk_size": len(ramdisk),
            "second_size": 0,
            "tags_addr": refh["tags_addr"],
            "os_version": refh["os_version"],
            "recovery_dtbo_size": 0,
            "recovery_dtbo_offset": 0,
            "dtb_size": sum(f["size"] for f in fdts),
            "dtb_addr": dtb_addr,
        },
        "kernel": {"file": Path(a.kernel).name, "size": len(kernel), "sha256": L.sha256_bytes(kernel)},
        "ramdisk": {
            "file": Path(a.ramdisk).name, "size": len(ramdisk), "sha256": L.sha256_bytes(ramdisk),
            "init_first_line": init_line,
        },
        "cmdline": {
            "full": full_cmd,
            "sha256": L.sha256_bytes(full_cmd.encode()),
            "source": "arg" if a.cmdline is not None else f"ref:{Path(a.ref).name}",
        },
        "fdts": {
            "count": len(fdts),
            "sizes": [f["size"] for f in fdts],
            "sha256": [f["sha256"] for f in fdts],
            "files": [f["file"] for f in fdts],
        },
        "kconfig": {"path": str(Path(a.config).resolve()), "values": kc_vals},
        "image": {"path": str(Path(a.image).resolve()), "size": len(image_bytes),
                  "sha256": L.sha256_bytes(image_bytes)},
    }

    out_path = Path(a.out)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_text(json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    print(f"[manifest] 写出 {out_path}")
    print(f"  round={a.round}  changes={len(changes)}")
    for c in changes:
        print(f"    - {c}")
    print(f"  kernel {len(kernel)} B sha256={manifest['kernel']['sha256'][:16]}…")
    print(f"  ramdisk {len(ramdisk)} B /init={init_line!r}")
    print(f"  fdts count={len(fdts)} sizes={manifest['fdts']['sizes']} dtb_size={manifest['layout']['dtb_size']} dtb_addr={dtb_addr:#x}")
    print("  kconfig " + " ".join(f"{k}={v}" for k, v in kc_vals.items()))

    # D3 回读断言
    failed = False
    for name, ok, detail in L.verify_image(image_bytes, manifest, cur_cfg):
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}  {detail}".rstrip())
        failed |= not ok
    if failed:
        print("[manifest] D3 回读断言 FAILED → 禁止上机", file=sys.stderr)
        sys.exit(1)
    print("[manifest] D3 回读断言全部通过")


if __name__ == "__main__":
    main()
