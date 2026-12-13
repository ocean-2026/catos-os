## 2026-12-13 15:44→16:50 · #PF（Alt+T 开 Terminal）组织轮 · Organizer
- 主题：桌面菜单 Alt+T → Enter 开 Terminal 的 #PF（eip=cr2=0x2612??0c）二分与修复（交接文档 §5 第一优先项）
- 结构：Organizer 只做调度/审批/独立核证/验收；施工交子代理（pf-bisect 线），独立复核交另一子代理（pf-verify 线，静态为主、动态冻结）
- 结论（唯一口径）：**未闭合**。当前门禁 13/15 绿 + 2 组 ERROR（stack-window / stack-menu，同一 #PF），不申报 15/15
- 已坐实的事实：
  1. 毒化非必要条件：btable_free 毒化整编译期关掉（4827551e）后 menu 0x2612120c、window 0x2612480c 仍崩 → 4789a6bd 活体排除
  2. 野指属 PDE9 mmap/PIE 区 [0x2400000,0x2700000)；合法内核代码必在 [0x1000000,_bss_end=0x01a300a8)
  3. 同族形态早于今天两笔 GUI 提交：00:05 A16 0x2612200c、03:05 shell 0x2612060c → 潜伏缺陷 + 触发概率变化，不是"今天新造"
  4. 崩点收敛：栈上 0x01021f6a = kb_getkey_timed 调 con_mouse_poll 的返回地址；con_mouse_poll(render.c:1650) 有 `call *%eax`（0x10199ed），eax=be->mouse_cursor(render_be.h:93)
  5. 探针轮 6 window + 4 menu 全无 fault、0 BAD/0 越界，但两处覆盖缺口：PF:MC 在 con_gui_owned=1 时早退（GUI 态未观测到该槽）、探针热路径串口写改变时序（基线崩溃未复现）→ 未见越界 ≠ 槽位已证明干净
- 提交（feat/shell-1212b，均未 push 未合 main）：4827551e 毒化开关默认关 / 637a4c70 交接 §5·§8 改判 / 30a66b2f·e72e53ae 探针(PF:HOOK/BTF/BTA/CALL/MC) / b972dae4 探针轮要点
- 明日第一刀：在 render.c:1650 前打 be / be->mouse_cursor / con_gui_owned / ret（GUI 态不早退版本），并在 .bss 0x1889504（be 指针）与后端静态表 0x3c 槽加写守卫；若仍抓不到，转 term_t 缓冲越界（term.c:45-61、t_ring_push:151-157、hist:208-210）与 chrome 桌面图标链/回调槽
- 用时：约 66 min（15:44 起），其中施工 ≈55 min、复核 ≈40 min 并行；QEMU 窗口 pf-bisect 共 8 次额度
- 特殊说明：全量 15 门按决定未跑（等根因闭合）；未改 tests 阈值/ink 下限/QEMU_MEM 默认；未碰其他工作树；未 merge/cherry-pick
