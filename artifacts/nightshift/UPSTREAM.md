# 上游短清单（今晚可采用）— 2026-12-02 21:30

- 上游基线：`Nothing-Left2024/CatOS-Next` @ `fe617f2`（只读，未改动）
- 本仓基线：`ocean-2026/catos-os` @ `14255ee`（本文件写完时的 `origin/main`）
- 口径：只列"今晚或本周能判断、能落地"的条目；每条给 adopt / defer / reject 与理由。
- 14 件编号沿用 `docs/developer/90-待办/全局待办总表.md` §1。

| # | 上游机制 | 上游证据 | 本仓现状 | 差异性质 | 结论 | 对应 14 件 | 工作量 |
|---|---|---|---|---|---|---|---|
| U1 | 块设备抽象 + 写后回读 | `src/block.c:150/167/184`（`block_read_disk`/`block_write_disk` 统一入口，后端优先级 AHCI→ATA→RAM） | `kernel_v25/src` 无 `block_read` 抽象，FAT 直接调 ATA PIO（grep `block_read` 无命中） | A 确实更优（分层缺失，不是风格差异） | **adopt（今晚只做抽象层，不切启动盘）** | #7 | 4–6 h |
| U2 | FAT 全卷只读 fsck（位图 + 显式队列） | `src/fsck.c:86/121/132`（lost/cross-link/bad-chain/loop 四类计数；`:38` 遍历用显式队列不用递归） | `kernel_v25/src/fat.c:1724` 只有目录树完整性扫描 `fsck_walk_dir`，无全卷 lost-cluster 位图 | A 确实更优（覆盖面差距） | **adopt（只读、不写盘，先出报告）** | #4 | 3–5 h |
| U3 | mutex/waitqueue + 丢失唤醒防护 | `src/sync.c:123/141/143`（CAS 失败→`wq_add`→`proc_block_current` 三步分离，存在唤醒窗口） | 无通用 mutex/waitqueue（grep 无命中），靠任务状态协作让出 | A 机制更完整，但**上游实现本身有 bug** | **adopt 机制、reject 其实现**（入队+条件复查+睡眠同临界区，或 wake 序号） | #5 | 6–8 h |
| U4 | 线程：栈顶 64B syscall headroom + 页归属单一 owner | `src/proc.c:495/521/546`（`proc_thread_create`；用户栈顶留 64B，`[esp]` 放 `USER_EXIT_STUB`） | `kernel_v25/src/task.c:292` 已有 `thread_create` + TLS（3A 已落地） | B 我们已有等价实现，但**缺 headroom 审计** | **adopt 为审计清单**（不改架构，查 task.c 取参路径） | #3 | 1–2 h |
| U5 | 嵌套 exec 的状态保存清单（镜像/BSS/堆水位/argv/内核 ESP/返回点/分层缓冲） | `LIMITS_AND_EXEC_NOTES.md`（逐项清单） | CE 加载器有 exec，嵌套语义未系统验证 | A 清单价值 > 代码价值 | **adopt 为 J8 负例来源** | #10 | 1 h（用例表） |
| U6 | 落盘扇区级 undo journal（22 槽、只包元数据、ACTIVE 回滚） | `src/journal.c:8/38/52-54`（`JSTATE_ACTIVE`、整扇区头、`j_cap=22`） | `src/fat.c` 只有内存态 FAT 条目日志，无落盘回滚 | A 确实更优（崩溃一致性能力缺口） | **defer**（先做 U2 只读 fsck；journal 单列 P2，不可宣称整操作原子） | #4 后续 | 8–12 h |
| U7 | TCP 重传定时器 + 4 槽连接表 | `src/net.c:220/313-324/1551`（`rtx_tries`、`net_tick()` 重发、5 次放弃） | `src/netstack.c:6` 头注明确 "no retransmission - fine for the local slirp network" | A 确实更优（单连接、无重传） | **defer**（不在 14 件，P1；要重传+连接表，不学其按序无窗口当规范） | 无 | 6–8 h |
| U8 | 无 capability 的用户态驱动模型（MMIO/DMA 直通） | `src/ce.c:649/675`（`mmio_map` 任意物理地址、64 KiB 共享 DMA arena）、`src/driver.c:69` | 内核态 SB16/ES1371，无用户驱动 ABI | C 不适用 v25 边界（安全模型不成立） | **reject**（只借"HDA 内核后端"思路，见专项报告；不做用户态直通） | 无 | — |

## 今晚采用的三条（按落地顺序）

1. **U2 FAT 全卷只读 fsck**（#4）：风险最低，只读不写盘，能直接产出"全卷 4 类损坏统计"报告，是 14 件里最可能今晚真绿的 P0/P1 项。
2. **U1 块设备抽象**（#7 前半）：只加 `block_*` 层并让现有 ATA 走它，不切启动盘、不注册 AHCI 块设备；为 W2 的 AHCI 读写留干净接口。
3. **U4 线程 headroom 审计 + U5 嵌套 exec 清单**（#3/#10）：纯审计/用例，不改内核架构，当晚可出结论。

## 明确不做

- 不搬 CDE 320×200 桌面、不搬用户态驱动直通（U8）、不搬 fork/COW 单 PDE 实现（rewrite 级，需 64 位/大地址空间前提）。
- 不因"上游有"重开 SMP 调度、long mode、大内存、全量汉化。
- 不 merge / cherry-pick 上游；所有采用项按本仓契约重写并独立 commit。

> 详细证据、逐条差异与风险见 `docs/developer/91-上游学习/上游优点-采用清单-2026-12-02.md`（22:30 前产出）。
