# J7 mutex / waitqueue + 丢失唤醒审计与方案（2026-12-02）

> 待办总表 §1 第 5 行（`docs/developer/90-待办/全局待办总表.md:43`）：`mutex` 记 owner、抢不到进 waitqueue；锁序只报不自愈；审计 `netstack.c`/`ssh.c`/`dl.c` 的“入队后、睡眠前”窗口；探针覆盖丢失唤醒。总表 §J7（`全局待办总表.md:506`）：**先做 waitqueue+mutex 两件套，再查 netstack/ssh 静态缓冲；开抢占前必须过一遍**。
> 本轮为**只读分析 + 实施方案**：不改内核代码、不跑门禁、不 push。上游对照依据 `artifacts/nightshift/upstream/C-kernel.md` 的 C.4/C.5/C.6/C.7（`:52-103`）。
> 路径基准：本仓内核 `kernel_v25/`；下文 `src/…` 均指 `kernel_v25/src/`，头文件指 `kernel_v25/include/`。

## 0. 结论先行

1. **现状**：本仓无具名自旋锁 / mutex / semaphore / waitqueue 类型（grep `spinlock`/`mutex_lock`/`sem_wait`/`waitqueue`/`wq_add` 无命中，对照 C.4 `C-kernel.md:56`）。同步全部走**任务状态机**：阻塞点 `task_block()`（`src/task.c:417`），唤醒点按状态翻转 `T_READY`；共享数据保护只有两套弱机制——`preempt_depth_v` 禁抢占计数（`src/task.c:136-140`）和零星裸 `cli`（见 §2.2）。
2. **本轮建议：不新增睡眠锁原语，先审计后实现**。与 C.4/C.5 的 defer 结论一致（`C-kernel.md:61`、`:75`）：在调度面尚未开 ring0 异步抢占、netstack/ssh 仍是单实例忙轮询的前提下，先把现有 7 条“检查 → 阻塞 → 唤醒”路径逐条核出窗口、配可复现探针；waitqueue/mutex 两件套落到第三微批次，且必须排在 ring0 抢占开放之前（`全局待办总表.md:43` 标注“是 ring0 抢占的前置；不先开抢占”）。
3. **窗口定级**：当前单核心 + 内核态不可抢占的模型下，进程上下文对进程上下文的路径（pipe、`task_wait_child`、`thread_join`）**今天基本不竞态**，但次序脆弱， preempt/线程化后第一个爆；真正今天就敞开的窗口是 **ISR 唤醒路径（键盘 `T_WAIT_KB`）**——检查与入队之间可被 IRQ 打断，而 `console_wake_all()` 只翻转 `state == T_WAIT_KB` 的任务，运行态任务收不到唤醒（§3.4）。
4. **修复模板分两档**：被 ISR 唤醒的路径必须用 `cli`/irqsave 把“复查谓词 + 入队 + 置阻塞态”包成临界区；只被进程上下文唤醒的路径，单核心上 `preempt_disable` 即可，SMP 化时再升级为关中断（§5）。
5. **工作量**：审计 3–4 人时（沿用 C.7 `C-kernel.md:101`），探针 + 既有路径补防 3–5 人时，waitqueue/mutex/lockdep 两件套 6–8 人时（C.5 `C-kernel.md:73`）；拆 3 个微批次见 §8。

---

## 1. 本地阻塞 / 唤醒原语核验（带 `文件:行号`）

### 1.1 阻塞与睡眠原语

| 原语 | 位置 | 行为核验 |
|---|---|---|
| `task_block(int state)` | `src/task.c:417-420` | `cur_task->state = state; reschedule();`。不保存等待原因、不入任何队列；等待关系靠任务状态枚举 + 对方指针/字段表达。 |
| `task_sleep_ticks(uint32_t ticks)` | `src/task.c:422-426` | 未起调度时忙等兜底（`:423`）；否则 `cur_task->wake_tick = timer_ticks + ticks; task_block(T_SLEEPING)`（`:424-425`）。 |
| `task_tick_wake(void)` | `src/task.c:440-447` | 定时器 IRQ 钩子（IF 关）；扫描 `T_SLEEPING`，到期翻 `T_READY` 并置 `need_resched`（`:443-445`）。由 `sched_timer_tick()` 在 `:471` 调用。 |
| `task_yield(void)` | `src/task.c:410-415` | 把自己置 `T_READY` 后 `reschedule()`；协作式让步，非阻塞等待。 |
| `task_maybe_yield(void)` | `src/task.c:431-437` | 计数器阈值让步；ISR 上下文（`g_in_syscall`）直接返回（`:433`）。 |

任务状态枚举见 `include/task.h:30-39`：`T_UNUSED/T_READY/T_RUNNING/T_SLEEPING/T_WAIT_KB/T_WAIT_CHILD/T_WAIT_PIPE/T_ZOMBIE/T_STOPPED`。**没有 `T_WAIT_NET` 一类网络等待态**（见 §3.5）。

### 1.2 pipe 阻塞 / 唤醒（双槽位单等待者）

pipe 结构：`src/task.c:1351-1359`，`buf[PIPE_BUF]`、`open_r/open_w`、`len/head/tail`、`task_t *wait_r`（`:1357`）、`task_t *wait_w`（`:1358`）。**每端只记一个等待者指针，不是队列**。

- 唤醒读者 `pipe_wake_reader`：`src/task.c:1435-1440`，取 `pp->wait_r`（`:1436`）→ 清空槽位（`:1438`）→ 仅当状态为 `T_WAIT_PIPE` 才翻 `T_READY`（`:1439`）。
- 唤醒写者 `pipe_wake_writer`：`src/task.c:1442-1447`，结构对称（`:1443` 取槽、`:1445` 清空、`:1446` 状态复查）。
- 写者等待 `pipe_wait_writer`：`src/task.c:1449-1456`，记计数 `:1450` → `pp->wait_w = cur_task`（`:1452`）→ `task_block(T_WAIT_PIPE)`（`:1453`）→ 醒来清槽（`:1455`）。
- 读者等待 `pipe_wait_reader`：`src/task.c:1458-1465`，对称（`:1461` 挂指针、`:1462` 阻塞、`:1464` 清槽）。

调用点：

- `kpipe_write`：满判断 `src/task.c:1475` `if (free <= 0) { pipe_wait_writer(pp); continue; }`；写完唤醒读者 `:1485`。
- `kpipe_read`：空判断 `src/task.c:1496` `while (pp->len == 0)`；EOF 判定 `:1497`；等待 `:1498`；排空后唤醒写者 `:1507`。
- 关端唤醒：`kpipe_close_write` `:1516`（EOF 醒读者）；`kpipe_close_read` `:1523`（读者走了醒写者）。

### 1.3 子进程 / 线程等待

| 路径 | 检查点 | 阻塞点 | 唤醒点 |
|---|---|---|---|
| `task_wait_child` | `src/task.c:697` 谓词 `child->state` 非 `T_ZOMBIE/T_UNUSED` 即等 | `src/task.c:698` `task_block(T_WAIT_CHILD)` | 退出 `:626-628`；`task_kill` `:685`；`SIGTSTP` 停岗 `:748-749` |
| `task_wait_child_or_stop` | `src/task.c:708-709` 非 `T_ZOMBIE/T_STOPPED/T_UNUSED` | `src/task.c:710` `task_block(T_WAIT_CHILD)` | 同上 |
| `thread_join` | `src/task.c:3644` `if (th->state != T_ZOMBIE)` | `:3645` `th->waiter = caller`；`:3646` `caller->state = T_WAIT_CHILD`；`:3647` `reschedule()` | `thread_exit_current` `:3631-3633`（`if (t->waiter) { t->waiter->state = T_READY; t->waiter = 0; }`） |

注意：`thread_join` 复用 `T_WAIT_CHILD` 状态（`:3646`），等待关系挂在 `task_t.waiter` 字段（`include/task.h:97`）；退出路径先 reap 再唤醒父进程的次序修复见 `src/task.c:621-625`（v2.52：先 `maybe_autoreap()` 再醒父，避免 autoreap 把僵尸从阻塞的 shell 底下收走）。

### 1.4 键盘 / 控制台等待

| 路径 | 检查点 | 阻塞点 | 唤醒点 |
|---|---|---|---|
| `SYS_GETCH` | `src/task.c:1854` `while (kb_peek() == 0)` | `src/task.c:1855` `task_block(T_WAIT_KB)` | `kb_irq()` `keyboard.c:84-87` → `console_wake_all()` |
| READLINE 抢控制台 | `src/task.c:1748` `while (!console_try_own())` | 同 `:1748` `task_block(T_WAIT_KB)` | 同上；释放 `console_release()` `:799-801`、`console_wake_release()` `:815-817` |
| `^Z` 停岗后重等键 | `src/task.c:1865` `while (t->state == T_STOPPED)`；`:1866` `while (kb_peek() == 0)` | `:1865`/`:1866` `task_block` | `task_signal(SIGCONT)` `:730-733`；键盘 IRQ |
| 图形确认闸门 | `src/render.c:704` `while (!kb_peek())` | `render.c:704` `task_block(T_WAIT_KB)` | 键盘 IRQ |

- `console_try_own()`：`src/task.c:791-795`；`console_owner_tid()` `:803`。
- `console_wake_all()`：`src/task.c:805-813`，遍历任务表翻 `state == T_WAIT_KB` 者为 `T_READY` 并置 `need_resched`（`:807`）；ISR 内**不调** `reschedule()`（注释 `:808-812`，2026-10-27 FIX：ISR 内切换会破坏中断帧）。
- 键盘入队先于唤醒：`keyboard.c:84-87` 先 `ps2_drain()` 入队，再 `console_wake_all()`；USB 路径 `kb_usb_feed()` `keyboard.c:127` 同序。

### 1.5 网络等待（无阻塞队列）

- `net_tcp_saccept()`：`src/netstack.c:504-515`，忙轮询约 300 万次，每轮 `net_poll()` + `task_maybe_yield()`（`:510-512`），无阻塞态、无等待槽。
- `net_tcp_srecv_all()`：`src/netstack.c:542-558`，`net_tcp_srecv()`（`:523-539`，非阻塞排空）返回 0 时 `net_poll()` + `task_maybe_yield()`（`:550-552`），30 秒空闲超时返回 -1。
- `sshd_daemon_main()`：`src/ssh.c:531` 网卡未起 `task_sleep_ticks(1)` 续转；`:539` `task_maybe_yield()`。
- 结论：网络路径**不存在两段式阻塞/唤醒**，代价是忙轮询占 CPU；本轮无丢失唤醒可审，但待办要求一并核静态缓冲（`全局待办总表.md:506`），留到微批次 B2 旁注。

---

## 2. 现有临界区手段盘点

### 2.1 禁抢占计数 `preempt_depth_v`（唯一的可嵌套临界区原语）

- 定义：`src/task.c:136` `static volatile int preempt_depth_v;`，注释 `:133-135`：单核普通 int 即可，无原子需求；tick 与 syscall 出口在深度归 0 前推迟重调度。
- 接口：`preempt_disable()` `:138`（`++`）；`preempt_enable()` `:139`（`>0` 才 `--`）；`preempt_depth()` `:140` 只读查询。
- 消费点 1（定时器抢占）：`src/task.c:476-480`，`preempt_depth_v > 0` 时只置 `need_resched`、不切换。
- 消费点 2（syscall 出口）：`preempt_at_syscall_exit()` `:1568-1569`，深度 >0 直接返回不挑新任务。
- **全部调用点（仅 dl.c 三处）**：

| 位置 | 函数 | 区间 | 保护对象 |
|---|---|---|---|
| `src/dl.c:506` ↔ `:516` | `dl_open()`（入口 `:185`） | 填 `dl_mods[slot]` 槽位字段 `used/handle/owner_tid/base/span/export_cnt/sh` | 模块槽位分配与句柄分配 |
| `src/dl.c:594` ↔ `:596/:598` | `dl_close()` `:592` | `dl_find` + `dl_detach`；坏句柄早退 `:596` 先 `preempt_enable()` | 模块表条目与共享引用计数 |
| `src/dl.c:604` ↔ `:609` | `dl_close_all()` `:602` | 遍历全表 detach 本任务模块 | 同上，批量路径 |

`dl.c` 其余共享数据（`dl_sh[]`、`refcnt`、RO 帧池）**未进任何临界区**，靠单核 + 调用点不在 ISR 间接管。

### 2.2 裸关中断 `cli` / 开中断 `sti`（无保存/恢复包装、无嵌套计数）

全仓枚举（`grep '"cli"\|"sti"'`）：

| 位置 | 上下文 | 备注 |
|---|---|---|
| `src/intr.c:100` | 启动后期 `sti` | 一次性开中断 |
| `src/intr.c:189` | `isr_exception()` panic 守卫 `cli` | BSOD 死循环前关中断 |
| `src/bsod.c:46` | BSOD 入口 `cli` | 崩溃路径 |
| `src/bsod.c:518` | 崩溃重入守卫 `cli` | 配合 `g_in_panic` |
| `src/bsod.c:673` | 诊断转储临时 `sti` | 随后 `:681` 再 `cli` |
| `src/be_vbe.c:191` | 缓存禁用 / MTRR 改写序列 `cli` | 硬件序列窗口，无对应 `sti`（落 `wbinvd` 后由后续流程恢复） |
| `src/shell.c:1885` | 挂死终审后 `cli` + `hlt` | 停机路径 |

**不存在** `irq_save()`/`irq_restore()`/`pushfl-popfl` 保存 EFLAGS 嵌套关中断包装；也没有中断嵌套深度计数。现有 `cli` 全部是“永久停中断”的终态用途，没有一处用于保护可被 ISR 竞争的共享数据。

### 2.3 ISR 上下文标记

- `g_in_syscall`：`src/task.c:430` 定义；`:433` `task_maybe_yield()` 据此在 ISR 内不让步；syscall 入口 `:1609` `++`，出口 `:2642` `--`。
- 含义：ISR 内只做入队 + 置 `need_resched`，调度动作推迟到安全出口（键盘路径注释 `:808-812`）。

### 2.4 现状小结

- 保护粒度：`preempt_disable` 只挡**任务切换**，不挡中断；裸 `cli` 只出现在停机/崩溃/硬件序列，不护共享数据。
- 临界区内**允许阻塞睡眠**吗？现状答案是“没人这么用”：dl.c 三段区间内无 `task_block`；但代码没有形式约束，新原语落地时必须明确禁止持 `preempt_depth_v` 进入睡眠（见 §5.2）。

---

## 3. 两段式路径逐条审计（检查点 → 阻塞点 → 唤醒点 + 窗口标注）

> 窗口定义：谓词检查与“挂上等待者/置阻塞态”之间，唤醒者能否先跑一遍唤醒而落空。标注：**开** = 当前模型下可被打断；**闭（UP 协作式）** = 今天不竞态，但次序脆弱；**N/A** = 非两段式。

### 3.1 pipe 写（满 → 等空间）

- 检查点：`src/task.c:1475` `free = PIPE_BUF - 1 - pp->len; if (free <= 0) …`
- 挂等待者：`pipe_wait_writer` `:1452` `pp->wait_w = cur_task`
- 阻塞点：`:1453` `task_block(T_WAIT_PIPE)`
- 唤醒点：读者排空 `:1507` `pipe_wake_writer`；读者关端 `:1523`；`pipe_wake_writer` 本体 `:1442-1447`
- **窗口：闭（UP 协作式），但有两处结构性缺陷。**
  - 今天读者只能在写者 `task_block` 让出 CPU 后运行，检查→挂槽之间读者插不进来；ISR 也不排空 pipe。
  - 缺陷 a：`wait_w` 单槽（`src/task.c:1358`），第二个写者阻塞会覆盖第一个的 `wait_w`，前者再无人唤醒——多等待者场景必丢。
  - 缺陷 b：唤醒者 `:1446` 复查状态为 `T_WAIT_PIPE` 才翻 `T_READY`，但槽位已在 `:1445` 清空；若唤醒跑在等待者挂槽之前，槽位为空直接 `return`（`:1444` `if (!w) return;`），与上游 C.7 同款“队列还是空的，唤醒落空”窗口（`C-kernel.md:96`）。

### 3.2 pipe 读（空 → 等数据）

- 检查点：`src/task.c:1496` `while (pp->len == 0)`；EOF `:1497`
- 挂等待者：`pipe_wait_reader` `:1461` `pp->wait_r = cur_task`
- 阻塞点：`:1462` `task_block(T_WAIT_PIPE)`
- 唤醒点：写者写完 `:1485`；写者关端 `:1516`；`pipe_wake_reader` `:1435-1440`
- **窗口：闭（UP 协作式）**，缺陷同 §3.1（单槽 `wait_r` `:1357`；早醒落空 `:1437`）。

### 3.3 `task_wait_child` / `task_wait_child_or_stop`

- 检查点：`src/task.c:697`（`task_wait_child`）、`:708-709`（or_stop）
- 阻塞点：`:698`、`:710` `task_block(T_WAIT_CHILD)`
- 唤醒点：子任务退出 `:626-628`；`task_kill` `:685`；停岗 `:748-749`
- **窗口：闭（UP 协作式）。** 父子同核心，子任务只能在父阻塞后被调度；v2.52 已修“先 reap 后唤醒”次序（`:621-625`）。残余风险：唤醒者只看 `parent->state == T_WAIT_CHILD`（`:626`、`:685`、`:748`），父任务若因别的信号被翻走状态，唤醒同样落空；当前无信号抢占路径，风险低。

### 3.4 键盘 / 控制台等待（ISR 唤醒）⚠️ 本轮唯一敞开的窗口

- 检查点：`src/task.c:1854` `kb_peek() == 0`（GETCH）；`:1748` `console_try_own()`（抢控制台）；`render.c:704` 同型
- 阻塞点：`:1855`、`:1748`、`render.c:704` `task_block(T_WAIT_KB)`
- 唤醒点：`keyboard.c:86` `console_wake_all()` → `src/task.c:805-813`（`:807` 状态复查翻 READY）
- **窗口：开。** 理由：
  1. 内核态 `IF` 处于开状态，IRQ1 可在“`kb_peek()` 返回 0”与“`task_block()` 置状态”之间任意一刻打断当前任务；
  2. ISR 入队按键后调 `console_wake_all()`，但此刻当前任务仍是 `T_RUNNING`，`:807` 的 `state == T_WAIT_KB` 复查不命中，唤醒被丢弃；
  3. 随后任务置 `T_WAIT_KB` 睡眠；按键字节仍在扫描队列里，可下一次按键 IRQ 才被再次唤醒——若用户不再按键，任务就永久阻塞在一个有pending 字节的队列上。
- 缓解现状：醒来后 `:1854`/`:1866` 重新 `kb_peek()` 复查谓词，不会读到错键；丢的是“这次唤醒”，不是数据。
- READLINE 抢控制台路径额外问题：`console_wake_all()` 只翻 `T_WAIT_KB`，不做所有权交接；唤醒后回到 `:1748` 循环重抢，属协作式重试，尚可工作。

### 3.5 网络 `net_ipc` / netstack / ssh

- 现状：无 `T_WAIT_NET`、无等待槽、无 ISR 唤醒；`net_tcp_saccept` `netstack.c:504-515`、`net_tcp_srecv_all` `:542-558`、`sshd_daemon_main` `ssh.c:531/:539` 全部忙轮询 + `task_maybe_yield()`。
- **窗口：N/A（非两段式）。** 待办点名的“`netstack.c`/`ssh.c` 入队后睡眠前窗口”在当前代码里不存在睡眠入队动作；本轮审计结论是把该路径记为“忙轮询基线”，未来若引入 `T_WAIT_NET` 阻塞态，必须先套 §5.1 的临界区模板。
- 旁注：`netstack.c:391`（乱序等待）、`:1415`（等第二个 CRLF 字节）是协议缓冲内的循环等待，非任务阻塞。

### 3.6 `dl.c` 临界区（非等待路径，并发保护审计）

- 三段 `preempt_disable` 区间见 §2.1 表；区间内不阻塞、不睡眠。
- **窗口：N/A 等待窗口；并发隐患两条。**
  1. `dl_detach` 内 `sh->refcnt--`（`src/dl.c:567`）与 RO 帧池释放只在 detach 路径计数；`dl_open` 共享段命中的 `refcnt++`（`src/dl.c:491`）位于 `preempt_disable` 区间（`:506`）之前，对称保护未在本轮逐行核完；
  2. `preempt_disable` 不挡中断，而 dl 模块表当前不被 ISR 访问，故今天成立；SMP/开抢占后需复核。

### 3.7 `thread_join`（线程等待，最接近未来锁场景的一条）

- 检查点：`src/task.c:3644` `th->state != T_ZOMBIE`
- 挂等待者：`:3645` `th->waiter = caller`
- 置阻塞态：`:3646` `caller->state = T_WAIT_CHILD`
- 阻塞点：`:3647` `reschedule()`
- 唤醒点：`thread_exit_current` `:3631-3633`
- **窗口：闭（UP 协作式），但次序是全仓最脆弱的一条。** 检查与挂 `waiter` 之间若线程退出（未来 ring0 可抢占 / 多线程调度下可能发生），退出路径 `:3631` 见 `waiter == 0` 不唤醒；join 方随后挂上 `waiter` 并睡眠，再无人唤醒——丢失唤醒。今天调用者在 syscall 内核态、不可被抢占，线程退出者插不进来。

### 3.8 审计汇总表

| # | 路径 | 检查点 | 阻塞点 | 唤醒点 | 窗口定级 | 唤醒上下文 |
|---|---|---|---|---|---|---|
| 3.1 | pipe 写 | `task.c:1475` | `task.c:1453`（挂槽 `:1452`） | `task.c:1507`/`:1523` → `:1442-1447` | 闭（UP）；单槽 + 早醒落空 | 进程上下文 |
| 3.2 | pipe 读 | `task.c:1496` | `task.c:1462`（挂槽 `:1461`） | `task.c:1485`/`:1516` → `:1435-1440` | 闭（UP）；同上 | 进程上下文 |
| 3.3 | wait_child | `task.c:697`/`:708` | `:698`/`:710` | `:626`/`:685`/`:748` | 闭（UP） | 进程上下文 |
| 3.4 | 键盘/控制台 | `task.c:1854`/`:1748`；`render.c:704` | `:1855`/`:1748`；`render.c:704` | `keyboard.c:86` → `task.c:805-813` | **开** | **ISR 上下文** |
| 3.5 | 网络 | — | — | — | N/A（忙轮询） | 软轮询 |
| 3.6 | dl.c 表 | `dl.c:506`/`:594`/`:604` | 不阻塞 | — | N/A | 进程上下文 |
| 3.7 | thread_join | `task.c:3644` | `:3646-3647`（挂槽 `:3645`） | `:3631-3633` | 闭（UP）；次序最脆弱 | 进程上下文 |

---

## 4. 上游丢失唤醒窗口对照（fe617f2 `src/sync.c`）

依据 `C-kernel.md:93-103`（C.7）：

- **`mutex_lock`**：`sync.c:141-144` 次序 `wq_add` → `proc_set_wait_target` → `proc_block_current` → `wq_remove`。检查锁失败与入队之间无内部互斥量包裹；持锁者恰在此刻解锁并 `wq_wake_one`，队列仍空，唤醒落空；等待者随后入队睡眠，再无人唤醒。
- **`mutex_unlock`**：`sync.c:148-155` 先清 `locked`，再 `wq_wake_one`。清标志与扫队列之间存在缝隙，新来的抢锁者可能抢到锁、旧等待者又被唤醒一次（假唤醒方向）。
- **`sem_wait`**：`sync.c:172-175` 入队 → 释放内部 mutex → 阻塞；计数复查在内部 mutex 内，但入队与放锁次序仍需逐路径核。
- **`sem_post`**：`sync.c:179-184` 内部 mutex 内递增计数，释放后再 `wq_wake_one`。

### 4.1 本仓要怎么避免（两条路线，新原语二选一或叠加）

**路线 A：同一临界区内“复查谓词 + 入队 + 置阻塞态”**

- 唤醒者在同一把锁 / 同一关中断区间内改条件并发唤醒；等待者在离开临界区之后才阻塞。
- 对应到本仓：进程上下文路径用 `preempt_disable` 包“复查 + 入队”；ISR 唤醒路径用 `cli/irqsave` 包（§5.1）。
- 解锁侧次序：先挂等待队列可接收唤醒，再放条件；本仓现有 pipe/child 反向（先改条件后唤醒），在队列抽象落地时统一为“队列就位 → 改条件 → 唤醒”。

**路线 B：wake_seq 序号（可检测假唤醒与漏唤醒）**

- 等待者在读谓词前记录 `seq = wq->wake_seq`；入队后睡眠；醒来复查谓词，若不满足且 `seq == wq->wake_seq`，说明本次唤醒是空跑，继续睡（或计数上报）。
- 唤醒者每次 `wake_one/wake_all` 先 `wake_seq++` 再翻状态。
- 优点：不要求临界区绝对包住入队，能把静默挂死变成可计数事件；缺点：仍需避免“序号自增与入队”跨窗口，作为路线 A 的兜底而非替代。

> 上游既有实现本身带此缺陷（`C-kernel.md:100`：不能照抄其加锁次序）；本仓新原语只借 wq 抽象思路（C.4 `C-kernel.md:54-55`），次序按路线 A+B 重写。

---

## 5. 修复模板（每条路径选关中断还是禁抢占，及理由）

### 5.1 选型规则

| 唤醒来源 | 临界区手段 | 理由 |
|---|---|---|
| ISR 上下文唤醒（键盘 `T_WAIT_KB`，未来可能的网卡 IRQ） | **关中断（irqsave/cli）**，把“复查谓词 → 入队/置等待槽 → 置阻塞态”包成一段 | `preempt_disable` 只挡任务切换，不挡 IRQ；ISR 仍可在区间内打断并跑唤醒，窗口 §3.4 复现。必须 EFLAGS 保存/恢复，支持嵌套（本仓现状缺这个包装，§2.2）。 |
| 进程上下文唤醒（pipe、child、join），单核心 | **`preempt_disable`** 即可 | 唤醒者也是任务，只能在等待者阻塞/让步后运行；禁抢占已阻止其在临界区内插入。SMP 化或 ring0 可抢占后，升级为关中断。 |
| 共享数据被 ISR 与任务同时访问 | 关中断，无论是否阻塞 | 与等待队列无关的纯数据竞争，`preempt_depth_v` 挡不住。 |

### 5.2 通用约束（新原语落地时写进注释/契约）

1. **禁止持睡眠锁进入 `task_block`**：临界区（无论关中断还是禁抢占）内不得睡眠；需要睡眠的锁（mutex/semaphore）必须在阻塞前释放底层自旋保护。
2. **醒来必须复查谓词**：现有 `while` 循环结构（`:1496`、`:1854`、`:708`）保留，不假定唤醒携带条件成立——容忍假唤醒。
3. **入队幂等**：同一等待者不得重复入队；唤醒后清槽/出队与翻状态同一临界区（对照上游 wq_add 幂等 `C-kernel.md:55`）。
4. **唤醒者侧**：先让队列可被看到，再改条件，最后唤醒；唤醒遍历在同一保护下。

### 5.3 逐路径修复模板

| 路径 | 模板 | 要点 |
|---|---|---|
| §3.4 键盘（GETCH/READLINE/render 闸门） | `irq_save` → 复查 `kb_peek()`/`console_try_own()` → 登记等待（进队列）→ `irq_restore` → `task_block`；醒来 while 复查 | 本轮唯一需要优先补防的路径；先加 irqsave 包装，队列抽象在 B3 落地后替换登记动作。 |
| §3.1/3.2 pipe | `preempt_disable` → 复查 `len/free` → 挂 `wait_r/wait_w` → `preempt_enable` → `task_block`；唤醒侧同区间改 `len` 后唤醒 | 单槽先扩成固定数组队列（B3）；今天补防只为未来开抢占兜底。 |
| §3.3 wait_child | 维持现状；`preempt_disable` 包住“复查 state + 挂 parent 等待关系” | 唤醒者三处（`:626`/`:685`/`:748`）对称加保护。 |
| §3.7 thread_join | `preempt_disable` → 复查 zombie → 挂 `waiter` → 置阻塞态 → `preempt_enable` → `reschedule` | 次序修正：挂 `waiter` 必须在置 `T_WAIT_CHILD` 之前且同区间内。 |
| §3.5 网络 | 本轮不改忙轮询；未来 `T_WAIT_NET` 引入时按 ISR 唤醒档（网卡 RX 走 `net_poll` 软轮询则按进程档）套模板 | 静态缓冲审计另列，不在 J7 锁范围。 |
| §3.6 dl.c | 保持 `preempt_disable`；补核 `refcnt`/帧池对称保护 | 不属等待窗口。 |

---

## 6. 丢失唤醒探针设计（可复现）

### 6.1 目标

- 复现 §3.4 键盘路径的敞开窗口；
- 在 §3.1/3.2/3.7 的检查与入队之间人为插延迟，模拟未来可抢占/SMP 下唤醒者先跑；
- 把“永久睡眠”变成可计数、可串口转储的事件。

### 6.2 探针机制（诊断编译开关，默认关）

1. **插桩延迟点**：在每条路径的“谓词检查之后、挂等待槽之前”插入 `CATOS_PROBE_LOST_WAKEUP` 宏；开启时跑一个校准过的忙等循环（轮数可串口调），时长足以让对侧跑一遍唤醒流程。
2. **序号对照**：等待者入队前读 `wake_seq`（§4.1 路线 B），醒来比对；不等且谓词不成立 → `g_lost_wakeup++`，串口打印 `tid/路径/seq_before/seq_after`。
3. **看门狗兜底**：阻塞任务记录 `block_tick`；`task_tick_wake` 旁挂巡检，`T_WAIT_*` 状态超过阈值（如 5 秒 = 500 tick）未醒，转储任务表状态、等待槽、对方任务状态，计 `g_stuck_wakeup++`。
4. **复现步骤**：
   - 键盘路径：起两个 CE 任务，A 阻塞 GETCH；探针在 `:1854` 与 `:1855` 之间放延迟；脚本/人工触发一次按键；期望旧实现下 A 永久阻塞（或等下一次按键），探针计数 +1；补防后 A 被即时唤醒。
   - pipe/join：生产者/消费者对跑；延迟插在检查与挂槽之间，强制对侧先唤醒一轮；观察等待者是否永久睡眠。
5. **验收判据**（沿用 C.7 `C-kernel.md:99`）：探针下等待者必被唤醒且不永久阻塞；补防前后计数对比留串口日志；探针代码不进 release 构建（`CATOS_BENCH`/诊断开关同级）。

### 6.3 探针不做什么

- 不做 AB-BA 等待图（lockdep）：那是 B3 随 mutex 落地的配套，思路见 C.6 `C-kernel.md:79-89`，本轮只预留 `wait_target` 字段位置。
- 不改调度策略、不引入 SMP 假设。

---

## 7. 与 ring0 抢占的关系（未开抢占前的风险边界）

### 7.1 当前调度事实

- 定时器只抢占 ring3 用户代码：`src/task.c:476` `(f->cs & 3) != 3` 才挑新任务；ring0、idle、`preempt_depth_v > 0` 一律只置 `need_resched`（`:477-479`）。
- 内核 syscall 体不可异步抢占；让步点只有显式 `task_block`/`task_yield`/`task_maybe_yield`。
- ISR 可打断内核态，但 ISR 内不入队等待、不跑对侧条件（键盘 ISR 只入队字节 + 置标志，`task.c:808-812` 注释）。

### 7.2 未开抢占前是否仍有丢失唤醒风险

- **进程上下文 ↔ 进程上下文路径（pipe/child/join）：风险低。** 检查与阻塞之间对侧任务拿不到 CPU；窗口只在未来三种条件下打开：① ring0 可抢占；② SMP；③ ISR 直接操作对侧条件。今天的审计结论是“次序留痕、探针预埋、不贸然改代码”。
- **ISR ↔ 任务路径（键盘）：风险今天就存在。** 与抢占无关，只要 `IF` 开着，IRQ 就能打断检查→阻塞间隙；这是 §3.4 定级“开”的原因，也是开抢占前必须先补防的一条。
- **开抢占前置条件**（对齐 `全局待办总表.md:43`“是 ring0 抢占的前置；不先开抢占”、`:335`“先定位 ①，再 J7 锁/等待队列，最后谈 ②”）：
  1. 全部现有等待路径套过 §5.3 模板；
  2. 探针在补防前后各跑一轮，无 stuck 计数；
  3. waitqueue/mutex 两件套落地且 lockdep 边记录就位；
  4. 明确临界区内禁止睡眠（§5.2-1）。

---

## 8. 数据结构草案与工作量拆分

### 8.1 `waitqueue_t` 草案（思路借上游 C.4，固定数组、幂等入队）

```c
#define WQ_WAIT_MAX  MAX_TASKS          /* 与任务槽位同界，对照上游 SYNC_WAIT_MAX */

typedef struct {
    int       waiters[WQ_WAIT_MAX];      /* 阻塞者 tid；-1 空槽；幂等：tid 已在队则不重复入 */
    uint32_t  seq;                       /* wake_seq：每次 wake_one/all 先自增 */
    int       count;                     /* 当前排队数 */
} waitqueue_t;

void wq_init(waitqueue_t *q);
int  wq_add(waitqueue_t *q, int tid);    /* 幂等；返回是否新入队 */
void wq_remove(waitqueue_t *q, int tid);
void wq_wake_one(waitqueue_t *q);        /* seq++ 后唤醒队首；状态翻转在调用方保护下 */
void wq_wake_all(waitqueue_t *q);
```

### 8.2 `mutex_t` 草案（owner 记录 + 内部 wq，非自旋长锁）

```c
typedef struct {
    int       owner;                     /* 持锁者 tid；-1 = 空闲 */
    waitqueue_t wq;
    uint32_t  seq;                       /* 可与 wq.seq 联动 */
    /* lockdep 预留：int wait_target; 见 C.6，B3 再加 */
} mutex_t;

void mutex_init(mutex_t *m);
int  mutex_trylock(mutex_t *m, int tid);
void mutex_lock(mutex_t *m, int tid);   /* 抢不到入 wq 睡眠；醒来 while 复查 owner */
void mutex_unlock(mutex_t *m, int tid); /* 先让队列就位 → 清 owner → wq_wake_one */
```

- 底层保护：UP 阶段 `preempt_disable`；ISR 可触碰的锁升级关中断。
- 持锁不可睡眠；`mutex_lock` 睡眠发生在释放底层保护之后。
- semaphore 留待 mutex/wq 验收通过后再抽（C.5 `C-kernel.md:67-68`），本轮不设计。

### 8.3 三个微批次

| 批次 | 内容 | 预估 | 出口判据 |
|---|---|---|---|
| **B1 审计 + 探针骨架** | 本仓 7 条路径清单落档（本文 §3）；`g_lost_wakeup/g_stuck_wakeup` 计数与 seq 字段；插桩宏与忙等延迟点；键盘路径复现脚本/步骤 | 3–4 人时 | 探针能在键盘路径复现一次漏唤醒并计数转储；release 构建不含插桩 |
| **B2 既有路径补防** | §5.3 模板落地：键盘路径 irqsave 包装优先；pipe/child/join 次序修正与 `preempt_disable` 区间；dl.c refcnt 对称保护复核；网络忙轮询基线旁注 | 3–5 人时 | 探针下所有路径即时唤醒、无 stuck；三门禁（vprobe/E3/F11）回归不退化 |
| **B3 wq + mutex 两件套 + lockdep 边** | §8.1/8.2 结构与接口；pipe/join 迁移到 wq；`wait_target` 等待边记录与成环回追（C.6）；双线程争用自测（各 200 次，计数对账） | 6–8 人时 | 自测无漏计数、无自死锁；成环用例违规计数 +1 并转储；作为 ring0 抢占开放的前置签收 |

> 次序硬约束：B1 → B2 → B3，不跳批；B3 未签收前不开放 ring0 异步抢占（§7.2）。

---

## 9. 遗留与待核

1. `dl.c` `dl_sh[]`/`refcnt`/RO 帧池的对称保护未逐行核完，列 B2 复核项。
2. `console_wake_all()` 不做所有权交接，READLINE 抢控制台靠循环重抢；未来多会话终端需在 wq 之上补“所有权队列”语义。
3. 网络未来若从忙轮询改阻塞，唤醒来源（软轮询 vs NIC IRQ）未定，临界区档位届时再选。
4. 本仓无 `irq_save/irq_restore` 包装（§2.2），B2 键盘路径补防时需先补这个基础小工具。

---

**一句话摘要**：J7 本轮只审计不实现——本地 7 条等待路径中仅键盘 ISR 唤醒窗口今天敞开，其余在 UP 协作式下闭但次序脆弱；先 B1 探针复现、B2 按“ISR 路径关中断 / 进程路径禁抢占”补防、B3 再落 wq+mutex，三件套签收前不开放 ring0 抢占。
