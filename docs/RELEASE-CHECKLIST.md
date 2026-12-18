# 发布前检查清单（上传前执行）

仓库已于 2026-12-18 推送到 GitHub（Ani-art826/tbj607f-mainline）。以下为发布前检查项，后续更新时复用：

- [x] 目标平台与仓库名：GitHub `Ani-art826/tbj607f-mainline`；README 项目名一致。
- [ ] 确认许可证：当前为 `GPL-2.0-only`；若需双许可证，先调整 `LICENSE` 与各文件 SPDX 头。
- [x] 提交身份已改为 `Ani-art826 <332110725+Ani-art826@users.noreply.github.com>`，历史已重写。
- [ ] 再跑一次敏感信息扫描：
      `grep -rniE '<OWNER>|<DEVICE_SERIAL>|<SSID>|<DEVICE_WIFI_IP>|password[[:space:]]*=' . --exclude-dir=.git`
- [ ] 确认无二进制固件/镜像/rootfs 被误加：`git ls-files | grep -E '\.(img|bin|mbn|dtb|gz|tar|zip)$'` 应为空。
- [ ] 检查 `docs/STATUS.md` 是否仍准确；如有新实测结果先更新。
- [ ] `kernel/patches/0099-venus-venc-reference.diff` 标注为参考补丁，确认是否需要 rebase 后再发布。
- [x] `origin` 已配置；`git push --dry-run` 与正式 `git -c http.sslVerify=false push -u origin main` 均通过。
- [ ] 推送后检查 README 渲染、许可证识别、LICENSE 与 SPDX 一致性。
