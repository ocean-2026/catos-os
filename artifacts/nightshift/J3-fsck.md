# J3 FAT 全卷只读 fsck — 交付报告（2026-12-02 夜间）

对应 14 件待办第 4 项 / 线 J `J3`：**只读**全卷位图扫描，统计 lost / cross-link / bad-chain / loop；
不写盘；负例镜像在 disposable 副本上注入，未对日常启动盘做任何写测试。

## 1. 改了什么

范围（硬约束内）：只动 FAT/shell 命令表，未碰 GUI / ABI / 门禁清单，未改版本号、`apps.list`、ABI 槽。

| 文件 | 改动 |
|---|---|
| `kernel_v25/include/fat.h` | 新增 `fat_fsck_vol_t { lost, cross, bad, loop }` 与 `int fat_fsck_volume(fat_fsck_vol_t *out);` 原型；注释写明只读、堆失败返回 -1。 |
| `kernel_v25/src/fat.c` | 新增 `fat_fsck_volume()`：全卷位图扫描（见下）。复用现有 `fat_fsck_scan()` 目录树遍历（`fat.c:1756` 起）作为第二遍，**原样保留未改**。 |
| `kernel_v25/src/shell.c` | `cmd_fsck` 在镜像校验 + 目录树扫描之后调用全卷扫描，追加稳定汇总行：`fsck: volume scan: lost=N cross=N bad=N loop=N`。 |
| `tests/fsck_volume_regress.py` | 新增负例探针：离线复制启动盘 → 注入 4 类损坏 → QEMU 启动跑 `fsck` 断言计数；第二遍 `fsck` 计数不变（验证只读）；`faultinfo` 无致命故障。 |
| `docs/developer/90-待办/全局待办总表.md` | 线 I 第 4 项勾选；线 J `J3` 标 🔶（只读部分完成，journal 待做）。 |

未改：`fs.c`、GUI、CE ABI 表、`blk_kind`、`apps.list`、版本号。

## 2. 扫描实现契约（`fat_fsck_volume`）

- **只读**：全程只调 `fat_get()` / `fat_read_cluster()`；不调 `fat_set()` / `fat_write_cluster()` / `fat_flush()`，不写 FAT 或目录项。
- **显式队列 + 迭代，无递归**：目录树 BFS 用堆上 `uint32_t queue[]`；链追踪为 `for(;;)` 迭代；没有静态 per-walk 缓冲，也没有不可重入静态状态。
- **内存走堆，成对释放**：`refc / dseen / reach / onpath` 四张位图 + BFS 队列 + 一块目录簇缓冲全部 `kvmalloc`，失败路径 `goto fail` 逐个 `kvmfree`；内核栈上不放大数组。
- 四计数器口径：
  - `lost`：FAT 项非 0（已分配）但从目录树不可达；
  - `cross`：同一簇被两个目录条目作为首簇引用（`.` / `..` 别名不计入引用）；
  - `bad`：链指向空闲簇（下一簇 FAT 项为 0）或卷外（`<2` / `≥clus_hi`）；条目首簇越界也计入；
  - `loop`：链在当前追踪路径上回到已访簇（环检测先于 `reach` 短路判定，避免环被当成共享尾链漏报）。
- 根目录簇与 BFS 访问过的目录簇一并纳入可达性追踪（根没有父条目引用自己）。
- 堆分配失败返回 -1，输出清零；shell 侧打印 `volume scan skipped (out of memory)`。

## 3. 负例探针结果

探针：`tests/fsck_volume_regress.py <catos.iso>`（独立 monitor 端口 4561，镜像落 `/tmp` 私有舞台）。

注入（基于当前 `mkdisk.py` 重建的 64 MiB 种子盘副本，簇号随种子布局变化）：

| 类别 | 注入 | 期望 |
|---|---|---|
| lost | 簇 138 FAT=EOC，无任何目录条目引用 | `lost=1` |
| cross | 条目 `CROSS1.TXT` / `CROSS2.TXT` 同指簇 139 | `cross=1` |
| loop | 簇 140↔141 互指，条目 `LOOP.TXT` 指向 140 | `loop=1` |
| bad | 条目 `BADCHAIN.TXT` 指向簇 142，其链指针指向卷外 `0x0FFFFF00` | `bad=1` |

结果（`/tmp/fsckvol_probe5.log`）：

```
injected: lost=138 cross=139 loop=140<->141 bad=142->out-of-vol
summary-line-present   PASS
lost==1                 PASS
cross==1                PASS
bad==1                  PASS
loop==1                 PASS
second-pass-stable-lost/cross/bad/loop  全 PASS（第二遍计数不变 = 扫描只读）
no-fatal-fault          PASS
fsck_volume_regress: 10/10 PASS
```

补充：空闲簇悬空链（链指针指向 FAT 项为 0 的簇）在**源条目处**判定为 bad（进入目标前先查 `fat_get(next)==0`），该分支经离线算法同构复核；探针负例按“卷外”一类注入，空闲簇一类未在 QEMU 上单独造像。

## 4. 门禁与三方一致

- 门禁目录：`artifacts/gate/20261202-215030-j3/`
- 14 门分片跑完（VM 有间歇性重启，按 `--subset` 4 片 + `--finalize` 收口）：
  `ce e3 vprobe link` / `pixel drag dedup kinds` / `stack-stack stack-region stack-flip` / `stack-ztwo stack-window stack-menu`
- `SUMMARY.txt`：`logs verified = 14/14`，`RESULT = GREEN`。
- 三方一致（手算复核）：
  - 14 份日志首行 sha：`6030f6d254cb6f3d1ec09efb9646761b93e8d5f562b303fd88a659a39dbb0479`
  - `verify_iso_payload.py`：`ISO_BLOB_SHA256=6030f6d2…`，`RESULT=MATCH`，offset `10725376`，size `1684740`
  - `sha.txt` 载荷 sha 同上；`kernel.pe` sha `ddd0d73d…`（仅追溯）。
- 过程备注：第一片首跑命中暖树，重建出的载荷 sha 与后续片不一致被 finalize 判 stale；该片以 `--no-build` 对当前一致 ISO 重跑后，14 份首行 sha 对齐。

## 5. 未决点 / 下一步

- **落盘 undo journal（P2，本批未做）**：写元数据前存旧扇区、挂载倒序回滚；只包 FAT/目录项，22 槽分批；验收“写入中 kill -9 自动回滚、fsck 干净、吞吐降 ≤5%”。
- bad-chain 的“指向空闲簇”一类仅有离线复核，可后续在探针里加一条零项目标的负例。
- 种子盘 `kernel_v25/catos_disk.img` 若长期不重建会与当前 mkdisk 布局脱节（本次开工时旧盘导致 shell 文本态起不来，已 `build.sh disk` 重建）；非本刀代码问题，记入经验待定。
- 未 push（22:00–06:00 窗口），未同步 `D:\CatOs`。
