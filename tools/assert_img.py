#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""上机前产物级断言（D3）：读 manifest.json，解包回读镜像逐项核对。

用法:
  python assert_img.py <manifest.json> [--image boot.img] [--config .config] [-q]

退出码: 0=全部 PASS（允许上机）；1=任一 FAIL（禁止上机）；2=用法/读取错误。
--image 缺省取 manifest.image.path；--config 缺省取 manifest.kconfig.path。
"""
import argparse
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import bootimg_lib as L


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("manifest")
    ap.add_argument("--image")
    ap.add_argument("--config")
    ap.add_argument("-q", "--quiet", action="store_true", help="只打印失败项与结论")
    a = ap.parse_args()

    try:
        m = json.loads(Path(a.manifest).read_text(encoding="utf-8"))
    except Exception as e:
        print(f"[assert] 读取 manifest 失败: {e}", file=sys.stderr)
        sys.exit(2)
    image_path = Path(a.image or m["image"]["path"])
    config_path = Path(a.config or m["kconfig"]["path"])
    if not image_path.is_file():
        print(f"[assert] 镜像不存在: {image_path}", file=sys.stderr)
        sys.exit(2)
    if not config_path.is_file():
        print(f"[assert] .config 不存在: {config_path}", file=sys.stderr)
        sys.exit(2)

    data = image_path.read_bytes()
    cfg = L.read_kconfig(config_path)

    print(f"[assert] round={m.get('round')}  image={image_path}")
    print(f"[assert] channel={m.get('channel')}")
    print(f"[assert] prediction={m.get('prediction')}")
    for c in m.get("changes", []):
        print(f"[assert] change: {c}")
    print(f"[assert] config={config_path}")

    checks = L.verify_image(data, m, cfg)
    # 镜像自身哈希：与生成 manifest 时一致（发现 manifest 之后被改写/重打）
    actual_sha = L.sha256_bytes(data)
    checks.append(("镜像 sha256（与 manifest 生成时一致）", actual_sha == m["image"]["sha256"],
                   f"实际={actual_sha[:16]}… 记录={m['image']['sha256'][:16]}…"))

    failed = 0
    for name, ok, detail in checks:
        if a.quiet and ok:
            continue
        print(f"  [{'PASS' if ok else 'FAIL'}] {name}  {detail}".rstrip())
        failed += (not ok)

    total = len(checks)
    if failed:
        print(f"[assert] {failed}/{total} 项 FAIL → 禁止上机")
        sys.exit(1)
    print(f"[assert] {total}/{total} 项全部 PASS → 允许上机")
    sys.exit(0)


if __name__ == "__main__":
    main()
