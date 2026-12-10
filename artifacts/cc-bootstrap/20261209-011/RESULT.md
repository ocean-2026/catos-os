# 011 真跑（2026-12-09 12:16–12:19，ACQUIRED 12:16 / RELEASED 12:19 rc=0）

窗口：`qemu_window.sh run bootstrap 10`（排队后自动获得锁；前一轮 gate_all 于 12:39 前已 RELEASED，当前锁空、无 qemu 进程）。
探针：`011-putc-args.patch`（`pp_putc` 入口第一次调用时打 `out / o / *o / c / cap`），内置 cc 自检 `image 207786 OK`。

## 串口原文（逐字，`out/run/`）
```
stage1  /SRC/CC.C   R out=35822120 o=36994236 v=0        c=47  cap=139264   → 134664 bytes, 28147 tokens, image 207786, OK -> /BIN/CC2.CE
stage2  /SRC/T1.C   R out=35822120 o=37027520 v=37027520 c=105 cap=139264   → 67 bytes, 31 tokens, page fault eip=0x02018f4b cr2=0x00000001
stage2  /SRC/T3.C   R out=35822120 o=37027520 v=37027520 c=105 cap=139264   → 38 bytes, 10 tokens, page fault eip=0x02018f4b cr2=0x1
stage2  /SRC/T4.C   R out=35822120 o=37027520 v=37027520 c=115 cap=139264   → 314 bytes, 111 tokens, page fault eip=0x02018f4b cr2=0x1
stage2  /BIN/T4.CE  → catos: unknown command: /BIN/T4.CE（产物根本没生成，与零写入一致）
```

## judge011 三判据
| 代号 | 判据 | 结论 |
|---|---|---|
| D1 | `out == 0`（空指针） | **不成立**：`out=35,822,120`，与 stage1 同址且非空 |
| D2 | `*o != 0` | **命中**：`v = 37,027,520` |
| D3 | `cap != 139,264` | **不成立**：`cap=139,264` |

## 根因（静态反汇编，可复核）
`v = 37,027,520` 恰好等于 `o` 指针本身（即 `&o`）。这不是"`*o` 存了个大数"，而是 **CC2 在守卫表达式里少解了一层引用**。看 CC2 的 `pp_putc`（`0x20067c8`，`host/cc2-putc-guard.asm`）：

```
20067d1: lea 0x10(%ebp),%eax     ; &o（实参槽）
20067d7: mov (%eax),%eax         ; eax = o（指针值）—— 到这里就停了
20067d9: push %eax
20067da: lea 0x14(%ebp),%eax
20067e0: mov (%eax),%eax         ; cap
20067e2: pop  %ecx
20067e3: cmp  %eax,%ecx          ; 比较的是 o(指针) vs cap
20067e5: setge %al
```

即 `if (*o >= cap)` 被编成 `if (o >= cap)`，**37,027,520 >= 139,264 恒真** ⇒ 每次 `pp_putc` 都走 0x20067f3 的 `err_set` + `ret` 早退 ⇒ 一个字节都不写、`*o` 从不自增 ⇒ `pp_len` 变垃圾（67/38/314）⇒ 31/10/111 tokens ⇒ 随后 `cr2=0x1` 页错误。
同一个函数里另外两处却**是对的**（双次解引用）：`out[*o]` 在 `0x2006816/0x200681e`（`lea 0x10 → mov → mov`）、`(*o)++` 在 `0x2006843`。所以不是"整个函数都错"，而是**比较表达式里的 `*o` 被折叠**。

> 为什么没看到 `cc: preprocess: ...`：`pp_putc` 的早退只置 `g_err`，`pp_process` 仍返回 1，主流程那句提示挂在 `!pp_process` 上；`g_err` 要到 `parse_program()` 之后才查，而页错误先发生。

## 宿主侧对照（`host/`，可重跑）
用 `.cc_host`（同一份 `cc.c` 由 gcc 编成的内置 cc）编三个最小用例，**同样的语句形态却编出正确的一次两次解引用**：
- `m1.c`（`unsigned int *o` + 单语句 if）：`0x200000e lea 0x10; 0x2000014 mov; 0x2000016 mov`（双次，正确）
- `m2.c`（`uint32_t` typedef 版本）：同样双次，正确
- `m3.c`（带花括号 + `err_set` 调用，与 cc.c 逐字同形）：同样双次，正确

## 结论
1. **G5 的单一因果找到了**：CC2 把 `pp_putc` 的守卫 `if (*o >= cap)` 编成 `if (o >= cap)`，指针值恒大于 cap，导致整份预处理输出"静默丢弃"，零写入 → `0 tokens`/垃圾 token → 页错误。K1/K2/K3、cap 传参、伪宏、`pp_ident` 全部由此收束，不再需要新假设。
2. **缺陷是"上下文相关"的 codegen 缺陷**：同形语句在 `m1/m2/m3` 里正确，在 4,000 行的 `cc.c` 里这一处漏解引用 ⇒ 下一步不是改内核逻辑，而是定位编译器在**什么条件下**丢掉这层解引用。
3. `out` 指针、`cap`、`*o` 存储本身全部正常（D1/D3 不成立）——"输出侧参数"这条线彻底关闭。

## 下一步（012，宿主侧先做，不占 QEMU）
- 宿主二分：把 `pp_putc` 及其前置上下文（`err_set`/`slen`/`sncpy`/`pp_resolve` 那段）搬进独立 `m4.c` 逐段加长，直到复现单次解引用；命中即可给出精确触发条件（估计与"同一函数内先出现过 `out[*o]` 或参数数量/栈槽重排"有关）。
- 同时给 012 真跑探针草案：在 `pp_putc` 内同一时刻打印两种写法 —— `uint32_t v1 = *o;` 与 `uint32_t v2 = o[0];`，若 `v1=&o` 而 `v2=0`，把"漏解引用"钉死在 `*` 形态（而非存储/栈槽）。
- 在拿到触发条件前**不改内核逻辑**；修法二选一：修 codegen（正解）或临时把守卫改成 `o[0] >= cap`（须过 14 门 + strict）。
