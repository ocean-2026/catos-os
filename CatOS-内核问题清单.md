
## #243 b39（#243 方案①真正版）结果 2026-12-21 05:51
- b39（commit cdc6cf5d）：任务0(shell/GUI 主循环)迁至专属 32KiB 内核栈 `task0_kstack_buf`（`SCHED:task0-kstack` 留痕），`tasks[0].kstack_top` 非 0，移除 b36-b38 主栈跳过切换守卫（该守卫会让其它任务饿死）。
- 压测 6 轮（`artifacts/review/v291/pf-repro-b39.log`）：**5/6 no-crash**，round6 CRASH `eip=cr2=0x2612010c`，`esp=01285eec`、`ksp=01285f8c`（落在 task0 专属栈 0127e9f0..012869f0 内，不再是 boot 主栈），`eax=0132834c=&tasks[0].ksp`、`ebx=1 ebp=0x31 esi=8 edi=1`。→ 结论：**主栈/task kstack 帧交叉不是根因**；0x2612?x0c 同样会写入 task0 自己的栈上协作帧返回槽。载荷 kernel `aea098c3…` / ISO `027ba0d8…`；候选冻结 `artifacts/delivery/candidate-b39.iso`。
- 待查：谁在写 task0 栈 ksp+0x10 槽（或 cpu_switch_to 恢复路径）；下一步可对 task0 kstack 做写保护/影子拷贝比对，或查 0x2612?x0c 数值来源（非映射地址、低字节恒 0x0c/0x10c）。
- b39 复核补充（06:25）：崩溃寄存器 edi=1/esi=8/ebx=1/ebp=0x31 正好等于从 tasks[0].ksp=01285f8c pop 出的四个 callee-saved 值，ret 槽(+0x10)=0x2612010c → 确认是 task0 切走期间其专属栈上的协作帧被改写。task0 kstack 仅 task0 使用（其余任务栈在 `task_kstacks` 0x01308ba0），下一嫌疑：①TSS.esp0 残留指向 task0 栈顶（崩溃转储 tss.esp0=0 与代码路径不符，需核实转储字段/偏移）导致 ring3 陷入时 ISR 从其栈顶向下压栈约 2.8KB 覆盖保存帧；②DMA/设备写物理内存 0x01285f8c 附近。建议下一轮：在 intr 入口打印 esp 所在区间若落入 task0 kstack 且 cur_task!=&tasks[0] 即留证；或对 task0 栈做写保护/影子校验。

## #243 b39 交付口径 2026-12-21 12:25
- g16 在 b39（ISO 027ba0d8 / kernel aea098c3）上 21/21 GREEN + pixel 全 PASS + install-boot rc=0；delivery/catos-v2.91.iso 已刷新为 b39。
- P0 仍开放：压测 5/6，第 6 轮 CRASH 0x2612010c（task0 专属栈保存帧被改写，写入者未定位）。结论：不得宣称 #243 已修复。

## #243 b40/b41 探针（2026-12-21 13:43，未修复，仅取证）
- b40：IRQ0 各阶段(task_stack_watch)比对任务0保存帧前5字——**0 次命中/从未 ARM**：IRQ0 触发时 cur_task 恒为 tasks[0]（GUI 休眠实际是切到 idle 任务 `cur=ffffffff next=tid0` 的极短往返，tick 未必落在窗口内）。
- b41：改在 schedule_to 入口比对：ARM 打印 ksp 在 01286efc/01286f8c 交替、合法帧 `v=[01329340,0132936c,01328be0, ebp, 01003d64]`，round1 4861帧 no-crash；round2 2251帧 CRASH 但为 **#UD eip=000a0001（非 0x2612?0c 签名）**，CHG=0，疑似探针串口输出时序副作用或二次故障，需继续跑完 6 轮确认。
- 意义：窗口锁定在 "任务0→idle 任务→任务0" 的 idle 运行段；若 CHG 命中，将同时给出 cur/next/新旧帧值。
