# Userspace fixes

| 目录 | 解决的问题 |
|---|---|
| `gdm-wait-graphics/` | udev coldplug 慢于 GDM 的 10 s graphics check → X11 回退且无 xsessions → GDM 崩溃/黑屏。用 `ExecStartPre` 等 `udevadm settle` 与 seat0 `CanGraphical`。 |
| `desktop-mount/` | GNOME Files 点击内部卷触发 polkit 认证弹窗导致 Shell 卡死。规则：user 免密挂载 + 隐藏内部 UFS 卷，只显示外接 USB。 |
| `powerkey/` | `powerkeyd`：grab 电源键，短按切 DPMS 息屏/亮屏，长按经 uinput 发 `KEY_POWER` 给 GNOME 原生对话框。 |
| `modem-wifi/` | 通过 sysfs 定位 UFS LUN，挂载厂商固件分区、启动 rmtfs/tqftpserv/modem；避免 sdX 字母互换导致 WiFi/BT 失效。 |

注意：这些脚本面向本机硬件配置，移植到其它设备需改 compatible / 分区号 / 输入设备名。
安装前先备份原有 unit 与规则文件。
