# J7 并发原语探针证据（lock-1212）

基线：`d7e30ec`（v2.83.22 验收轮 tip）；工作树 `/home/user/work/wt-lock-1212`，分支 `feat/lock-1212`。
strict：`check_link_layout.py --strict` RC=0，`_bss_end=0x01a2cbe8`（arena `[0x02000000,0x02800000)`）。

## 四条判据串口原文（`serial-locktest.txt`，逐行）

```
LK:mutex sum=10000 expect=10000 PASS
LK:reentry depth=2 held=1 released=1 PASS
LK:wq one sleeps=1000 wakes=1000 PASS
LK:wq all sleeps=1000 wakes=1000 PASS
LK:isr rounds=1000 lost=0 PASS
```

探针驱动：`tests/locktest_probe.py`（RESULT=PASS rc=0）。

## 三处真实用户接线（file:line）

1. 收发队列 mutex（`kernel_v25/src/netstack.c`，UDP 上下文）
   - 锁定义：601 `static mutex_t udp_lock;`；懒初始化 603-604
   - `udp_send_pkt`：609-610 lock，632 unlock
   - `udp_handle`：636-637 lock；早退 638 / 653 unlock；662 unlock
   - `net_udp_recv`：682-683 lock；早退 684 unlock；702 unlock
2. `dl.c` 模块表 mutex（桩保留，锁为真保护）
   - 锁定义：42 `static mutex_t g_dl_lock;`；注释 40
   - `dl_open`：516 lock，517 `preempt_disable()`（桩保留），528 unlock
   - `dl_close`：607 lock，608 preempt_disable，610/613 unlock
   - `dl_close_all`：620 lock，621 preempt_disable，627 unlock
3. 键盘 ISR→shell 唤醒（`kernel_v25/src/task.c`）
   - `kb_block()` 827：cli 内 `wq_add` + 置 `T_WAIT_KB`（入队/睡眠原子完成）
   - ISR 唤醒 854：`wq_wake_all(&kb_wait_wq)`（ISR 安全：不睡眠/不调度/不分配）
   - 等待点：1800（console 所有权）、1907（GETCH 队列）
   - 第三处等待点 `kernel_v25/src/render.c:752`：`kb_wait_block()`
   - ISR 钩子：`task.c:469` `locktest_tick_hook()`

## 原语实现

- `kernel_v25/include/lock.h`：`wq_t` / `mutex_t`；API `wq_init/wq_add/wq_remove/wq_wake_one/wq_wake_all/wq_sleep`、`mutex_init/mutex_trylock/mutex_lock/mutex_unlock`；`lock_irq_save/restore` 嵌套安全。
- `kernel_v25/src/lock.c`：重入按 `depth++`，unlock 递减归零释放；unlock 在临界区内唤醒（cli → 清 owner/depth → `wq_wake_one` → 放开中断）。
- `kernel_v25/include/task.h`：枚举新增 `T_WAIT_WQ`；导出 `task_wakeup/task_reap_zombie/kb_wait_block`。

## 语义口径（原话）

非抢占下 mutex 保护的是睡眠/唤醒交接点，不是 CPU 并行。
本轮不做：优先级继承、抢占、调度策略改动；单核。

## 未完成 / 待办

- 全量门禁（14 既有门 + locktest）尚未跑；`gate_all.sh --finalize` 待执行。
- 新设计文档页、总表 J7 / §526 回填、STATUS 本轮段、台账起止时间与用时 尚未写。
- ISO **未出**（`catos-v2.83.23.iso` 等用户核对四条判据后另行通知）。
- 本轮本地 commit，**未 push**。
