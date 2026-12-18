# GDM wait-for-graphics

## 问题

设备上 UFS 分区多，udev coldplug 约 36 s；GDM 在约 6 s 启动，
`GdmLocalDisplayFactory` 的 `SEAT0_GRAPHICS_CHECK_TIMEOUT=10 s` 超时后走 X11 回退分支，
但 rootfs 无 `/usr/share/xsessions` 与 Xorg → `no session desktop files installed` → GDM SIGTRAP，
后续 gnome-shell 拿不到 DRM master，屏幕停在 fbcon。

## 修复

- `tbj-gdm-wait-graphics.sh`：`udevadm settle --timeout=50` + 等 seat0 `CanGraphical=true`（≤15 s）。
- `10-tbj-wait-graphics.conf`：GDM unit drop-in，`ExecStartPre` 调用上面的脚本。
- `install.sh`：安装到 `/usr/local/sbin` 与 `/etc/systemd/system/gdm.service.d/`，`daemon-reload`。
- `verify-after-boot.sh`：冷启动后验证 gdm active、NRestarts=0、`dri/1/state` 的 allocated by。

## 用法

```sh
sudo sh install.sh
# 重启后用 verify-after-boot.sh 验证；若仍失败，保留日志再调整超时值
```

脚本中的设备名/超时按本机实测取值，其它设备需重新测量 coldplug 时间。
