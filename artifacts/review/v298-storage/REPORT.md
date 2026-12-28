# v298-storage 报告：AHCI 后端骨架 → S2 DMA 命令路径（加固）+ GPT/MBR 解析与宿主 KAT

- 分支：`feat/v298-storage`（工作树 `/home/user/wt/storage`），基线 main `de74326d`；批① `2788cd91`，批② `63145962`，批③ 本地提交见回传
- 批次：① 探测/接口骨架 + GPT 解析；② S2 命令路径代码先行 + 基础 KAT；③ S2 加固（槽位边界/busy 守卫/超时与错误细分/PRDT 段数组预留）+ KAT 扩例 + 可执行 QEMU 检查清单
- 口径：代码先行，**QEMU 被门禁子代理独占，本批未起 QEMU**；ATA PIO 回退不变；不注册块设备；本地提交源码+文档，不 push、不合 main
- 远端核对（只读 `git ls-remote`）：本仓 `ocean-2026/catos-os` HEAD `de74326d`（与基线一致）；上游 `Nothing-Left2024/CatOS-Next` HEAD `c88222c8`（晚于既有笔记基线 `fe617f2`，未做增量比对）

## 1. 现状与差距（代码实证）

### 1.1 既有磁盘读写调用链

- **FAT 卷读写**：`fat.c` 卷结构 `g_vol[slot]` 字段 `d_drive` / `d_start`，宏别名 `cur_drive` / `part_start`；扇区读写直调 `ata_read(drive, lba, n, buf)` / `ata_write(...)`。
- **分区扫描**：`part.c` 经 `ata_drive_count()` + `ata_read(d, 0, 1, mbr)` 逐盘读 LBA 0，解析分区项，产出 `part_t`。
- **消费点**：`fs.c` `part_lookup` → `part_get` → `fat_mount_partition(p->drive, p->start, p->size, ...)`；`bootscan.c` `part_count/part_get/part_devname`（只认 `fat32`）；`fs.c` `fat_volume_owns(p->drive, p->start)`。
- **块抽象**：D4 设计规划的 `block.h/block.c` **尚未落地**；树内无 `block_init/block_read` 符号。本轮**不建块层**，AHCI 后端只在驱动内成型。
- **ATA PIO**：`ata.c` 4 槽位 LBA28 PIO，`ata_read/ata_write/ata_flush_cache`；是当前唯一可达 FAT 的磁盘后端。

### 1.2 三批落地情况

| 项 | 批①骨架 | 批② S2 路径 | 批③ 加固 |
|---|---|---|---|
| AHCI 探测记录 | per-port 记录表 | 补 `ctrl/nslots/xfer`、`port_find` | 补 `busy` 占用标志 |
| AHCI 命令路径 | 传输桩 -1 | 命令头 32B/命令表/PRDT 16B；LBA48 DMA EXT FIS；单槽单 PRDT；PxCI 轮询 | 槽位边界校验、busy 守卫；PRDT 段数组预留 8 项；超时/ERR 细分 EIO |
| 完成握手 | 无 | 轮询兜底；中断未使能 | 超时与设备 ERR 分别落 EIO，IS/TFD 写串口诊断；中断仍未接 |
| GPT 解析 | 0xEE 路由；主/备份头；头+项 CRC；128B 项枚举；basic-data GUID | 逻辑不变；补 host-test 重置钩子 | 解析主体零改动；KAT 扩 9 例（坏备份头/项数边界/LBA 越界/MBR 扩展类型） |
| 块层接线 | 无 | 无 | 仍无；未注册块设备，FAT 仍只走 ATA PIO |

## 2. 设计

### 2.1 AHCI S2 命令路径（`ahci.c` / `ahci.h`）

**安全边界**：探测行为与现状一致；不注册块设备；任何 mount/FAT 代码在块层注册与读一致性探针落地前不得调用传输接口。

- **per-port 记录** `ahci_port_t {bar, ctrl, port, present, nslots, sectors, model[41], cl, fis, ct, buf, xfer, busy}`，静态表 `g_port[AHCI_MAX_PORT=8]`。
- **命令头（32B/槽，AHCI 4.3.1）**：DW0 = CFL(5 dword) | C | PRDTL(nseg) | W(写)；DW2/3 = 命令表物理地址（32 位，高地址 0）。
- **命令表（4.3.2）**：0x00 H2D FIS 64B；0x80 PRDT 数组，每项 16B（DBA/DBAU/reserved/DBC+IPC+PRD）。
- **段数组预留**：`ahci_seg_t {phys, bytes}`，`AHCI_PRDT_MAX=8`；`ahci_submit` 按段数循环填 PRDT，末项 PRD=1。本批仍只传单段 bounce 帧；多帧 scatter-gather 实体、帧池为后续。
- **LBA48 FIS**：`0x27` 类型 + C=1；命令 `0x25` READ DMA EXT / `0x35` WRITE DMA EXT；count 低/高字节；LBA 6 字节（本轮仅填低 32 位，高位 0）；device 0x40 LBA 模式。
- **槽位边界**：单槽（`nslots=1`），提交前校验 `slot < nslots`；`busy` 标志在提交期间占用、完成后释放；busy 再入返回 EIO。
- **完成握手**：清 PxIS → 置 PxCI 槽 0 → 轮询 PxCI 清零（`wait_bits` 既有预算）→ 查 PxTFD ERR 位。超时与 ERR 均为 EIO，串口打印 IS/TFD。中断路径本轮不使能、不挂 ISR。
- **返回码**：`0` 成功；`-1 ENODEV`（无记录/不在线/缺帧/参数非法/已停机）；`-2 EIO`（busy、LBA 越界、bounce 分配失败、完成超时、设备 ERR）。无后端设备安全返回 -1。

### 2.2 GPT 解析器（`part.c` / `part.h`）

1. **protective MBR**：4 条 MBR 项类型 `0xEE` → GPT 路径；否则旧 MBR 四主项解析。
2. **头部**：主头 LBA 1；签名 `"EFI PART"`；头 CRC32（前 `header_size` 字节，CRC 字段清零）；主头 CRC 不符按备份 LBA 读备份镜像双校验；均失败拒绝该盘。
3. **项数组**：`entry_lba/n_entry/entry_size/entry_array_crc` 入参校验（项大小 128B、项数 1..128、LBA 非 0 且 32 位可达）；按 512B 扇区增量喂 CRC32（IEEE 802.3 反射，位运算无表），整组不符拒绝。
4. **枚举**：第二遍按扇区缓存读 128B 项；type GUID 全零跳过；`first/last LBA` 合法、`last>=first` 且 ≤0xFFFFFFFF 收录；`size = last − first + 1`；basic-data GUID 标 `fat32=1`。
5. **拒绝口径**：读失败/签名坏/头 CRC 坏/项 CRC 坏/参数非法 → 该盘不录条目（与旧 MBR 不可读即跳过一致），串口一行诊断。
6. **结构**：`part_t` 含 `gpt`、`type_guid[16]`；MBR 条目 `gpt=0`、GUID 清零。

### 2.3 明确不做（本轮边界）

- 不建 `block_*` 抽象层；不把 AHCI 端口挂进卷/挂载候选。
- 不接 NCQ/多命令槽、不做多帧 PRDT 实体散射聚合、不接 DMA 中断 ISR、不扩 64 位 LBA API。
- 不改 `part_lookup` 的 `entry 1..4` 限定。
- 不起 QEMU、不构造镜像跑金属实证。

## 3. 接口清单

### 3.1 头文件声明（`include/ahci.h`、`include/part.h`）

| 声明 | 语义 |
|---|---|
| `int ahci_disk_count(void)` | 探测到的在线端口数 |
| `const char *ahci_disk_model(int i)` | 端口槽 i 的 IDENTIFY 型号；空槽 `""` |
| `uint32_t ahci_disk_sectors(int i)` | 端口槽 i 扇区数；空槽 0 |
| `int ahci_read_sectors(int ctrl, int port, uint32_t lba, uint8_t count, void *buf)` | S2 读；返回 0 / -1 ENODEV / -2 EIO；未 QEMU 验证 |
| `int ahci_write_sectors(int ctrl, int port, uint32_t lba, uint8_t count, const void *buf)` | S2 写；同上 |
| `void part_test_reset(void)`（`CATOS_HOST_TEST` 守卫） | 宿主 KAT 清空缓存表；release 内核不编译 |

### 3.2 内部静态（part.c / ahci.c）

- part.c：`rd_le32/rd_le64`、`crc32_feed`、`gpt_sig_ok`、`gpt_header_ok`、`guid_eq`、`gpt_parse_drive`。
- ahci.c：`port_find`、`ahci_submit`（命令头/FIS/PRDT 段数组编程 + 轮询）、`ahci_xfer`（守卫 + busy 占用 + bounce 帧 + 拷贝 + 提交）；段类型 `ahci_seg_t`。

### 3.3 未改动的既有接口

`ata_read/ata_write/ata_flush_cache/ata_drive_count/ata_drive_sectors`；`part_scan/part_count/part_get/part_lookup/part_devname`；`ahci_probe/ahci_stop_all/ahci_is_stopped`；`fat_mount_partition` 签名。

## 4. 逐文件 diff 摘要（批③）

| 文件 | 改动摘要 |
|---|---|
| `kernel_v25/include/ahci.h` | 传输接口注释补返回码口径（0 / -1 ENODEV / -2 EIO）与单帧上限、轮询完成、未验证禁调用说明。 |
| `kernel_v25/src/ahci.c` | 新增 `AHCI_PRDT_MAX=8`、`AHCI_ENODEV/EIO`、`ahci_seg_t`；记录补 `busy`；`ahci_submit` 改段数组入参、槽位边界校验、PRDT 循环填项、超时/ERR 落 EIO 并打 IS/TFD；`ahci_xfer` 补 busy 守卫、越界/分配失败落 EIO、提交期间占用/释放 busy；探测/停机主流程零改动。 |
| `tests/host/host_gpt_test.c` | 扩 S6–S9：坏备份头拒绝、项数 0/129 边界、>32 位 LBA 与 last<first 跳过、MBR 扩展类型 0x05/0x0F/0x0B 口径；builder 支持空 GUID 槽与头 CRC 重算助手。 |
| `全部待办.md` | AHCI P1 条目补记批③加固进度。 |

> 批③未改 `part.c`/`part.h`（解析主体沿用批①②）；未新增内核 `.c`；`build.sh` 源码清单无需改。

## 5. 红线自查表

| 红线 | 自查结论 |
|---|---|
| CE ABI append-only：不改 `ce_abi.h`、不增删 syscall 槽位、不动既有 ABI 语义 | ✅ 未触碰 `ce_abi.h`/`ce_rec_gen.h`/槽位表；无新增 CE 接口 |
| freestanding：无 libc、无递归、无浮点、无 SSE/x87 | ✅ 内核侧仅 `stubs.c` 的 `memcpy/memset`；函数均非递归；无浮点/向量；编译沿用 `-ffreestanding -mno-sse -mno-80387`；宿主测试二进制允许 stdio，不进内核 |
| 不引 GPL/AGPL；不抄上游 GPL 代码 | ✅ CRC32/寄存器/FIS/PRDT 均自写；未引入第三方源码 |
| 无失控静态大数组 | ✅ `g_part[PART_MAX]` 既有；`g_port[8]` 约 0.6 KiB；bounce 帧走帧分配器；段数组为栈上 8 项小结构；不在 .bss 放扇区缓冲 |
| 内核栈 8 KiB | ✅ ahci 传输路径无栈上大缓冲；part.c 栈缓冲单扇区 512B；合计约 2 KiB |
| 不抬高无关 MAX 上限 | ✅ `PART_MAX=16` 未变；`AHCI_MAX_PORT=8`、`AHCI_XFER_MAX=8`、`AHCI_PRDT_MAX=8` 为本轮局部常量；GPT 项数 128 为 UEFI 规格值，受 `PART_MAX` 钳制 |
| ATA PIO 既有路径不能破坏 | ✅ `ata.c` 零改动；part.c 旧 MBR 解析保留；FAT 调用链未改 |
| 避让其他线：cc.c、glib、标准头、task.c、vma.c、paging.c、posix_proc.c、netstack、tls.c、browser.c | ✅ diff 仅 ahci 两件 + KAT 驱动 + 待办文档；上述文件均未触碰 |
| 生成物不入库 | ✅ 快验重生成的 `results.md`、`tier0.ce` 已回退；KAT 二进制临时目录退出即删；证据日志存 `artifacts/review/`（被 gitignore 豁免入库） |
| 不 push、不合 main | ✅ 本地提交（交付要求）；未 push、未 merge main |

## 6. 快验与 KAT 结果、证据

### 6.1 `sh tools/fast_check.sh`（无 QEMU）

证据目录：`artifacts/review/v298-efficiency/fast_check/20261228-182551/`

| 检查项 | 结果 | 证据 |
|---|---|---|
| conformance 全量 | GREEN：cases=439 PASS=439 FAIL=0 | `conformance.log`；`results.md` 439/439 |
| bootstrap --host | GREEN：CC2 == CC3 逐字节 | `bootstrap.log` |
| Tier-0 Northstar | GREEN：`steps=3987 rc=91`，`TIER0 PASS: rc=91` | `tier0.log` |
| 内核 + extapp 编译 clean | GREEN：rc=0；新增警告 **0**（`warnings-new.txt` 为空） | `build.log`；`warnings-current.txt` |

### 6.2 GPT/MBR 宿主 KAT

命令：`sh tests/host_gpt_test.sh`（RC 0 全过）。日志：`artifacts/review/v298-storage/kat/host_gpt_test.log`

**21 条断言全 PASS**（批②基线 12 条只增不减，批③新增 9 条）：

| 组 | 断言 | 结果 |
|---|---|---|
| S1 MBR 双分区回归 | 枚举 2；0x0C 两项 fat32=1/extended=0/gpt=0；LBA 2048/30720、size 28672/32768 | ok ×4 |
| S2 合法 GPT | 枚举 2；basic-data fat32=1/gpt=1/GUID 一致/LBA 2048 size 30720；Linux GUID fat32=0/LBA 32768 size 32768 | ok ×5 |
| S3 坏头 CRC | 头字节翻转 → 整盘拒绝，0 条目 | ok |
| S4 坏项数组 CRC | 项字节翻转 → 项 CRC 不符拒绝，0 条目 | ok |
| S5 坏 GPT 签名 | 头区垃圾 → 签名不符拒绝，0 条目 | ok |
| S6 坏备份头 | 主头 CRC 坏、备份镜像（LBA 63）空/坏 → 拒绝，0 条目 | ok |
| S7 项数边界 | n_entry=0 拒绝；n_entry=129（>128）拒绝 | ok ×2 |
| S8 LBA 越界 | >32 位 LBA 项跳过；last<first 跳过；零 GUID 跳过；仅 basic-data 存活，LBA/size 正确 | ok ×2 |
| S9 MBR 扩展类型 | 0x05、0x0F 标 extended=1/fat32=0；0x0B 标 fat32=1/extended=0；type 字节落档 | ok ×3 |

## 7. 待 QEMU 实证项（可执行检查清单，留门禁窗口）

> 前置：QEMU 释放后再跑；本批未启动任何 `qemu-system-i386`。下列命令与判据按当前树内脚本/镜像路径写，执行时若脚本路径漂移以实际为准。

### 7.1 GPT raw 镜像枚举与挂载

- **准备**：用 `tests/mkpart_disk.py`（或等价脚本）生成含 protective MBR(0xEE) + 主/备份头 + 正确 CRC32 项数组的 raw 镜像；basic-data 分区内放 FAT32 卷。
- **启动**：`qemu-system-i386 -hda <image>.img`（AHCI 场景 `-device ich9-ahci -drive ...` 按既有 QEMU 启动脚本）。
- **期望串口/日志判据**：
  1. 启动期串口无异常 `part: gpt` 拒绝行；正常路径不出现诊断。
  2. 分区枚举得到 basic-data 卷；`part_lookup/part_get` 落到 `fat_mount_partition`，挂载成功（既有挂载/目录列举串口打印出现，无 `mount fail`）。
  3. 目录列举/读文件返回数据，与镜像内容一致。
- **回归对照**：同镜像换 ATA PIO 后端路径行为一致。

### 7.2 坏 CRC / 坏签名金属拒绝

- **准备**：复制 7.1 镜像，分别篡改：主头 CRC 区字节、项数组字节、头签名 `"EFI PART"`；另备主头坏、备份镜像也坏的镜像。
- **启动**：逐镜像 QEMU 启动。
- **期望判据**：
  1. 该盘 0 条目收录（无 `hd0pN` 落档、无挂载尝试）。
  2. 串口出现对应 `part: gpt header CRC fail` / `entry array CRC fail` / `bad signature` / `entry array params reject` 诊断行。
  3. 不 panic、不串盘、不停在超时循环；其余盘（若有）枚举不受影响。

### 7.3 MBR 双分区镜像回归

- **准备**：`tests/mkpart_disk.py` 双 FAT32 分区镜像；另备含 0x05/0x0F 扩展类型的镜像。
- **期望判据**：双 0x0C 分区挂载/umount/df 回归通过；扩展类型条目标 `extended=1`、不被当 FAT32；旧 MBR 扩展类型口径（0x05/0x0F/0x85/0xC5）与改动前一致。

### 7.4 AHCI 探测打印与停机路径回归

- **启动**：`ich9-ahci` 挂盘 QEMU；后续补 VMware SATA 标签对照。
- **期望判据**：
  1. 串口出现控制器 `cap=`/`pi=`/`v` 版本行；端口 `det=3`、IDENTIFY 型号/容量打印稳定，无异常 `out of frames` / `timeout`。
  2. 停机路径 `ahci=stop-all`：逐端口 `cr=0 fr=0 timeout=0`，`stop-all ok=<n> fail=0`；不回归卡死。
  3. 确认 FAT/挂载路径未调用 `ahci_read_sectors/ahci_write_sectors`（传输接口仅在探测记录与桩路径出现）。

### 7.5 S2 DMA 读写一致性探针

- **前置**：块层注册与后端选择落地后再跑；本批接口仍未接块层。
- **探针内容**：
  1. 已知扇区模式（递增/伪随机）写后回读，逐扇区比对哈希一致。
  2. 单帧 8 扇区边界（1/8/9 扇区请求：9 扇区应被守卫拒绝，当前上限 8）。
  3. 错误盘/缺帧/越界请求返回 -1/-2，不损坏调用方缓冲。
  4. 写后回读哈希探针通过后，方可把 AHCI 挂进卷候选。

### 7.6 后续开发项（非本批实证）

中断使能 + ISR 挂接（GHC.IE/PxIE/waitqueue）、多帧 PRDT 散射聚合实体、DMA 帧池、48 位 LBA API 放宽、NCQ/多槽、COMRESET、热插拔；块层注册与后端选择（ATA 回退保留）。

## 8. 已知限制与剩余工时估计

**本轮已知限制**

- 传输单槽、单段 PRDT，count ≤ 8 扇区；段数组形状预留 8 项，实体多帧 scatter-gather 未做。
- LBA API 仍 32 位；FIS 高 3 字节填 0，48 位宽寻址未开放。
- 完成握手仅轮询；未使能 GHC.IE/PxIE，未挂 ISR。
- 错误码分 ENODEV/EIO 两类；未细分 EIO 子类（超时/ERR/分配失败/越界）。
- `part_lookup` 仍限 `entry 1..4`；>32 位 LBA 项跳过；备份头仅主头 CRC 失败时尝试；项大小非 128B 拒绝；项数组两遍读取。

**剩余工时估计（粗估）**

| 后续工作 | 估计 |
|---|---|
| GPT QEMU 镜像枚举/挂载 + 坏例金属复核 + MBR 镜像回归 | 0.5–1 批 |
| AHCI DMA 读一致性探针 + 单帧边界 + 错误盘快失败 | 0.5–1 批 |
| 多帧 PRDT 实体 + DMA 帧池 + 中断 ISR | 1 批 |
| 块层注册 + 后端选择（ATA 回退）+ 写后回读哈希 | 1 批 |
| 48 位 LBA 放宽、NCQ/多槽、热插拔；lookup 放宽、备份头加固 | 0.5–1 批 |

## 9. 未闭环 / blocked 项

- 无接口不清或依赖缺口导致的 blocked；本批代码可编译、KAT 宿主全过、接口边界明确。
- 未闭环均为“待 QEMU 批次门禁”：§7 五项；当前 QEMU 被门禁子代理独占，清单已写成可执行判据，窗口释放后照单执行。无需要换线等待的外部依赖。
