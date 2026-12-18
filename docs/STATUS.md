# 支持矩阵与验证状态

基线：Linux 7.3.9（自编 aarch64 Image）+ Debian 13 trixie / GNOME 48 Wayland。
设备：Lenovo XiaoXin Pad Plus 2021（TB-J607F，SM7225 / lagoon，6 GB RAM / 128 GB UFS）。

| 功能 | 状态 | 实现位置 / 说明 |
|---|---|---|
| 内核启动、DTB 合并 | ✅ | `fastboot boot` 与 `boot_a` 持久启动均验证；须保留原厂 `dtbo_a` |
| framebuffer / fbcon | ✅ | simple-framebuffer 与 msmdrmfb 两阶段 |
| DSI 面板 1200×2000 | ✅ | `panel-himax-hx83102.c` 补丁 + DTS 面板节点 |
| 背光 | ✅ | `sgm_bl.c`（I2C 0x36，12-bit） |
| 触控 | ✅ | `himax-hx83102e-spi.c`，零闪存芯片，启动时上传固件 |
| 熄屏恢复 / ESD | ✅ | resume 延迟重放 FW + 周期性状态检查 |
| UFS / 块设备 / 分区 | ✅ | 主线 ufshcd；LUN0/LUN4/LUN5 定位须经 sysfs（sdX 会互换） |
| CPUfreq / suspend | ✅ | s2idle + RTC/电源键唤醒 |
| WiFi | ✅ | WCN3990 SNOC + ath10k（固件由设备厂商分区提供） |
| 蓝牙 | ✅ | hci_qca on QUPv3 SE1；A2DP AAC |
| USB gadget / 串口 / NCM | ✅ | configfs ACM + NCM；Windows 侧需 `os_desc` 与 `bcdDevice` |
| USB host（U 盘 / 耳机） | ✅ | OTG、UAS、exfat/ntfs3/vfat 中文名 |
| GPU | ✅ | Adreno 619 freedreno / Mesa，kmscube 60 fps；Turnip Vulkan 枚举 |
| Venus 视频 | ✅ | H.264 硬解；1080p 硬编需 `0099-venus-venc-reference.diff` |
| 音频 | ✅ | TERT_MI2S_RX + cs35l41；UCM2 + WirePlumber `S16_LE` |
| 电源键 / 充电 | ✅ | uinput 策略守护进程；DCP 自动 3 A |
| GDM 冷启动 | ⚠️ | 修复已发布，`userspace/gdm-wait-graphics/`；冷启动复验待补 |
| 偶发引导 CrashDump | ⚠️ | pstore 为空，判为 ABL/XBL 层；未复现，见 `docs/RETROSPECTIVE.md` |
| USB3.1 SuperSpeed | ❌ | SS 不链接，暂缓 |
| WiFi WoW / SSR | ❌ | 未验证 |

## 版本记录

| 阶段 | 内核 | 结果 |
|---|---|---|
| V1–V3 | 6.19.14 | fbcon → DRM/DSI → 触控 → WiFi → UFS 根 |
| V4 | 7.3.9 | 音频/蓝牙/深睡/外设/视频/GDM/持久启动 |
| 最终 | 7.3.9 | 主线化 patches + 本文支持矩阵 |

所有镜像均经过打包侧 31 项产物断言（kernel sha、FDT 数量/大小、cmdline、init 首行、关键 Kconfig）后才上机。
