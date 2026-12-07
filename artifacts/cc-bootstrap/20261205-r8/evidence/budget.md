# R8 组合 C 预算与 VMA 对照

## 堆内九项工作集（i386 结构尺寸；token_t 24 B / sym_t 76 B / stdef_t 1952 B）

| 工作集 | 计算 | 字节 |
|---|---|---:|
| OB_MAX | 代码对象 | 131,072 |
| SRC_MAX | 源缓冲（128 KiB） | 131,072 |
| g_pp scratch | 预处理展开（第九项，R8 计入） | 131,072 |
| TOK_HEAP × sizeof(token_t) | 28,000 × 24 | 672,000 |
| DATA_MAX | 数据段 | 65,536 |
| SYM_MAX × sizeof(sym_t) | 1,024 × 76 | 77,824 |
| STRUCT_MAX × sizeof(stdef_t) | 16 × 1,952 | 31,232 |
| 2 × REL_MAX × sizeof(int) | 2 × 1,024 × 4 | 8,192 |
| 2 × CALLMAX × sizeof(int) | 2 × 1,024 × 4 | 8,192 |
| **合计** | | **1,256,192** |

- 可用 arena payload = `USER_HEAP_MAX 0x140000` − `sizeof(heap_hdr_t)` = **1,305,568 B**
- **slack = 49,376 B**，fits=True。
- 实测 token 峰值：**27,551**（28,000 池内）；源长 131,071 B（128 KiB 池内）。

## 两段用户 VMA（`kernel_v25/include/paging.h`，组合 C 后）

| 段 | 起 | 止 | 大小 |
|---|---:|---:|---:|
| 堆 VMA | `0x2100000` | `0x2240000` | `0x140000`（1.25 MiB） |
| 栈 VMA | `0x2320000` | `0x2340000` | `0x20000`（128 KiB） |

- 栈守卫页：`USER_STACK_GUARD = 0x231f000`（栈底 `0x2320000` 之下一页）。
- 堆尾 → 栈底间隙：`0x2320000 − 0x2240000 = 0xe0000` = **896 KiB**。
- **overlap = False**（堆 `[0x2100000,0x2240000)` 与栈 `[0x2320000,0x2340000)` 不相交）。
- 栈顶 `0x2340000` < `USER_ARENA_END 0x2400000`，未触 mmap 扩展 arena（PDE 9）。
- task.c 栈/堆映射全部走上述宏，无硬编码旧栈址（已 grep 核实）。

## 常量落地对照

| 常量 | R7 | R8 |
|---|---:|---:|
| `USER_HEAP_MAX` | `0x100000`（1 MiB） | `0x140000`（1.25 MiB） |
| `USER_STACK_TOP` | `0x2300000` | `0x2340000` |
| `SRC_MAX` | 112 KiB（114,688） | 128 KiB（131,072） |
| `TOK_MAX` / `TOK_HEAP` | 25,000 | 28,000 |

## 留 R9（本刀按约束未扩）

- `DATA_MAX = 65,536`（64 KiB）：stage1 在发射阶段 `data section full`，
  失败时未打印已填字节数；R9 需在 `err_set("data section full")` 处补 `g_dlen` 用量计数，
  再据实测决定扩容幅度（受堆 slack 49,376 B 约束，扩 DATA 须同步重算九项预算）。
