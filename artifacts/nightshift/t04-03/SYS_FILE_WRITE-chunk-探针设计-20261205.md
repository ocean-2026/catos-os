# SYS_FILE_WRITE 分块口径缺陷（4 B/次）+ 16 KiB 探针设计

- 补丁：`artifacts/nightshift/t04-03/SYS_FILE_WRITE-chunk.patch`（`git apply --check` **通过**，语法检查通过）
- 状态：**草案，未应用**；登记 T-2026-12-05-05（bug，2 天 SLA）
- 关联：R15 的「`save_image` 失联」与 R11/R12 的「写盘不持久」——桩是假象（已证伪），但这条是**真的内核缺陷**，两者别混。

## 1. 缺陷

`kernel_v25/src/task.c:2125-2134`：

```c
char *wbuf = e3_fw_buf[t->tid];      /* 指向 char[E3_FW_CHUNK=4096] 的指针 */
...
uint32_t n = (uint32_t)size - off;
if (n > sizeof(wbuf)) n = (uint32_t)sizeof(wbuf);   /* sizeof(char*) == 4  ← BUG */
```

- `sizeof(wbuf)` 是指针宽度（i386 = 4），不是数组元素宽度 → **每次只搬 4 字节**，然后调一次 `fs_write_raw_mode(p, wbuf, 4, off?1:mode)`。
- 后果：`size = 16384` 的一次用户态写 → **4096 次** “追加”系统内调用，每次走 `fs_write_raw_mode → fat_write_file → fat_write_cluster → ata_write`，含 FAT 读改写 + FLUSH。
- 副作用：吞吐塌陷（16 KiB 写从毫秒级变秒级）、FAT 目录项被反复重写（掉电窗口放大 4096 倍）、对 `save_image`/`cc` 这类“大文件写”直接表现为超时或半截文件。

## 2. 补丁（一行语义，加注释）

```c
-                    if (n > sizeof(wbuf)) n = (uint32_t)sizeof(wbuf);
+                    /* wbuf is a POINTER: sizeof(wbuf) == 4 on i386, so the
+                     * old bound appended 4 bytes at a time -- a 16 KiB write
+                     * became 4096 fs_write_raw_mode() calls ... Size the
+                     * chunk from the per-tid array element. */
+                    if (n > sizeof(e3_fw_buf[0])) n = (uint32_t)sizeof(e3_fw_buf[0]);
```

- 修后分块 = `E3_FW_CHUNK = 4096` → 16 KiB 写为 **4 次**调用（不是 4096 次）。
- 若要“真·一次写完”，需把 `E3_FW_CHUNK` 提到 16384：`MAX_TASKS=16` 时静态 bss 从 64 KiB 涨到 256 KiB（**+196,608 B**）。这与 P1-a 降 bss 的方向相反，**建议不做**，除非实测 4 次仍不够快；本条按 4096 收。

## 3. 探针设计（先不跑）

**目标**：一条探针同时证明「字节正确」与「分块次数正确」，且不需要改内核也能判。

### 3.1 主判据（前缀时长法，零内核改动）
1. guest 内造 16 KiB 文本：`/TMP/BIG.TXT`，内容可校验（例如 16384 字节的 `0123456789abcdef` 循环 + 行尾 `\n`），用 **shell 重定向一次写入**（`cat /TMP/SRC.TXT > /TMP/BIG.TXT` 或 `ce` 写助手），保证只有一次 `SYS_FILE_WRITE(size=16384)`。
2. 断言 A（正确性）：宿主用 `boot.staged_disk` 回读（**必须走 staged 路径**，见 T-2026-12-05-04）→ `size == 16384` 且 `md5` 等于期望值。
3. 断言 B（分块口径）：同一次写步骤的墙钟 `t`。判据：
   - 修后（4 次调用）：`t < 800 ms`；
   - 缺陷态（4096 次调用）：实测/预估 `t > 5 s`（4096 次 FAT RMW 叠 ATA FLUSH）。
   - 取阈值 **2,000 ms** 作分界（留 2.5× 余量，避免宿主抖动误判），并在日志里打印实测值，供后续收紧。
4. 断言 C（幂等/无半截）：写后立刻 `fsck` 只读一遍，要求 `lost=0 cross=0 bad=0 loop=0`（4 B 追加会把目录项/簇链写脏，会出现 lost/cross）。

### 3.2 加严判据（可选，需 3 行内核计数）
在 `fs_write_raw_mode()` 入口加 `static uint32_t g_fw_calls;`，导出 `fsstat`（`fw_calls=N`）。探针：写 16 KiB 前后取差值，**要求 == 4**（修后）或 **== 4096**（缺陷态）；这是最硬的判据，但要顺带一个小 shell 子命令，故列为可选。

### 3.3 探针落点
- 文件：`tests/fw_chunk_probe.py`（新），复用 `qemu_driver.boot()` + `staged_disk` 回读。
- 门禁归属：建议并入 `ce` 门（与 `fsck_volume_regress` 同批，N6），**不新增门**，避免墙钟继续涨。
- 预计墙钟：+8~12 s（一次启动、一次 16 KiB 写、一次 fsck）。

## 4. 判据（通过/失败定义）

| 结果 | 条件 |
|---|---|
| **PASS** | A：size/md5 一致；B：`t < 2000 ms`；C：fsck 全 0；日志含实测 `t` 与（若启用）`fw_calls=4` |
| **FAIL（缺陷仍在）** | A 通过但 B 超阈 → 分块口径没改对 |
| **FAIL（数据错）** | A 的 md5/size 不一致 → 写路径另有缺陷（不是分块数问题） |
| **BLOCKED** | 回读读错副本（未用 `staged_disk`）→ 直接判 BLOCKED，不算 PASS/FAIL |

## 5. 回滚

- 单行语义改动，`git revert` 即回到 4 B 分块；无 ABI、无数据格式、无迁移。
- 若探针阈值误伤（宿主慢），只调阈值不动代码；阈值调整要在 `ce` 门里留记录，不许静默放宽。
