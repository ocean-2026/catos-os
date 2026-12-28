# v298-storage 报告：AHCI 后端骨架 → S2 DMA 命令路径 + GPT 解析器与宿主 KAT

- 分支：`feat/v298-storage`（工作树 `/home/user/wt/storage`），基线 main `de74326d`；上一批骨架已入库 `2788cd91`
- 批次：① 2026-12-27 晚 探测/接口骨架 + GPT 解析；② 2026-12-28 下午 S2 命令路径代码先行 + GPT/MBR 宿主 KAT
- 口径：代码先行，**未起 QEMU**；ATA PIO 回退不变；不注册块设备；本批结束本地提交源码+文档，不 push、不合 main
- 远端核对（只读 `git ls-remote`）：本仓 `ocean-2026/catos-os` HEAD `de74326d`（与基线一致）；上游 `Nothing-Left2024/CatOS-Next` HEAD `c88222c8`（晚于既有笔记基线 `fe617f2`，未做增量比对）

## 1. 现状与差距（代码实证）

### 1.1 既有磁盘读写调用链

- **FAT 卷读写**：`fat.c` 卷结构 `g_vol[slot]` 字段 `d_drive` / `d_start`，宏别名 `cur_drive` / `part_start`；扇区读写直调 `ata_read(drive, lba, n, buf)` / `ata_write(...)`。
- **分区扫描**：`part.c` 经 `ata_drive_count()` + `ata_read(d, 0, 1, mbr)` 逐盘读 LBA 0，解析分区项，产出 `part_t`。
- **消费点**：`fs.c` `part_lookup` → `part_get` → `fat_mount_partition(p->drive, p->start, p->size, ...)`；`bootscan.c` `part_count/part_get/part_devname`（只认 `fat32`）；`fs.c` `fat_volume_owns(p->drive, p->start)`。
- **块抽象**：D4 设计规划的 `block.h/block.c` **尚未落地**；树内无 `block_init/block_read` 符号。本轮**不建块层**，AHCI 后端只在驱动内成型。
- **ATA PIO**：`ata.c` 4 槽位 LBA28 PIO，`ata_read/ata_write/ata_flush_cache`；是当前唯一可达 FAT 的磁盘后端。
- **AHCI 基线（批①前）**：仅 PCI class `0x010601` 探测、BAR 映射、GHC 复位、单端口 IDENTIFY `0xEC` 轮询；不注册块设备、不写、无 DMA 命令路径。

### 1.2 两批落地情况

| 项 | 批①骨架 | 批② S2 代码先行 + KAT |
|---|---|---|
| AHCI 探测记录 | per-port 记录表（BAR/端口/型号/容量/命令帧） | 记录补 `ctrl`/`nslots`/`xfer` bounce 帧；`port_find` 按 ctrl+port 定位 |
| AHCI 命令路径 | 传输桩一律 -1 | 命令头 32B / 命令表 FIS 0x00 + PRDT 0x80 布局；LBA48 READ/WRITE DMA EXT FIS；单槽单 PRDT 项；PxCI 轮询完成 + TFD ERR 检查；缺记录/缺帧/超界/计数超界安全 -1 |
| 完成握手 | 无 | 轮询兜底；中断使能（GHC.IE/PxIE）与 ISR 挂接留后续 |
| GPT 解析 | protective MBR(0xEE) 路由；主/备份头；头+项数组 CRC32；128B 项枚举；basic-data GUID | 逻辑不变；补宿主 KAT（MBR 双分区回归、合法 GPT、坏头 CRC、坏项 CRC、坏签名） |
| 块层接线 | 无 | 仍无；未注册任何块设备，FAT 仍只走 ATA PIO |

## 2. 设计

### 2.1 AHCI S2 命令路径（`ahci.c` / `ahci.h`）

**安全边界**：探测行为与现状一致；不注册块设备；任何 mount/FAT 代码在块层注册与读一致性探针落地前不得调用传输接口。

- **per-port 记录** `ahci_port_t {bar, ctrl, port, present, nslots, sectors, model[41], cl, fis, ct, buf, xfer}`，静态表 `g_port[AHCI_MAX_PORT=8]`。`probe_port()` IDENTIFY 成功后回填；`xfer` 为 DMA bounce 帧，首用懒分配。
- **命令头（32B/槽，AHCI 4.3.1）**：DW0 = CFL(5 dword) | C | PRDTL(1) | W(写方向)；DW2/3 = 命令表物理地址（32 位，高地址 0）。
- **命令表（4.3.2）**：0x00 H2D FIS 64B；0x80 PRDT 数组，每项 16B（DBA/DBAU/reserved/DBC+IPC+PRD）。
- **LBA48 FIS**：`0x27` 类型 + C=1；命令 `0x25` READ DMA EXT / `0x35` WRITE DMA EXT；count 低/高字节；LBA 6 字节（本轮仅填低 32 位，高位 0）；device 0x40 LBA 模式。
- **PRDT 项 0**：bounce 帧物理地址，DBC = 扇区数×512 − 1，PRD=1（末项）；单帧单条目，`AHCI_XFER_MAX=8` 扇区（4 KiB 一帧）。
- **完成握手**：清 PxIS → 置 PxCI 槽 0 → 轮询 PxCI 清零（`wait_bits` 既有预算）→ 查 PxTFD ERR 位；读路径完成后 bounce → 调用方缓冲。中断路径本轮不使能、不挂 ISR。
- **拒绝条件**：`ahci_stopped`、count 为 0 / >8、buf 空、记录找不到/不在线/缺帧、LBA+count 超容量、bounce 帧分配失败 → 返回 -1。

### 2.2 GPT 解析器（`part.c` / `part.h`，批①成型，批②补 KAT）

1. **protective MBR**：4 条 MBR 项类型 `0xEE` → GPT 路径；否则旧 MBR 四主项解析。
2. **头部**：主头 LBA 1；签名 `"EFI PART"`；头 CRC32（前 `header_size` 字节，CRC 字段清零）；主头 CRC 不符按备份 LBA 读备份镜像双校验；均失败拒绝该盘。
3. **项数组**：`entry_lba/n_entry/entry_size/entry_array_crc` 入参校验（项大小 128B、项数 ≤128、LBA 非 0 且 32 位可达）；按 512B 扇区增量喂 CRC32（IEEE 802.3 反射，位运算无表），整组不符拒绝。
4. **枚举**：第二遍按扇区缓存读 128B 项；type GUID 全零跳过；`first/last LBA` 合法且 ≤0xFFFFFFFF 收录；`size = last − first + 1`；basic-data GUID（`EBD0A0A2-B9E5-4433-87C0-68B6B72699C7`，盘上混合端序）标 `fat32=1`。
5. **拒绝口径**：读失败/签名坏/头 CRC 坏/项 CRC 坏/参数非法 → 该盘不录条目（与旧 MBR 不可读即跳过一致），串口一行诊断。
6. **结构**：`part_t` 含 `gpt`、`type_guid[16]`；MBR 条目 `gpt=0`、GUID 清零。

### 2.3 明确不做（本轮边界）

- 不建 `block_*` 抽象层；不把 AHCI 端口挂进卷/挂载候选。
- 不接 NCQ/多命令槽、不做多帧 PRDT 散射聚合、不接 DMA 中断 ISR、不扩 64 位 LBA API。
- 不改 `part_lookup` 的 `entry 1..4` 限定。
- 不构造 QEMU 镜像、不起 QEMU。

## 3. 接口清单

### 3.1 头文件声明（`include/ahci.h`、`include/part.h`）

| 声明 | 语义 |
|---|---|
| `int ahci_disk_count(void)` | 探测到的在线端口数 |
| `const char *ahci_disk_model(int i)` | 端口槽 i 的 IDENTIFY 型号；空槽 `""` |
| `uint32_t ahci_disk_sectors(int i)` | 端口槽 i 扇区数；空槽 0 |
| `int ahci_read_sectors(int ctrl, int port, uint32_t lba, uint8_t count, void *buf)` | S2 读；guarded 拒绝；未 QEMU 验证 |
| `int ahci_write_sectors(int ctrl, int port, uint32_t lba, uint8_t count, const void *buf)` | S2 写；guarded 拒绝；未 QEMU 验证 |
| `void part_test_reset(void)`（`CATOS_HOST_TEST` 守卫） | 宿主 KAT 清空缓存表；release 内核不编译 |

### 3.2 内部静态（part.c / ahci.c）

- part.c：`rd_le32/rd_le64`、`crc32_feed`、`gpt_sig_ok`、`gpt_header_ok`、`guid_eq`、`gpt_parse_drive`。
- ahci.c：`port_find`、`ahci_submit`（命令头/FIS/PRDT 编程 + 轮询）、`ahci_xfer`（参数守卫 + bounce 帧 + 拷贝 + 提交）。

### 3.3 未改动的既有接口

`ata_read/ata_write/ata_flush_cache/ata_drive_count/ata_drive_sectors`；`part_scan/part_count/part_get/part_lookup/part_devname`；`ahci_probe/ahci_stop_all/ahci_is_stopped`；`fat_mount_partition` 签名。

## 4. 逐文件 diff 摘要（批②）

| 文件 | 改动摘要 |
|---|---|
| `kernel_v25/include/ahci.h` | 传输接口注释更新为 S2 code-first：命令头/FIS/PRDT 规格落桩、单帧 8 扇区上限、轮询完成、未验证禁调用；查询接口不变。 |
| `kernel_v25/include/part.h` | 补 `CATOS_HOST_TEST` 守卫的 `part_test_reset()` 声明。 |
| `kernel_v25/src/ahci.c` | 寄存器/布局宏（PxIE、GHC.IE、命令头位、命令表偏移、PRDT 位、DMA EXT 命令码、`AHCI_XFER_MAX`）；记录补 `ctrl/nslots/xfer`；`port_find`；`ahci_submit` 编程命令头/LBA48 FIS/PRDT 并轮询完成；`ahci_xfer` 守卫 + bounce 帧懒分配 + 拷贝；读/写入口转交 `ahci_xfer`。探测/停机主流程零改动。 |
| `kernel_v25/src/part.c` | 仅补 `part_test_reset()`（host-test 守卫）；解析逻辑零改动。 |
| `tests/host/host_gpt_test.c` | 宿主 KAT 驱动：stub ATA 层 + 内存镜像；MBR 双分区、合法 GPT、坏头 CRC、坏项 CRC、坏签名五组 fixture；12 条断言。 |
| `tests/host_gpt_test.sh` | KAT 构建/运行脚本（`-fno-builtin -DCATOS_HOST_TEST`，编译真实 `part.c` + 驱动）。 |
| `全部待办.md` | 两条 P1 补记两批进度与待 QEMU 实证项；条目仍未勾选。 |

> 未新增内核 `.c`；`build.sh` 显式源码清单已含 `ahci.c/part.c`。

## 5. 红线自查表

| 红线 | 自查结论 |
|---|---|
| CE ABI append-only：不改 `ce_abi.h`、不增删 syscall 槽位、不动既有 ABI 语义 | ✅ 未触碰 `ce_abi.h`/`ce_rec_gen.h`/槽位表；无新增 CE 接口 |
| freestanding：无 libc、无递归、无浮点、无 SSE/x87 | ✅ 内核侧仅 `stubs.c` 的 `memcpy/memset`；函数均非递归；无浮点/向量；编译沿用 `-ffreestanding -mno-sse -mno-80387`；宿主测试二进制允许 stdio，不进内核 |
| 不引 GPL/AGPL；不抄上游 GPL 代码 | ✅ CRC32/寄存器/FIS/PRDT 均自写；未引入第三方源码 |
| 无失控静态大数组 | ✅ `g_part[PART_MAX]` 既有；`g_port[8]` 约 0.6 KiB；bounce 帧走帧分配器，不在 .bss 放扇区缓冲 |
| 内核栈 8 KiB | ✅ ahci 传输路径无栈上大缓冲；part.c 栈缓冲单扇区 512B；合计约 2 KiB |
| 不抬高无关 MAX 上限 | ✅ `PART_MAX=16` 未变；`AHCI_MAX_PORT=8`、`AHCI_XFER_MAX=8` 为本轮局部常量；GPT 项数 128 为 UEFI 规格值，受 `PART_MAX` 钳制 |
| ATA PIO 既有路径不能破坏 | ✅ `ata.c` 零改动；part.c 旧 MBR 解析保留；FAT 调用链未改 |
| 避让其他线：cc.c、glib、标准头、task.c、vma.c、paging.c、posix_proc.c、netstack、tls.c、browser.c | ✅ diff 仅 ahci/part 四件 + 测试 + 待办文档；上述文件均未触碰 |
| 生成物不入库 | ✅ 快验重生成的 `results.md`、`tier0.ce` 已回退；KAT 二进制临时目录退出即删；证据日志存 `artifacts/review/` |
| 不 push、不合 main | ✅ 本地提交（本批交付要求）；未 push、未 merge main |

## 6. 快验与 KAT 结果、证据

### 6.1 `sh tools/fast_check.sh`（无 QEMU）

证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-130019/`

| 检查项 | 结果 | 证据 |
|---|---|---|
| conformance 全量 | GREEN：cases=439 PASS=439 FAIL=0 | `conformance.log`；`results.md` 439/439 |
| bootstrap --host | GREEN：CC2 == CC3 逐字节 | `bootstrap.log` |
| Tier-0 Northstar | GREEN：`steps=3987 rc=91`，`TIER0 PASS: rc=91` | `tier0.log` |
| 内核 + extapp 编译 clean | GREEN：rc=0；新增警告 **0**（`warnings-new.txt` 为空） | `build.log`；`warnings-current.txt` |

### 6.2 GPT/MBR 宿主 KAT

命令：`sh tests/host_gpt_test.sh`（RC 0 全过）。日志：`artifacts/review/v298-storage/kat/host_gpt_test.log`

| 用例 | 断言 | 结果 |
|---|---|---|
| S1 MBR 双分区回归 | 枚举 2 项；0x0C 两项 `fat32=1`/`extended=0`/`gpt=0`；LBA 2048/30720、size 28672/32768 | ok ×4 |
| S2 合法 GPT | 枚举 2 项；basic-data `fat32=1`/`gpt=1`/GUID 一致/LBA 2048 size 30720；Linux GUID `fat32=0`/LBA 32768 size 32768 | ok ×5 |
| S3 坏头 CRC | 头字节翻转 → 整盘拒绝，0 条目 | ok |
| S4 坏项数组 CRC | 项字节翻转 → 项 CRC 不符拒绝，0 条目 | ok |
| S5 坏 GPT 签名 | 头区填充垃圾 → 签名不符拒绝，0 条目 | ok |

合计 12 条断言全过，`HOST GPT KAT: PASS`。

## 7. 待 QEMU 实证项（随批次门禁）

1. **GPT 镜像实证**：protective MBR + 主/备份头 + 正确 CRC 项数组 raw 镜像，QEMU 启动：串口枚举分区；basic-data 卷经 `part_lookup/part_get` 落到 `fat_mount_partition`，可挂载、读目录。
2. **坏例实证**：篡改头 CRC / 项 CRC / 签名 → 无条目收录、串口诊断正确、不 panic、不串盘（KAT 已覆盖宿主逻辑，金属行为待 QEMU 复核）。
3. **MBR 回归**：`tests/mkpart_disk.py` 双 FAT32 镜像挂载/umount/df 回归；扩展类型 0x05/0x0F/0x85/0xC5 口径不变。
4. **AHCI 探测回归**：`ich9-ahci`（及后续 VMware SATA）下 CAP/PI/VS、IDENTIFY 型号/容量稳定；`ahci=stop-all` 不回归；传输接口未被 FAT 调用。
5. **S2 DMA 实证**：读一致性探针（已知扇区模式读回比对）→ 写后回读哈希；单帧 8 扇区边界；错误盘快失败。
6. **后续开发项**：中断使能 + ISR 挂接、多帧 PRDT 散射聚合、DMA 帧池、48 位 LBA API 放宽、NCQ/多槽、COMRESET、热插拔；块层注册与后端选择（ATA 回退保留）。

## 8. 已知限制与剩余工时估计

**本轮已知限制**

- 传输单槽单 PRDT 条目，count ≤ 8 扇区；跨帧 scatter-gather 未做。
- LBA API 仍 32 位；FIS 高 3 字节填 0，48 位宽寻址未开放。
- 完成握手仅轮询；未使能 GHC.IE/PxIE，未挂 ISR。
- 传输错误码未细分 EIO/ENODEV；bounce 帧每端口一帧，无池化。
- `part_lookup` 仍限 `entry 1..4`；>32 位 LBA 项跳过；备份头仅主头 CRC 失败时尝试；项大小非 128B 拒绝；项数组两遍读取。

**剩余工时估计（粗估）**

| 后续工作 | 估计 |
|---|---|
| GPT QEMU 镜像枚举/挂载 + 坏例金属复核 + MBR 镜像回归 | 0.5–1 批 |
| AHCI DMA 读一致性探针 + 单帧边界 + 错误盘快失败 | 0.5–1 批 |
| 多帧 PRDT + DMA 帧池 + 中断 ISR | 1 批 |
| 块层注册 + 后端选择（ATA 回退）+ 写后回读哈希 | 1 批 |
| 48 位 LBA 放宽、NCQ/多槽、热插拔；lookup 放宽、备份头加固 | 0.5–1 批 |

## 9. 未闭环 / blocked 项

- 无接口不清或依赖缺口导致的 blocked；本批代码可编译、KAT 宿主全过、接口边界明确。
- 未闭环均为“待 QEMU 批次门禁”：§7 六项；无需要换线等待的外部依赖。
