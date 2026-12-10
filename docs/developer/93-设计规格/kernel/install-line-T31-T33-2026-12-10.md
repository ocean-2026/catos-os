# T-31 / T-33 安装线收口（2026-12-10）

> 范围：硬盘自举（T-30 已由 5e3abf2 落地）、安装器 T-31、启动设备判定 T-32 的取值链、
> 第 15 门 `install-boot` T-33。证据目录：`artifacts/t31/`、`artifacts/gate/ib-*`。
> 口径红线：**ISO = 安装介质 / 只读体验态；完整功能只在硬盘安装态**。

---

## 1. 引导链（真磁盘，不经过 GRUB）

```
BIOS → MBR(LBA0, stage1 408B) → 读 LBA1 的 BPB → 根目录找 BOOT → 再找 KERNEL.BIN
     → 记参数块 @0x0500（CSB1 签名 + spc/fatsz/fat_lba/data_lba/first_clus/size/drive）
     → 从保留区 LBA9..32 载 stage2(672B) → 保护模式 → 按 FAT 链把内核搬到 0x01000000
     → EAX=0x43415431("CAT1")、EBX=0x7000(multiboot info) → 跳内核
```

- 布局常量（`src/fat.c` `fat_mkfs()` 与 `build/mkdisk.py` 两侧逐字节一致，`build/mkboot.py` 构建期强校验）：
  `PART_START=1`、`RESERVED=32`、`NUM_FATS=2`、`ROOT_CLUS=2`、分区类型 `0x0C`、stage2 固定 LBA 9。
- **硬约束（stage1 单簇扫描）**：根目录与 `/boot` 都必须落在**一个簇**内（stage1 只扫一簇，
  不跟目录链）。因此 `fat_mkfs()` 强制 `spc >= 8`（4 KiB/簇 = 128 个目录项）。
- **本次修的引导 Bug**：`fat_mkfs()` 原按容量给 64 MiB 盘选 `spc=1`（16 项/簇），而 mkfs 写目录时
  带 LFN（每个目录名占 1 条 LFN + 1 条 8.3），9 个顶层目录就把根目录撑到 3 个簇（2→11→571），
  stage1 只读簇 2 → 屏幕 `S1ERR`、串口空白（**装盘成功但引导失败**的典型）。修法=簇大小地板 8。

## 2. 启动设备判定（T-32 取值链，本机实测）

| 路径 | 串口首行（verbatim） | 含义 |
|---|---|---|
| ISO / GRUB El Torito | `IB:boot=iso-grub magic=0x2badb002` | GRUB multiboot magic |
| 硬盘 stage1→stage2 | `IB:boot=disk-stage1 magic=0x43415431` | CatOS "CAT1" magic |

判定权威信号 = 加载器 magic（EAX）；旁证 = stage1 参数块 `0x0500+0` 的 `CSB1`(`0x31425343`)，
硬盘路径打印 `stage1_param=ok`，GRUB 路径永远不会留下这个块。

**本次修的 magic Bug**：`boot/boot.s` 入口的防御性 bss 清零用 `rep stosl`，EAX 是填充字，
把 Multiboot magic 清成 0 → 旧日志 `BOOTDEV:unknown magic=0`。修法=先把 EAX 存 ESI
（stosl 只动 EDI/ECX/EAX），压栈时用 ESI，EBX(info) 不变。

## 3. 安装器（T-31）

入口：shell `install`（需 `CAP_FSADMIN`/`CAP_FORMAT`，与 `format` 同权限），实现 `src/install.c`。

流程与串口打点（固定前缀 `IB:`，供第 15 门断言）：

| 阶段 | 串口行 | 说明 |
|---|---|---|
| 选盘 | `IB:install-begin target=0 sectors=131072` | 枚举 ATA，跳过零容量/只读；El Torito 不在 ATA 枚举里，天然排除 ISO 自身 |
| 格式化 | （mkfs 成功后继续） | `fat_mkfs_drive(drv,sectors)`，spc≥8，写 MBR/DBR/FSInfo/FAT/根目录 |
| 播种 | `IB:install-seed ok` | `/bin`、`/etc`、字体、驱动、内置包仓库（`ce_install_builtins`+`ce_install_pkg_repo`） |
| stage1 | `IB:install-stage1 ok` | 写 MBR 代码区 0..445（保留分区表 + `55AA`），回读逐字节校验 `CATS1` |
| stage2 | `IB:install-stage2 ok` | 写 LBA9..32，回读校验 `CSC2` |
| 内核 | `IB:install-kernel ok bytes=N` | 运行中的内核镜像（`_bss_end - 0x01000000`）→ `/boot/KERNEL.BIN`，回读 dirent size |
| 完成 | `IB:install-ok` | 上面全部通过后才写 `/etc/install.ok`（16 B） |

失败语义：
- 失败一律 `IB:install-fail code=N` + 人话错误码（`install_strerror`：`no writable hard disk attached` /
  `FAT32 format failed` / `stage1 boot sector write/verify failed` / `stage2 loader write/verify failed` /
  `kernel image write/verify failed` / `post-write verification mismatch`）。
- **绝不半装报成功**：mkfs 之后任何一步失败都 `rollback()`——MBR 代码区清零（保留分区表/55AA）、
  保留区 LBA9..32 清零、`IB:install-rollback`，且**不写** `/etc/install.ok`。
- 只读/预览会话直接拒绝：`IB:install-fail code=1`（`INST_ERR_TARGET_RO`）。

## 4. 四步自验（判据，逐段串口 + 帧）

驱动：`artifacts/t31/t31_qemu.py`（所有 QEMU 一律经 `tools/qemu_window.sh`；镜像先复制到 /tmp
再给 QEMU，规避本工作区 OFD 写锁；HMP `screendump` 出帧、`sendkey` 走键盘、串口取证）。

| 步 | 场景 | 判据（串口） | 帧 |
|---|---|---|---|
| 1 | ISO + 空盘 → `install` | `IB:boot=iso-grub`、`IB:installed=no`、四个 `IB:install-*`、`IB:install-ok` | `frames/02-install-ok.png` |
| 2 | 卸 ISO，只挂该盘启动 | `BOOTDEV:disk-stage1 magic=0x43415431 stage1_param=ok`、`IB:installed=yes`、`IB:desktop-up` | `03-disk-boot.png`、`04-desktop.png` |
| 3 | 桌面里改设置（设置面板色板，走真实 UI 注入） | `IB:cfg-set accent=#f85149 via=settings-ui` | `05-accent-set.png` |
| 4 | 再重启（仍只挂硬盘） | `IB:cfg accent=#f85149`（值来自 `/etc/cde.conf`） | `06-reboot-persisted.png` |

第 3 步不是“直接改文件”：`gui setpanel-accent 3` 走 `gui_settings_open()` + 真实 hit-test 点击色板
（`settings.c` `st_acc_click` → `cdeconf_save_accent()` → `cfg_set("/etc/cde.conf")`），与用户鼠标点击同一条代码路径。

## 5. 第 15 门 install-boot（T-33）

- 脚本：`tools/gate_install_boot.sh`；挂进 `tools/gate_all.sh` 全量轮（`--subset` 分片不跑）。
- **计分**：默认**不计入** 14/14，SUMMARY 单列 `install-boot = GREEN/RED/NOT_RUN`；
  连续两轮稳定绿之后才谈并入总数（`EXPECT` 刻意不动）。
- 日志：`artifacts/gate/<ts>-install-boot/install-boot.log`，**首行 `SHA256 <payload>`**
  （payload = `build/kernel.bin`，即 ISO 里被 GRUB 引导、安装器写盘的那份扁平镜像），
  其后每行 `[stepA|stepB|stepC] IB:...`，末尾 `RESULT = GREEN|RED` + `install-boot = ...`。
- 轮次证据：`artifacts/gate/ib-round1/`、`ib-round2/`（两轮均 GREEN，见各目录 `install-boot.log`）。

### 5.1 三类反例（`--selftest`，门禁必须抓到，否则门禁本身是假的）

| 反例 | 制造方式 | 本门判据 | 实测 |
|---|---|---|---|
| a 装盘成功但引导失败 | 装完后抹掉 MBR 代码区 0..445（保留分区表/55AA） | 卸 ISO 启动必须拿不到 `BOOTDEV:disk-stage1` | `[selftest-a] detected` |
| b 引导成功但设置不持久 | 改完设置后把落盘的 `accent=#f85149` 改成 `#123456` | 重启必须出现 `IB:cfg accent=#123456` → `stepC FAIL` | `[selftest-b] detected` |
| c 卸 ISO 后仍从 ISO 启动 | ISO 继续挂着且 `-boot order=d` | 必须判成 `iso-grub` 而不是 `disk-stage1`（证明引导没真写盘） | `[selftest-c] detected` |

`install-boot-selftest = GREEN (3/3 counterexamples caught)` 写进日志，与“正常轮 GREEN”分开。

### 5.2 与 14 门的关系（当前）
- 14 门口径不变（`GATES` 仍 14 项、`EXPECT` 不变）；
- `install-boot` 是“用户真实形态”的补充门，两轮绿只说明可并入，**本轮不并**；
- 并入前需再确认：硬盘安装态的 UI 门（pixel/drag 等）也在安装盘上跑过，而不是只在 ISO 上跑过。

## 6. 本轮顺手修掉的、会被误读成“安装失败”的 Bug

1. **`boot/boot.s` magic 被 bss 清零吞掉**（见 §2）→ 判定为 unknown，预览/安装分流全错。
2. **`fat_mkfs` `spc=1` 让根目录跨簇** → 真盘 `S1ERR`（见 §1）。
3. **`e1000_irq` 在任务目录下 #PF**（`CR2=BAR0=0xFEB800C0`，`EIP=e1000_irq+0x12`）：
   BAR0 只 map 进 kdir，任务目录靠 syscall 时同步；中断可能落在“还没发过 syscall”的任务目录上。
   修法=`e1000_irq()` 先 `paging_sync_lfb_dir(cpu_cr3_read())` 再读 ICR（已在同步时是 no-op）。
   该 Bug 在“硬盘启动”才暴露（ISO 路径中断时序不同），不修就会把安装线判成红。

## 7. 复现命令

```sh
# 构建 + 造一张空盘
cd kernel_v25 && sh build.sh iso && sh build.sh disk
truncate -s 64M /tmp/blank.img

# 单步手跑（例：装盘）
sh tools/qemu_window.sh run t31-manual 8 -- python3 artifacts/t31/t31_qemu.py \
  --iso kernel_v25/catos.iso --disk /tmp/blank.img \
  --serial artifacts/t31/serial/manual-install.log --frames artifacts/t31/frames \
  --step "wait:S9 shell prompt ready" --step "key:install" --step "wait:IB:install-ok"

# 第 15 门（正常一轮 / 反例自检）
sh tools/gate_install_boot.sh --no-build
sh tools/gate_install_boot.sh --no-build --selftest
```

## 8. 已知限制 / 未做

- stage1 仍是“根目录与 /boot 各一簇”的紧凑实现（446 B 上限内），加目录时必须守住 `spc>=8` 与
  “/boot 单簇”两条；`mkboot.py` 目前校验尺寸/指纹/布局常量，**未**校验根目录项数上限——
  后续可把 `mkdisk.py` 的目录项统计做成构建期断言。
- 安装器只做“整盘单分区 FAT32 + 播种 + 写引导”，无分区选择 UI、无保留现有数据、无进度条；
  GUI 安装向导仍属后续（I1 GUI 向导）。
- 预览模式默认开关未改：ISO 仍按 `ROMODE:off` 进桌面，只有 `preview` 命令行/构建宏才进只读态；
  T-32 的“角标”已实现（预览态桌面右上角 `预览模式 PREVIEW`，串口 `IB:preview-badge shown`），
  但“ISO 默认预览”属产品口径变更，需另行拍板（会与“ISO 直接装盘”冲突，安装入口需先放行）。
