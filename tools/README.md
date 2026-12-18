# Build / inspection tools

| 工具 | 用途 |
|---|---|
| `bootimg_lib.py` | Android boot.img v2/v4 头解析与打包原语 |
| `pack_boot_v2.py` | 按原厂布局打包 hdr v2 + kernel/ramdisk/dtb（注意 `dtb_size` 在头偏移 1648） |
| `manifest.py` | 记录每轮镜像的字段级输入与 sha256 |
| `assert_img.py` | 31 项产物断言：kernel sha、FDT 数量/大小、cmdline、init 首行、关键 Kconfig；失败退出码非 0 |
| `mk_hybrid_dts.py` | 给自建 DTS 补 `__dtbo_dummies` 与 overlay 所需 `__symbols__` |
| `dtbo_symbols.py` | 从 dtbo 提取 fixup 符号，核对基底 DTB 覆盖情况 |
| `fb_probe.py` | ABL 会话存活探测（不要用 `fastboot devices` 判断） |
| `parse_gpt.py` / `mk_gpt.py` / `verify_gpt.py` | UFS GPT 解析、生成与离线校验（CRC/分区边界） |

典型用法见 `docs/BUILD.md`。所有路径参数默认已改为占位，需传自己的原厂备份路径。
