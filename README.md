# TB-J607F Mainline Linux Port

> Mainline Linux bring-up for Lenovo XiaoXin Pad Plus 2021 (TB-J607F, SM7225 / "lagoon").
> Verified on-device with Linux 7.3.9 + Debian 13 + GNOME 48 Wayland.

本项目整理 TB-J607F 主线 Linux 移植中**可开源的自有成果**：自写驱动、内核补丁、启动镜像工具、用户态修复脚本，以及脱敏后的硬件事实与方法论文档。

## 当前状态（实机验证）

| 子系统 | 状态 | 备注 |
|---|---|---|
| 内核启动 | ✅ | 主线 7.3.9，`fastboot boot` 与 `boot_a` 持久启动均通过 |
| 显示 / 触控 | ✅ | DSI 1200×2000、横屏、HX83102E SPI 触摸、sgm-bl 背光 |
| UFS / 存储 | ✅ | 磁盘 rootfs、userdata 40 GiB、linuxroot2 64.41 GiB |
| 网络 | ✅ | WCN3990 WiFi、USB NCM gadget、SSH |
| 桌面 | ✅ | Debian 13 + GNOME 48 Wayland、中文输入、ibus-libpinyin |
| 电源 | ✅ | 充电限流、CPUfreq、s2idle、电源键策略 |
| 多媒体 | ✅ | freedreno GPU、Venus H.264 解码/1080p 编码、Moonlight |
| 音频 | ✅ | TERT_MI2S + cs35l41，WirePlumber S16_LE |
| 已知问题 | ⚠️ | 偶发引导层 CrashDump 未定性；USB3.1 SS 未链接 |

## 仓库结构

| 目录 | 内容 |
|---|---|
| `kernel/drivers/` | 三个全新驱动：HX83102E 触控、sgm-bl 背光、qpnp-lcdb 稳压器 |
| `kernel/patches/` | 相对上游 7.3.9 的 unified diff（含 Venus 编码 quirk 参考补丁） |
| `kernel/dts/` | 最终板级 DTS（需配合 `tools/mk_hybrid_dts.py` 生成 hybrid DTB） |
| `tools/` | boot.img 解包/打包、manifest 与产物断言、hybrid DTS、GPT 工具 |
| `userspace/` | GDM 启动等待、桌面挂载、电源键、modem/WiFi 初始化 |
| `examples/` | 双系统启动切换示例（高风险，仅作参考） |
| `docs/` | 硬件事实、构建指南、工作纪律、项目复盘 |

## 明确不包含

- 厂商固件 / 分区镜像 / 反编译的 vendor DTS / Venus 或 WLAN 固件二进制。
- Android 备份、SSH 私钥、Wi-Fi 凭据、设备序列号、个人路径。
- 完整 rootfs 镜像、预编译内核、任何需从设备提取的二进制。

本仓库只提供自有源码与可复现方法。硬件寄存器的数值属于从设备读取的事实，不含厂商源代码复制。

## 快速开始

```sh
# 1) 准备上游 linux 7.3.9 源码树（aarch64 交叉编译环境）
K=/path/to/linux-7.3.9

# 2) 应用补丁（0001-0018），并放入三个新驱动
for p in kernel/patches/00*.diff; do patch -p1 -d "$K" < "$p"; done
cp -r kernel/drivers/* "$K"/drivers/

# 3) 打开自定义 Kconfig（见 docs/BUILD.md）
# 4) 生成 hybrid DTB 并打包 boot.img（见 docs/BUILD.md）
# 5) 上机前跑产物断言：31/31 PASS 才允许启动
python3 tools/assert_img.py manifests/<version>.json
```

**红线**：原厂 `dtbo_a` 保持不动（sha `8f66a481…ab78` 在原始设备上）；每次 `fastboot boot` 前换会话；不要刷写 `persist` / `modemst`；不要对已改 `boot_a` 的设备做 Android OTA。

## 许可

`GPL-2.0-only`（见 `LICENSE`）。内核派生代码必须保持 GPL 兼容；工具与脚本同样按 GPL-2.0-only 提供。上游 Linux 与第三方项目各自保持其原始许可。

## 免责声明

实验性项目。刷机与修改分区可能导致设备无法启动或数据丢失。操作前自行完整备份，风险自负。

详见 `docs/BUILD.md`、`docs/HARDWARE.md`、`docs/RETROSPECTIVE.md`。
