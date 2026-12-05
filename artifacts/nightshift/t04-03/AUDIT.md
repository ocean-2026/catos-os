# T-2026-12-04-03 审计：ring3 arena 窗口 `[0x02000000,0x02800000)` 内的内核静态表

- 日期：2026-12-05
- 对象：待办 T-2026-12-04-03（截止 2026-12-07）
- 结论级别：**已审·方案定稿（未实改）**。本轮不实改的原因见 §6。
- 证据：`artifacts/nightshift/t04-03/strict-at-head.txt`（对 HEAD 构建产物 `kernel.pe` sha256 `b38f013afb0cafce8d90325ae468879f275e398d2a9562318e01c055fbb13ef2` 跑 `check_link_layout.py --strict`，RC=0）、基线 `artifacts/nightshift/t01-pre/strict-baseline.txt`。

## 1. 方法

1. 冻结当前 HEAD 的 `kernel.pe`，直接对**现有产物**跑 `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict`（只读，不构建、不跑 QEMU，因此与同期其它构建/门禁无冲突）。
2. 解析输出里全部 `static \`name\` A..B sits in the arena window` 行，按 `(name, 起址, 止址, 字节数)` 建表统计。
3. 对每个**≥4 KiB** 的对象回源码定位归属 TU、类型与用途，判断「是否会被用户页覆盖 / 是否在 caller CR3 上解引用」。
4. 与 T-09（`lfb_pde_last` 被用户帧垃圾值覆盖 → `kdir` 越界读）、T-2026-12-04-01（`fat_cache` 跨地板）的既有根因模型对齐，不另立新说。

## 2. 统计（HEAD 实测）

| 指标 | 数值 |
|---|---|
| 窗口内静态对象条数 | **702** |
| 其中 ≥ 4096 B 的对象 | **63** 张 |
| ≥ 4096 B 对象合计字节 | **1,476,524 B（≈1.41 MiB）** |
| 跨地板（起始地址 < 0x02000000）的对象 | **1 张：`tmp_cells`** |

> 即：待办里点名的 5 项只是**最大**的几张，窗口内实际躺着 1.41 MiB 的静态缓冲，风险面是系统性的，不是个别符号。

## 3. 待办点名的 5 张表：归属与形态

| 符号 | 归属 TU | 地址范围 | 字节 | 全在窗口 / 跨地板 | 类型与用途 |
|---|---|---|---|---|---|
| `tmp_cells` | `src/render.c:33` | `0x01ffb720..0x02022820` | 160,000 | **跨地板 141,344 B** | `con_cell_t[CON_MAX_ROWS][CON_MAX_COLS]` 滚动重排用双缓冲 |
| `cells` | `src/render.c:32` | `0x02022820..0x02049920` | 160,000 | 全在窗口 | 同上，主屏字符网格影子 |
| `S` | `src/ssh.c:177`（`struct` 结束处） | `0x020df000..0x020fcd60` | 122,208 | 全在窗口 | SSH 会话结构体（含 `s_body/s_shell_payload/s_loop_payload` 各 `SSH_IN_MAX`、`s_out`、8 KiB 输出缓冲等），单个静态实例 |
| `slots` | `src/gui/btable.c:13` | `0x02141520..0x02158d20` | 96,256 | 全在窗口 | `block slots[GUI_MAX_BLOCKS=256]` 块表 |
| `slots` | `src/gui/anim.c:36` | `0x02171400..0x021714e0` | 224 | 全在窗口 | `anim_slot_t slots[ANIM_SLOTS=16]` |
| `slots` | `src/gui/svg.c:557` | `0x02171d20..0x02172020` | 768 | 全在窗口 | `struct svg_icon slots[SVG_CACHE_SLOTS=8]` 图标缓存 |

（`slots` 三个同名符号分别在 `anim.o`/`svg.o`/`btable.o`，按大小 224 / 768 / 96,256 B 与源码数组维度一一对上，无歧义。）

其余 ≥4 KiB 的大件（供下轮排队）：`tcp`（netstack，69,668 B）、`tool_buf`（49,184 B）、`g_raw`/`g_ser`/`whole.6`/`g_nodes`/`g_tmp`（各 ≈46–47 KiB）、`rbuf.0`（32,768 B）等，完整清单见证据文件。

## 4. 危害模型（为什么在窗口里就等于有风险）

1. 窗口 `[0x02000000,0x02800000)` 是 **ring3 用户页/帧**的映射区。内核静态表落在里面，就存在「同一 VA 被用户帧占用」的可能：用户任务拿到该 VA 的帧并写入 → 内核表被**用户数据覆盖**（T-09 的实证路径：`lfb_pde_last` 被覆盖 → `kdir` 越界读）。
2. `paging.c` 的 B′ supervisor mirror 只解决**可达性**（caller CR3 上内核页仍然可读），**不解决覆盖**：mirror 不阻止用户页在同一 VA 建立映射。
3. 因此判据不是「这张表是否在 caller CR3 上解引用」，而是两条取其一即可定案：
   - **位置类风险**：任何落在窗口内的可写静态表，只要其 VA 可能被 arena 分配器发出去，就存在被覆盖的窗口期；
   - **可达类风险**：即使未被覆盖，若该表在用户 CR3 下被读写，读到垃圾就是错误数据。

   `cells/tmp_cells`（`con_write`/滚动路径，shell 与 `sys_write` 都会走）、`S`（SSH 会话，网络中断/软中断路径）、`slots`（GUI 绘制）三者都同时命中两条。

## 5. 处理方案（下轮按此执行，不改口径）

**A 档 · 钉地板（首选，与 T-09/T-04-01 同法）**
- 对象：`tmp_cells`+`cells`（`render.o`，320,000 B）、`S`（`ssh.o`，122,208 B）、`slots`（`btable.o` 96,256 B、`anim.o` 224 B、`svg.o` 768 B）。
- 做法：`kernel_v25/build.sh` 的**两条**源清单（普通与 provisional 链）里把这些 `.o` 前置到 `paging.o` 之后、`fat.o` 之前的位置，使其落在地板 `0x02000000` 以下；地板下可用余量按 T-04-01 记录 ≈8.17 MiB，容纳 ≈540 KiB 足够。
- 注意：`render.o`/`ssh.o` 移动会牵动全部后续符号地址，**必须**重跑 `check_link_layout.py --strict` + 全量 14 门 + vprobe canary（T-09 的教训）。
- 验收：strict 输出中上述 6 个符号不再出现在窗口警告里；`nm -S build/kernel.pe` 显示其地址 < `0x02000000` 且余量 > 1 MiB；14/14 GREEN，payload 记录在案。

**B 档 · 证明 + 护栏（不能钉的）**
- 对体积过大或与 interrupt-latency 相关、钉到地板会破坏缓存局部性的对象（如 `tcp`、46 KiB 级缓冲簇），写「不在用户 CR3 路径解引用」的代码证明（file:line + 调用链），并在 `check_link_layout.py` 增加**分级**：≥4 KiB 且全在窗口 → `[link][risk]`，跨地板 → `[link][fatal]`（`--strict` 下致命）。
- 现状不允许直接把 63 张全判 fatal（会让当前树红），因此分两步：先引入 `[link][risk]` 级别（只报告、不影响 RC），把 63 张列成待清账清单；钉完 A 档后再把 `render/ssh/btable` 三个 TU 纳入 strict 致命表，防回归。

**C 档 · 明确不修**
- 窗口内 ≥4 KiB 但**只读**（`.rodata` 里的字模表等）不属本项：只读段被覆盖会立刻崩溃且可被探针发现，性价比低，不在本项范围。需在清单里标注「只读·不修」。

## 6. 本轮为什么只出方案不实改

- 本轮主线是 T-2026-12-04-02（构建非确定性），其修复本身就改 `kernel_v25/build.sh` 的两条清单；若同时改清单做「钉地板」，两边**同文件同段落冲突**，且 QEMU 单实例（常驻子代理在跑自举线门禁）不允许并行跑第二套 14 门。
- 钉地板属于「改布局 → 必须整套 strict + 14 门 + canary」的 1–1.5 h 闭环，串行做才不失真。故本轮只交付**已审定的方案与清单**，实改排下一轮，且必须排在 T-02 合入之后。

## 7. 未完成 / 需后续

1. A 档实改 + strict + 14 门（下轮）。
2. B 档 `[link][risk]` 分级与 63 张清单成文（脚本改动，不含内核构建）。
3. 702 条里 <4 KiB 的 639 条未逐条判；按 §4 判据它们属「标量/小结构」，与 T-09 的覆盖型风险同型但影响面小，建议并入 B 档清单统一看，不单独造轮次。
