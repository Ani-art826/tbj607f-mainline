# 发布前检查清单（上传前执行）

当前仓库已在本地初始化并提交，**未配置 remote，未推送**。上传前逐项确认：

- [ ] 确认目标平台与仓库名（README 中的项目名 currently `tbj607f-mainline`）。
- [ ] 确认许可证：当前为 `GPL-2.0-only`；若需双许可证，先调整 `LICENSE` 与各文件 SPDX 头。
- [ ] 设置提交身份：本地已设 `WorkBuddy <workbuddy@localhost>`；发布前改成真实作者身份并 amend 或追加提交。
- [ ] 再跑一次敏感信息扫描：
      `grep -rniE '<OWNER>|<DEVICE_SERIAL>|<SSID>|<DEVICE_WIFI_IP>|password[[:space:]]*=' . --exclude-dir=.git`
- [ ] 确认无二进制固件/镜像/rootfs 被误加：`git ls-files | grep -E '\.(img|bin|mbn|dtb|gz|tar|zip)$'` 应为空。
- [ ] 检查 `docs/STATUS.md` 是否仍准确；如有新实测结果先更新。
- [ ] `kernel/patches/0099-venus-venc-reference.diff` 标注为参考补丁，确认是否需要 rebase 后再发布。
- [ ] 选择 `git remote add origin <URL>`，先 `git push --dry-run`，确认无误后再正式推送。
- [ ] 推送后检查 README 渲染、许可证识别、LICENSE 与 SPDX 一致性。
