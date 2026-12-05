# 补丁复核：SYS_FILE_WRITE-chunk / P1-a-sb-kvheap（@ c1c1100，2026-12-05 跨夜）

- 复核方式：`git apply --check` + 逐 hunk 对**当前 main**读码（不是对补丁生成时的基线）
- 结论：**两份补丁在 `c1c1100` 均 `git apply --check` 通过，与 P0 的 `be_vbe24.c` 改动零交集**；P1-a 需在 GUI 线落地后再 check 一次（见 §3）

## 1. SYS_FILE_WRITE-chunk.patch（1 hunk，`src/task.c`）

`git apply --check` → **OK**。

| 核对点 | 实测 |
|---|---|
| hunk 位置 | `@@ -2131,7 +2131,12 @@`，落在 `isr_syscall` 的 `SYS_FILE_WRITE` 分支 |
| 缺陷仍在 | `src/task.c:2125` `char *wbuf = e3_fw_buf[t->tid];` → `:2134` `if (n > sizeof(wbuf)) n = sizeof(wbuf);` → **sizeof=4** |
| 缓冲实体 | `src/task.c:173` `static char e3_fw_buf[MAX_TASKS][E3_FW_CHUNK];`，`E3_FW_CHUNK 4096`（`task.c:167`） |
| 修改后 | `sizeof(e3_fw_buf[0])` = **4096** → 16384 B 写 = **4 次** `fs_write_raw_mode`（原 4096 次） |
| 语义是否变 | 不变：`r = fs_write_raw_mode(p, wbuf, n, off ? 1 : mode)` 的 truncate 只在第一块（`off==0`）发生；`copy_from_user` 的目标缓冲仍是 4096 B，上限不变 |
| 与 P0 冲突 | 无。P0 = `4dd624b`，`--stat` 只有 `kernel_v25/src/be_vbe24.c`（+7/−1） |

**残余（不改）**：修后仍是 4 次内核调用而非"真一次"。要一次写完须把 `E3_FW_CHUNK` 提到 16384 → `16 × 16384 = 262,144 B`（比现在 +196,608 B bss），与 P1 降 bss 反向，**不做**；探针里用 `calls==4` 作为"分块口径已修"的硬断言。

## 2. P1-a-sb-kvheap.patch（7 hunk / 3 文件）

`git apply --check` → **OK**；`--stat`：`render.h +1`、`kernel.c +2`、`render.c +56/−11`。

| # | Hunk | 复核结果 |
|---|---|---|
| H1 | `render.h` 在 `render_init()` 后加 `render_sb_heap_init()` 原型 | 位置正确（front-end console API 段）；无重名 |
| H2 | `kernel.c` 加 `#include "render.h"` | 当前 `kernel.c` 未直接 include render.h，靠 `vga.h` 间接；显式加不会重复定义（有 `#ifndef RENDER_H` 守卫） |
| H3 | `kernel.c` 在 `kvheap_selftest()` 后调 `render_sb_heap_init()` | 顺序安全：`kernel.c:41 vga_init()` → `src/vga.c:24 render_init()`，**控制台已就绪**才可能 `con_write`；调用点在 `intr_enable()` 之前 → 无抢占竞态；`kvmalloc(uint32_t size, uint32_t align)`（`include/kvheap.h:24`）签名匹配，`align=8` 合法 |
| H4 | `render.c` 加 `#include "kvheap.h"` | 无循环依赖（kvheap.h 只依赖 paging/fs 基本类型） |
| H5 | `sb` 双路径 | `RENDER_SB_STATIC` → `sb_cell_t[10000][100]` + `SB_ROW(k)=sb[k]`；默认 → `sb_cell_t *sb` + `SB_ROW(k)=sb+k*100`。两种写法在 `[x].field` 下同型（数组退化 vs 指针算术），已用 `-DRENDER_SB_STATIC` 双路 `gcc -fsyntax-only` 验过零告警 |
| H6 | `render_sb_heap_init()` + 8 MB 清零循环 | `sb_cell_t` 恰好 8 B（`u32 cp` + 4×`u8`），**无填充字节** → 逐字段赋值不存在"残留垃圾"；`kvmalloc` 不保证清零，循环必要（≈100 万次 8 B 拷贝，量级 10–30 ms，在 `intr_enable()` 前） |
| H7 | 两处归档访问改 `SB_ROW()`（共 10 个字段引用） | 全仓 `render.c` 内 `sb[...]` 只此两处（`scroll_one` 写、`sb_row_to_cell` 读），补丁全覆盖；`sb_count` 在 `render.c:1327` 有 `want > sb_count → want = sb_count` 兜底，**分配失败（count=0）时不会读到 NULL** |

**递归/自噬检查**：`SB:alloc fail` 那行 `con_write` 若触发 `scroll_one()`，此时 `sb_ready==-1` → `SB_READY()` 假 → 跳过归档，不会递归、不会写空指针。✔

**唯一遗留条件**：GUI 线 8 个补丁若动到 `kernel_v25/src/render.c` 或 `kernel.c`，本补丁的上下文可能失效 —— 落地前必须重跑 `git apply --check`（P0 只动 `be_vbe24.c`，今天不冲突）。

## 3. 落地顺序建议（窗口到手后）

1. `git apply --check` 两份补丁（任一失败 → 重生成补丁，不硬合）；
2. 先落 `SYS_FILE_WRITE-chunk`（1 文件，风险最低）→ build + strict + 14 门；
3. 再落 P1-a（动 bss 布局）→ build + strict（核 §P1-a 清单数字）+ 14 门 + 串口 `SB:heap ok`；
4. 两笔**分两个 commit**，回滚互不牵连。
