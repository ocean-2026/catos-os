# CC2 静态证据：`pp_putc` 函数体逐条核对（宿主层，无 QEMU）

对象：`artifacts/cc-bootstrap/R16/g1/cc2.ce`（207,349 B，md5 `25b5164d54ca8798a0a21ae91a53f93e`，即 G1 产出、G5 复用的那份）
反汇编：`objdump -D -b binary -m i386 --adjust-vma=0x2000000`，入口 `0x20067c8`（由字符串 `"preprocess buffer full"` @VA `0x202a904` 的引用点 `0x20067f3` 反查得到）。

参数槽（按 cc.c:654 签名 `pp_putc(char c,char *out,uint32_t *o,uint32_t cap)`）：

| 槽 | 形参 | 证据 |
|---|---|---|
| `0x8(%ebp)` | `c` | `0x2006826 lea 0x8(%ebp),%eax; 0x200682c movsbl (%eax),%eax` |
| `0xc(%ebp)` | `out` | `0x200680d lea 0xc(%ebp); mov (%eax),%eax` → 与 `*o` 相加 |
| `0x10(%ebp)` | `o` | `0x20067d1 lea 0x10(%ebp); mov (%eax),%eax`（守卫与自增都用它） |
| `0x14(%ebp)` | `cap` | `0x20067da lea 0x14(%ebp); mov (%eax),%eax` → `cmp` |

三处关键指令：
- 守卫：`0x20067e3 cmp %eax,%ecx`（`ecx=*o`, `eax=cap`）→ `0x20067e5 setge` → `je 0x200680d`；越界分支 `0x20067f3 mov $0x202a904,%eax; call err_set`。
- 存储：`0x200681e mov (%eax),%eax`（`*o`）→ `0x2006821 add %eax,%ecx`（`out+*o`）→ `0x2006835 mov %cl,(%eax)`。
- 自增回写：`0x2006839 mov 0x10(%ebp),%eax`（`o`）→ `0x2006843 mov (%eax),%eax`（`*o`）→ `add $1` → `0x200684f mov %eax,(%ecx)`。

**结论：CC2 的 `pp_putc` 本体是正确的** —— 守卫读的是真 `*o`/真 `cap`，存储写到真 `out+*o`，自增写回真 `*o`。007 的实测（`cap=139264`、`*o=0`、`&o` 在栈区）与这里完全一致：入参正常，函数体正常。

## 调用链一侧（同样重要）
- `pp_putc` 的 `out` 在 `pp_expand_line` 里由 `0x10(%ebp)` 传入（`0x2006912 lea 0x10(%ebp)`），`o` 由 `0x14` 传入、`cap` 由 `0x18` 传入，**顺序正确**（`0x200692d..0x2006949` 的四次交换把 `(c,out,o,cap)` 摆成调用序）。
- 函数 `0x2007221`（frame 极大，3371 条指令，含对 `pp_expand_line` 的唯一调用 `0x200843c` 与对 `pp_putc` 的唯一调用）在其完整区间内读取形参：`0xc(%ebp)` 47 次、`0x10(%ebp)` 3 次、`0x14(%ebp)` 1 次、`0x1c(%ebp)` 10 次 —— **`out`/`olen`/`cap` 都不是"整段丢形参"**。

> 注：先前我用截断窗口（9855–11338 行）得到"该函数 0 次读 `out`/`cap`"的说法是**窗口截断假象**，已作废，不得引用。

## 下一步（仍需 QEMU）
`out`/`*olen` 的取值只能实测（008 探针已备），静态层面已排到"函数体与调用顺序都对"。若 008 三判据仍全不成立，则要查 `pp_process` 主循环里 `out` 那 3 次读取对应的语句是否就是 `0x20083de` 之后那段（`lea -0x19c(%ebp)` / `lea -0x21c(%ebp)` 的两块栈缓冲），即**是否写进了局部缓冲而不是调用方给的 `out`**。
