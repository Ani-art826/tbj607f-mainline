# Desktop mount rules

## 问题

GNOME Files 点击内部 UFS 卷 → udisks2 请求 polkit 认证 → Wayland Shell 的认证路径卡死。
系统本身未死（SSH 正常、无内核报错），但桌面不可用。

## 规则

- `49-tbj-udisks-mount.rules`：允许 `user` 组成员免密 mount/unmount/eject（udisks2 polkit）。
- `89-tbj-hide-internal-ufs.rules`：按 `ID_PATH` 匹配内部 UFS 设备，置 `UDISKS_IGNORE=1`；
  Files 只显示外接 USB 设备，插 U 盘仍可见可挂。

## 安装

```sh
sudo cp 49-tbj-udisks-mount.rules /etc/polkit-1/rules.d/
sudo cp 89-tbj-hide-internal-ufs.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules && sudo udevadm trigger
```

验证：CLI `udisksctl mount -b <外接设备>` 应免密成功；内部卷应显示 `HintIgnore=true`。
