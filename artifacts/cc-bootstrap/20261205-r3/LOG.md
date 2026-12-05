# R3 = B1（P0）自举堆扩容 + token 预算重算 —— 工作日志

- 分支: `feat/cc-bootstrap`（worktree `/home/user/work/catos-cc-boot`）
- 主树 `/home/user/work/catos-os` 未触碰；未 push；未合 main。
- 时间盒 75 min；起点约 2026-12-05 08:59 CST，终点 09:35:39 CST，实际约 36 min。

## 1. 起点 / 终点

- 起点前提（已核实）: 主线收口 `f6eacc8` v2.83 晨间交付，门禁 GREEN；开场 `pgrep` 无他人 qemu 实例；`kernel_v25/catos.iso` 已在主树产出。
- 终点状态:
  - 固定点 cc2==cc3: **否**（cc2/cc3 均未产出，stage1 在解析期中止）。
  - 14 门: **verified 14/14**，门禁级全部 GREEN（详见 `evidence/gate-summary.txt`）。
  - strict 链接检查: **RC=0**，0 个 `[link][RISK]`。
  - 堆预算: token 实测 19,581 / 25,000（截断源）；堆字节预算合计 1,020,352 B / payload 1,048,568 B，slack 28,216 B。

## 2. 每步耗时与证据

| 步骤 | 结果 | 证据 |
|---|---|---|
| 改两项常量 → `sh build.sh iso`（约 3 min） | RC=0，产出 catos.iso 12,500,992 B / kernel.pe 1,842,492 B（09:04:36） | `evidence/build.log` |
| `check_link_layout.py --strict` | RC=0，0 RISK，703 条既有静态 BSS arena warn | `evidence/strict.txt` |
| 宿主侧驱动侦察 + 编写 `tests/cc_bootstrap_driver.py` | 磁盘注入 /SRC/CC.C 自检通过，fs verify 0 错 | 驱动源码；`evidence/bootstrap.txt` |
| QEMU 双段自举（driver 真实模式） | stage1 中止 line 461；cc2/cc3 缺失；两次复现一致 | `evidence/bootstrap.txt`、`evidence/verify-bootstrap.log` |
| verify_bootstrap.sh 真实模式接线 | 脚本→驱动→QEMU→回读→比对，端到端 RC=1（产物缺失） | `evidence/verify-bootstrap.log` |
| 全量 14 门（`--no-build`，分片跑） | 14/14 GREEN，payload sha 一致 | `evidence/gate-summary.txt`、`artifacts/gate/20261205-r3/` |
| 收工清理 | 无残留 qemu-system，无 `/tmp/catos_qemu_stage_*` | `evidence/qemu-ps.txt` |

## 3. 堆 / token 预算算式（实算，非拍脑袋）

新堆 `USER_HEAP_MAX = 0x100000`（1 MiB = 1,048,576 B）。
`heap_hdr_t` = 两个 uint32 = 8 B，arena payload = 1,048,576 − 8 = **1,048,568 B**。

cc_alloc 八项请求（i386 结构尺寸：token_t 24 B、sym_t 76 B、stdef_t 1,952 B）:

| 项 | 算式 | 字节 |
|---|---|---|
| OB_MAX 代码缓冲 | 131,072 | 131,072 |
| SRC_MAX 源缓冲 | 98,304 | 98,304 |
| TOK_HEAP token 池 | 25,000 × 24 | 600,000 |
| DATA_MAX 数据缓冲 | 65,536 | 65,536 |
| SYM_MAX 符号表 | 1,024 × 76 | 77,824 |
| STRUCT_MAX 结构表 | 16 × 1,952 | 31,232 |
| REL_MAX 重定位 | 2 × 1,024 × 4 | 8,192 |
| CALLMAX 调用链 | 2 × 1,024 × 4 | 8,192 |

- 固定项（不含 token）合计: **420,352 B**
- token 池: **600,000 B**
- 总预算: **1,020,352 B**；对 payload slack = 1,048,568 − 1,020,352 = **28,216 B（≈27.55 KiB）**。
- `TOK_HEAP`: 旧值 4,800（对应旧 512 KiB 堆 / 4,088 B 余量）→ 新值 **25,000**（= TOK_MAX 编译期上限）。

guest 实测（截断源 98,303 B）: **19,581 tokens**，距 25,000 上限 slack 5,419；按字符比例外推全量 106,751 B ≈ **21,264 tokens**（slack ≈3,736）。token 预算预计够，未触顶。

## 4. 失败判因（三分类，分开写）

### ① 布局敏感（BSS / 影子表面 / arena 地板 / 堆栈 VMA 重叠）
- 新堆 VMA `[0x2100000, 0x2200000)`，栈 VMA `[0x21e0000, 0x2200000)`（USER_STACK_TOP=0x2200000，USER_STACK_SZ=0x20000=128 KiB），**重叠 128 KiB**。堆从 0x2100000 向上增长，逼近 1 MiB 工作集时可能侵入栈区。
- 本轮 guest 在解析期即中止，未走到堆满载分配 / 栈深调用，**未实测到堆栈冲突**；这是 B1 sanctioned 范围外的成对布局改动，本轮只记录、不修。
- link strict 仅有既有的静态 BSS 落在 arena 窗口的 warn（703 条），0 RISK；这些由 supervisor mirror + task_page_is_user 重映射覆盖，非致命。

### ② token / 源预算不足
- token: 未触顶（见 §3）。
- 源缓冲 `SRC_MAX=98,304`（96 KiB，**本轮禁改**）：`cc.c` 实际 **106,751 B**，guest 只读到 **98,303 B**，尾部 **8,448 B** 被截掉。即便堆扩到 1 MiB，96 KiB 源缓冲仍装不下整份 cc.c。这是预算类硬约束，留待后续刀次评估提额，本轮不为绿而放宽 SRC_MAX。

### ③ cc 编不了自身某特性（具体行）
- 首段中止: **cc.c line 461**
  ```c
  #define FNREL_MAX 64
  static int g_fnrel_at[FNREL_MAX];   /* line 461 */
  ```
  解析诊断: `cc: line 461: expected ] [token: id 'FNREL_MAX']`。
- 根因: 本 cc 的预处理只做 `#if/#ifdef/#else/#endif` 行跳过，**不做对象式宏 `#define` 展开**；`FNREL_MAX` 停留为标识符 token。数组尺寸 `const_size()` 只在 enum 常量表 `c_find()` 命中时取值，`#define` 名不在表中 → 返回 0 → 解析器找不到 `OP_RSB`。
- 同类宏-尺寸构造（未编到、先在此处停）: `g_loc[LOC_MAX]`、`g_fnrel_sym[FNREL_MAX]`、`g_apiref[APIREF_MAX]`、`g_drel_at/off[DREL_MAX]`，以及 `stdef_t` 内 `tag[TAG_MAX]`、`m_*[SMEM_MAX]` 等。
- 归属: **B3 预处理面（对象宏展开）缺口**；不是堆/栈布局问题，也不是 token 预算问题。

## 5. 改动清单（B1 范围）

- `kernel_v25/include/paging.h`: `USER_HEAP_MAX` `0x80000` → `0x100000`，注释同步（含堆/栈重叠记录）。
- `kernel_v25/extapp/cc.c`: `TOK_HEAP` 4,800 → 25,000；预算注释表 / ce_main 注释 / 1 MiB 说明同步。
- `tests/cc_bootstrap_driver.py`: 新增宿主侧自举驱动（FatImage 重建带内置应用的盘并注入 `/SRC/CC.C`；QEMU 双段；FAT32 回读 cc2/cc3；PID 隔离 + atexit/finally 清理暂存目录）。
- `tools/verify_bootstrap.sh`: 真实模式接驱动；产物缺失给明确 MISSING 判定；过时注释更新。
- 证据: `artifacts/cc-bootstrap/20261205-r3/`。

未改: SRC_MAX、栈 / arena 布局常量、其它任何源码；未动主树；未 push；未合 main。

## 6. 剩余问题 / 下一刀

- **B3 批②（宿主层）可立即开**: 对象式宏 `#define` 展开——先覆盖数组尺寸 / 常量表达式位置的宏替换，解除 line 461 类失败；再做 `#include` 与极简宏。这是自举链路当前最靠前的硬卡点。
- 源体量: `SRC_MAX` 96 KiB 装不下 106.7K 的 cc.c，需后续刀次评估提额（不在 B1）。
- 堆/栈 VMA 重叠 128 KiB 需在布局刀次成对调整（堆地板或栈顶）。
- **B5 仍未 PASS**: 语言面、300 例、头被 cc 摄入均未达成，与本刀独立。
- 备注: 主机约每 10 分钟周期性重启，后台门禁壳曾被清两次；vprobe 首跑在 strcpy 前中断，重跑 10/10 通过，判为瞬时主机抖动，非本次改动回归。
