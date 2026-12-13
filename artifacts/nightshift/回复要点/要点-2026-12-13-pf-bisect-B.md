# 2026-12-13 pf-bisect 探针轮要点（报告-A §2.1）

## 起止与用时
- 探针构建起：16:09；落盘：16:25；本轮约 16 分钟（不含前面基线/A 轮）。
- 工作树：`/home/user/work/wt-shell-1212b`，`feat/shell-1212b`。
- 证据：`artifacts/gate/pf-bisect-20261213-1609-probe/`（`kernel.pe(.mc)`、`nm.txt`/`nm-mc.txt`、serial/ppm/png/console）。
- 报告：`/home/user/Doubao/chats/38460170834745090/artifacts/pf/修复报告-A.md`。

## 探针（规格-B，临时诊断，用完即摘）
- `30a66b2f`：PF:HOOK（input.c 键/轮/注入）、PF:BTF/BTA（btable free/alloc 配对）、PF:CALL（render + 两处 on_click）区间断言宏。
- `e72e53ae`：PF:MC（render.c:1650 `be->mouse_cursor` 间接调用前留档 be/fn/ret，越界只打不 abort）。
- 硬约束遵守：不改控制流、不改阈值、不改 QEMU_MEM、探针自身不引入间接调用、越界只打印不 abort。

## 取证结果
- 探针轮 10/10 未崩（window 6、menu 4）；0 BAD、0 PF:CALL 越界、0 PDE9（0x24/0x26/0x27）值、0 毒化常量。
- 观测到的钩子/回调 fn（01088370/01090a40/0108e3d0/010c4e40 等）均在合法 `.text` [0x1000000,_bss_end=0x01a300a8)；BTF 释放块五槽除内核文本回调外全 0。

## 关键限制（必须带上）
1. 探针热路径串口写改变时序/布局，基线崩溃状态本轮未复现；**未见越界 ≠ 槽位已证明干净**。
2. `PF:MC` 计数 0：`con_gui_owned=1` 时 con_mouse_poll 早退（render.c:1645），`mouse_cursor` 槽在 GUI 路径未被观测到。
3. 根因（PDE9 用户区地址写入哪条槽/哪条指令）未闭合；未申报 GREEN/15-15。

## 下一步（探针未见越界 → 规格-B §5 两方向）
- 方向 1：term_t 缓冲越界覆盖栈返回地址（term.c:45-61、t_ring_push:151-157、hist:208-210、t_copy/t_cat 裁剪）。
- 方向 2：非块槽全局函数指针 / CE·VMA 地址泄漏（chrome.c desk_item_blk:944 / render:1155 / drag:1236、tb_ent[]、popover/decl、registry g_recs 外钩子表）。
- 另：旧源码 0c0831e3 + 新构建对照实验仍未做。

## 特殊说明
- 未 push；未 merge/cherry-pick；台账.md 为另一线脏改，未纳入提交；既有要点文件未改动。
