#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only
"""探测设备是否仍在快速启动（ABL）界面并响应命令。

用法: python fb_probe.py [fastboot.exe路径] [超时秒]
退出码: 0 = ABL 响应（仍在 fastboot）；1 = 无响应（已跳转/挂死）；2 = 用法错误
判据：`fastboot getvar current-slot` 在超时内成功返回且输出含 "current-slot:"。
"""
import subprocess
import sys

DEFAULT_FB = r"D:\tools\platform-tools\fastboot.exe"


def main():
    fb = sys.argv[1] if len(sys.argv) > 1 and sys.argv[1] else DEFAULT_FB
    timeout = float(sys.argv[2]) if len(sys.argv) > 2 else 4.0
    try:
        r = subprocess.run([fb, "getvar", "current-slot"], capture_output=True, timeout=timeout)
    except subprocess.TimeoutExpired:
        print("DEAD timeout")
        sys.exit(1)
    except Exception as e:
        print(f"DEAD {e}")
        sys.exit(2)
    out = (r.stdout + r.stderr).decode("utf-8", "replace")
    if r.returncode == 0 and "current-slot:" in out:
        print("ALIVE " + out.strip().replace("\n", " | ")[:200])
        sys.exit(0)
    print("DEAD " + out.strip().replace("\n", " | ")[:200])
    sys.exit(1)


if __name__ == "__main__":
    main()
