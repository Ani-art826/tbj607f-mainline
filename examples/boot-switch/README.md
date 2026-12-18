# Boot switching examples (HIGH RISK)

本目录只提供**参考脚本**，展示如何在这台设备的 Linux 与 Android 间切换 `boot_a`：

- `tbj-android.sh`：Linux 侧把原厂 boot_a 备份写回 boot 分区并重启到 Android。
- `action.sh`：Android 侧 Magisk 模块操作，把 Linux 镜像写入 boot_a 并重启。
- `switch-linux-android.sh`：早期切换脚本，保留作历史参考。
- `module.prop`：Magisk 模块元数据示例。

## 警告

- 这些脚本会直接写 boot 分区，写错或断电会导致设备无法启动。
- 本仓库**不包含**任何 boot 镜像、原厂备份或固件；`boot-linux.img` / `android-boot_a.img` 必须由用户自己提供。
- Android 11 + Magisk 30.7 环境下 root 命令路径可能与常见教程不同；不要盲目复用脚本。
- 已改 `boot_a` 的设备**不要做 Android OTA**。
- 兜底恢复：PC 侧 `fastboot flash boot_a <自己的原厂备份>`，或 EDL 整包。

仅供学习实现思路，不建议直接执行。
