# R8 门禁状态（`gate_all.sh --no-build`，对现行 kernel.pe / catos.iso）

- 最终 kernel.pe payload sha256：`be78b3cdd4a84c44ecd46d01dfa5bdfd0a7c412c56de066478074dab887b1281`
- 日志核对：**14/14**，`RESULT = GREEN`，gate_all 退出码 0。

| # | 门禁 | 结果 |
|--:|---|---|
| 1 | ce | GREEN |
| 2 | e3 | GREEN |
| 3 | vprobe | GREEN |
| 4 | pixel | GREEN |
| 5 | drag | GREEN |
| 6 | dedup | GREEN |
| 7 | kinds | GREEN |
| 8 | stack-stack | GREEN |
| 9 | stack-region | GREEN |
| 10 | stack-flip | GREEN |
| 11 | stack-ztwo | GREEN |
| 12 | stack-window | GREEN |
| 13 | stack-menu | GREEN |
| 14 | link | GREEN |

## 说明

- R7 遗留的 `intr.c` 异常帧通用寄存器串口面包屑（+5 行，仅异常路径、不改正常路径）
  随本轮 14 门真跑通过，未致红；按约束**未回退**。
- `check_link_layout.py --strict`：**RC=0**；仅有既有 arena-window static 告警（非失败项）。
- T-2026-12-05-01 销项判据：两段 VMA 打印见 `../budget.md`（堆 `[0x2100000,0x2240000)`、
  栈 `[0x2320000,0x2340000)`，overlap=False）；14/14 GREEN 见本表。
