#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Android(root) 手动测试版：把 boot-linux.img 写进 boot_a 并重启进 Linux（不等 Magisk 模块）
# 用法：adb push work/boot/boot-linux.img /data/local/tmp/ ; adb shell su -c "sh /data/local/tmp/switch-linux.sh"
IMG=${1:-/data/local/tmp/boot-linux.img}
DST=/dev/block/by-name/boot_a
EXPECT=3b1a9676c34ad6148c42038621b172fbd1cb143ef5c0bce1bee24fb815ada26e

[ -f "$IMG" ] || { echo "missing $IMG"; exit 1; }
[ -b "$DST" ] || { echo "missing $DST"; exit 1; }
GOT=$(sha256sum "$IMG" | cut -d' ' -f1)
[ "$GOT" = "$EXPECT" ] || { echo "sha mismatch: $GOT (expect $EXPECT)"; exit 1; }
dd if="$IMG" of="$DST" bs=4096 conv=fsync
sync
reboot
