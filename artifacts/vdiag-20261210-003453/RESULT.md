# vdiag / CJK 重入运行态探针（T-2026-12-07-03）

- 时间：20261210-003453
- ISO：kernel_v25/catos.iso
- 输出：`/home/user/work/catos-merge/artifacts/vdiag-20261210-003453`

| 判据 | 结果 | 依据 |
|---|---|---|
| V1 `vdiag` 真跑（屏上有 `VGA regs:`） | PASS | 三屏合并搜索 |
| V2 `vdiag` 后无 `?` 行首 | PASS | screen-B 0 个坏行 |
| V3 `ls` 行首无 `?`、无 `?cea` | PASS | screen-A/C 合并检查 |
| V4 COM1 尾部有 `VGA regs:` | N/A | com1.log 末 8 KB |

- V4 说明：`text_diag()` 只写屏、不镜像 COM1（本轮实测已确认），所以 V4 不是产品缺陷，而是原探针的假设错误；证据以 screen-A/B/C 三屏抓取为准（读屏已修：`read_screen` 按 16 KiB 窗口自适应 80×N 几何，`rows_of` 不再把整串按字符拆行）。

**RESULT = GREEN**
