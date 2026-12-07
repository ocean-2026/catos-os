# R7 门禁状态（本轮未分片重跑，继承 R5 裁决）

R7 时间盒内未跑 4 个补门；下列沿用 R5（10:02 构建）结果，不报假绿。

## 已 GREEN（10 门）
e3、vprobe、pixel、drag、dedup、kinds、stack-stack、stack-region、stack-flip、link。
- 本轮重建内核后复跑 `check_link_layout.py --strict`：**RC=0**（arena-window static 告警为既有提示，非失败）。

## 未跑（4 门，任务④待补）
- `ce`、`stack-ztwo`、`stack-window`、`stack-menu`

## T-2026-12-05-01 销项状态
**未销项。** 判据（堆/栈两段 VMA 不重叠 + 14/14 GREEN）本轮未达成：4 门未跑；组合 C 尚未落地，VMA 仍为 R5 布局（堆 `[0x2100000,0x2200000)`，栈 `[0x22e0000,0x2300000)`）。待越界站点修复、组合 C 落地后，按新布局重跑两段 VMA 核对 + 14/14 再销项。

## conformance 套件（本轮已重跑）
- 总数 **76** / PASS **49** / FAIL **27**（R6 基线 73/46/27；新增 074/075/076 三例括号解引用左值，全部 PASS）。
- 探针（`tests/cc_self_probe.sh`）越过原 640 卡点，下一处失败：`line 819: data section full`（数据段容量，属预算/容量项，非解析缺口）。
