# modem / WiFi initialization

`tbj-net.sh` + `tbj-net.service`（systemd oneshot）：

1. 经 `/sys/class/scsi_device/0:0:0:N/device/block` 找 LUN4/LUN5（**sdX 字母会在启动时互换**）。
2. 挂载 LUN4 上的厂商 firmware 分区到 `/mnt/fw`，软链到 firmware 搜索路径。
3. 为 LUN5 的 modem 状态分区建立 by-partlabel 符号链接。
4. 启动 `rmtfs` 与 `tqftpserv`，启动 modem remoteproc。
5. WiFi 交给 NetworkManager（脚本中的旧 `tbj-wifi.sh` 调用已注释保留作历史参考）。

## 前置

- 内核：MPSS remoteproc、qrtr、pd-mapper、ath10k snoc 等已启用。
- 用户态：`rmtfs`、`tqftpserv`、固件文件由设备厂商分区提供（本仓库不包含）。
- rmtfs vmid 必须与 MSS 侧一致；错误 vmid 会触发 XPU 访问异常。

`tbj-net.service` 需在网络管理器之前运行；安装后用 `systemctl status tbj-net` 与 dmesg 确认 wlan0 出现。
