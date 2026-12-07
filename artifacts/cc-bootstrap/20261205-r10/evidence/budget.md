# R10 九项工作集预算 / 池用量复核

## 1. R10 相对 R9 的改动

- 本刀**未动** `paging.h` 与 `src/**`；只在 `extapp/cc.c` 内抬高两个重定位/调用池。
- `REL_MAX` 1024 → **1536**；`CALLMAX` 1024 → **1536**（各 +512 槽，每槽 2×4 B）。
- 其余池沿用 R9 落地值：`DATA_MAX=131072`、`SYM_MAX=1024`、`STRUCT_MAX=16`、
  `TOK_HEAP=28000`、`OB_MAX=SRC_MAX=131072`。

## 2. 九项工作集预算（i386：token_t 24 B / sym_t 76 B / stdef_t 1952 B）

| 工作集 | 计算 | 字节 |
|---|---|---:|
| OB_MAX（代码对象） | | 131,072 |
| SRC_MAX（源缓冲） | 128 KiB | 131,072 |
| g_pp scratch（预处理展开） | SRC_MAX | 131,072 |
| TOK_HEAP × sizeof(token_t) | 28,000 × 24 | 672,000 |
| DATA_MAX（R9） | 128 KiB | 131,072 |
| SYM_MAX × sizeof(sym_t) | 1,024 × 76 | 77,824 |
| STRUCT_MAX × sizeof(stdef_t) | 16 × 1,952 | 31,232 |
| 2 × REL_MAX × sizeof(int) | 2 × 1,536 × 4 | 12,288 |
| 2 × CALLMAX × sizeof(int) | 2 × 1,536 × 4 | 12,288 |
| **合计** | | **1,329,920** |

- `USER_HEAP_MAX = 0x150000`（1.3125 MiB = 1,376,256 B）；可用 payload = 1,371,104 B。
- **slack = 41,184 B（≥16 KiB 余量）**，fits=True。两池共 +8,192 B（R9 slack 49,376 → 41,184）。
- 未压任何其他池；`DATA_MAX` / CE 静态 BSS / 静态后备尺寸均未变。

## 3. 实测用量（宿主重建 cc_host，自编译 cc.c）

| 池 | 峰值 | 容量 | 余量 |
|---|---:|---:|---:|
| source | 131,071 B | 131,072 | 1 |
| tokens | 27,457 | 28,000 | 543 |
| code (`g_olen`) | 117,253 B | 131,072 | 13,819 |
| data (`g_dlen`) | 87,954 B | 131,072 | 43,118 |
| image | 205,231 B | — | — |
| symbols | 898 | 1,024 | 126（临近，下一刀若再撞 `too many symbols` 需评估） |

> 抬高 REL/CALL 之前宿主逐级撞过：call 1251、rel 1086；抬高后越过池卡点，
> 宿主段已能把源解析到完成（探针 VERDICT: parsed to completion）。

## 4. VMA / span（沿用 R9，未改）

- 堆 VMA `[0x2100000,0x2250000)`，栈 VMA `[0x2330000,0x2350000)`，间隙 896 KiB；
  守卫页 `0x232f000`；`USER_ARENA_END 0x2400000`。overlap=False。
- strict 链接布局检查 `check_link_layout.py --strict` **rc=0**（仅有既存 arena-window 静态告警）。
