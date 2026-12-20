
## #243 b39（#243 方案①真正版）结果 2026-12-21 05:51
- b39（commit cdc6cf5d）：任务0(shell/GUI 主循环)迁至专属 32KiB 内核栈 `task0_kstack_buf`（`SCHED:task0-kstack` 留痕），`tasks[0].kstack_top` 非 0，移除 b36-b38 主栈跳过切换守卫（该守卫会让其它任务饿死）。
- 压测 6 轮（`artifacts/review/v291/pf-repro-b39.log`）：**5/6 no-crash**，round6 CRASH `eip=cr2=0x2612010c`，`esp=01285eec`、`ksp=01285f8c`（落在 task0 专属栈 0127e9f0..012869f0 内，不再是 boot 主栈），`eax=0132834c=&tasks[0].ksp`、`ebx=1 ebp=0x31 esi=8 edi=1`。→ 结论：**主栈/task kstack 帧交叉不是根因**；0x2612?x0c 同样会写入 task0 自己的栈上协作帧返回槽。载荷 kernel `aea098c3…` / ISO `027ba0d8…`；候选冻结 `artifacts/delivery/candidate-b39.iso`。
- 待查：谁在写 task0 栈 ksp+0x10 槽（或 cpu_switch_to 恢复路径）；下一步可对 task0 kstack 做写保护/影子拷贝比对，或查 0x2612?x0c 数值来源（非映射地址、低字节恒 0x0c/0x10c）。
