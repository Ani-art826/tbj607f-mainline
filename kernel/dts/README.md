# Device Tree

`sm7225-lenovo-tb-j607f.dts` 为最终板级 DTS（主线风格），包含：

- SoC/PMIC  regulator、UFS 供给、QUPv3 SPI/I2C/UART；
- DSI 面板节点与 Himax 初始化序列；
- 触控 SPI 节点与复位 GPIO；
- 背光、LCDB、充电、音频、GPU/UBWC 相关节点。

## 重要：hybrid DTB

设备的 `dtbo_a` 是 20 个 overlay 的 dt_table，ABL 在跳转前会做 fixup。
自建基底 DTB 若缺少 overlay 所需的符号，ABL 会静默拒绝加载，表现为 `Booting OKAY` 后从未执行内核。

正确做法：

```sh
python3 ../../tools/mk_hybrid_dts.py \
  --base sm7225-lenovo-tb-j607f.dts \
  --dtbo <your own dtbo_a.img> \
  --out board-hybrid.dts
dtc -I dts -O dtb -o board.dtb board-hybrid.dts
```

`tools/dtbo_symbols.py` 可检查哪些 fixup 符号仍缺失。
**不要**通过擦除 `dtbo_a` 来绕过：那会导致设备无法启动回 Android。
