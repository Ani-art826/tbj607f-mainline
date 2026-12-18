#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Linux -> Android 切换（在 Linux rootfs 里以 root 运行）
# 把原厂/Magisk boot_a 镜像写回 LUN4 #12 (boot_a)，然后 reboot -f 回 Android。
# 依据：work/PLAN-20261218-ufs-boot.md Phase 4。镜像已放 /boot/android-boot_a.img（96 MiB, sha 19d8f56d…88b3）
# 2026-12-18: LUN4 的 sdX 字母可能为 sde 或 sdf → 先按 by-partlabel，其次 sysfs LUN4，绝不写死 sde12。
set -e
IMG=/boot/android-boot_a.img
EXPECT=19d8f56d5918d30f9d44545e4129a96862375ff0e4d9702738b5f8c5f24d88b3
DST=/dev/disk/by-partlabel/boot_a
if [ ! -b "$DST" ]; then
  L4=$(ls /sys/class/scsi_device/0:0:0:4/device/block 2>/dev/null | head -n1)
  DST=/dev/${L4}12
fi
[ -f "$IMG" ] || { echo "missing $IMG"; exit 1; }
[ -b "$DST" ] || { echo "missing boot_a block device"; exit 1; }
GOT=$(sha256sum "$IMG" | cut -d' ' -f1)
[ "$GOT" = "$EXPECT" ] || { echo "sha mismatch: $GOT"; exit 1; }
echo "writing android boot_a ($GOT) -> $DST"
dd if="$IMG" of="$DST" bs=4096 conv=fsync
sync
echo "done; rebooting to Android"
reboot -f
