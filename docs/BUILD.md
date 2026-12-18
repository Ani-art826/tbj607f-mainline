# 构建与打包指南

本指南给出可复现步骤；路径中的 `<...>` 为本地占位，需自行替换。

## 前置

- 上游 `linux-7.3.9` 源码树（干净），aarch64 交叉编译器（`aarch64-linux-gnu-`）。
- `dtc`、`cpio`、`gzip`、`python3`（含 `pyelftools` 可选项）。
- 一份从自己设备导出的原厂 `boot_a.img` / `dtbo_a.img`（**不随本仓库分发**）。

## 1. 内核源码

```sh
K=<path/to/linux-7.3.9>

# 应用自有补丁（0001-0018 为 7.3.9 基线；0099 是 Venus 参考补丁，可能需手工 rebase）
for p in kernel/patches/00[0-1]*.diff; do patch -p1 -d "$K" < "$p"; done

# 三个新驱动（补丁只改 Kconfig/Makefile，源文件在此）
cp -r kernel/drivers/input/touchscreen/himax-hx83102e-spi.c "$K"/drivers/input/touchscreen/
cp kernel/drivers/video/backlight/sgm_bl.c "$K"/drivers/video/backlight/
cp kernel/drivers/regulator/qpnp-lcdb-regulator.c "$K"/drivers/regulator/
```

自定义 Kconfig（须为 `=y`）：

```
CONFIG_TOUCHSCREEN_HIMAX_HX83102E=y
CONFIG_BACKLIGHT_SGM_BL=y
CONFIG_REGULATOR_QPNP_LCDB=y
CONFIG_CHARGER_QCOM_SMB5=y
CONFIG_DRM=y
CONFIG_DRM_MSM=y
CONFIG_DRM_FBDEV_EMULATION=y
CONFIG_FRAMEBUFFER_CONSOLE=y
CONFIG_USB_G_SERIAL=y
CONFIG_U_SERIAL_CONSOLE=y
CONFIG_EXFAT_FS=y
CONFIG_NTFS3_FS=y
CONFIG_NLS_DEFAULT="utf8"
```

编译：`make -C "$K" ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc) Image`

## 2. 设备树

`kernel/dts/sm7225-lenovo-tb-j607f.dts` 是最终板级 DTS。原厂 `dtbo_a` 必须保留，
ABL 会做 overlay fixup，因此基底 DTB 必须带完整 `__symbols__`：

```sh
python3 tools/mk_hybrid_dts.py \
  --base kernel/dts/sm7225-lenovo-tb-j607f.dts \
  --dtbo <path/to/dtbo_a.img> \
  --out out/board-hybrid.dts
dtc -I dts -O dtb -o out/board.dtb out/board-hybrid.dts
```

## 3. boot.img 打包与断言

```sh
python3 tools/pack_boot_v2.py \
  --ref <path/to/stock_boot_a.img> \
  --kernel "$K"/arch/arm64/boot/Image \
  --ramdisk out/initramfs.cpio.gz \
  --dtb out/board.dtb \
  --out out/boot.img

python3 tools/manifest.py --ref <stock_boot_a.img> --image out/boot.img --out manifests/next.json
python3 tools/assert_img.py manifests/next.json     # 必须 31/31 PASS
```

initramfs 要点：

- gadget 串口（`ttyGS0`）需 `tbj-com-getty.service` 风格的 agetty，冷启动不要依赖 `serial-getty@ttyGS0`。
- rootfs 定位经 sysfs LUN 映射，不能写死 `/dev/sde*` 或 `/dev/sdf*`。
- Venus 固件须放进 initramfs（驱动在 rootfs 挂载前 probe）。

## 4. 上机

```sh
adb reboot bootloader
fastboot boot out/boot.img        # 一个会话只给一次
```

判读顺序：屏上 fbcon 文本 → USB 串口完整 dmesg → 用户态服务。
失败时不要连试；按 `docs/METHOD.md` 的“不确定 → 校准通道”处理。

## 5. 回滚

- 临时 `fastboot boot` 失败：重启进 bootloader 即可（未写分区）。
- 已写 `boot_a`：PC 侧 `fastboot flash boot_a <自己的原厂 boot_a 备份>`，或走 EDL 整包恢复。
- 不要擦写 `dtbo_a` / `persist` / `modemst`；不要把 Android OTA 装到已改 `boot_a` 的设备上。
