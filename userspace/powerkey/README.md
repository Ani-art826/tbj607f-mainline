# powerkeyd

Android 风格的电源键行为，用主线输入设备实现：

- 短按：DPMS Off/On 息屏/亮屏，不锁屏、不需要密码。
- 长按 ≥0.65 s：先亮屏，再通过 uinput 发 `KEY_POWER`，由 GNOME `power-button-action='interactive'`
  弹出原生关机/重启对话框。

## 组成

- `powerkeyd`：Python 守护进程，grab `pm8941_pwrkey`，处理按键时长与 uinput 注入。
- `powerkeyd.service`：systemd unit，`ExecStartPre` 等待 `/dev/uinput` 就绪。

## 依赖与安装

```sh
# 内核：CONFIG_INPUT_UINPUT=y
sudo install -m 755 powerkeyd /usr/local/bin/powerkeyd
sudo cp powerkeyd.service /etc/systemd/system/
sudo systemctl daemon-reload
sudo systemctl enable --now powerkeyd
```

按键设备名与音量键处理在本机 DTS 中定义；换设备需修改守护进程中的设备匹配。
测试时保留 ESC 退出对话框的路径，避免误关机。
