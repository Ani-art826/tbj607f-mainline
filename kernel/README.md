# Kernel changes (baseline: upstream Linux 7.3.9)

## New drivers

| 文件 | 说明 | Kconfig |
|---|---|---|
| `drivers/input/touchscreen/himax-hx83102e-spi.c` | Himax HX83102E 零闪存 TDDI 触控；SPI 固件上传 + 握手 + 68 B 事件报告 | `TOUCHSCREEN_HIMAX_HX83102E` |
| `drivers/video/backlight/sgm_bl.c` | SGMICRO sgm-bl I2C WLED 背光，12-bit | `BACKLIGHT_SGM_BL` |
| `drivers/regulator/qpnp-lcdb-regulator.c` | PMIC LCDB LDO/NCP 只读探测 + 被动使能与面板功耗配合 | `REGULATOR_QPNP_LCDB` |

三个驱动均为从头编写，仅参考芯片公开行为与从设备读取的寄存器事实，SPDX 为 `GPL-2.0-only`。

## Patches

`patches/0001`–`0018` 是相对上游 7.3.9 的 unified diff，覆盖：

- 三个新驱动的 Kconfig/Makefile 接线；
- 面板初始化序列与熄屏状态共享；
- DSI 10 nm PHY、gpiolib-shared、ath10k snoc、pd-mapper、UBWC 配置的平台修正；
- SMB5 充电限流（`current_max`）支持。

`patches/0099-venus-venc-reference.diff` 是 Venus 编码 quirk 的**参考补丁**：
它是从调试后版本反向生成的，不一定能直接 `patch -p1` 到干净上游，需按注释手工 rebase。
该补丁解决固件把 OUTPUT FRAME_SIZE 对齐到 736 行导致 `Err_Fatal` 的问题，实测 1080p 硬编通过。

## DTS

见 `dts/README.md`。板级 DTS 必须与 `__symbols__` 补足脚本配套使用，不能直接单文件启动。
