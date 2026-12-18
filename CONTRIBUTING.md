# Contributing

1. 只提交自有代码或明确可再分发的补丁；不要提交厂商固件、分区镜像、反编译 vendor DTS、SSH 密钥或个人数据。
2. 内核代码使用 `SPDX-License-Identifier: GPL-2.0-only`；新增文件须带 SPDX 头。
3. 每个内核改动附 unified diff（`--- a/… / +++ b/…`），注明目标内核版本。
4. 脚本/工具改动需给出可复现命令；涉及设备的改动需写清回滚路径。
5. 提交前运行 `python3 tools/assert_img.py`（若有对应 manifest）并确认敏感信息扫描通过：
   `grep -rniE '<OWNER>|<DEVICE_SERIAL>|<SSID>|<DEVICE_WIFI_IP>|password[[:space:]]*=' .`
6. Commit message 用英文祈使句，正文说明「为什么」而不是只写「改了什么」。

设备相关实验遵守 `docs/METHOD.md` 的单变量、事前预测、三态判读与两轮法则。
