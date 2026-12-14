# 2026-12-13 pf-bisect 线 #PF 二分要点（修复报告-A）

## 起止与用时
- 起始：2026-12-13 15:47（UTC+8）；落盘：16:10；本轮约 23 分钟。
- 工作树：`/home/user/work/wt-shell-1212b`，分支 `feat/shell-1212b`，tip `e1e77a56`。
- 证据：`artifacts/gate/pf-bisect-20261213-1546/`（`p3c/serial-window.log`、`p4c/serial-menu.log`、`build.log`、`build-roundA.log`、console/ppm/png）。
- 完整报告：`/home/user/Doubao/chats/38460170834745090/artifacts/pf/修复报告-A.md`。

## 结论（未达成 green，根因未闭合）
1. 现场：ring0 取指到未映射野地址 `0x2612??0c`，`err=0`（页不存在），`eip==cr2`，PDE/PTE 全 0；三次 `esp=011daa14` 固定。
2. 地址归属：`0x2612??0c` ∈ PDE9 mmap/PIE 懒映射区 `[0x2400000, 0x2700000)`；合法内核代码指针必须落在 `[0x1000000, _bss_end=0x01a2f0a8)`。即内核从某槽位取出用户区地址被跳转。
3. 同族形态早于今天两笔提交：00:05 A16 `0x2612200c`、03:05 shell `0x2612060c`；属潜伏内存安全缺陷被布局/概率变化暴露，不是今天新造。

## A/B 实测（命中率 n=1–2，未达 3×3 协议）
- R0 基线（毒化开启，PE `6a87c850…`）：window 1/1 无 fault、`WINDOW_INK=GREEN`；menu 1/1 #PF `0x2612470c`，`MENU_SEL_ROW=ERROR` rc=2。
- RA（毒化收进 `#ifdef CATOS_GUI_POISON` 默认关闭，PE `ef90781d…`）：menu 1/1 #PF `0x2612120c`；window 1/1 #PF `0x2612480c`。
- 判读：**毒化不是触发因**。`kind=4`（非 `0xFF`）、`rnd=0`（非 `0xB10CDF00`），kind 下标 / 毒化 render 回调两条路径本实例排除。`25b978b2` 静态形态不符取指野指，未做活体 A/B。

## 未闭合 / 下一步
- 把 PDE9 地址写入槽位的指令未定位；后端钩子槽静态只在初始化赋值、无运行期写点。阶段二：完整 SP 帧 nm 反推 + 回调/钩子/`focus_ud` 写守卫，定位写入源；必要时拉临时树 `0c0831e3` 旧源码 + 新构建对照。
- 定位后在生命周期层修复（摘树 → 置空持有引用 → 取用前 `btable_get` 校验），再重跑全量 15 门并过 `tools/gate_logcheck.py`。
- 本轮未跑全量门，**不得申报 15/15 或 GREEN**；window/menu 维持 ERROR rc=2。

## 特殊说明
- 未改 tests 断言阈值 / ink 下限；未改 `QEMU_MEM`（默认 256）；未 merge、未 cherry-pick、未 push。
- `artifacts/nightshift/任务时长台账.md` 是并行复核线遗留脏改，非本线产物，未纳入本线提交。
- 现有 `btable.c` 改动：毒化改 `CATOS_GUI_POISON` 编译期开关、默认关闭；属诊断可观测性收口，**不是**根因修复。
