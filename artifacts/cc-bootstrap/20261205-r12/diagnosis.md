# R12 写盘链读码定位（A 段，宿主层；未改 `src/**`）

- 时间：2026-12-05 17:05–17:45 +08；基线 `261644e`（R11）。
- 目标：沿 `shell 重定向 → fs_write_raw_mode → fat_update_entry / fat_write_cluster → ata_write`
  逐行标出，回答四个问题，列“写入断电点”表；补丁只给草案，不落地。

## 0. 调用链全图（文件 : 行号）

| 层 | 位置 | 作用 |
|---|---|---|
| shell 重定向缓冲 | `kernel_v25/src/shell.c:206` `redir_flush()` | 命令结束把 tee 缓冲落盘 |
| shell 截断/追加 | `shell.c:211-214` | 先 `fs_write_raw_mode(path,"",0,0)` 截断/建文件，再 `...,buf,len,1)` 追加 |
| CE 系统调用入口 | `kernel_v25/src/task.c:2113` `case SYS_FILE_WRITE` | 拷用户串/缓冲，`mode` 校验 0/1 |
| CE 写盘分发 | `task.c:2139` | `fs_write_raw_mode(p, wbuf, n, off?1:mode)` |
| fs 写入口 | `kernel_v25/src/fs.c:1225` `fs_write_raw_mode` | 路径解析、权限、新建/覆写/追加 |
| fs 新建目录条目 | `fs.c:1256-1259` | 缺失则 `fat_mkfile_name`，再 `fat_lookup` 取回 |
| fs 覆写/追加 | `fs.c:1261-1265` | `fat_write_file`(mode0) / `fat_append_file`(mode1) |
| fs 回写条目尺寸 | `fs.c:1267` | `fat_update_entry(parent,n83,cluster,new_size)` |
| FAT 新建（共享） | `kernel_v25/src/fat.c:933` `fat_create_nl` | 重名/非法名/别名/分配首簇 |
| FAT 新建文件(短名) | `fat.c:1142` `fat_mkfile_nt` | 分配零簇 → 写簇 → 写目录条目 → `fat_flush` |
| FAT 新建(LFN) | `fat.c:880` `dir_write_lfn` → `fat.c:903` `dir_put_run` | 长名目录条目落簇 |
| 目录条目写簇 | `fat.c:502` `dir_write_dent`；`fat.c:513/526` `fat_write_cluster` | 8.3 条目 |
| 条目尺寸回写 | `fat.c:1163` `fat_update_entry`；`fat.c:1181` `fat_write_cluster` | 改簇号/尺寸/时间戳 |
| 数据簇覆写 | `fat.c:1211` `fat_write_file`；`fat.c:1232` `fat_alloc`；`fat.c:1239` `fat_write_cluster`；`fat.c:1259` `fat_flush` | 逐簇写 + 截断旧链 |
| 簇写直写 ATA | `fat.c:303` `fat_write_cluster` → `fat.c:306` `ata_write` | 数据/目录簇都走这里 |
| FAT 表分配 | `fat.c:246` `fat_alloc`；`fat.c:271` `fat_set(c,FAT_EOC)` | 只改内存 `fat_cache` + journal |
| FAT 表落盘 | `fat.c:227` `fat_flush`；`fat.c:212` `fat_flush_sector`；`fat.c:224` `ata_write` | journal RMW 回写 FAT#1/#2 |
| ATA 写 | `kernel_v25/src/ata.c:238` `ata_write`；`:249` `CMD_WRITE(0x30)`；`:252` `ata_wait_drq`；`:256` `CMD_FLUSH(0xE7)`；`:257` `ata_wait_ready` | 命令/等待/刷缓存 |
| 关机刷盘 | `kernel_v25/src/power.c:263` `fs_sync_all()`；`fat.c:1987` `fs_sync_all` → `fat.c:1993` `fat_flush` | 干净关机只补刷 FAT journal |

## 1. 四个问题的回答

### Q1 新文件：目录条目何时、在哪一行写进 FAT 目录区？还是只写进内存 dir cache？
- **不是只写内存**。新建文件走 `fat_mkfile_nt`：
  - 零簇 `fat.c:1150` `fat_write_cluster(nc, buf)`；
  - 目录条目 `fat.c:1154` `dir_write_dent(parent,&de)` → `fat.c:513/526` `fat_write_cluster`；
  - LFN 路径 `dir_write_lfn:880` → `dir_put_run:903/847` 同样 `fat_write_cluster`。
- 目录簇内容经 `fat_write_cluster:303` 直写 `ata_write:238`，**设计上是落盘的**，不是内存 dir cache。
- 注意：目录条目所在簇的 FAT 链链接（`fat_set`）只进 journal，由 `fat_flush:1155/1259` 落盘；若 `fat_flush` 失败被忽略，目录簇链可能悬空。

### Q2 数据簇：`fat_alloc` 返回的簇号有没有真正写回 FAT 表？首簇写盘路径在哪？
- `fat_alloc:271` 只 `fat_set(c, FAT_EOC)`：改内存 `fat_cache` 并记 `fat_journal[]`（`fat.c:140-158`），**不直接写盘**。
- FAT 表落盘靠 `fat_flush:227`：遍历 journal，`fat_flush_sector:212` 先 `ata_read` 回读扇区、合并条目、再 `ata_write:224` 回写 FAT#1 与 FAT#2。
- 首簇**数据**写盘路径：`fat_write_file:1239` / `dir_write_dent:513` → `fat_write_cluster:303` → `ata_write:306`（直写数据簇，不经 journal）。
- 风险点：`fat_flush` 是 `void`，`fat.c:236-237` 扇区写失败时 `return` 但**不清 journal**，上层 `fat_write_file`/`fs_write_raw_mode` 拿不到失败信号。

### Q3 `ata_write`：命令是否真发出（0x30/0xCA）？是否等 BSY/DRQ？是否读 ERR？返回值谁检查、谁吞了？
- 命令：`ata.c:249` 发 `CMD_WRITE=0x30`；`:256` 发 `CMD_FLUSH=0xE7`（无 0xCA 命令，写命令就是 0x30）。
- 等待：`:243` `ata_wait_ready` 等 BSY 清；每扇区 `:252` `ata_wait_drq`，DRQ 超时/ERR 位返回 -1。
- **ERR 读取缺口**：
  - 传输前 `ata_wait_drq` 会看 ERR（`ata.c` 内 `st & 0x01` 返回 -1）；
  - 但 `:256` FLUSH 之后 `:257` 只 `ata_wait_ready` 等 BSY，**没有再读状态寄存器 ERR 位**，`:258` 无条件 `return 0`。刷缓存/写后错误可能被当成成功。
- 返回值检查链：
  - `fat_write_cluster:306` 原样返回 `ata_write`；
  - 被检查：`fat_write_file:1239`、`dir_write_dent:513/526`、`dir_put_run:847`、`fat_append_file:1659/1684`；
  - **被吞/未检查**：`fat.c:1150` `fat_write_cluster(nc, buf);`（零簇）返回值未接；`fat_flush` 失败不回传；`fs_sync_all:1993` 不汇总失败。

### Q4 flush：有没有 FLUSH CACHE(0xE7) 或等价刷盘？关机/卸载有没有把脏块刷到 IDE？
- 每簇写后 `ata.c:256` 发 `CMD_FLUSH 0xE7`（但 ERR 未回读，见 Q3）。
- 干净关机：`cmd_shutdown:2248` → `sys_shutdown:255` → `power.c:263` `fs_sync_all()` → `fat.c:1987/1993` 对每个卷 `fat_flush()`。
- **`fs_sync_all` 只补刷 FAT journal + FSInfo**；数据簇/目录簇在写入当时就直写 ATA，关机路径**不会重写**这些脏簇。也就是说：若写入当时的 `ata_write` 没落上盘，关机补刷也救不回来。
- shell 无独立 `sync` 命令；`umount`（`shell.c:7465`）是否触发 `fat_flush` 需 R13 复核。

## 2. “写入断电点”表

| # | 可能失败位置 | 文件:行号 | 现状判断 | 证据方式 / 待验 |
|---|---|---|---|---|
| D1 | FLUSH 后未读 ERR，写后错误被报成功 | `ata.c:257-258` | **最可疑**：`ata_wait_ready` 只等 BSY，不采样 ERR；设备拒绝/写失败仍 `return 0`，上层误以为落盘 | 打点：FLUSH 后读 `base+7`，ERR(0x01)/DF 位置位则返回 -1；客人写后读回比对 |
| D2 | 数据/目录簇直写 ATA 但目标驱动器映射错（写到 CD/ATAPI 或另一槽） | `fat.c:78` `cur_drive=V()->d_drive`；`ata.c:208` `ata_bundle` | 读能成功说明通道通；写不落盘需排除“读写落到不同设备/槽” | 打点：打印 `cur_drive`、`g_drv[d].base/dev/sectors`；对照 `ata_scan` 4 槽探测结果 |
| D3 | 零簇写返回值被吞，分配簇未真正清零落盘 | `fat.c:1150` | 次要：`fat_write_cluster(nc,buf)` 未接返回；失败后仍继续建条目 | 接返回值，失败回滚 `fat_free_chain` |
| D4 | `fat_flush` 失败不回传，FAT 链链接悬空 | `fat.c:236-237`；`fat.c:227`(void) | journal 写盘失败只 `return`，不清 journal 也不上报；上层 `fat_write_file` 继续 | 让 `fat_flush` 返回 rc，`fs_sync_all`/调用方汇总并打串口 |
| D5 | 关机只刷 FAT journal，不重刷脏数据/目录簇 | `power.c:263`；`fat.c:1987-1995` | **B 段已排除**：优雅退出与直接 kill 两组皆缺，不是强杀未刷盘的假象 | 已由 `persist/persist-result.txt` 对照排除 |
| D6 | 权限/只读误拒（已基本排除） | `fs.c:1236`；`shell.c:184`；`user.c:992` | cc/shell 继承 root，`fs_perm_check` 直接放行；`/dev` 才 RO | 复跑确认客人无 `permission denied` 串口行 |

## 3. B 段探针（已实跑，QEMU 空闲窗口）

- 脚本：`tests/fs_persist_probe.py`（一次性、可复跑；不提交 guest 产物）。
- 两组对照实测（`persist/persist-result.txt`）：
  1. **优雅退出**：`echo hello > /TMP/P.TXT` → `shutdown`（走 `fs_sync_all`）→ 宿主回读：**P.TXT MISSING**。
  2. **直接 kill**：`echo hello > /TMP/Q.TXT` → 不关机直接 `kill_qemu` → 宿主回读：**Q.TXT MISSING**。
- **判定：两组都缺失 → 真写失败**，排除“脏块未在强杀前落盘”的缓存假象（D5）。
  - 依据：数据簇/目录簇在写入当时就由 `fat_write_cluster→ata_write` 直写 ATA，**不延迟到关机**；`fs_sync_all` 只补刷 FAT journal。直写成功的簇本应已在镜像上，两组皆缺说明直写 ATA 这步没把簇/条目提交到镜像。
  - 待补证据：优雅组未单独抓 `shutdown` 完成屏幕；R13 可在 `sys_shutdown` 串口行与 `fs_sync_all` 返回值上打点复核。跑前已 `pgrep`；跑完已清本任务 stage 与进程，未碰他人实例。

## 4. 补丁草案（R13 落地，本刀**不修改** `src/**`；仅贴 diff 思路与行号清单）

> 约束：本刀主线占门禁窗口，不改内核、不跑 `--strict` + 14 门；以下留 R13 评审后落地。

1. **D1 `ata.c:257-258`**：FLUSH 后补 ERR 采样
   ```c
   outb(drv->base + 7, CMD_FLUSH);
   ata_wait_ready(drv);
   uint8_t st = inb(drv->base + 7);
   if (st & 0x01) return -1;          /* ERR: flush/write rejected */
   return 0;
   ```
2. **D3 `fat.c:1150`**：接零簇写返回值，失败回滚
   ```c
   if (fat_write_cluster(nc, buf) != 0) { fat_free_chain(nc); return -1; }
   ```
3. **D4 `fat.c:227`**：`fat_flush` 改返回 `int`；`fat.c:236-237` 扇区写失败回传 rc；
   `fat.c:1987` `fs_sync_all` 汇总失败并 `ser_write("FS:sync=fail vol=N\n")`。
4. **D2 打点（先诊断后改）**：在 `fat_activate:1412`/`ata_bundle:208` 打印卷号、`d_drive`、
   槽位 base/dev、`sectors`，确认可写数据盘与被挂载卷一致。
5. 行号清单：`ata.c:257`、`ata.c:258`、`fat.c:1150`、`fat.c:227`、`fat.c:236`、`fat.c:237`、
   `fat.c:1987`、`fat.c:1993`、`fat.c:78`、`ata.c:208`。

## 5. 下一卡点（一句话）

B 段已判定为**真写失败**（优雅退出 / 直接 kill 两组皆缺，排除缓存假象）；最可疑断点
`ata.c:257-258`（FLUSH 后未读 ERR，写失败被报成功），次疑 `fat.c:78`/`ata.c:208`
驱动器映射（读写是否落到同一可写数据盘）。R13 先在 ATA 状态寄存器与卷-盘映射上打点确认，
再按第 4 节草案落地补丁。
