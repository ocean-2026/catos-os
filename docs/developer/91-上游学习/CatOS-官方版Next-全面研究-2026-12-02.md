# CatOS 官方版（上游 `Nothing-Left2024/CatOS-Next`）全面研究

- **研究对象**：`master` @ `26f4afe`（2026-12-02，「窗口主题：圆角 / 渐变标题栏 / 棋盘阴影 + theme 命令」），Apache-2.0。
- **规模**：`src/` 49 个 `.c` / **23,591 行**，`include/` 49 个头 / 2,625 行；`extapp/` 44 个 `.c`；`build/` **182 个 `.py` / 12,817 行**；根目录 13 篇 NOTES/ROADMAP。
- **方法**：浅克隆后按「启动 → 内存 → 进程 → ABI → 存储 → 图形/网络 → 安装 → 工程链」逐层读源码与头文件；关键结论标 `文件:行号`。前作 [全部可学清单](CatOS-上游Next-全部可学清单-2026-12-01.md)（基线 `fe617f2`）与 [声卡与驱动模型](CatOS-官方版Next-声卡与驱动模型-2026-12-01.md) 仍是细节补充，本文不重复抄录。
- **口径**：`已核实` = 本轮在 `26f4afe` 上实读；`沿引` = 来自前作笔记、本轮未逐行复核，落地前须回读。

---

## 0. 一句话判断

上游是一个**作者非常诚实、边界写得很清楚的教学 OS**：23.6k 行覆盖了引导、分页、进程、FAT32、AHCI、四款网卡、安装器、Win95 风桌面和用户态驱动，**每个子系统都小到一晚能读完**；代价是所有"现代 OS 该有的抽象"都被换成了最短路径——固定 4 MiB 用户窗口、单 PDE 的 COW、位图表驱动的 FAT 缓存、表驱动的驱动模型、直绘桌面。

它最值钱的不是功能，是 **13 篇 NOTES 里的失败记录**（GRUB 硬盘引导为什么走不通、AHCI 的 BSY 位、FAT32 BPB 偏移、PCnet 的 RAP 寄存器、BDL 不能带 IOC）。这些"现象 → 根因 → 修法 → 验收"是花钱买不到的。

---

## 1. 系统全貌

```
GRUB(Multiboot1) ──┐
                   ├─> boot/boot.s ─> kernel_main() ─┬─ vga/splash/klog/sysmode
自研 stage1+stage2 ┘                                ├─ mm → kheap → gdt → idt(+int 0x80)
                                                    ├─ kb → paging(恒等 512MiB) → proc(PIT 100Hz)
                                                    ├─ ipc → driver → auth
                                                    ├─ block(ahci|ata|ram) → usb(msc) → part
                                                    ├─ smp(AP idle) → net(4 NIC + 协议栈)
                                                    └─ bootmode: live | setup | boot | auto
                                                          └─ shell_run()  ← 所有路径最终回 shell

CE 容器：ring3，独立 PD，4 MiB 窗口，int 0x80，185 槽
桌面 CDE：内核态（cde.c），8 窗口 / 56 控件，320×200×8
用户态驱动：普通 .ce + drv_register + IO 端口租约 + /dev 通道
```

`kernel_main()` 的初始化顺序已核实（`src/kernel.c:194-372`），见下表：

| 步 | 动作 | 关键点 |
|---|---|---|
| 1 | `detect_boot_origin` / `bootmode_parse` | 从 multiboot 命令行取 `catos_mode=`；loader 名要立刻拷走（低内存会被分配器覆盖，`kernel.c:198-215`） |
| 2 | `vga_init` → `bootsplash_init` → `serial_init` | COM1 在任何日志之前初始化（VMware 曾因 5/7 位陈旧设置把日志打成乱码，`kernel.c:37-52`） |
| 3 | `klog_init` → `sysmode_init` | 日志环先于一切 |
| 4 | `mm_init` → `kheap_init` | 4 KiB 页框位图；内核堆 16 MiB 窗口 |
| 5 | `gdt_init` → `idt_init` → `idt_enable_syscall_gate` | 用户段 + TSS + `int 0x80` |
| 6 | `kb_init` → `paging_init` | 内核恒等映射，开 CR0.PG/WP |
| 7 | `proc_init` | PIC + PIT 100 Hz；**shell 成为 0 号任务** |
| 8 | `ipc_init` → `driver_init` → `auth_init` | fd 表、内建驱动表、uid 模型 |
| 9 | `block_init` → `usb_init` → `vol_find_resource` → `part_init` → 全盘 `part_scan_disk` | USB 在分区扫描之前，U 盘开机即可见 |
| 10 | 无盘时 `block_ramdisk_create` + `fat_mkfs` | live 会话（改动重启即失） |
| 11 | `smp_init` | 只唤醒 AP 跑 idle |
| 12 | `net_init` | 探测 4 款网卡 + DHCP |
| 13 | `bootmode` 分派 | setup 向导 / 启动选择 / 直接 shell |
| 14 | `shell_run` | 任何路径都回到这里，取消安装也可恢复 |

---

## 2. 引导：两套链，自研那套是被 GRUB 逼出来的

**ISO 路径**：GRUB Multiboot 1，内核加载到 `0x01000000`。

**硬盘路径**（`HDD_BOOT_NOTES.md` 全文已核实）：

- 作者先试 GRUB 装盘：能进 normal shell、`insmod fat` 成功，但一读分区就 `Read out of range`；BPB 逐字段复现 GRUB 检查全通过；memdisk 方案又被 Windows 版 GRUB 的 LZMA 截断 10 MiB 内核。**结论是工具链问题，不是配置问题**，于是自写两阶段。
- 磁盘布局：LBA0 stage1（512 B，INT13h AH=42h 读 LBA1..4）→ LBA1..4 stage2（2 KiB，实模式读盘 + INT15h AH=87h 搬到 16 MiB）→ LBA5..2047 空隙 → LBA2048 起 FAT32 → 分区之后 24 MiB 内核保留区。
- 为什么全程实模式：早期"实模式读一块 → 保护模式搬一块 → 回实模式"循环第二次 `int 0x13` 就 triple fault，因为 SeaBIOS 的磁盘服务是 32 位 thunk，换过 GDTR/IDTR 后状态已坏。**要么全程实模式，要么全程保护模式，不能来回切。**
- 为什么 INT13h 而不是自己驱动 ATA：ATA PIO 快（约 4800 扇区/秒）但只认 `0x1F0`，纯 AHCI 机器不暴露该端口；BIOS 服务通用，代价是 10 MiB 内核要 8–10 秒。
- 三个硬细节：`AH=42h` 单次最多 127 扇区（实战 120）；`AH=87h` 的 `CX` 是**字数**不是字节；GDT 的 `0x20/0x28` 必须是有效 flat CS/SS，留空即 triple fault。
- 入口不是 `load_addr`，而是 multiboot header `+0x1C` 的 `entry_addr`；直接跳 `0x1000000` 是跳进数据。

**四种模式**（`bootmode.h`）：`auto`（光盘：未装→向导，已装→菜单）、`setup`、`boot`、`live`。硬盘 stage1/2 固定传 `boot`，所以单系统也显示选择菜单。

**首启体验**：启动页块字母 logo + 百分比（刻意放慢到约 7 秒）；`bootselect_probe_all()` 扫所有盘/分区，按 `/etc/version` 从新到旧列；`sysmode` 区分 `installed` / `live-cd`，live 下账号等持久化功能直接提示"请安装"而不是假装能用。

---

## 3. 内存与地址空间

| 项 | 事实 | 位置 |
|---|---|---|
| 内核映射 | 前 512 MiB 恒等映射（4 KiB 页，supervisor） | `paging.h` |
| 用户窗口 | `USER_BASE=0x2000000`，固定 **4 MiB = 一个页表** | `paging.h` |
| 窗口布局 | CE 镜像 + bss + 用户堆 + 32 KiB 主栈 + guard page + syscall stub `0x23FF000` | `paging.h` |
| 线程栈 | 主栈顶到 stub 之间约 476 KiB，每槽 16 KiB，最多 28 槽 | `paging.h` |
| guard page | 栈下 1 页不映射，溢出触发 #PF 并诊断为 STACK OVERFLOW | `paging.c` / `proc.h` |
| COW | PTE 的 AVL bit9 作 `PAGE_COW`，写故障时复制 | `paging.h` / `proc.c` |
| 用户堆 | CE 容器内 bump + first-fit，512 KiB | `ce.c` |
| 大内存 | 无 PAE、无换页、无 highmem；堆优先 64 MiB 的 16 MiB 窗口，RAM 不足自动下移 | `README` 技术说明 |

**关键结论**：整个进程/COW/fork 设计都建立在"用户地址空间恰好 4 MiB"上。这不是巧合，是让 `fork` 只需遍历一个 PDE、`virt_to_phys` 只需查一层、COW 不需要 VMA 的前提。**一旦要 8 MiB 窗口或 64 位，这三个机制同时失效。**

---

## 4. 进程、线程、同步、IPC

### 4.1 进程与线程

- `PROC_MAX=32`，进程与线程**共用一张表**；线程用 `user_thread=1` + `tgid` 标记（`proc.h`）。
- 每进程：独立 PD、8 KiB 内核栈、30 ms 时间片（`PROC_SLICE=3`）。
- 0 号槽是内核 shell，在 ring0 跑，所以后台程序死循环时 shell 仍可响应。
- 线程复用 leader 的 PD，`npages=0`，页记在进程名下；线程栈顶**预留 64 B** 给 syscall 从用户栈取 8 个 cdecl 参数（否则 ring0 #PF）。
- 缺陷：线程槽与进程槽混用，`free_slot()` 先取任意空槽再判断是否超过 `USER_MAX_THREAD_SLOT=28`，只剩高槽时"有空位却创建失败"（沿引）。

### 4.2 fork + COW（已核实 `proc.c:375-470`）

- 复制 `proc_t` → 新建 PD → 取父 PD 的 `USER_BASE>>22` **一个 PDE** → 逐 PTE 标 `PAGE_COW`、清 `PAGE_RW`、`page_get`。
- 子进程复制内核栈上的 syscall frame，`eax=0` 作为 `fork()` 返回值。
- 写故障时 `pfa_alloc0` 复制整页，改 PTE 为私有，`page_ref=1`。
- **可学**：页引用计数 + 只读共享 + frame 复制。
- **不可学**：单 PDE 遍历；多线程进程 fork 的锁/堆幽灵状态没有处理。

### 4.3 同步（已核实 `sync.c:117-170`）

- 有 `atomic_cas`/`spinlock`/`mutex`/`semaphore`/`waitqueue`/`lockdep`（AB-BA 等待图）。
- **mutex 有经典丢失唤醒**：CAS 失败 → 读 owner → `wq_add` → `proc_block_current()`，全程不在同一临界区。若 owner 在 `wq_add` 之前解锁，unlock 看到空队列不唤醒，waiter 随即无条件睡眠 → **永久挂起**。
- **sem_wait 同样**：`mutex_unlock(&s->m)` 之后、`proc_block_current()` 之前，`sem_post()` 可能已经 wake；wake 发生在 block 之前，block 仍无条件睡。
- 正确写法：入队、条件复查、睡眠必须在同一临界区（关中断或持锁），或用 wake 序号。
- 另：`spinlock` 没有"持有期间不可阻塞"的运行时检查，靠注释约束。

### 4.4 IPC（已核实 `ipc.c:80-245`）

- 每进程 8 fd，0/1/2 固定 stdio；文件 fd、管道 fd、console fd 三类。
- **`ipc_close` 的管道引用计数是错的**：`if (--p->readers <= 0 && --p->writers <= 0)`——短路求值导致 readers 未归零时 writers 根本不减；两边都减也会"关读端把写端引用也扣掉"，EOF 语义直接坏。
- **文件 fd 没有 offset**：`ipc_read` 永远从文件头读，`ipc_write` 对文件 fd 直接返回 -1；所谓 fd 只是"能打开多个视图"。
- **信号在 PIT 中断里直接调用户 handler**（`ipc_poll_signals` → `h(sig)`）：等于在 ring0/IRQ 上下文执行用户代码，栈和重入都不可控。正确做法是只置 pending，回用户态 trampoline 投递。
- **`ipc_kill` 不做 uid/capability 检查**：任何进程能杀任何进程。

---

## 5. CE 容器与 ABI（185 槽）

| 项 | 值 |
|---|---|
| 槽数 | `CE_API_SLOTS 185`，API 2.25（尾槽 `dma_alloc`） |
| 文件格式 | 20 字节头 `CE01` + entry + bss_size + api_offset + image_size |
| 加载基址 | `0x2000000`；镜像 ≤256 KiB，bss ≤512 KiB |
| 入口 | `int ce_main(int argc, char **argv)`，`int 0x80` |
| 栈 | 主 128 KiB / 每次嵌套子进程 64 KiB（原 8 KiB） |
| 堆 | 512 KiB，first-fit + bump，带 snapshot/restore |
| 嵌套 exec | `CE_NEST_MAX=4`，按层轮转 768 KiB 镜像缓冲 |
| 窗口 | 4 MiB，含镜像/bss/堆/栈/guard/stub |

**API 分段**（按 `ce.h` 注释）：

| 版本 | 内容 |
|---|---|
| 1.x–2.14 | 控制台、文件、FS、网络、图形、鼠标、CDE 控件、电源 |
| 2.15 | guest 输入归属 |
| 2.16 | fd / pipe / 信号（Phase 2） |
| 2.17 | `fork`（Phase 3b） |
| 2.18 | 驱动模型（Phase 9） |
| 2.19 | 用户线程（Phase 10） |
| 2.20 | 完整用户驱动 API |
| 2.21 | 驱动数据通道 `/dev/<name>` |
| 2.22 | 中断 + `sleep_ticks` |
| 2.23 | PCI 配置 / MMIO / VA→PA（用户态驱动原语） |
| 2.24 | 流式文件读（绕开 128 KiB 编辑器视图） |
| 2.25 | 物理连续 DMA（64 KiB 静态 arena） |

**嵌套 exec 的保存清单**（`LIMITS_AND_EXEC_NOTES.md`，对本轮兼容层最有价值）：调用者镜像+bss、堆空闲链表头+bump 水位、argv/argc、内核 ESP/返回点、镜像缓冲按层轮转。**单层静态缓冲会在两层嵌套时互相覆盖**——这是上游真实踩过的崩溃。

---

## 6. 存储栈

```
block.c（统一 8 盘抽象，hd0..hd7）
  ├─ ahci.c   4 控制器 × 8 端口，48 位 LBA，PRDT 4 MiB，COMRESET，rescan
  ├─ ata.c    PIO LBA28，4 个 IDE 槽位全扫（多设备）
  ├─ usb.c    UHCI + Bulk-Only + SCSI（≤4 个 LUN）
  └─ ramdisk  16 MiB，仅 live
part.c  MBR + EBR + GPT（保护性 MBR 0xEE → GPT 头/备份头）
fat.c   FAT32：整表缓存（≤4 MiB）、LFN、递归删除、脏扇区写回、写后校验
journal.c  卷保留区 8..31，22 槽 undo journal
fsck.c     全卷位图：lost / cross-link / bad chain / loop，-r 回收
recovery.c /var/log/state dirty 标志
vol.c     MBR 0x1A0 "CATOSRSC" 卷标签（资源盘优先挂载）
iso.c/atapi.c  ATAPI + ISO9660（只读，无 Rock Ridge/Joliet）
```

关键设计：

- **`block.c` 是唯一抽象层**，上层（分区/FAT/安装器）只认 disk index；`block_read_disk()` 可在不改当前选择的情况下读任意盘（分区扫描必须这样）。
- **AHCI 的错误策略**：命令出错软复位重试一次；连续 4 条失败把端口短路，后续 I/O 立即 -1；`disk rescan` 恢复。这是"坏盘不要把系统拖死"的正确取舍。
- **journal 只包元数据**，22 槽，超过就 `commit_and_restart()` 分批——**不是整操作原子**，作者自己写清了。
- **`fat_mkfs()` 预留盘尾 24 MiB** 放内核；卷太小（`part_sec <= 2*KERNEL_RESERVE_SECS`）时不做预留，安装器会报错而不是写坏盘。
- **格式化逐写校验 + 回读**，失败输出具体原因（只读盘 / 容量不符 / 回读不一致）。
- **挂载失败给具体原因**（NTFS / FAT16 / exFAT / 无引导记录 / FAT 表过大），不是 unknown error。
- **USBMSC 插上即成为 hdN**，`format`/`ls`/安装器与 SATA 盘完全同路径。

---

## 7. 安装、启动选择与卷标签

- `install.c`：mode 13h 图形向导，五步 Welcome/License/Disk/Options/Confirm + 进度 + 完成；`boot_install()` 写 stage1 → stage2 → 内核到保留区 → 回读校验 `0x1BADB002`。
- **顺序承重**：`boot_install()` 必须在 `vol_tag_write()` 之前，因为卷标签写在 MBR `0x1A0`，正落在 stage1 覆盖区。
- `bootselect.c`：扫所有盘/分区找 `/bin/sh.ce`，按 `/etc/version` 选最高；探测前保存、结束后恢复"原盘 + 原挂载卷"，否则 shell 会突然指向最后扫到的分区。
- `vol.c`：`CATOSRSC` 标签让"装在 hd1 的系统"下次启动仍是系统盘，不用改固件启动顺序。
- `sysmode`：live 下账号/日志等持久化功能显式降级并提示安装。

---

## 8. 图形与桌面

- **显示**：320×200×8bpp，两条路径——VGA mode 13h（`0xA0000`）与 VMware SVGA 线性帧缓冲；支持 640×400 二倍缩放（`gfx_set_scale`）。
- **双缓冲 + 脏矩形** `gfx_flush`；显存不够自动退回直写。
- **CDE 内核态**：8 窗口（`CDE_MAX_WINS`）、56 控件（`CDE_MAX_WIDGETS`）、事件队列 20 种事件；标题栏/最小化/最大化/关闭/缩放/拖动/置顶；下拉菜单 + `&` 加速键 + Alt+字母；任务栏按钮 + 时钟。
- **主题（Phase 19，`26f4afe`）**：`cde_theme_t` 表驱动，圆角、抖动渐变标题栏、棋盘阴影，`theme` 命令切换；`gfx_fill_round_rect` / `gfx_vgradient` / `gfx_shadow` 新增在 `gfx.c`。
- **字体**：8×16 VGA 字库裁成 8×12（丢空行、不重采样），标题 15 px、菜单 13 px、列表行 12 px。
- **job.c**：窗口程序不能 `ce_run()`（会冻结桌面），改成"进程 + 两条管道 + 非阻塞轮询"；`cde_job_*` 让终端里 `run calc.ce` 可交互，慢命令不冻桌面。
- **guest 窗口**：图形程序由内核托管到窗口（`cde_guest_begin`），独立进程运行、崩溃不拖垮桌面，画面按窗口自动缩放。
- **取舍**：直绘没有合成缓冲，窗口重叠会撕裂（作者承认）；但 320×200 下换来了极低内存与延迟。

---

## 9. 网络

- **4 款网卡**自动探测：e1000/e1000e（MMIO+DMA 环）、RTL8139（I/O + 8 KiB 环）、PCnet-PCI（I/O + 32 位描述符）、NE2000/RTL8029（远程 DMA，不依赖 guest DMA）。探测顺序 e1000 → rtl8139 → pcnet → ne2000。
- 协议：ARP / IPv4 / ICMP / UDP / DNS / DHCP / TCP；`curl` 支持裸主机名与任意 HTTP 状态。
- **TCP**：4 连接槽（`TCP_MAX_CONN 4`），每槽独立 seq/ack/rxbuf；发送记录 `rtx_seq/rtx_len/rtx_flags/rtx_data[1024]/rtx_time/rtx_tries`；`net_tick()` 超时重发（300 ms 起指数退避，5 次判死链）。
- **边界**：只接受按序段，乱序直接丢；无滑动窗口/拥塞控制；无 RST/TIME_WAIT；无 `listen/accept`（纯客户端）。**不是完整 TCP**。
- **内存布局**：网卡 DMA 区固定 16 MiB 以下（PCnet 24 位地址上限），PCnet `0x500000`、e1000 `0x520000`、RTL8139 `0x530000`；NE2000 用卡内缓冲。

---

## 10. 安全与多用户

| 项 | 事实 | 评价 |
|---|---|---|
| 账号 | `/etc/passwd` `name:uid:hash:home`，最多 8 用户，`/home/<name>` | 持久化做对了 |
| 口令 | **FNV-1a，无盐，无 KDF** | 作者明说"教学简化，不是真安全" |
| 权限 | root/非 root；`/etc/perms` 的 ACL-lite（48 条，`path|mode|uid`） | **默认开放**：不在表里的文件任何人可读写 |
| 审计 | 32 条环，`audit` 查看 | 有比没有强 |
| 用户驱动 | 只仲裁 IO 端口；MMIO / PCI 配置空间**不检查归属** | 单用户信任模型 |
| DMA | 一块 64 KiB 共享 arena，固定 VA，一次一个 CE | 无 per-device 隔离 |
| 进程间 | `ipc_kill` 不校验 uid | 任何进程可杀任何进程 |

**结论**：它是"单用户工作站"的安全模型，不是多用户 OS。我们要接用户驱动/应用 ABI，必须补 capability + 设备归属，不能照搬。

---

## 11. 可观测性与可靠性

- `klog`：192 行内存环，落盘 `/var/log/klog`；`dmesg` 看本次，`dmesg -p` 看上次（含上次 fault/panic）。
- `bsod`：全屏蓝底白字，STOP 码 / 异常名 / CR2 / 寄存器 / `函数+偏移` 符号化 EIP，并镜像 COM1；用户态异常只杀进程。
- `ksym`：从 `nm` 生成符号表，供 BSOD 与栈回溯。
- `recovery`：挂载写 dirty、正常关机写 clean；硬断电后下次启动告警并提示 `fsck -r`。
- `hwinfo`：CPUID / 内存 / 显示模式 / RTC / bootloader / SATA 控制器与端口位图 / 每盘型号容量 / 分区表 / 整条 PCI 总线（含"NVMe 无驱动"提示）/ 网卡。
- `sysmode`：启动横幅直接显示 `installed` / `live-cd`。

---

## 12. 构建与验证体系

- `build.sh`：Windows MinGW / MSYS 下无 make；`resolve_toolchain()` 会 smoke-test `-m32` 并缓存，避免 PATH 里第一个 gcc 是坏的 32 位构建（`GCC_CRASH_FIX_NOTES.md` 记录过 cc1 崩溃）。
- ISO：优先 `grub-mkrescue`+`xorriso`，没有就用自带 Python 生成器（ISO9660 + El Torito no-emulation）。
- **Python 是构建必经依赖**：`gen_builtin.py`（缺 `play.ce` 现场编译）、`gen_bootblob.py`（stage1/2 → `bootblob.inc`）；找不到 python 直接报错。
- 测试：`build/qrun.py` 支持 `QRUN_EXTRA` / `QRUN_DRIVE` 组合 IDE/AHCI/SMP；无头 QEMU + `screendump` 做 GUI 回归；ISO 构建后解析 PVD → 根目录 → `kernel.bin` extent，与 `build/kernel.bin` 比 md5，防"ISO 里是旧内核"。
- **弱点**：182 个脚本没有统一入口、没有 pass/fail 汇总，`*2/*3/*4/*5.py` 大量并存；这是"一个 Phase 一支脚本"的累积资产，不是产品化测试系统。

---

## 13. 设计取舍表（哪些是"教学简化"，哪些是"工程债"）

| 取舍 | 换来了什么 | 代价 | 我们该学吗 |
|---|---|---|---|
| 固定 4 MiB 用户窗口 | fork/COW/virt_to_phys 都只需一层页表，代码极短 | 地址空间无法增长；fork 只遍历一个 PDE；64 位直接失效 | **只学机制，不学实现** |
| 内核态 CDE 直绘 | 无合成器、低延迟、内存极小 | 窗口撕裂；应用与桌面同崩溃域；控件不可跨进程复用 | 不学（我们块树契约更远） |
| 表驱动用户驱动（无 LKM） | 内核保持单二进制；驱动就是 `.ce` | 无 MMIO/PCI 归属检查；DMA 共享 arena；无 IOMMU | 学生命周期，安全模型重做 |
| 位图表 FAT 缓存（≤4 MiB） | 实现简单、查找快 | 大卷直接拒绝（"FAT32 table too large to cache"） | 可学，需支持回退 |
| journal 22 槽 | 实现小、可预测 | 大事务被拆分，不是整操作原子 | 学，但要对内说清边界 |
| 快照式嵌套 exec（深度 4） | 不用真进程也能"程序调程序" | 深度硬限；镜像缓冲 4×768 KiB 静态 | 只借保存清单 |
| 单用户安全模型 | 省掉 capability/IOMMU/审计对象 | 任意 CE 可改任意 PCI、杀任意进程 | 不学 |
| AP 只跑 idle 的 SMP | 证明 AP 能进内核，不用改分配器/控制台/进程表 | 不是真并行，收益接近 0 | 不学 |
| FNV-1a 口令 | 20 行实现 | 无盐、无 KDF，不可当安全 | 不学 |

---

## 14. 缺陷与风险清单（`26f4afe` 实读）

> 只列会改变行为的；"沿引"表示前作记录、本轮未逐行复核。

| # | 级别 | 位置 | 问题 | 影响 |
|---|---|---|---|---|
| 1 | P0 | `sync.c:117-146` | mutex 入队/复查/睡眠不在同一临界区 | 丢失唤醒 → 线程永久挂起 |
| 2 | P0 | `sync.c:152-170` | sem_wait 同类窗口 | 同上 |
| 3 | P0 | `ipc.c:92-105` | 管道 close 短路递减 readers/writers | EOF 语义坏；引用计数错 |
| 4 | P0 | `ipc.c:225-236` | PIT 中断里直接调用户 signal handler | ring0 执行用户代码；崩溃/重入 |
| 5 | P0 | `proc.c:381-404` | fork 只复制一个 PDE | 窗口一变大即静默丢页 |
| 6 | P1 | `ipc.c:109-120` | 文件 fd 无 offset；write 直接 -1 | API 语义不成立 |
| 7 | P1 | `ipc.c:208-212` | `ipc_kill` 无 uid 检查 | 任意进程杀任意进程 |
| 8 | P1 | `ce.c:649-661` | `mmio_map` 任意物理地址 | 任意 CE 映射任意 MMIO |
| 9 | P1 | `ce.c:675-690` | 64 KiB 共享 DMA arena | 并发音频/多驱动互相踩 |
| 10 | P1 | `driver.c` | 只仲裁 IO 端口，PCI 配置写不检查 | 用户驱动可改任意设备 |
| 11 | P2 | `proc.c` `free_slot` | 线程槽与进程槽混用，先取任意空槽再判上限 | "有空位却创建失败" |
| 12 | P2 | `proc.h` 注释 | 写"fork 是完整物理拷贝（no COW yet）"，实际已 COW | 文档漂移，误导读者 |
| 13 | P2 | `fat.h` 注释 | 写"只支持 8.3、读时跳过 LFN"，实际有 LFN | 文档漂移 |
| 14 | P2 | `README` | 写"系统调用表（API 2.15）"，实际 2.25 | 文档漂移 |
| 15 | P2 | `journal.c` | 头结构历史上只有 16 字节，`block_read` 读 512 字节会越界写 | 沿引；当前需复核 |
| 16 | P2 | `fsck.c` | 递归调 `fat_iterate()` 会因单静态缓冲只扫一个目录 | 沿引；已改显式队列，需复核 |
| 17 | P2 | `net.c` | 仅按序接收、无窗口/乱序/RST/TIME_WAIT | 能力边界，非 bug |
| 18 | P2 | `cde.c` | 3434 行 / 132 函数单文件；全局单例 | 可维护性 |

---

## 15. 与发行版的差异（摘要）

完整逐维度表见 [官方版 vs 发行版 · 逐维度对标](官方版-vs-发行版-对标-2026-12-02.md)。三句话：

1. **上游强在底层能力密度**：存储栈、并发原语、进程模型、安装与首启、网卡覆盖。
2. **发行版强在工程治理与产品面**：14 道门禁与三方一致证据、capability/签名包/ACL、24bpp 与块树契约、应用生态与包管理。
3. **兼容的真正障碍不是 185 个槽，而是槽背后的 fork/signal/mutex/嵌套 exec/AHCI 语义**。

---

## 16. 可借鉴清单（按我方价值排序）

**P0（卡住我们自己的批次）**

| 学什么 | 具体机制 | 落地形态 |
|---|---|---|
| FAT 全卷 fsck | 位图标记已见簇 + 显式队列遍历；lost/cross-link/bad-chain/loop 四类统计；`-r` 回收 | 先只读，再 `-r`；不改写盘路径，风险最低 |
| dirty 标志 | `/var/log/state` 挂载写 dirty、正常关机写 clean | 十行级改动，立刻有告警 |
| 锁的正确写法 | 入队+复查+睡眠同临界区；lockdep 等待图 | 我们做 waitqueue/mutex 时直接照这个反面教材避开 |
| AHCI 块层 | 4 控制器 × 8 端口、4 MiB PRDT、错误软复位、4 次短路、COMRESET、rescan | 我们已有只读探测，下一步接 `block` 抽象；切换前必须写后回读验哈希 |

**P1（能力拼图）**

- GPT 解析 + 稳定分区命名（`hd0p1`/`ahci0p1`/`usb0p1`）+ 卷标签；
- 最小 devfs（null/zero/random/console/version/uptime/meminfo），所有输出带边界；
- TCP 重传 + 连接表（我们 sshd 是服务端，客户端丢包恢复弱）；
- HDA 内核 backend（复用现有 `snd.c` 的 PCM 接口，不开放用户态 MMIO）；
- USB 大容量存储（UHCI + BOT/SCSI）；
- 安装向导的"五步 + 进度 + 取消可回退"形态。

**P2（只借思路）**

- 每个 Phase 配一支可复跑验收脚本（但要编号、单入口，不要 `xxx2.py`）；
- ISO 构建后自校验 kernel.bin 的 extent；
- BSOD 的 `函数+偏移` 符号化。

**明确不学**：单 PDE COW、固定 4 MiB 窗口、IRQ 里调用户 handler、全局 fd 无 offset、AP 只 idle 的 SMP、无 capability 的用户驱动、FNV-1a 口令、320×200 直绘 CDE、182 个无入口的一次性脚本。

---

## 17. 结论

上游的价值可以压缩成三句话：

1. **它证明了一个人用 2.4 万行 C 能做出"能装、能跑、能上网、有桌面"的完整系统**——路径是砍抽象，不是堆功能。
2. **它把所有踩过的坑写成了可复用的失败学**——AHCI 的 BSY 位、BDL 的 IOC 位、BIOS 的 127 扇区/字数字段、FAT32 的 BPB 偏移、GRUB 硬盘引导为什么走不通。这些比代码值钱。
3. **它的边界极其清楚**：无换页、无窗口、无真 SMP、无安全模型、无 64 位；作者自己写"Phase 17 的 64 位 ROI 最低"。

对我们的用法应该是：**把它的 NOTES 当检查表，把它的最小实现当参照，把它的架构当反例**。学"机制正确"，不学"教学简化"。

---

## 18. 本轮实读文件（可复现）

`src/kernel.c`、`src/proc.c:340-470`、`src/sync.c:95-185`、`src/ipc.c:80-245`、`src/ce.c:640-700`、`src/install.c`（函数表）、`src/cde.c`（头 60 行）、`src/shell.c`（命令表）、`build.sh`（头 45 行）、`include/{proc,sync,ipc,job,paging,block,ahci,part,fat,journal,install,bootmode,bootselect,vol,bootorigin,sysmode,gfx,net,usb,driver,devfs,auth,perm,klog,bsod,smp,recovery,iso,atapi,ata,version}.h`、`HDD_BOOT_NOTES.md`、`LIMITS_AND_EXEC_NOTES.md`、`README.md`、`MODERN_OS_ROADMAP.md`（Phase 标题与结论段）。

复现命令：

```sh
git clone --depth 1 https://github.com/Nothing-Left2024/CatOS-Next.git
cd CatOS-Next && git log -1 --format='%h %ad %s' --date=short
```
