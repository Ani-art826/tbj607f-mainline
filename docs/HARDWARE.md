# 硬件事实（脱敏）

来源：从设备读取的分区头、DTB/DTBO 结构解析、内核 probe 日志与实机测量。
仅记录事实性数值；不包含厂商源代码或专有固件的再分发。

| 项 | 值 |
|---|---|
| 设备 | Lenovo XiaoXin Pad Plus 2021，TB-J607F |
| SoC | Qualcomm SM7225 / lagoon（Kryo 470，8 核） |
| GPU | Adreno 619 |
| 显示 | DSI 面板 1200×2000@60，Himax HX83102 系列 |
| 触控 | Himax HX83102E，SPI（qupv3 SE0，@0x888000），无片上 flash |
| 背光 | SGMICRO sgm-bl @ I2C 0x36（QUPv3 SE7） |
| LCDB | PMIC LCDB LDO/NCP，探测值 5700 mV / 5850 mV boost |
| UFS | 多 LUN：LUN0 系统、LUN4 厂商固件与旧根、LUN5 modem 状态区 |
| WiFi / BT | WCN3990：WiFi 走 SNOC（ath10k），BT 走 QUPv3 SE1 UART |
| 音频 | TERT_MI2S_RX + cs35l41×4 功放；USB-C 模拟耳机经 fsa4480 |
| 充电 | PM7250b SMB5；bootloader ICL 1 A / FCC 2 A / FV 4.42 V |
| 电源键 | PM6350 pwrkey；音量键 resin |
| 串口 | QUPv3 geni UART（原厂 boot header 中的 earlycon 地址与 vendor DTS 不一致，以 boot header 为准） |

## 引导结构（实测）

- `boot_a` 为 Android boot header **v2**，页大小 4096；`dtb_size` 字段位于头偏移 1648，`dtb_addr=0x1f00000`。
  注意：偏移 1632 是 `recovery_dtbo_size`，不要误读成 `dtb_size`。
- 原厂 dtb 段由 6 个首尾相接的 FDT 组成，总计 2,017,086 B。
- `dtbo_a` 是 20 个真实 FDT 的 dt_table。ABL overlay fixup 依赖基底 DTB 的 `__symbols__`；自建 DTB 需补假符号（见 `tools/mk_hybrid_dts.py`）。
- `fastboot boot` 在一个 ABL 会话中只给一次缓冲，第二次会报 `Load Error`；每张镜像前需换会话。
- 擦除 `dtbo_a` 会让 Android 无法启动；回 Android 前必须刷回原厂镜像。

## LUN 字母互换

UFS LUN4/LUN5 的 `sdX` 字母在不同启动中互换（LUN4 可为 `sde` 或 `sdf`）。
所有脚本必须通过 `/sys/class/scsi_device/0:0:0:N/device/block` 定位块设备，不能硬编码 `/dev/sde*`。
