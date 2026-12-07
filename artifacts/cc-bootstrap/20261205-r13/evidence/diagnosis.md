# R13 根因诊断：客人态“写盘不持久”实为测试桩回读 bug

日期：2026-12-05　基线：`9e647be`（feat/cc-bootstrap）　本轮未改 `kernel_v25/src/**`

## 0. 结论先行

- **内核 fs/ATA 写盘链路本来就是好的**：客人写盘会真实落盘，三组对照（优雅退出 / 直接 kill / writethrough）全部 `exists=True`，内容一致。
- R11/R12 “产物不落盘”的判定来自**宿主测试桩回读了开机前的种子副本**，而不是 QEMU 实际打开并写入的 stage 副本；再叠加 `read_back` 只扫 `/BIN`，导致 `/TMP/*` 永远匹配不到。
- R12 草案中的 ata/fat 回传失败、回滚等内核补丁**无证据支持，本轮一律未落地**。

## 1. 打点实测（诊断 ISO，已 revert 回干净 src）

串口打点覆盖：`ata_scan` 盘位、`ata_read` 首读驱动、`ata_write` 命令前/每扇区 DRQ/FLUSH 后 STATUS+ERR、`probe_volume` 卷-盘映射。

| 观测点 | 实测值 | 判断 |
|--------|--------|------|
| 扫描到的盘 | 仅 1 台：`base=0x1F0 dev=0xE0 sec=0x20000`（= disk.img 容量） | 仅一台可写 IDE 盘 |
| 读驱动 vs 写驱动 | 同为 `0x1F0/0xE0` | **排除 D2 挂错设备**（读得到写不进的盘不是两台） |
| 写前 STATUS | `0x50`（DRDY 0x40 + DSC 0x10），ERR=0 | 盘已就绪 |
| FLUSH 后 STATUS | `0x50`，ERR=0，DF=0x00 | **排除 D1 写命令被 ERR 拒绝却报成功** |
| DRQ 等待 | 无 `W-DRQFAIL` | 数据传输门控未报错 |
| writethrough 对照 | 修桩后 wt 组同样 `exists=True` | **排除 QEMU 缓存/FLUSH 语义问题** |

> 诊断打点代码曾临时进入 `ata.c`/`fat.c`，定位完成后已 `git checkout` 还原，最终 `src/**` 与基线逐字节一致。

## 2. 真正根因：测试桩 stage 副本与回读副本不一致

`qemu_driver._stage_image()`（`tests/qemu_driver.py:95-125`）：

1. 把种子盘 `disk.img` 复制到 `/tmp/catos_qemu_stage_<pid>/disk.img`；
2. QEMU **打开的是这份 stage 副本**并向它写入。

而探针/驱动回读时：

- `tests/fs_persist_probe.py` 与 `tests/cc_bootstrap_driver.py` 原来把 `read_back(disk, ...)` 指向 **run_once 自建的种子副本路径**，从未读 QEMU 打开的 stage 副本；
- `read_back()` 原来只在根目录找 `BIN` 子树，探针写 `/TMP/P.TXT` 等永远匹配不到。

于是“客人写没写进去”被拿一份**开机后从未被 QEMU 触碰的种子**来比对，必然 MISSING。R12 的两组皆缺、R11 的 CC2.CE/HELLO.CE 覆写不生效，均由此产生。

### 端到端佐证

三份已启动过的 stage 盘与重新生成的种子盘 **md5 逐字节一致**（在错误回读口径下测得，恰好说明回读的是种子副本本身）；修桩后同一份客人写出的 `hello \n` 在 stage 副本里被宿主读回，三组一致。

## 3. 本轮测试桩修复（全部在 `tests/**`，不碰内核）

| 文件 | 改动 |
|------|------|
| `tests/qemu_driver.py` | `boot()` 记录 `boot.staged_disk` = QEMU 实际打开的 stage 盘；新增 `drive_cache`/`serial` 透传 |
| `tests/fs_persist_probe.py` | 回读 `staged_disk`；新增 `wt`（writethrough）对照组；串口落盘；stage 前缀改 r13 |
| `tests/cc_bootstrap_driver.py` | `read_back()` 遍历所有根子目录按文件名匹配；驱动回读 `staged_disk` |
| `tests/cc2_launch_probe.py` | 新增 stage2 专项诊断探针（见 §5） |

## 4. 写盘持久化判定（修桩后，干净 ISO）

`tests/fs_persist_probe.py` 三组：

| 模式 | 缓存 | exists | size | 内容 | md5 |
|------|------|--------|------|------|-----|
| graceful（`shutdown` 走 `fs_sync_all`） | default | True | 7 | `hello \n` | `1a77a834…bbbaa0` |
| kill（写后直接杀） | default | True | 7 | `hello \n` | `1a77a834…bbbaa0` |
| wt（writethrough） | writethrough | True | 7 | `hello \n` | `1a77a834…bbbaa0` |

**判定：写盘成立。** 优雅退出与强杀都持久化，说明数据/目录簇在写入当时即直写 ATA，不依赖关机刷盘；R12 的 D5“脏块未在强杀前落盘”假象一并排除。

## 5. 固定点（B1）现状：未达成，卡点在 stage2

- Stage1：`/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` 成功，`image 205231 B`；宿主回读 **CC2.CE 落盘**（`CE01` 头；两次运行 on-disk 大小 69764 / 49656 B，**大小非确定**，已标记待查）。
- Stage2：`/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE` → **CC3.CE 缺失**。

尚未区分的两种可能：
1. 新写的 `CC2.CE` 在客人态被 CE 加载/执行口径拒绝（路径解析、exec 权限、 freshly-written 文件目录/页缓存不可见）；
2. `CC2.CE` 能加载，但自编译过程崩溃/报错，未产出 CC3。

**观测限制**：首个长任务（CE 编译）结束后，VGA 帧缓冲回读即卡死，`ls /BIN` 也回显上一条命令旧行，屏幕证据不可信；需要串口或进程表信号定位 stage2 到底是“没起来”还是“起来后崩”。诊断探针：`tests/cc2_launch_probe.py`。

## 6. R12 草案补丁处置

| R12 草案 | 本轮处置 | 依据 |
|----------|----------|------|
| `ata.c:257-258` FLUSH 后读 ERR 返回 -1 | **未落地** | 实测 FLUSH 后 ERR=0，无拒绝 |
| `fat.c:1150` 零簇写接返回值+回滚 | **未落地** | 无写失败证据 |
| `fat.c:227/236/237/1987/1993` flush 回传 rc | **未落地** | 无 flush 失败证据 |
| 卷-盘映射打点 | 已做，read/write 同盘，映射正确 | 见 §1 |

若后续在真实 ATA ERR 位上抓到失败，再按上表逐项落地；现阶段不预防性改内核行为。

## 7. Bug 台账

- **T-2026-12-05-02**（“kernel fs/ATA 写未提交”）：**建议销项/证伪**。证据见 §1、§4——写盘真实落盘，原现象由宿主测试桩回读副本错误造成。
- **新登记（下一阶段）**：stage2 用新写的 `CC2.CE` 编译不出 `CC3.CE`；需先定位是加载/执行拒绝还是自编译崩溃，并复查 CC2.CE on-disk 大小非确定问题。
