#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""Android boot img (v0-v2) 解析与 D3 产物断言的公共库。纯标准库。

依据（2026-12-15 字节复读，见 FACTS.md F-A01 更正）：
  boot_a.img 原厂头：hdr v2, page_size=4096, header_size=1660,
  recovery_dtbo_size=0 (@1632), dtb_size=2,017,086 (@1648), dtb_addr=0x1f00000 (@1652)
  其后 payload：kernel @0x1000, ramdisk @页对齐, 再后 dtb 区（页对齐）= 6 个首尾相接 FDT。
"""
import bz2
import gzip
import hashlib
import lzma
import struct
from pathlib import Path

BOOT_MAGIC = b"ANDROID!"
FDT_MAGIC = b"\xd0\x0d\xfe\xed"
HEADER_V2_SIZE = 1660

# PLAN 阶段 1 必查 4 项 + 1 项本轮相关项
REQUIRED_KCONFIG = [
    "CONFIG_DRM",
    "CONFIG_DRM_SIMPLEDRM",
    "CONFIG_DRM_MSM",
    "CONFIG_FRAMEBUFFER_CONSOLE",
]
TRACKED_KCONFIG = REQUIRED_KCONFIG + ["CONFIG_DRM_FBDEV_EMULATION"]


def sha256_bytes(b):
    return hashlib.sha256(b).hexdigest()


def sha256_file(p):
    return sha256_bytes(Path(p).read_bytes())


def align_up(n, a):
    return (n + a - 1) // a * a


def parse_boot(data):
    """解析 boot img 头与各段偏移。不合法直接抛 ValueError。"""
    if len(data) < 1660 or data[:8] != BOOT_MAGIC:
        raise ValueError("magic 不是 ANDROID! 或文件过短")
    (ks, ka, rs, ra, ss, sa, ta, pg, hv, osv) = struct.unpack_from("<10I", data, 8)
    if pg == 0 or (pg & (pg - 1)) or pg < 2048:
        raise ValueError(f"page_size 非法: {pg}")
    if hv > 2:
        raise ValueError(f"header_version={hv} 超出本库支持范围 (0-2)")
    h = {
        "kernel_size": ks, "kernel_addr": ka,
        "ramdisk_size": rs, "ramdisk_addr": ra,
        "second_size": ss, "second_addr": sa,
        "tags_addr": ta, "page_size": pg,
        "header_version": hv, "os_version": osv,
        "name": data[48:64].split(b"\0")[0].decode("ascii", "replace"),
        "cmdline": data[64:576].split(b"\0")[0].decode("utf-8", "replace"),
        "extra_cmdline": data[608:1632].split(b"\0")[0].decode("utf-8", "replace"),
    }
    h["full_cmdline"] = h["cmdline"] + ((" " + h["extra_cmdline"]) if h["extra_cmdline"] else "")
    if hv >= 1:
        h["recovery_dtbo_size"] = struct.unpack_from("<I", data, 1632)[0]
        h["recovery_dtbo_offset"] = struct.unpack_from("<Q", data, 1636)[0]
        h["header_size"] = struct.unpack_from("<I", data, 1644)[0]
    else:
        h["recovery_dtbo_size"] = 0
        h["recovery_dtbo_offset"] = 0
        h["header_size"] = 1632
    if hv >= 2:
        h["dtb_size"] = struct.unpack_from("<I", data, 1648)[0]
        h["dtb_addr"] = struct.unpack_from("<Q", data, 1652)[0]
    else:
        h["dtb_size"] = 0
        h["dtb_addr"] = 0

    seg = {}
    off = align_up(h["header_size"], pg)
    seg["kernel"] = {"offset": off, "size": ks}
    off += align_up(ks, pg)
    seg["ramdisk"] = {"offset": off, "size": rs}
    off += align_up(rs, pg)
    seg["second"] = {"offset": off, "size": ss}
    off += align_up(ss, pg)
    if hv >= 1:
        seg["recovery_dtbo"] = {"offset": off, "size": h["recovery_dtbo_size"]}
        off += align_up(h["recovery_dtbo_size"], pg)
    if hv >= 2:
        seg["dtb"] = {"offset": off, "size": h["dtb_size"]}
        off += align_up(h["dtb_size"], pg)
    h["segments"] = seg
    h["payload_end"] = off
    # FDT 扫描起点：v2 的 dtb 段起点；其余情况 = payload 页对齐末尾
    h["fdt_area_offset"] = seg["dtb"]["offset"] if hv >= 2 else off
    return h


def read_segment(data, seg):
    o, s = seg["offset"], seg["size"]
    if o + s > len(data):
        raise ValueError(f"段越界: offset={o:#x} size={s} file={len(data)}")
    return data[o:o + s]


def scan_fdts(data, start):
    """从 start 起扫描首尾相接的 FDT（允许零填充），返回 [{offset,size,sha256}]。
    首个 FDT 之前允许零填充；FDT 链结束后出现的非零数据（如原厂分区尾部的 AVB
    元数据）视为链终止并忽略；截断/非法的 FDT 头直接抛 ValueError。"""
    n = len(data)
    pos = start
    out = []
    while pos < n:
        if data[pos:pos + 4] == FDT_MAGIC:
            if pos + 8 > n:
                raise ValueError(f"FDT@{pos:#x} 头被截断")
            ts = struct.unpack_from(">I", data, pos + 4)[0]
            if ts < 40 or pos + ts > n:
                raise ValueError(f"FDT@{pos:#x} totalsize 非法: {ts} (file={n})")
            out.append({"offset": pos, "size": ts, "sha256": sha256_bytes(data[pos:pos + ts])})
            pos += ts
        else:
            nxt = data.find(FDT_MAGIC, pos)
            if nxt < 0:
                break
            gap = data[pos:nxt]
            if gap.strip(b"\x00"):
                break  # FDT 链终止（后面是 AVB 等其它数据）
            pos = nxt
    return out


def read_kconfig(path):
    vals = {}
    with open(path, "r", encoding="utf-8", errors="replace") as f:
        for line in f:
            line = line.rstrip("\r\n")
            if line.startswith("CONFIG_") and "=" in line:
                k, v = line.split("=", 1)
                vals[k] = v.strip()
            elif line.startswith("# CONFIG_") and line.endswith(" is not set"):
                vals[line[2:-len(" is not set")]] = "n"
    return vals


def kconfig_val(vals, sym):
    """规范化取值：y / m / n（未出现或明确 not set）/ 其它原样字符串。"""
    v = vals.get(sym)
    if v is None:
        return "n"
    return v


def _decompress_ramdisk(b):
    if b[:2] == b"\x1f\x8b":
        return gzip.decompress(b)
    if b[:6] == b"\xfd7zXZ\x00":
        return lzma.decompress(b)
    if b[:3] == b"BZh":
        return bz2.decompress(b)
    if b[:4] == b"\x28\xb5\x2f\xfd":
        try:
            import zstandard  # type: ignore
        except ImportError as e:
            raise ValueError("ramdisk 是 zstd，但本解释器没有 zstandard 模块") from e
        return zstandard.ZstdDecompressor().decompress(b)
    if b[:4] == b"\x04\x22\x4d\x18":
        try:
            import lz4.frame  # type: ignore
        except ImportError as e:
            raise ValueError("ramdisk 是 lz4，但本解释器没有 lz4 模块") from e
        return lz4.frame.decompress(b)
    return b  # 视为未压缩 cpio


def iter_newc(buf):
    """遍历 newc cpio，产出 (name, data, mode)。遇到 TRAILER!!! 停。"""
    i = 0
    n = len(buf)
    while i + 110 <= n:
        if buf[i:i + 6] not in (b"070701", b"070702"):
            break
        hdr = buf[i:i + 110]
        try:
            f = [int(hdr[6 + j * 8:6 + (j + 1) * 8], 16) for j in range(13)]
        except ValueError:
            break
        mode, filesize, namesize = f[1], f[6], f[11]
        name = buf[i + 110:i + 110 + namesize - 1].decode("utf-8", "replace")
        data_off = (i + 110 + namesize + 3) // 4 * 4
        data = buf[data_off:data_off + filesize]
        yield name, data, mode
        i = (data_off + filesize + 3) // 4 * 4
        if name == "TRAILER!!!":
            break


def _norm_name(name):
    while name.startswith("./"):
        name = name[2:]
    return name.lstrip("/")


def ramdisk_init_first_line(ramdisk_bytes):
    """读 ramdisk 内 /init 的首行。文本行原样返回；二进制返回 BIN:<前16字节hex>。"""
    raw = _decompress_ramdisk(ramdisk_bytes)
    for name, dat, mode in iter_newc(raw):
        if _norm_name(name) != "init":
            continue
        if not dat:
            return "EMPTY"
        line = dat.split(b"\n", 1)[0]
        try:
            txt = line.decode("utf-8")
            if all(ch.isprintable() or ch == "\t" for ch in txt):
                return txt.rstrip("\r")
        except UnicodeDecodeError:
            pass
        return "BIN:" + dat[:16].hex()
    raise ValueError("ramdisk 内未找到 /init")


def verify_image(data, manifest, kconfig_vals):
    """按 manifest 的期望逐项断言。返回 [(check_name, ok, detail)]。"""
    checks = []

    def add(name, ok, detail=""):
        checks.append((name, bool(ok), detail))

    try:
        h = parse_boot(data)
    except ValueError as e:
        add("header 可解析", False, str(e))
        return checks
    add("header magic", data[:8] == BOOT_MAGIC, repr(data[:8]))

    exp = manifest["layout"]
    keymap = [
        ("header_version", exp["header_version"]),
        ("page_size", exp["page_size"]),
        ("header_size", exp["header_size"]),
        ("kernel_addr", exp["kernel_addr"]),
        ("kernel_size", exp["kernel_size"]),
        ("ramdisk_addr", exp["ramdisk_addr"]),
        ("ramdisk_size", exp["ramdisk_size"]),
        ("second_size", exp["second_size"]),
        ("tags_addr", exp["tags_addr"]),
        ("os_version", exp["os_version"]),
        ("recovery_dtbo_size", exp["recovery_dtbo_size"]),
        ("dtb_size", exp["dtb_size"]),
        ("dtb_addr", exp["dtb_addr"]),
    ]
    for k, v in keymap:
        hv = h.get(k)
        fmt = (lambda x: hex(x)) if "addr" in k else (lambda x: str(x))
        add(f"header.{k}", hv == v, f"实际={fmt(hv)} 期望={fmt(v)}")

    # kernel
    try:
        seg = h["segments"]["kernel"]
        kb = read_segment(data, seg)
    except ValueError as e:
        add("kernel 段可读", False, str(e))
        kb = b""
    if kb or h["kernel_size"] == 0:
        add("kernel.size", len(kb) == manifest["kernel"]["size"],
            f"实际={len(kb)} 期望={manifest['kernel']['size']}")
        add("kernel.sha256", sha256_bytes(kb) == manifest["kernel"]["sha256"],
            f"实际={sha256_bytes(kb)[:16]}… 期望={manifest['kernel']['sha256'][:16]}…")
    else:
        add("kernel.sha256", False, "段不可读")

    # ramdisk
    try:
        seg = h["segments"]["ramdisk"]
        rb = read_segment(data, seg)
    except ValueError as e:
        add("ramdisk 段可读", False, str(e))
        rb = b""
    add("ramdisk.size", len(rb) == manifest["ramdisk"]["size"],
        f"实际={len(rb)} 期望={manifest['ramdisk']['size']}")
    add("ramdisk.sha256", sha256_bytes(rb) == manifest["ramdisk"]["sha256"],
        f"实际={sha256_bytes(rb)[:16]}… 期望={manifest['ramdisk']['sha256'][:16]}…")
    if rb or manifest["ramdisk"]["size"] == 0:
        try:
            line = ramdisk_init_first_line(rb)
            add("ramdisk./init 首行", line == manifest["ramdisk"]["init_first_line"],
                f"实际={line!r} 期望={manifest['ramdisk']['init_first_line']!r}")
        except ValueError as e:
            add("ramdisk./init 首行", False, f"解析失败: {e}")
    else:
        add("ramdisk./init 首行", False, "ramdisk 段不可读")

    # cmdline
    add("cmdline 全文", h["full_cmdline"] == manifest["cmdline"]["full"],
        f"实际={h['full_cmdline'][:60]!r}… 期望={manifest['cmdline']['full'][:60]!r}…")

    # FDT 区：hdr v2 且 dtb_size>0 时，dtb 段就是 [dtb_offset, dtb_offset+dtb_size)
    try:
        if h["dtb_size"] > 0:
            doff = h["segments"]["dtb"]["offset"]
            if doff + h["dtb_size"] > len(data):
                raise ValueError(f"dtb 段越界: {doff:#x}+{h['dtb_size']} > {len(data)}")
            fdts = scan_fdts(data[doff:doff + h["dtb_size"]], 0)
        else:
            fdts = scan_fdts(data, h["fdt_area_offset"])
        exp_fdts = manifest["fdts"]
        sizes = [f["size"] for f in fdts]
        add("尾部 FDT 数量", len(fdts) == exp_fdts["count"],
            f"实际={len(fdts)} 期望={exp_fdts['count']}")
        add("尾部 FDT 各自大小", sizes == exp_fdts["sizes"],
            f"实际={sizes} 期望={exp_fdts['sizes']}")
        add("尾部 FDT sha256", [f["sha256"] for f in fdts] == exp_fdts["sha256"],
            "逐块比对" + ("一致" if [f["sha256"] for f in fdts] == exp_fdts["sha256"] else "不一致"))
        if h["dtb_size"] > 0:
            add("dtb_size == FDT 大小之和", sum(sizes) == h["dtb_size"],
                f"sum={sum(sizes)} dtb_size={h['dtb_size']}")
    except ValueError as e:
        add("FDT 区结构", False, str(e))

    # Kconfig
    if kconfig_vals is None:
        add("kconfig 可读", False, "未提供可读的 .config")
    else:
        exp_vals = manifest["kconfig"]["values"]
        for sym in REQUIRED_KCONFIG:
            act = kconfig_val(kconfig_vals, sym)
            add(f"kconfig {sym}", act == exp_vals[sym], f"实际={act} 期望={exp_vals[sym]}")
        for sym in TRACKED_KCONFIG:
            if sym in REQUIRED_KCONFIG:
                continue
            act = kconfig_val(kconfig_vals, sym)
            add(f"kconfig {sym}", act == exp_vals[sym], f"实际={act} 期望={exp_vals[sym]}")

    # 文件体量
    add("镜像长度 >= payload 页对齐末尾", len(data) >= h["payload_end"],
        f"len={len(data)} payload_end={h['payload_end']:#x}")
    return checks
