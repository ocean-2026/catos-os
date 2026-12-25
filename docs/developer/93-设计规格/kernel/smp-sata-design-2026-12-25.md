# CatOS 多核（SMP）与 SATA/AHCI 支持设计规格（2026-12-25）

> 分支：`docs/v295-design-1225`（基线 `origin/main` = `2f966835`，v2.94.0）。
> 范围：把现有「拓扑观察 + 单 AP 唤醒打印 + AHCI 只读探测」推进到可落地的
> 多核调度骨架与 SATA 块设备骨架。本文只做**可执行设计 + 阶段一骨架建议**，
> 不要求本轮全部合入；任何代码改动必须先保证 `cd kernel_v25 && sh build.sh iso` 通过。
>
> 关联用户原话：「准备增加多核支持和 SATA 支持」。

---

## 0. 结论摘要（TL;DR）

| 线 | 现状（v2.94.0） | 阶段目标 | 风险最高项 |
|---|---|---|---|
| 多核 | MADT 枚举 + BSP LAPIC 探测；1 个 AP 经 INIT-SIPI-SIPI 唤醒后读 APIC ID、打印、`cli;hlt` 停机；无 IOAPIC 重编、无 per-core GDT/TSS、调度器仍是单核 | M0 全 AP 唤醒可运行 idle；M1 spinlock/原子/per-CPU；M2 SMP 调度 + 迁移 + TLB shootdown | AP 启动页表/栈/TSS；锁中断安全；TLB 一致性 |
| SATA | AHCI 控制器 + 单端口只读探测：PCI class `0x010601`、ABAR MMIO、CAP/PI/VS、GHC.AE/RST、IDENTIFY `0xEC`、轮询 PxCI；**未注册块设备、无 READ DMA、无 ISR**；ATA PIO 仍是唯一可用磁盘路径 | S1 端口初始化 + IDENTIFY 收口；S2 READ/WRITE DMA EXT（PRDT + 中断或轮询）；S3 挂到块设备层，ATA PIO 保留为回退 | DMA 缓冲帧对齐/物理连续；多端口/NCQ 留后；与 FAT 挂载后端选择 |

---

## 1. 现状盘点（代码实证）

下列条目均在本工作树 `kernel_v25/src/` 内核对过，行号以 v2.94.0 为准。

### 1.1 SMP / ACPI / 中断 / 锁 / 调度现状

#### 1.1.1 `src/smp.c`（244 行）——拓扑观察 + 最小 AP 释放，不是多核运行时

- **拓扑枚举**：`smp_init()`（`smp.c:162`）先 `acpi_init()`，再用 CPUID leaf 1 取 BSP APIC ID（`EDX[9]` APIC 特性位），读 MSR `0x1B`（IA32_APIC_BASE）取 LAPIC 基址与使能位（`smp.c:166-173`）。
- **MADT 计数**：`fw_cpus` 只统计 MADT 中 `flags & 1`（enabled）的记录；`online_cpus` 初始 1（`smp.c:177-183`）。
- **AP 释放路径（v2.86，证明路径可用）**：`smp_release_aps()`（`smp.c:113`）
  - 恒等映射未覆盖 LAPIC MMIO（`0xFEE00000`），先 `paging_kmap()` 映射（`smp.c:118`）；
  - LAPIC SVR 使能；把 `_smp_tramp_*` trampoline 拷贝到物理 `0x8000`，回填 4 个数据槽（cr3/cr4/entry/stack，`smp.c:121-132`）；
  - 对每个 enabled AP 发 INIT assert → de-assert → SIPI（向量 `0x08` → `0x8000`）→ 第二片 SIPI（`smp.c:142-153`）；
  - **只唤醒第一个 AP 后 `break`**（`smp.c:158`）；AP 入口 `smp_ap_entry()`（`smp.c:86`）读 LAPIC ID 寄存器、打印一行、置 `smp_ap_online=1`，随后无限 `cli; hlt`。
- **明确未做**（文件头注释 `smp.c:10-11`）：无 IOAPIC 重编程、无 per-core GDT/TSS、无调度器改动；BSP 继续跑全部任务。
- **现状缺口**：
  - 单个 `ap_stack[4096]` 静态槽（`smp.c:71`），只能支撑 1 个 AP；
  - 无 per-AP 页表描述、无 per-AP TSS、无 AP 中断向量表接线；
  - AP 上跑的是 BSP 相同内核地址空间，但 AP 没装自己的 GDT/TSS/IDT 切换路径；
  - 无 LAPIC 定时器、无 IPI 除 INIT-SIPI 外的其它用途（TLB shootdown、调度重驱均缺）。

#### 1.1.2 `src/acpi.c`（277 行）——只读固定表遍历，无 AML

- **RSDP 发现**：先 EBDA（`0x40E` 指针），再 `0xE0000..0xFFFFF` 扫描（`acpi.c:48-66`）；
- **RSDT/XSDT 遍历**：按 RSDP revision 选 XSDT(8B 项) 或 RSDT(4B 项)（`acpi.c:69-98`）；
- **MADT 解析**（`acpi.c:101-143`）：
  - type 0 Processor Local APIC：`proc_id/u8, apic_id/u8, flags/u32`；
  - type 1 IO APIC：`id/u8, rsvd/u8, addr/u32, irq_base/u32`；
  - type 2 Interrupt Source Override：`bus/u8, source/u8, global/u32, flags/u16`；
  - 边界由 `phys_ok()` 按恒等映射 RAM 上界守住，坏表降级为「无 ACPI」而不是 `#PF`；
- **FADT**：解析 I/O 空间 reset GAS（`0x38`）与 PM1a/PM1b 端口（`acpi.c:146-168`）；
- **缺口**：不解析 type 3（Interrupt Source Interrupt / NMI 等保留项）、type 5（LAPIC NMI）、type 6（LAPIC 覆盖）、type 10（x2APIC）；无 DSDT/AML；无处理器从属/簇拓扑（NUMA 域、smt/core 层级）。

#### 1.1.3 `src/intr.c`（385 行）——8259 PIC + PIT，无 IOAPIC 路径

- IDT 256 项，`idt_set()` 选择器 `0x08`（`intr.c:72-77`）；
- `pic_remap()`（`intr.c:82-90`）把主从 8259 重映射到 `0x20/0x28`，只留 cascade(2) 开；
- `intr_timer_init()` 配 PIT channel 0；`intr_enable()` 解掩 timer(0)/kbd(1)/cascade（`intr.c:93-103`）；
- `isr_irq()`（`intr.c:301`）按 `intno-0x20` 分发：IRQ0 节拍、IRQ1 键盘；IRQ7/spurious 有处理；
- **缺口**：中断仍走 8259 有线线；没有任何 IOAPIC 寄存器访问、没有 LAPIC 中断投递配置；APIC 定时器未接管节拍；无 IPI 向量（schedule-reschedule、TLB shootdown、stop 等）。

#### 1.1.4 `src/lock.c`（358 行）——单核 mutex + waitqueue，无自旋锁/原子原语

- `mutex_t`（owner tid + depth + wq）、`wq_t`（固定槽队列 + seq）；语义口径写明「非抢占单核心，mutex 保护睡眠/唤醒交接点，不是 CPU 并行」（`lock.h` 文件头）；
- 已有 `lock_irq_save()/lock_irq_restore()`（`lock.h` 末尾，`pushfl/popl;cli` 嵌套安全）；
- **缺口**：
  - 无 `xchg` / `lock cmpxchg` / `lock bts` / `lock inc` 等带 `lock` 前缀的原子原语；
  - 无 spinlock（忙等、不可睡眠、中断可关）；
  - 无 per-CPU 数据区；临界区保护模型是「关中断 + 单核协作让出」，不是多核互斥；
  - 无优先级继承、无死锁检测（注释明示本轮不做）。

#### 1.1.5 `src/task.c`——非抢占 ring0 协作调度，单核运行队列

- 调度模型（`task.c:4-9`）：ring0 代码不被异步切换，靠 `task_yield()/task_block()` 协作让出；ring3 用户代码由 PIT ISR 直接抢占；
- 有 `preempt_disable()/preempt_enable()`（`task.c:157-158`），但只是嵌套计数；
- TLS 走 GDT ring3 数据描述符 + GS_BASE（`tls_apply()`，`task.c:351`），per-task TLS 页已存在；
- **缺口**：单 runnable 队列、`cur_task` 单当前任务；无 per-CPU runqueue、无任务迁移、无跨 CPU 上下文切换的锁保护、无 TLB shootdown；FPU 切换已有 lazy FPU + `#NM` 陷阱（`task.c:352`），可复用。

### 1.2 磁盘驱动现状

#### 1.2.1 `src/ata.c`（384 行）——PIO ATA，当前唯一可用磁盘路径

- 4 个 IDE 槽位（primary/secondary × master/slave，`ata.c:169-174`），IDENTIFY `0xEC`；
- `ata_read()` / `ata_write()`（`ata.c:240/265`）LBA28 PIO，`inw/outw` 逐字传 512B；写后 `CMD_FLUSH 0xE7` 并采样 ERR/DF；
- 只读/预览模式闸门在 `ata_write()` 单点（`ata.c:270-282`）；
- 容量：LBA28 优先，LBA48 回退并钳到 `0x0FFFFFFF`（128 GiB，`ata.c:146-155`）；
- **缺口**：PIO 中断可用但当前为轮询；无 DMA；无 ATAPI；通道共享占用期间无并发。

#### 1.2.2 `src/ahci.c`（365 行）——只读 AHCI 探测，不注册块设备

- **PCI 扫描**：0xCF8/0xCFC 裸配置；class `0x010601`（AHCI 1.0）匹配（`ahci.c:244-245`）；命令寄存器置 bus-master enable（`0x6`，`ahci.c:247-248`）；
- **BAR**：取 `0x24`（BAR5）去低 4 位，`vbe_lfb_map()` 映射 `0x2000` 字节（`ahci.c:250-252`）；
- **控制器寄存器**：`CAP@0x00 / GHC@0x04 / IS@0x08 / PI@0x0C / VS@0x10`（`ahci.c:66-70`）；流程：AE → RST → 等 RST 清 → 仅 AE；复位后重读 PI（`ahci.c:270-278`）；
- **端口**：`PORT_BASE(p)=0x100 + p*0x80`；选 `PxSSTS.DET==3` 且签名 `0x101/0/0xFFFFFFFF` 的端口（`ahci.c:289-298`）；
- **命令资源**：每端口 4 个 4KiB 对齐帧：命令列表 CLB、FIS 接收区 FB、命令表 CT、数据缓冲 buf（`ahci.c:148-157`）；命令头 `CFL=5, C=1, PRDTL=1`（`ahci.c:177`）；
- **命令**：H2D FIS `0x27`，CMD `0xEC` IDENTIFY，PRDT 1 项 DBC=511（`ahci.c:182-194`）；`PxCI` 轮询到 bit0 清（`ahci.c:197-202`）；校验 TFD ERR 位后解析型号/容量；
- **停机路径**：`ahci_stop_all()`（`ahci.c:336`）逐端口清 ST→等 CR=0→清 FRE→等 FR=0，置 `ahci_stopped`；
- **缺口（明确未做）**：
  - 不注册块设备、不进入 FAT 挂载候选；
  - 无 READ DMA EXT `0x25` / WRITE DMA EXT `0x35`；
  - 无 PRDT 多表项 / 链式 scatter-gather；无 NCQ/多命令槽；
  - 无 AHCI ISR（`PxIE` 未配、GHC.IE 未开），完成判定纯轮询；
  - 无 FIS 接收中断处理（ device presence/change、SDB FIS）；
  - 数据缓冲为单帧，未做跨帧 DMA 缓冲池；无 DMA 缓冲缓存一致性清洗（x86  WB 下主存可忽略，但 MMIO 写屏障需复核）。

#### 1.2.3 调用顺序（`src/kernel.c`）

- `smp_init()`（`kernel.c:92`）在早期；`ahci_probe()`（`kernel.c:168`）在磁盘路径前；ATA 扫描由 `bootdev.c`/FAT 路径按需触发。

---

## 2. 多核支持设计

### 2.1 目标与非目标

**目标（本轮规格覆盖）**：
- M0：MADT 全部 enabled AP 经 INIT-SIPI-SIPI 唤醒，进入各自 idle 循环，可回读 APIC ID 与 per-CPU 序号；
- M1：spinlock + 32 位原子原语 + per-CPU 数据区，中断安全临界区；
- M2：per-CPU runqueue、协作式任务迁移、调度重驱 IPI、TLB shootdown IPI。

**非目标（明确留后）**：
- 抢占式内核调度（ring0 仍协作式）；SMT/簇拓扑感知调度；NUMA 亲和；
- x2APIC（物理模式先做，x2APIC MSR 模式作为后续开关）；
- 热插拔 CPU；CPU 离线/停驻热路径。

### 2.2 拓扑与 ACPI 扩充

1. **MADT 解析扩充**（`acpi.c`）：
   - 增补 type 5（LAPIC NMI）、type 6（LAPIC 地址覆盖）、type 10（x2APIC，识别即可，不启用）；
   - 保留 type 3/4/7/8/9/11 为「记录但不使用」；
   - 输出结构：`acpi_cpu_t` 增加 `acpi_id/uid` 占位；新增 per-IOAPIC 引脚数（CAP 不可得时按 24 估算）；
2. **LAPIC 基址裁决**：MSR `0x1B` 与 MADT `madt_lapic_addr` 不一致时以 MSR 为准并打串口告警；x2APIC（MSR 高位置位）记录 `apic_mode`，M0/M1 仍按物理模式跑；
3. **BSP 自描述**：BSP 也进 `cpu_online[]` 表，序号 0，APIC ID 来自 CPUID/MSR。

### 2.3 AP 引导序列（M0 收口）

#### 2.3.1 内存与资源

| 资源 | 方案 | 备注 |
|---|---|---|
| Trampoline 低内存 | 沿用物理 `0x8000`（16→32 位），`src/cpu.s` `_smp_tramp_*` | 多 AP 串行复用：BSP 逐片唤醒，每片等 AP 进入 C 入口后再发下一片；trampoline 内容在所有 AP 间不变 |
| AP 内核栈 | 每 AP 独立 8 KiB（kvheap 帧分配，16B 对齐），`ap_stack[cpu]` 表 | 替换现有单槽 `ap_stack[4096]`；栈顶回填 trampoline 数据槽 |
| 页表 | AP 复用 BSP 内核 `cr3`（恒等映射 + 内核段）；用户态页表在切到具体任务时再换 | 不做 per-AP 私有内核页表；trampoline 回填 BSP `cr3/cr4`（沿用 `smp.c:126-132`） |
| GDT/TSS | 每 AP 独立 GDT 副本 + 独立 TSS（ring0 栈指针 TSS.rsp0 = 本 AP 栈） | BSP GDT 先复制一份；AP 在 `pm` 段 `lgdt` 后切段；TSS 描述符索引固定 |
| IDT | AP 直接复用 BSP IDT（IDT 基址在全体 CPU 共享页） | 中断门 DPL=0；AP 上 `lidt` 同一表 |
| 中断状态 | AP 入口先 `cli`，装完 GDT/TSS/栈后再由调度路径决定开中断 | AP 早期绝不允许中断投递到未就绪向量 |

#### 2.3.2 引导时序（BSP 侧）

1. `paging_kmap(LAPIC_BASE)`；SVR 使能；
2. 分配 AP 栈/登记 `cpu_online[]`；
3. 拷贝 trampoline 到 `0x8000`，回填 cr3/cr4/entry=`ap_entry_c`/stack；
4. 对目标 APIC ID：INIT assert（ICR lo `0x0000C500`）→ 延时 10ms → de-assert（`0x00008500`）→ 延时 10ms → SIPI（`0x00004608`，向量 0x08）→ 延时 2ms → 第二 SIPI；
5. 等 AP 置 `cpu_online[i].ready`（忙等上限 2s，超时记 `ap_boot_failed`，继续下一片）；
6. 全部 AP 收完后，BSP 进入正常调度。

#### 2.3.3 AP 侧入口（`ap_entry_c`）

```
ap_entry_c:
  /* 已在 32 位保护模式、paging on、自有栈、共享 cr3 */
  1. 读自身 LAPIC ID（ID 寄存器 >>24），核对与 MADT 记录一致；
  2. 装本 AP GDT + TSS（rsp0 = 本 AP 栈）；lidt 共享 IDT；
  3. 写 per-CPU 区：cpu_no = 序号, lapic_id, online=1；
  4. 使能 LAPIC SVR；cli；
  5. 置 ready 标志；转入 idle 循环（hlt 等 IPI / 任务）；
```

**M0 验收**：`-smp N`（QEMU `-smp N`）下串口打印每个 AP 的 `apic_id` 与序号；`smp` 诊断命令列出全部 online CPU；任一 AP 引导失败不拖垮 BSP；重启/停机路径不误触未在线 AP。

**回滚**：M0 失败可由 `kernel.cmdline`/编译开关 `CONFIG_SMP=0` 退回现有「单 AP 证明路径」行为；`smp_online_cpus()` 退回 1。

### 2.4 锁模型与原子原语（M1）

#### 2.4.1 原子原语（`src/atomic.c` 新增，`include/atomic.h`）

32 位 x86，freestanding C89，GCC inline asm：

| 原语 | 语义 | 实现要点 |
|---|---|---|
| `atomic_read/set` | 普通读写 | `volatile` 读写；必要时 `__atomic` 回退 |
| `atomic_inc/dec` | `lock incl/decl`，返回新值 | `lock` 前缀；溢出不处理 |
| `atomic_xchg` | `xchg`（自带锁语义） | 返回旧值 |
| `atomic_cmpxchg` | `lock cmpxchg` | 期望==旧则写新，返回旧值 |
| `atomic_bts/btc` | `lock bts/btc` 位测试置位/清位 | 自旋锁标志位候选 |

#### 2.4.2 spinlock（`src/spinlock.c`）

```c
typedef struct { volatile uint32_t lock; } spinlock_t;

void spin_init(spinlock_t *l);
/* 持锁期间禁止睡眠/调度；irq_save 版本关中断防本地 ISR 重入 */
uint32_t spin_lock_irqsave(spinlock_t *l);
void      spin_unlock_irqrestore(spinlock_t *l, uint32_t f);
```

- 实现：`atomic_bts` 忙等；持锁者记录 `cpu_no`（调试用）；
- 中断安全：`irqsave` 变体在取锁前 `cli`，放锁后 `restore`；纯 `spin_lock()` 只用于确定无 ISR 竞争的路径；
- **禁止**：持锁期间 `task_yield/block/sleep`；调用可能阻塞的分配（帧分配走预留槽或回收路径评审）；
- 死锁防护（调试态）：同 CPU 重入检测（持锁者 `cpu_no == 当前` 即 panic）；M1 不做优先级继承。

#### 2.4.3 per-CPU 数据

- **方案 A（首选，M1）**：静态 `struct cpu_data g_cpu[CONFIG_NCPU]`，按 `cpu_no` 索引；当前 CPU 号存 per-CPU 变量，读路径 `g_cpu[cpu_current()]`；
- **方案 B（后续）**：GS 段基址指向本 CPU 区（类似现有任务 TLS 的 GS_BASE），`%gs:offset` 取当前 CPU；M1 先用方案 A，避免动 GDT/段描述符；
- 每个 CPU 的：`cpu_no / lapic_id / cur_task / runqueue 指针 / idle_ticks / irq_save_nesting / stats`。

#### 2.4.4 现有 mutex 的位置

- `mutex_t`（睡眠锁）保留给「需要阻塞等待」的交接点；多核下其内部队列表头必须由 spinlock 保护；
- ISR 安全的 `wq_wake_*` 路径在 M1 复核：摘链 + `task_wakeup` 持短自旋锁，不睡眠；
- `lock_irq_save/restore` 继续作为临界区关中断原语复用。

### 2.5 调度器 SMP 化（M2）

#### 2.5.1 运行队列与调度点

- 每 CPU 一个 runqueue（`cpu_data[cpu].rq`）；`pick_ready()` 先取本 CPU 队列；空队列再按「跨 CPU 迁移」规则找偷取候选；
- 调度点沿用现有协作式：`task_yield()`、`task_block()`、ISR 节拍内的可抢占点；ring0 仍不被异步抢占；
- 任务归属：`task_t` 增加 `cpu_affinity`（掩码，默认全允许）、`last_cpu`、`load_weight`；不强制绑核的任务可被迁移。

#### 2.5.2 任务迁移

1. 迁移决策：本 CPU 队列空 / 负载差超阈值（可先做简单：本队列为空即偷）；
2. 迁移交接：目标任务必须不在内核临界区（检查 `preempt_depth==0`、未持自旋锁）；摘出旧队列 → 持目标队列锁 → 入队；
3. 上下文切换：`schedule_to()` 切到 next 时更新 `cpu_data[me].cur_task`；FPU lazy 切换路径复用；
4. 迁移后旧 CPU 下次调度不再回到该任务。

#### 2.5.3 中断与 IPI

新增 IPI 向量（预留 0x40+）：

| IPI | 用途 | 投递 |
|---|---|---|
| `IPI_RESCHED` | 目标 CPU 上有新可运行任务，请求尽快调度 | 发送方 `lapic_send_ipi(target, vec)` |
| `IPI_TLB_FLUSH` | 目标 CPU 刷新指定页表/地址空间 TLB | 带地址空间号 + 可选页地址；收方 `invlpg` 或刷新整个 CR3 重载 |
| `IPI_STOP` | 停机/调试路径停驻目标 CPU | 收方 `cli; hlt` 环 |

- **TLB shootdown**：页表项撤销/换出路径，对持有该地址空间的在线 CPU 发 `IPI_TLB_FLUSH`；等待 ACK 计数归零再继续释放页；
- **LAPIC 定时器**：M2 可选接管节拍（每 CPU 独立 LAPIC timer 周期中断）；过渡期仍用 PIT IRQ0，节拍 ISR 内按 `cur_task` 记账。

#### 2.5.4 M2 验收 / 回滚

- 两 CPU 下两个 CPU 密集任务分别落在两个 CPU，`thread_switches`/tick 计数双 CPU 增长；迁移探针：任务在两队列间转移且不重复运行；TLB shootdown 探针：改页表后目标 CPU 下次访问拿到新映射；
- 回滚：`CONFIG_SMP=0` 退回单核调度；M2 模块独立编译开关，缺陷时先关 per-CPU runqueue 迁移。

### 2.6 阶段划分与验收对照表

| 阶段 | 内容 | 验收判据（串口/探针） | 回滚方式 |
|---|---|---|---|
| M0 | 全 AP 唤醒 + idle 循环；per-CPU 序号/ID 登记 | 每 AP 打印 `apic_id`；`smp` 诊断列全 online；失败 AP 不拖垮 BSP | 编译/命令行关 SMP，回单 AP 证明路径 |
| M1 | 原子原语、spinlock、per-CPU 区、mutex 队列加锁 | 原子算子宿主/探针单测；持锁重入检测；ISR 路径加锁评审通过 | 新原语独立文件，摘除不影响单核路径 |
| M2 | per-CPU runqueue、迁移、RESCHED/TLB/STOP IPI、shootdown | 双 CPU 负载分布；迁移不重复运行；TLB 一致性探针通过 | 退回单 runqueue 协作调度 |

---

## 3. SATA / AHCI 块设备设计

### 3.1 目标与非目标

**目标**：
- S1：控制器/端口初始化收口，IDENTIFY 稳定（现有探测加固为正式初始化路径）；
- S2：READ/WRITE DMA EXT，PRDT scatter-gather，中断完成通知（保留轮询兜底）；
- S3：注册到块设备层，与 ATA PIO 并列；FAT 挂载可选择 SATA 后端；ATA PIO 保留为回退。

**非目标（留后）**：NCQ 多命令队列、原生命令队列（NCQ/NCQ-admin）、Port Multiplier、热插拔事件处理、SATA 接口电源管理、AHCI 64 位寻址（32 位物理先做）。

### 3.2 探测与控制器初始化

#### 3.2.1 PCI 探测

- class 三字节 `0x01 0x06 0x01`（mass storage / SATA / AHCI 1.0）；现有 `ahci.c:245` 已匹配；
- 命令寄存器置 bus-master + MMIO enable（`0x6`）；BAR5（偏移 `0x24`）映射；
- 读 `CAP`：NCS(位0-4)、CCS(位8-12)、EMS(位13)、XS(位14)、NS(位15)、64-bit 支持(位31)、SNTF(位29)、SMPS(位30)；M1 只用 NCS/CCS；
- `VS` 主/次版本号记录；`PI` 实现端口位图；
- **GHC 流程**（沿用 `ahci.c:270-278`）：AE 置位 → RST 置位 → 等 RST 自清 → 清 RST 仅留 AE；复位后重读 PI。

#### 3.2.2 端口初始化（每实现端口）

1. 停端口：清 `PxCMD.ST` → 等 `CR(15)=0`；清 `FRE(4)` → 等 `FR(14)=0`；
2. 分配并对齐：命令列表（1KiB，1KiB 对齐）、FIS 接收区（256B，256B 对齐）、命令表槽（256B/命令，按 NCS）；现有 4KiB 单帧方案在 S2 改为帧池；
3. 写 `PxCLB/PXFB`（低 32 位；64 位支持留后，`PxCLBU/PXFBU=0`）；
4. 清 `PxIS`（写 1 清零）；`PxIE` 按使能位置位（成功/错误/数据就绪）；
5. 置 `FRE` → 等 `FR=1`；置 `ST` → 等 `CR=1`；
6. 读 `PxSSTS.DET` 与 `PxSIG`：`DET==3` 且签名 `0x101`（ATA）/`0x103`（ATAPI，留后）才视为有盘。

### 3.3 命令路径

#### 3.3.1 命令表与 PRDT

- 命令头（CL 内 32B/项）：`CFL(位0-3)=5`、`C(位10)=1`、`PRDTL(位16-19)`；`CTBA`（命令表物理地址）；
- 命令表：0x00 H2D FIS（64B）→ 保留 → 0x80 PRDT 项（16B/项：`DBA 64B 低32`/`DBAU 高32`/`reserved`/`DBC(16位)+IPC(15)+PRD(14)`）；
- PRDT 约束：每块物理连续（x86 帧分配 4KiB 天然满足）；跨帧用多 PRDT 项；DBC = 字节数-1；最后一项 PRD=1；
- DMA 缓冲：从帧池取 4KiB 对齐帧；读路径缓冲内容在命令完成后拷贝到调用方；写路径命令提交前把数据拷入 DMA 缓冲。

#### 3.3.2 命令集

| 命令 | FIS CMD | 说明 |
|---|---|---|
| IDENTIFY DEVICE | `0xEC` | 现有路径；1 扇区 512B |
| READ DMA EXT | `0x25` | LBA48：LBA 24bit 分 3 字节 + count 2 字节；多扇区 |
| WRITE DMA EXT | `0x35` | 同上；完成后可选 `FLUSH CACHE EXT 0xEA` |
| FLUSH CACHE EXT | `0xEA` | 写缓存落盘 |

- LBA48 寄存器填法：FIS `feature`、`sector_count(hi/lo)`、`lba_low/mid/high(hi/lo)`、`device`（位 6=LBA，位 4=0）；
- 错误判定：`PxTFD` 位 0=ERR、位 5=DF；`PxIS` 位 3=冲突/位 2=错误；出错读 `PxSERR` 记录。

#### 3.3.3 完成通知：中断优先，轮询兜底

- **中断**：GHC.IE（位 1）置位；端口 `PxIE` 使能 `DXCE(位1)`、`PSE(位2)`、`SDBE(位3)`；AHCI ISR 按控制器/端口扫 `PxIS`，清 IS 位，唤醒等待队列；
- **轮询兜底**：命令提交后带超时轮询 `PxCI` 对应位清 + TFD 无 ERR；用于早期中断未接线场景与超时兜底；
- ISR 上下文只做：登记完成/错误、摘等待队列、置 runnable；不做数据拷贝、不调度。

### 3.4 与现有 IDE/ATA 的回退关系

1. **设备枚举顺序**：ATA 4 槽位扫描保留；AHCI 控制器端口独立枚举；块设备表按 `(bus, slot)` 编号；
2. **挂载选择**：FAT 挂载优先策略（建议，可配）：SATA 盘 > IDE PIO；引导盘（stage1/ISO）路径不变；
3. **风险隔离**：AHCI 驱动在 S2 前仍保持「探测不注册」；一旦注册块设备，必须保证后端选择不会把已有 ATA 数据盘挂到未验证的 AHCI 后端（现有 `ahci.c:7-10` 注释描述的损坏风险）；
4. **写路径闸门**：预览/只读模式拦截点沿用块写单点口径；AHCI 写路径同样过只读闸门。

### 3.5 平台差异：QEMU ich9-ahci vs VMware

| 项 | QEMU `ich9-ahci` | VMware（默认 AHCI 控制器） | 处置 |
|---|---|---|---|
| 设备挂接 | `-device ich9-ahci,id=ahci -drive if=none,id=d0,file=… -device ide-hd,drive=d0,bus=ahci.0`（见 `tests/shutdown_probe.py:372-374`） | SATA 控制器 + 虚拟磁盘；PCI class 同为 `0x010601` | 探测不按型号白名单，按 class + CAP/PI 泛化 |
| 端口/签名 | 未起端口 `PxSIG` 可读 `0xFFFFFFFF`，`DET==3` 即接受（`ahci.c:295`） | 签名通常就绪后稳定为 `0x101` | 接受 `0x101/0/0xFFFFFFFF` 三态；起端口后复测签名 |
| MMIO 映射 | BAR5 映射 `0x2000` 足够 | 同规范；BAR 空间大小按 CAP/实现 | 映射长度按端口数 ×0x80 + 0x100 上取整到 4KiB |
| 中断 | 可用 IOAPIC/PIC 线；QEMU 默认引脚可共享 | VMware 走线通常独立 | S2 先轮询兜底，中断接线后再切；ISR 注册按 IRQ 号 |
| 64 位 | 多为 32 位 DMA | 视版本支持 64 位 | M1 强制 32 位地址；64 位 PRDT 留后 |

### 3.6 阶段验收

| 阶段 | 判据 |
|---|---|
| S1 | QEMU `-device ich9-ahci` 下控制器 CAP/PI/VS 打印稳定；IDENTIFY 型号/容量解析正确；复位/停机路径干净（复用 `ahci_stop_all` 判据） |
| S2 | READ DMA EXT 读已知扇区（如引导扇区/已知测试扇区）数据与 ATA 路径一致；WRITE DMA EXT + FLUSH 回读一致；中断与轮询两条路径都有探针覆盖 |
| S3 | 块设备表出现 SATA 盘；FAT 可挂载/读写；无 ATA 盘时 AHCI 单独可用；ATA PIO 回退路径回归通过 |

### 3.7 风险与不可行条件

- **DMA 缓冲不连续/未对齐**：PRDT 每项要求物理连续；跨帧必须拆项；帧分配器返回 4KiB 对齐帧是前置条件；
- **中断未就绪即依赖 ISR**：先轮询兜底，ISR 接线并探针验证后再把默认完成切到中断；
- **多命令竞态**：S2 单命令槽串行即可；NCQ/多槽在未做队列仲裁前不启用；
- **不可行条件（停止条件）**：若目标平台 BAR MMIO 无法恒等映射、或帧分配无法提供 DMA 可访问内存，S2 降级为「仅 IDENTIFY 探测」，不注册块设备；
- **数据损坏红线**：AHCI 后端未通过读一致性探针前，不得成为可写挂载后端。

---

## 4. 阶段一可开工的最小代码骨架建议

> 以下为草案/接口建议，**不要求本轮合入**；合入前必须过 `build.sh iso` 与既有探针。

### 4.1 内核侧（M0/S1 骨架，独立文件，便于摘除）

```c
/* include/smp_boot.h（草案） */
#define CONFIG_NCPU_MAX 8

typedef struct {
    uint8_t  apic_id;
    uint8_t  cpu_no;
    uint8_t  online;
    uint8_t  ready;
    uint32_t stack_phys;
} cpu_slot_t;

extern cpu_slot_t g_cpu[CONFIG_NCPU_MAX];
int  smp_boot_ap(uint8_t apic_id, uint32_t entry, uint32_t stack_phys);
void smp_ap_entry_c(void);          /* AP C 入口 */
```

- `smp.c` 拆出：拓扑表（MADT 枚举）保留；AP 引导循环改 `g_cpu[]` 多槽；trampoline 复用 `cpu.s` 现有 blob；
- 新增 `include/atomic.h`：`atomic_inc/xchg/cmpxchg/bts` inline asm；
- 新增 `src/spinlock.c`：`spinlock_t` + `irqsave` 变体；
- S1：`ahci.c` 拆 `ahci_ctrl_t / ahci_port_t` 结构；初始化序列函数化（`ahci_port_reset` / `ahci_port_start`），IDENTIFY 路径复用为命令槽 0。

### 4.2 宿主可测纯函数（优先落地切片候选）

- APIC ID/序号表查找、MADT 记录过滤（enabled 位、去重）这类纯逻辑可抽成无内核依赖函数，配宿主单测（参照 `tests/preview_mode_host_test.c` 模式）；
- AHCI PRDT 拆分计算（给定缓冲长度/帧边界 → 项数与各段 DBC）可纯函数化，宿主测覆盖跨帧/整帧/尾帧。

### 4.3 探针/验证清单（起步）

- `tests/smp_topology_host_test.sh`：MADT 记录过滤/编号纯逻辑；
- `tests/ahci_prdt_host_test.sh`：PRDT 项数/DBC 计算；
- 既有 `tests/shutdown_probe.py` S4 场景保持绿色（AHCI 停机路径不回归）。

---

## 5. 剩余待实现清单（Backlog）

**多核**
- [ ] M0：全 AP 多槽栈/表、per-AP GDT/TSS、AP C 入口 idle；失败隔离
- [ ] M1：`atomic.h` 原语、spinlock（irqsave + 重入检测）、per-CPU 区、mutex 队列加锁
- [ ] M2：per-CPU runqueue、任务迁移、RESCHED/TLB/STOP IPI、TLB shootdown ACK 计数
- [ ] ACPI：type 5/6/10 记录；x2APIC 模式识别（不启用）；CPU 层级拓扑留后
- [ ] LAPIC 定时器接管节拍（可选，M2 后）

**SATA/AHCI**
- [ ] S1：控制器/端口初始化函数化；CAP/PI/VS 校验；IDENTIFY 收口
- [ ] S2：DMA 帧池；READ/WRITE DMA EXT；PRDT scatter-gather；中断完成 + 轮询兜底
- [ ] S3：块设备注册；FAT 后端选择；ATA PIO 回退回归；只读闸门接入 AHCI 写路径
- [ ] 留后：NCQ/多命令槽、Port Multiplier、热插拔、64 位 DMA、电源管理

**验证基建**
- [ ] 宿主纯函数单测（拓扑过滤、PRDT 拆分）
- [ ] QEMU `-smp N` 多 AP 串口探针；双 CPU 负载/迁移探针；TLB 一致性探针
- [ ] AHCI 读/写一致性探针（与 ATA 路径交叉校验同一镜像）
