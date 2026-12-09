# vdiag / CJK 重入运行态探针（T-2026-12-07-03）

- 时间：20261209-130418
- ISO：/home/user/work/catos-merge/kernel_v25/catos.iso
- 输出：`/home/user/work/catos-merge/artifacts/vdiag-20261209-130418`

| 判据 | 结果 | 依据 |
|---|---|---|
| V1 `vdiag` 真跑（屏上有 `VGA regs:`） | FAIL | 三屏合并搜索 |
| V2 `vdiag` 后无 `?` 行首 | PASS | screen-B 0 个坏行 |
| V3 `ls` 行首无 `?`、无 `?cea` | PASS | screen-A/C 合并检查 |
| V4 COM1 尾部有 `VGA regs:` | FAIL | com1.log 末 8 KB |

**RESULT = RED**

坏行样本：`[]`
