#!/system/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Magisk 模块「操作」按钮：把 Linux boot 镜像写入 boot_a 并重启进 Linux
# 部署前必须把 EXPECT 填成 boot-linux.img 的实际 sha256（66,056,192 B；当前 v4-42 镜像。若换镜像须同步改 EXPECT）。
# 只写 boot_a(sde12)；不动 boot_b / dtbo_a / vbmeta。
MODDIR=${0%/*}
IMG="$MODDIR/boot-linux.img"
DST=/dev/block/by-name/boot_a
EXPECT=3b1a9676c34ad6148c42038621b172fbd1cb143ef5c0bce1bee24fb815ada26e

[ -f "$IMG" ] || { echo "missing $IMG"; exit 1; }
[ -b "$DST" ] || { echo "missing $DST"; exit 1; }
GOT=$(sha256sum "$IMG" | cut -d' ' -f1)
[ "$GOT" = "$EXPECT" ] || { echo "sha mismatch: $GOT (expect $EXPECT)"; exit 1; }
echo "boot_a <= $IMG ($GOT); rebooting to Linux"
dd if="$IMG" of="$DST" bs=4096 conv=fsync
sync
reboot
